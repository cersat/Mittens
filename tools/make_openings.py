#!/usr/bin/env python3
"""Генерирует набор сбалансированных дебютов: случайные 8 полуходов,
затем Stockfish проверяет, что позиция примерно равная.

Пример:
	python3 tools/make_openings.py --sf ../sf/stockfish15 --count 200 --out tools/openings.epd
"""
import argparse
import random

import chess
import chess.engine


def main():
	ap = argparse.ArgumentParser()
	ap.add_argument("--sf", required=True)
	ap.add_argument("--count", type=int, default=200)
	ap.add_argument("--plies", type=int, default=8)
	ap.add_argument("--maxcp", type=int, default=60)
	ap.add_argument("--out", default="openings.epd")
	args = ap.parse_args()

	rnd = random.Random(2026)
	sf = chess.engine.SimpleEngine.popen_uci(args.sf)
	seen = set()
	out = []
	while len(out) < args.count:
		b = chess.Board()
		for _ in range(args.plies):
			moves = list(b.legal_moves)
			if not moves:
				break
			b.push(rnd.choice(moves))
		if b.is_game_over():
			continue
		epd = b.epd()
		if epd in seen:
			continue
		info = sf.analyse(b, chess.engine.Limit(depth=12))
		sc = info["score"].white().score(mate_score=100000)
		if abs(sc) <= args.maxcp:
			seen.add(epd)
			out.append(epd)
	sf.quit()
	with open(args.out, "w") as f:
		for e in out:
			f.write(e + "\n")
	print(f"{len(out)} openings -> {args.out}")


if __name__ == "__main__":
	main()
