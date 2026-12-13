#include <stdio.h>
#include <string.h>
#include <stdlib.h>
#include "position.h"
#include "tt.h"
#include "nnue.h"

TLOCAL Position pos;
U64 z_piece[12][64], z_side, z_castle[16], z_ep[8];
static int cmask[64];

static U64 zrng = 0x9E3779B97F4A7C15ULL;
static U64 zrand(void)
{
	zrng ^= zrng << 13;
	zrng ^= zrng >> 7;
	zrng ^= zrng << 17;
	return zrng;
}

void pos_init(void)
{
	for (int p = 0; p < 12; p++)
		for (int s = 0; s < 64; s++)
			z_piece[p][s] = zrand();
	z_side = zrand();
	for (int i = 0; i < 16; i++)
		z_castle[i] = zrand();
	for (int i = 0; i < 8; i++)
		z_ep[i] = zrand();
	for (int s = 0; s < 64; s++)
		cmask[s] = 15;
	cmask[0] = 15 & ~2;
	cmask[4] = 15 & ~3;
	cmask[7] = 15 & ~1;
	cmask[56] = 15 & ~8;
	cmask[60] = 15 & ~12;
	cmask[63] = 15 & ~4;
}

static inline void put_raw(int pc, int sq)
{
	pos.board[sq] = pc;
	pos.bb[pc] |= BIT(sq);
	pos.occ[PCOLOR(pc)] |= BIT(sq);
	pos.occ[2] |= BIT(sq);
}

static inline void remove_raw(int pc, int sq)
{
	pos.board[sq] = NO_PIECE;
	pos.bb[pc] &= ~BIT(sq);
	pos.occ[PCOLOR(pc)] &= ~BIT(sq);
	pos.occ[2] &= ~BIT(sq);
}

static inline void put_full(int pc, int sq)
{
	put_raw(pc, sq);
	CUR.key ^= z_piece[pc][sq];
	if (PTYPE(pc) == PAWN)
		CUR.pkey ^= z_piece[pc][sq];
	nnue_add(pc, sq);
}

static inline void remove_full(int pc, int sq)
{
	remove_raw(pc, sq);
	CUR.key ^= z_piece[pc][sq];
	if (PTYPE(pc) == PAWN)
		CUR.pkey ^= z_piece[pc][sq];
	nnue_sub(pc, sq);
}

int pos_set_fen(const char *fen)
{
	memset(pos.bb, 0, sizeof(pos.bb));
	memset(pos.occ, 0, sizeof(pos.occ));
	for (int i = 0; i < 64; i++)
		pos.board[i] = NO_PIECE;
	pos.sp = 0;
	State *s = &pos.st[0];
	memset(s, 0, sizeof(*s));
	s->ep = -1;
	s->captured = NO_PIECE;
	int r = 7, f = 0;
	const char *p = fen;
	while (*p == ' ')
		p++;
	while (*p && *p != ' ') {
		if (*p == '/') {
			r--;
			f = 0;
		} else if (*p >= '1' && *p <= '8') {
			f += *p - '0';
		} else {
			const char *pcs = "PNBRQKpnbrqk";
			const char *q = strchr(pcs, *p);
			if (!q || f > 7 || r < 0)
				return 0;
			int pc = (int)(q - pcs);
			put_raw(pc, SQ(f, r));
			f++;
		}
		p++;
	}
	while (*p == ' ')
		p++;
	pos.side = (*p == 'b') ? BLACK : WHITE;
	while (*p && *p != ' ')
		p++;
	while (*p == ' ')
		p++;
	while (*p && *p != ' ') {
		if (*p == 'K')
			s->castle |= 1;
		else if (*p == 'Q')
			s->castle |= 2;
		else if (*p == 'k')
			s->castle |= 4;
		else if (*p == 'q')
			s->castle |= 8;
		p++;
	}
	while (*p == ' ')
		p++;
	if (*p && *p != '-' && p[1]) {
		int epsq = SQ(p[0] - 'a', p[1] - '1');
		int us = pos.side;
		if (pawn_att[us ^ 1][epsq] & PIECES(us, PAWN))
			s->ep = epsq;
		p += 2;
	} else if (*p) {
		p++;
	}
	while (*p == ' ')
		p++;
	if (*p)
		s->fifty = atoi(p);
	if (!pos.bb[MAKE_PIECE(WHITE, KING)] || !pos.bb[MAKE_PIECE(BLACK, KING)])
		return 0;
	pos.ksq[WHITE] = lsb(PIECES(WHITE, KING));
	pos.ksq[BLACK] = lsb(PIECES(BLACK, KING));
	U64 k = 0, pk = 0;
	for (int sq = 0; sq < 64; sq++)
		if (pos.board[sq] != NO_PIECE) {
			k ^= z_piece[pos.board[sq]][sq];
			if (PTYPE(pos.board[sq]) == PAWN)
				pk ^= z_piece[pos.board[sq]][sq];
		}
	if (pos.side == BLACK)
		k ^= z_side;
	k ^= z_castle[s->castle];
	if (s->ep >= 0)
		k ^= z_ep[FILE_OF(s->ep)];
	s->key = k;
	s->pkey = pk;
	nnue_refresh();
	return 1;
}

