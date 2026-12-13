#ifndef POSITION_H
#define POSITION_H

#include "types.h"
#include "bitboard.h"

typedef struct {
	U64 key;
	U64 pkey; /* хэш только пешек (для истории коррекции) */
	int castle;
	int ep;
	int fifty;
	int captured;
	Move move;
} State;

typedef struct {
	U64 bb[12];
	U64 occ[3];
	int board[64];
	int side;
	int ksq[2];
	State st[MAX_GAME + MAX_PLY + 8];
	int sp;
} Position;

extern TLOCAL Position pos;
extern U64 z_piece[12][64], z_side, z_castle[16], z_ep[8];

#define CUR (pos.st[pos.sp])
#define PIECES(c, t) (pos.bb[MAKE_PIECE(c, t)])

void pos_init(void);
int pos_set_fen(const char *fen);
void pos_get_fen(char *out);
U64 attackers_to(int sq, U64 occ);
int sq_attacked(int sq, int by);
int make_move(Move m);
void unmake_move(void);
void make_null(void);
void unmake_null(void);
int is_repetition(void);
int insufficient_material(void);
int see_ge(Move m, int threshold);
int has_non_pawn(int c);
void move_to_str(Move m, char *out);
void pos_print(void);

static inline int in_check(void)
{
	return sq_attacked(pos.ksq[pos.side], pos.side ^ 1);
}

#endif
