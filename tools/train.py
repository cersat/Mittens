#!/usr/bin/env python3
"""Обучение NNUE для Mittens.

Вход: бинарные файлы от команды движка `pack` (по 72 байта на позицию).
Архитектура: (768*4 король-вёдер -> HID) x 2 перспективы -> 8 выходных вёдер (по числу фигур), SCReLU.
Цель: lam * оценка учителя (Stockfish 15) + (1 - lam) * результат партии.

Пример:
	python3 tools/train.py --data data/train.bin --out mittens.nnue --epochs 20
"""
import argparse
import math
import os
import struct
import time

import numpy as np
import torch
import torch.nn as nn

HID = 512
BUCKETS = 8
QA = 255
QB = 64
SCALE = 400
KB = 4
IN = 768 * KB
PAD = IN

REC = np.dtype([
	("cp", "<i2"), ("wdl", "u1"), ("stm", "u1"), ("count", "u1"),
	("pad", "u1", 3), ("pcs", "<u2", 32),
])


def load(paths):
	sizes = [os.path.getsize(p) // REC.itemsize for p in paths]
	data = np.empty(sum(sizes), dtype=REC)
	o = 0
	for p, k in zip(paths, sizes):
		data[o:o + k] = np.memmap(p, dtype=REC, mode="r")
		o += k
	n = len(data)
	us = np.empty((n, 32), dtype=np.int16)
	them = np.empty((n, 32), dtype=np.int16)
	step = 1 << 18
	idx32 = np.arange(32)[None, :]
	for i in range(0, n, step):
		d = data[i:i + step]
		pcs = d["pcs"].astype(np.int32)
		valid = idx32 < d["count"].astype(np.int32)[:, None]
		pc, sq = pcs // 64, pcs % 64
		color, typ = pc // 6, pc % 6
		is_k = valid & (typ == 5)
		feats = []
		for persp in (0, 1):
			ksq = np.where(is_k & (color == persp), sq, 0).sum(axis=1)
			if persp == 1:
				ksq = ksq ^ 56
			f, r = ksq & 7, ksq >> 3
			mir = (f >= 4).astype(np.int32)
			f = np.where(mir == 1, f ^ 7, f)
			kb = np.where(r == 0, np.where(f < 2, 0, 1), np.where(r <= 2, 2, 3))
			osq = sq ^ (56 if persp == 1 else 0)
			osq = osq ^ (7 * mir[:, None])
			own = np.where(color == persp, 0, 384)
			feats.append(np.where(valid, kb[:, None] * 768 + own + typ * 64 + osq, PAD))
		white, black = feats
		stm = d["stm"].astype(np.int32)[:, None]
		us[i:i + step] = np.where(stm == 0, white, black)
		them[i:i + step] = np.where(stm == 0, black, white)
	cp = np.clip(data["cp"].astype(np.float32), -3000, 3000)
	wdl = data["wdl"].astype(np.float32) / 2.0
	bucket = np.minimum((data["count"].astype(np.int64) - 2) // 4, BUCKETS - 1)
	return us, them, cp, wdl, bucket


class Net(nn.Module):
	def __init__(self):
		super().__init__()
		self.ft = nn.EmbeddingBag(PAD + 1, HID, mode="sum", padding_idx=PAD)
		self.ft_bias = nn.Parameter(torch.zeros(HID))
		self.out = nn.Linear(2 * HID, BUCKETS)
		with torch.no_grad():
			self.ft.weight.normal_(0.0, 0.04)
			self.ft.weight[PAD].zero_()
			self.out.weight.normal_(0.0, 0.04)
			self.out.bias.zero_()

	def forward(self, us, them, bucket):
		a = self.ft(us) + self.ft_bias
		b = self.ft(them) + self.ft_bias
		x = torch.cat([torch.clamp(a, 0, 1) ** 2, torch.clamp(b, 0, 1) ** 2], dim=1)
		return self.out(x).gather(1, bucket[:, None]).squeeze(1)

	def clip(self):
		with torch.no_grad():
			self.ft.weight.clamp_(-1.98, 1.98)
			self.ft.weight[PAD].zero_()
			self.out.weight.clamp_(-1.98, 1.98)


def export(net, path):
	w1 = net.ft.weight.detach().numpy()[:IN]
	b1 = net.ft_bias.detach().numpy()
	w2 = net.out.weight.detach().numpy()
	b2 = net.out.bias.detach().numpy()
	q_w1 = np.clip(np.round(w1 * QA), -32767, 32767).astype("<i2")
	q_b1 = np.clip(np.round(b1 * QA), -32767, 32767).astype("<i2")
	q_w2 = np.clip(np.round(w2 * QB), -127, 127).astype("<i2")
	q_b2 = np.round(b2 * QA * QB).astype("<i4")
	with open(path, "wb") as f:
		f.write(b"MTN3")
		f.write(struct.pack("<III", HID, BUCKETS, KB))
		f.write(q_w1.tobytes())
		f.write(q_b1.tobytes())
		f.write(q_w2.tobytes())
		f.write(q_b2.tobytes())
	return os.path.getsize(path)


def main():
	ap = argparse.ArgumentParser()
	ap.add_argument("--data", nargs="+", required=True)
	ap.add_argument("--out", default="mittens.nnue")
	ap.add_argument("--epochs", type=int, default=20)
	ap.add_argument("--batch", type=int, default=16384)
	ap.add_argument("--lr", type=float, default=0.001)
	ap.add_argument("--lam", type=float, default=1.0, help="доля оценки учителя в цели")
	ap.add_argument("--threads", type=int, default=2)
	args = ap.parse_args()

	torch.set_num_threads(args.threads)
	torch.manual_seed(1)
	t0 = time.time()
	us, them, cp, wdl, bucket = load(args.data)
	n = len(cp)
	print(f"positions: {n}, loaded in {time.time() - t0:.1f}s", flush=True)

	rng = np.random.default_rng(1)
	perm = rng.permutation(n)
	nval = min(100000, max(1, n // 100))
	val_idx, tr_idx = perm[:nval], perm[nval:]

	us_t = torch.from_numpy(us)
	them_t = torch.from_numpy(them)
	bucket_t = torch.from_numpy(bucket)
	target_t = args.lam * torch.sigmoid(torch.from_numpy(cp) / SCALE) + (1 - args.lam) * torch.from_numpy(wdl)

	net = Net()
	opt = torch.optim.AdamW(net.parameters(), lr=args.lr, weight_decay=0.0)
	sched = torch.optim.lr_scheduler.CosineAnnealingLR(opt, T_max=args.epochs, eta_min=args.lr * 0.03)

	def batch_loss(b):
		p = torch.sigmoid(net(us_t[b].long(), them_t[b].long(), bucket_t[b]))
		return ((p - target_t[b]) ** 2).mean()

	def val_loss():
		net.eval()
		with torch.no_grad():
			tot = 0.0
			for i in range(0, len(val_idx), 65536):
				b = torch.from_numpy(val_idx[i:i + 65536])
				tot += batch_loss(b).item() * len(b)
		net.train()
		return tot / len(val_idx)

	best = math.inf
	for ep in range(args.epochs):
		te = time.time()
		order = torch.from_numpy(rng.permutation(tr_idx))
		run = 0.0
		nb = 0
		for i in range(0, len(order), args.batch):
			loss = batch_loss(order[i:i + args.batch])
			opt.zero_grad(set_to_none=True)
			loss.backward()
			opt.step()
			net.clip()
			run += loss.item()
			nb += 1
		sched.step()
		vl = val_loss()
		mark = ""
		if vl < best:
			best = vl
			export(net, args.out)
			mark = " *saved"
		print(f"epoch {ep + 1}/{args.epochs} train {run / nb:.6f} val {vl:.6f} lr {sched.get_last_lr()[0]:.6f} {time.time() - te:.0f}s{mark}", flush=True)

	print(f"done, best val {best:.6f}, net -> {args.out}")


if __name__ == "__main__":
	main()