void pos_get_fen(char *out)
{
	const char *pcs = "PNBRQKpnbrqk";
	char *o = out;
	for (int r = 7; r >= 0; r--) {
		int empty = 0;
		for (int f = 0; f < 8; f++) {
			int pc = pos.board[SQ(f, r)];
			if (pc == NO_PIECE) {
				empty++;
			} else {
				if (empty)
					*o++ = (char)('0' + empty);
				empty = 0;
				*o++ = pcs[pc];
			}
		}
		if (empty)
			*o++ = (char)('0' + empty);
		if (r)
			*o++ = '/';
	}
	*o++ = ' ';
	*o++ = pos.side == WHITE ? 'w' : 'b';
	*o++ = ' ';
	int c = CUR.castle;
	if (!c)
		*o++ = '-';
	if (c & 1)
		*o++ = 'K';
	if (c & 2)
		*o++ = 'Q';
	if (c & 4)
		*o++ = 'k';
	if (c & 8)
		*o++ = 'q';
	*o++ = ' ';
	if (CUR.ep >= 0) {
		*o++ = (char)('a' + FILE_OF(CUR.ep));
		*o++ = (char)('1' + RANK_OF(CUR.ep));
	} else {
		*o++ = '-';
	}
	sprintf(o, " %d 1", CUR.fifty);
}

U64 attackers_to(int sq, U64 occ)
{
	return (pawn_att[BLACK][sq] & PIECES(WHITE, PAWN)) |
	       (pawn_att[WHITE][sq] & PIECES(BLACK, PAWN)) |
	       (knight_att[sq] & (PIECES(WHITE, KNIGHT) | PIECES(BLACK, KNIGHT))) |
	       (king_att[sq] & (PIECES(WHITE, KING) | PIECES(BLACK, KING))) |
	       (bishop_att(sq, occ) & (PIECES(WHITE, BISHOP) | PIECES(BLACK, BISHOP) | PIECES(WHITE, QUEEN) | PIECES(BLACK, QUEEN))) |
	       (rook_att(sq, occ) & (PIECES(WHITE, ROOK) | PIECES(BLACK, ROOK) | PIECES(WHITE, QUEEN) | PIECES(BLACK, QUEEN)));
}

int sq_attacked(int sq, int by)
{
	U64 occ = pos.occ[2];
	if (pawn_att[by ^ 1][sq] & PIECES(by, PAWN))
		return 1;
	if (knight_att[sq] & PIECES(by, KNIGHT))
		return 1;
	if (king_att[sq] & PIECES(by, KING))
		return 1;
	U64 bq = PIECES(by, BISHOP) | PIECES(by, QUEEN);
	if (bq && (bishop_att(sq, occ) & bq))
		return 1;
	U64 rq = PIECES(by, ROOK) | PIECES(by, QUEEN);
	if (rq && (rook_att(sq, occ) & rq))
		return 1;
	return 0;
}

static void castle_rook(int to, int *rf, int *rt)
{
	switch (to) {
	case 6: *rf = 7; *rt = 5; break;
	case 2: *rf = 0; *rt = 3; break;
	case 62: *rf = 63; *rt = 61; break;
	default: *rf = 56; *rt = 59; break;
	}
}

