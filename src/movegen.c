#include <string.h>
#include "movegen.h"
#include "position.h"

static inline void add(MoveList *l, int f, int t, int fl)
{
	l->m[l->n++] = MV(f, t, fl);
}

static void add_promos(MoveList *l, int f, int t, int cap, int type)
{
	int base = cap ? F_CPN : F_PN;
	if (type != GEN_QUIETS)
		add(l, f, t, base + 3);
	if (type != GEN_CAPTURES) {
		add(l, f, t, base + 0);
		add(l, f, t, base + 1);
		add(l, f, t, base + 2);
	}
}

static void gen_pawns(MoveList *l, int type)
{
	int us = pos.side, them = us ^ 1;
	U64 pawns = PIECES(us, PAWN);
	U64 empty = ~pos.occ[2];
	U64 enemy = pos.occ[them];
	U64 promo_rank = us == WHITE ? RANK_8_BB : RANK_1_BB;
	U64 third = us == WHITE ? RANK_3_BB : RANK_6_BB;
	int up = us == WHITE ? 8 : -8;

	U64 single = us == WHITE ? (pawns << 8) & empty : (pawns >> 8) & empty;
	U64 b = single & promo_rank;
	while (b) {
		int t = poplsb(&b);
		add_promos(l, t - up, t, 0, type);
	}
	if (type != GEN_CAPTURES) {
		b = single & ~promo_rank;
		U64 dbl = us == WHITE ? ((single & third) << 8) & empty : ((single & third) >> 8) & empty;
		while (b) {
			int t = poplsb(&b);
			add(l, t - up, t, F_QUIET);
		}
		while (dbl) {
			int t = poplsb(&dbl);
			add(l, t - 2 * up, t, F_DOUBLE);
		}
	}
	{
		U64 left, right;
		int dl, dr;
		if (us == WHITE) {
			left = ((pawns & ~FILE_A_BB) << 7) & enemy;
			right = ((pawns & ~FILE_H_BB) << 9) & enemy;
			dl = 7;
			dr = 9;
		} else {
			left = ((pawns & ~FILE_A_BB) >> 9) & enemy;
			right = ((pawns & ~FILE_H_BB) >> 7) & enemy;
			dl = -9;
			dr = -7;
		}
		for (int k = 0; k < 2; k++) {
			U64 c = k == 0 ? left : right;
			int d = k == 0 ? dl : dr;
			U64 pr = c & promo_rank;
			c &= ~promo_rank;
			while (pr) {
				int t = poplsb(&pr);
				add_promos(l, t - d, t, 1, type);
			}
			if (type != GEN_QUIETS)
				while (c) {
					int t = poplsb(&c);
					add(l, t - d, t, F_CAP);
				}
		}
		if (type != GEN_QUIETS && CUR.ep >= 0) {
			U64 att = pawn_att[them][CUR.ep] & pawns;
			while (att) {
				int f = poplsb(&att);
				add(l, f, CUR.ep, F_EP);
			}
		}
	}
}

void gen_moves(MoveList *l, int type)
{
	int us = pos.side, them = us ^ 1;
	U64 occ = pos.occ[2];
	U64 targets_cap = pos.occ[them];
	U64 targets_q = ~occ;
	l->n = 0;
	gen_pawns(l, type);
	for (int pt = KNIGHT; pt <= KING; pt++) {
		U64 pcs = PIECES(us, pt);
		while (pcs) {
			int f = poplsb(&pcs);
			U64 a;
			switch (pt) {
			case KNIGHT: a = knight_att[f]; break;
			case BISHOP: a = bishop_att(f, occ); break;
			case ROOK: a = rook_att(f, occ); break;
			case QUEEN: a = queen_att(f, occ); break;
			default: a = king_att[f]; break;
			}
			if (type != GEN_QUIETS) {
				U64 c = a & targets_cap;
				while (c)
					add(l, f, poplsb(&c), F_CAP);
			}
			if (type != GEN_CAPTURES) {
				U64 q = a & targets_q;
				while (q)
					add(l, f, poplsb(&q), F_QUIET);
			}
		}
	}
	if (type != GEN_CAPTURES) {
		int c = CUR.castle;
		if (us == WHITE) {
			if ((c & 1) && !(occ & (BIT(5) | BIT(6))) && !sq_attacked(4, BLACK) && !sq_attacked(5, BLACK) && !sq_attacked(6, BLACK))
				add(l, 4, 6, F_OO);
			if ((c & 2) && !(occ & (BIT(1) | BIT(2) | BIT(3))) && !sq_attacked(4, BLACK) && !sq_attacked(3, BLACK) && !sq_attacked(2, BLACK))
				add(l, 4, 2, F_OOO);
		} else {
			if ((c & 4) && !(occ & (BIT(61) | BIT(62))) && !sq_attacked(60, WHITE) && !sq_attacked(61, WHITE) && !sq_attacked(62, WHITE))
				add(l, 60, 62, F_OO);
			if ((c & 8) && !(occ & (BIT(57) | BIT(58) | BIT(59))) && !sq_attacked(60, WHITE) && !sq_attacked(59, WHITE) && !sq_attacked(58, WHITE))
				add(l, 60, 58, F_OOO);
		}
	}
}

Move parse_move(const char *s)
{
	MoveList l;
	char buf[8];
	gen_moves(&l, GEN_ALL);
	for (int i = 0; i < l.n; i++) {
		move_to_str(l.m[i], buf);
		size_t n = strlen(buf);
		if (!strncmp(buf, s, n) && (s[n] == 0 || s[n] == ' ' || s[n] == '\n' || s[n] == '\r'))
			return l.m[i];
	}
	return NO_MOVE;
}

long long perft(int depth)
{
	MoveList l;
	gen_moves(&l, GEN_ALL);
	long long c = 0;
	for (int i = 0; i < l.n; i++) {
		if (!make_move(l.m[i]))
			continue;
		c += depth > 1 ? perft(depth - 1) : 1;
		unmake_move();
	}
	return c;
}
