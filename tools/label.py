#!/usr/bin/env python3
"""Разметка позиций учителем и упаковка для обучения.

1. Берёт сырые файлы datagen ("fen | результат"), выбрасывает битые и повторяющиеся строки.
2. Пропатченный Stockfish 15 (команда evalfens) дописывает свою оценку.
3. Движок Mittens командой pack превращает всё в бинарный файл для train.py.

Пример:
	python3 tools/label.py --raw data/raw*.txt --sf ../sf/stockfish15 --engine ./mittens --out data/train.bin
"""
import argparse
import os
import subprocess

import chess


def main():
	ap = argparse.ArgumentParser()
	ap.add_argument("--raw", nargs="+", required=True)
	ap.add_argument("--sf", required=True)
	ap.add_argument("--engine", required=True)
	ap.add_argument("--out", required=True)
	args = ap.parse_args()

	base = os.path.splitext(os.path.abspath(args.out))[0]
	clean = base + "_clean.txt"
	labeled = base + "_labeled.txt"
	seen = set()
	kept = bad = dup = 0
	with open(clean, "w") as fo:
		for path in args.raw:
			for line in open(path):
				parts = line.strip().split("|")
				if len(parts) != 2:
					bad += 1
					continue
				fen = parts[0].strip()
				try:
					b = chess.Board(fen)
				except ValueError:
					bad += 1
					continue
				if not b.is_valid() or b.is_check():
					bad += 1
					continue
				key = " ".join(fen.split()[:4])
				if key in seen:
					dup += 1
					continue
				seen.add(key)
				fo.write(f"{fen} | {parts[1].strip()}\n")
				kept += 1
	print(f"clean: {kept} kept, {bad} broken, {dup} duplicates", flush=True)

	out = subprocess.run([args.sf], input=f"evalfens {clean} {labeled}\nquit\n", capture_output=True, text=True).stdout
	print(out.strip().splitlines()[-1], flush=True)
	out = subprocess.run([args.engine], input=f"pack {labeled} {os.path.abspath(args.out)}\nquit\n", capture_output=True, text=True).stdout
	print(out.strip().splitlines()[-1], flush=True)


if __name__ == "__main__":
	main()