int make_move(Move m)
{
	int us = pos.side, them = us ^ 1;
	int from = MFROM(m), to = MTO(m), fl = MFLAG(m);
	State *old = &pos.st[pos.sp];
	State *s = &pos.st[pos.sp + 1];
	s->key = old->key;
	s->pkey = old->pkey;
	s->castle = old->castle;
	s->fifty = old->fifty + 1;
	s->ep = -1;
	s->captured = NO_PIECE;
	s->move = m;
	pos.sp++;
	nnue_push();

	int pc = pos.board[from];
	if (old->ep >= 0)
		s->key ^= z_ep[FILE_OF(old->ep)];

	if (fl == F_EP) {
		int csq = to + (us == WHITE ? -8 : 8);
		s->captured = pos.board[csq];
		remove_full(s->captured, csq);
		s->fifty = 0;
	} else if (IS_CAP(m)) {
		s->captured = pos.board[to];
		remove_full(s->captured, to);
		s->fifty = 0;
	}
	remove_full(pc, from);
	if (IS_PROMO(m))
		put_full(MAKE_PIECE(us, PROMO_TYPE(m)), to);
	else
		put_full(pc, to);

	if (PTYPE(pc) == PAWN) {
		s->fifty = 0;
		if (fl == F_DOUBLE) {
			int epsq = from + (us == WHITE ? 8 : -8);
			if (pawn_att[us][epsq] & PIECES(them, PAWN)) {
				s->ep = epsq;
				s->key ^= z_ep[FILE_OF(epsq)];
			}
		}
	} else if (PTYPE(pc) == KING) {
		pos.ksq[us] = to;
		if (IS_CASTLE(m)) {
			int rf, rt;
			castle_rook(to, &rf, &rt);
			int rk = MAKE_PIECE(us, ROOK);
			remove_full(rk, rf);
			put_full(rk, rt);
		}
	}
	if (s->castle) {
		int nc = s->castle & cmask[from] & cmask[to];
		if (nc != s->castle) {
			s->key ^= z_castle[s->castle] ^ z_castle[nc];
			s->castle = nc;
		}
	}
	pos.side = them;
	s->key ^= z_side;
	tt_prefetch(s->key);
	if (sq_attacked(pos.ksq[us], them)) {
		unmake_move();
		return 0;
	}
	if (PTYPE(pc) == KING)
		nnue_king_moved(us);
	return 1;
}

void unmake_move(void)
{
	State *s = &pos.st[pos.sp];
	Move m = s->move;
	int from = MFROM(m), to = MTO(m), fl = MFLAG(m);
	pos.side ^= 1;
	int us = pos.side;
	int pc = pos.board[to];
	remove_raw(pc, to);
	if (IS_PROMO(m))
		pc = MAKE_PIECE(us, PAWN);
	put_raw(pc, from);
	if (fl == F_EP)
		put_raw(s->captured, to + (us == WHITE ? -8 : 8));
	else if (s->captured != NO_PIECE)
		put_raw(s->captured, to);
	if (PTYPE(pc) == KING) {
		pos.ksq[us] = from;
		if (IS_CASTLE(m)) {
			int rf, rt;
			castle_rook(to, &rf, &rt);
			int rk = MAKE_PIECE(us, ROOK);
			remove_raw(rk, rt);
			put_raw(rk, rf);
		}
	}
	pos.sp--;
	nnue_pop();
}

void make_null(void)
{
	State *old = &pos.st[pos.sp];
	State *s = &pos.st[pos.sp + 1];
	*s = *old;
	s->move = NULL_MOVE;
	s->captured = NO_PIECE;
	s->fifty = 0;
	if (old->ep >= 0)
		s->key ^= z_ep[FILE_OF(old->ep)];
	s->ep = -1;
	s->key ^= z_side;
	pos.side ^= 1;
	pos.sp++;
}

void unmake_null(void)
{
	pos.side ^= 1;
	pos.sp--;
}

int is_repetition(void)
{
	U64 k = CUR.key;
	int lim = pos.sp - CUR.fifty;
	if (lim < 0)
		lim = 0;
	for (int i = pos.sp - 4; i >= lim; i -= 2)
		if (pos.st[i].key == k)
			return 1;
	return 0;
}

