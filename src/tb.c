#include <stdio.h>
#include <string.h>
#include "tb.h"
#include "position.h"
#include "movegen.h"
#include "fathom/tbprobe.h"

int tb_cardinality = 0;

int tb_load(const char *path)
{
	tb_free();
	tb_cardinality = 0;
	if (!path || !*path || !strcmp(path, "<empty>"))
		return 0;
	if (!tb_init(path))
		return 0;
	tb_cardinality = (int)TB_LARGEST;
	return tb_cardinality;
}

#define TBARGS \
	pos.occ[WHITE], pos.occ[BLACK], \
	PIECES(WHITE, KING) | PIECES(BLACK, KING), \
	PIECES(WHITE, QUEEN) | PIECES(BLACK, QUEEN), \
	PIECES(WHITE, ROOK) | PIECES(BLACK, ROOK), \
	PIECES(WHITE, BISHOP) | PIECES(BLACK, BISHOP), \
	PIECES(WHITE, KNIGHT) | PIECES(BLACK, KNIGHT), \
	PIECES(WHITE, PAWN) | PIECES(BLACK, PAWN)

int tb_probe_wdl_pos(void)
{
	if (!tb_cardinality || CUR.castle || CUR.fifty != 0 || popcnt(pos.occ[2]) > tb_cardinality)
		return -1;
	unsigned r = tb_probe_wdl(TBARGS, 0, 0, CUR.ep >= 0 ? (unsigned)CUR.ep : 0, pos.side == WHITE);
	return r == TB_RESULT_FAILED ? -1 : (int)r;
}

int tb_probe_root_move(Move *best, int *score)
{
	if (!tb_cardinality || CUR.castle || popcnt(pos.occ[2]) > tb_cardinality)
		return 0;
	unsigned res = tb_probe_root(TBARGS, (unsigned)CUR.fifty, 0, CUR.ep >= 0 ? (unsigned)CUR.ep : 0,
	                             pos.side == WHITE, NULL);
	if (res == TB_RESULT_FAILED || res == TB_RESULT_CHECKMATE || res == TB_RESULT_STALEMATE)
		return 0;
	int from = TB_GET_FROM(res), to = TB_GET_TO(res), pr = TB_GET_PROMOTES(res);
	int ptype = pr == TB_PROMOTES_QUEEN ? QUEEN : pr == TB_PROMOTES_ROOK ? ROOK :
	            pr == TB_PROMOTES_BISHOP ? BISHOP : pr == TB_PROMOTES_KNIGHT ? KNIGHT : -1;
	MoveList l;
	gen_moves(&l, GEN_ALL);
	for (int i = 0; i < l.n; i++) {
		Move m = l.m[i];
		if (MFROM(m) != from || MTO(m) != to)
			continue;
		if (ptype >= 0 ? !(IS_PROMO(m) && PROMO_TYPE(m) == ptype) : IS_PROMO(m))
			continue;
		if (!make_move(m))
			continue;
		unmake_move();
		int wdl = TB_GET_WDL(res);
		*score = wdl == TB_WIN ? TB_WIN_SCORE : wdl == TB_LOSS ? -TB_WIN_SCORE : 0;
		*best = m;
		return 1;
	}
	return 0;
}
