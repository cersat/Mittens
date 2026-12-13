#!/usr/bin/env python3
"""Потоком качает базу оценок Lichess (lichess_db_eval.jsonl.zst) и вытаскивает
тихие позиции: без шаха, и первый ход лучшей линии — не взятие и не превращение.

Пишет строки "fen | 0.5" (результат партии неизвестен, при обучении берётся только оценка учителя).

Пример:
	python3 tools/lichess_fens.py --count 12000000 --out data/lichess.txt
"""
import argparse
import io
import json
import sys
import urllib.request

import chess
import zstandard

URL = "https://database.lichess.org/lichess_db_eval.jsonl.zst"


def quiet(fen, move):
	try:
		b = chess.Board(fen)
	except ValueError:
		return False
	if b.is_check() or not b.is_valid():
		return False
	try:
		m = chess.Move.from_uci(move)
	except ValueError:
		return False
	if m.promotion or b.is_capture(m) or b.gives_check(m):
		return False
	return True


def main():
	ap = argparse.ArgumentParser()
	ap.add_argument("--count", type=int, default=1000000)
	ap.add_argument("--out", required=True)
	ap.add_argument("--skip", type=int, default=0, help="пропустить первые N строк базы")
	args = ap.parse_args()

	req = urllib.request.urlopen(URL)
	reader = io.TextIOWrapper(zstandard.ZstdDecompressor().stream_reader(req), encoding="utf-8")
	kept = seen = 0
	with open(args.out, "w") as fo:
		for line in reader:
			seen += 1
			if seen <= args.skip:
				continue
			try:
				d = json.loads(line)
				line0 = d["evals"][0]["pvs"][0]["line"].split()[0]
			except (KeyError, IndexError, ValueError):
				continue
			fen = d["fen"] + " 0 1"
			if not quiet(fen, line0):
				continue
			fo.write(fen + " | 0.5\n")
			kept += 1
			if kept % 200000 == 0:
				print(f"read {seen}, kept {kept}", flush=True)
			if kept >= args.count:
				break
	print(f"done: read {seen}, kept {kept}", flush=True)


if __name__ == "__main__":
	sys.exit(main())