int insufficient_material(void)
{
	if (PIECES(WHITE, PAWN) | PIECES(BLACK, PAWN) | PIECES(WHITE, ROOK) | PIECES(BLACK, ROOK) |
	    PIECES(WHITE, QUEEN) | PIECES(BLACK, QUEEN))
		return 0;
	int minors = popcnt(PIECES(WHITE, KNIGHT) | PIECES(BLACK, KNIGHT) | PIECES(WHITE, BISHOP) | PIECES(BLACK, BISHOP));
	return minors <= 1;
}

int has_non_pawn(int c)
{
	return (PIECES(c, KNIGHT) | PIECES(c, BISHOP) | PIECES(c, ROOK) | PIECES(c, QUEEN)) != 0;
}

static const int see_val[6] = { 100, 300, 300, 500, 900, 0 };

int see_ge(Move m, int threshold)
{
	int fl = MFLAG(m);
	if (fl == F_EP || IS_PROMO(m) || IS_CASTLE(m))
		return 0 >= threshold;
	int from = MFROM(m), to = MTO(m);
	int swap = (pos.board[to] == NO_PIECE ? 0 : see_val[PTYPE(pos.board[to])]) - threshold;
	if (swap < 0)
		return 0;
	swap = see_val[PTYPE(pos.board[from])] - swap;
	if (swap <= 0)
		return 1;
	U64 occ = pos.occ[2] ^ BIT(from) ^ BIT(to);
	int stm = pos.side;
	U64 attackers = attackers_to(to, occ);
	U64 bishops = PIECES(WHITE, BISHOP) | PIECES(BLACK, BISHOP) | PIECES(WHITE, QUEEN) | PIECES(BLACK, QUEEN);
	U64 rooks = PIECES(WHITE, ROOK) | PIECES(BLACK, ROOK) | PIECES(WHITE, QUEEN) | PIECES(BLACK, QUEEN);
	int res = 1;
	for (;;) {
		stm ^= 1;
		attackers &= occ;
		U64 stm_att = attackers & pos.occ[stm];
		if (!stm_att)
			break;
		res ^= 1;
		U64 bb;
		if ((bb = stm_att & PIECES(stm, PAWN))) {
			if ((swap = see_val[PAWN] - swap) < res)
				break;
			occ ^= bb & -bb;
			attackers |= bishop_att(to, occ) & bishops;
		} else if ((bb = stm_att & PIECES(stm, KNIGHT))) {
			if ((swap = see_val[KNIGHT] - swap) < res)
				break;
			occ ^= bb & -bb;
		} else if ((bb = stm_att & PIECES(stm, BISHOP))) {
			if ((swap = see_val[BISHOP] - swap) < res)
				break;
			occ ^= bb & -bb;
			attackers |= bishop_att(to, occ) & bishops;
		} else if ((bb = stm_att & PIECES(stm, ROOK))) {
			if ((swap = see_val[ROOK] - swap) < res)
				break;
			occ ^= bb & -bb;
			attackers |= rook_att(to, occ) & rooks;
		} else if ((bb = stm_att & PIECES(stm, QUEEN))) {
			if ((swap = see_val[QUEEN] - swap) < res)
				break;
			occ ^= bb & -bb;
			attackers |= (bishop_att(to, occ) & bishops) | (rook_att(to, occ) & rooks);
		} else {
			return (attackers & ~pos.occ[stm]) ? res ^ 1 : res;
		}
	}
	return res;
}

void move_to_str(Move m, char *out)
{
	int f = MFROM(m), t = MTO(m);
	out[0] = (char)('a' + FILE_OF(f));
	out[1] = (char)('1' + RANK_OF(f));
	out[2] = (char)('a' + FILE_OF(t));
	out[3] = (char)('1' + RANK_OF(t));
	out[4] = 0;
	if (IS_PROMO(m)) {
		out[4] = "nbrq"[MFLAG(m) & 3];
		out[5] = 0;
	}
}

void pos_print(void)
{
	const char *pcs = "PNBRQKpnbrqk.";
	char fen[128];
	for (int r = 7; r >= 0; r--) {
		printf(" %d  ", r + 1);
		for (int f = 0; f < 8; f++)
			printf("%c ", pcs[pos.board[SQ(f, r)]]);
		printf("\n");
	}
	printf("    a b c d e f g h\n");
	pos_get_fen(fen);
	printf("FEN: %s\nKey: %016llx\n", fen, (unsigned long long)CUR.key);
}
