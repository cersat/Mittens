#!/usr/bin/env python3
"""Матч двух UCI-движков с подсчётом Elo.

Каждый дебют играется дважды, со сменой цветов.

Пример:
	python3 tools/match.py --e1 ./mittens --e2 ../sf/stockfish15 --games 40 --tc 10+0.1 \
		--openings tools/openings.epd --opt2 "UCI_LimitStrength=true" --opt2 "UCI_Elo=2000"
"""
import argparse
import math
import random
import threading
import time
from concurrent.futures import ThreadPoolExecutor

import chess
import chess.engine


def parse_opts(lst):
	res = {}
	for s in lst or []:
		k, v = s.split("=", 1)
		if v.lower() in ("true", "false"):
			v = v.lower() == "true"
		else:
			try:
				v = int(v)
			except ValueError:
				pass
		res[k] = v
	return res


def elo(score):
	score = min(max(score, 1e-4), 1 - 1e-4)
	return -400 * math.log10(1 / score - 1)


def play_game(e1, e2, fen, e1_white, base, inc, maxmoves=400):
	board = chess.Board(fen)
	clocks = {chess.WHITE: base, chess.BLACK: base}
	white = e1 if e1_white else e2
	black = e2 if e1_white else e1
	while not board.is_game_over(claim_draw=True) and board.ply() < maxmoves:
		eng = white if board.turn == chess.WHITE else black
		lim = chess.engine.Limit(white_clock=clocks[chess.WHITE], black_clock=clocks[chess.BLACK],
		                         white_inc=inc, black_inc=inc)
		t = time.time()
		r = eng.play(board, lim)
		used = time.time() - t
		clocks[board.turn] -= used
		if clocks[board.turn] < 0:
			return ("0-1" if board.turn == chess.WHITE else "1-0"), "time"
		clocks[board.turn] += inc
		if r.move is None:
			break
		board.push(r.move)
	if board.ply() >= maxmoves:
		return "1/2-1/2", "maxmoves"
	return board.result(claim_draw=True), "rules"


def main():
	ap = argparse.ArgumentParser()
	ap.add_argument("--e1", required=True)
	ap.add_argument("--e2", required=True)
	ap.add_argument("--opt1", action="append")
	ap.add_argument("--opt2", action="append")
	ap.add_argument("--games", type=int, default=20)
	ap.add_argument("--tc", default="10+0.1")
	ap.add_argument("--openings", default=None)
	ap.add_argument("--concurrency", type=int, default=1)
	ap.add_argument("--seed", type=int, default=1)
	args = ap.parse_args()

	base, inc = (float(x) for x in args.tc.split("+"))
	if args.openings:
		fens = [l.strip().split(" ;")[0] for l in open(args.openings) if l.strip()]
		if len(fens[0].split()) == 4:
			fens = [f + " 0 1" for f in fens]
	else:
		fens = [chess.STARTING_FEN]
	random.Random(args.seed).shuffle(fens)
	o1, o2 = parse_opts(args.opt1), parse_opts(args.opt2)

	lock = threading.Lock()
	stats = {"w": 0, "d": 0, "l": 0, "time": 0}

	def worker(pair_ids):
		e1 = chess.engine.SimpleEngine.popen_uci(args.e1.split())
		e2 = chess.engine.SimpleEngine.popen_uci(args.e2.split())
		e1.configure(o1)
		e2.configure(o2)
		try:
			for gi in pair_ids:
				fen = fens[(gi // 2) % len(fens)]
				e1_white = gi % 2 == 0
				res, how = play_game(e1, e2, fen, e1_white, base, inc)
				with lock:
					if res == "1/2-1/2":
						stats["d"] += 1
					elif (res == "1-0") == e1_white:
						stats["w"] += 1
					else:
						stats["l"] += 1
					if how == "time":
						stats["time"] += 1
					n = stats["w"] + stats["d"] + stats["l"]
					sc = (stats["w"] + 0.5 * stats["d"]) / n
					print(f"game {n}/{args.games}: {res} ({how})  e1 +{stats['w']} ={stats['d']} -{stats['l']}  score {sc:.3f}  elo {elo(sc):+.0f}", flush=True)
		finally:
			e1.quit()
			e2.quit()

	ids = list(range(args.games))
	chunks = [ids[i::args.concurrency] for i in range(args.concurrency)]
	with ThreadPoolExecutor(args.concurrency) as ex:
		list(ex.map(worker, chunks))

	n = stats["w"] + stats["d"] + stats["l"]
	sc = (stats["w"] + 0.5 * stats["d"]) / n
	# погрешность (95%) через дисперсию счёта
	pw, pd, pl = stats["w"] / n, stats["d"] / n, stats["l"] / n
	var = pw * (1 - sc) ** 2 + pd * (0.5 - sc) ** 2 + pl * (0 - sc) ** 2
	err = 1.96 * math.sqrt(var / n)
	lo, hi = elo(max(sc - err, 1e-4)), elo(min(sc + err, 1 - 1e-4))
	print(f"\nRESULT e1 vs e2: +{stats['w']} ={stats['d']} -{stats['l']} ({n} games, {stats['time']} on time)")
	print(f"score {sc:.3f}, Elo diff {elo(sc):+.0f} (95%: {lo:+.0f} .. {hi:+.0f})")


if __name__ == "__main__":
	main()
