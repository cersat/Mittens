#ifndef BITBOARD_H
#define BITBOARD_H

#include "types.h"

extern U64 pawn_att[2][64];
extern U64 knight_att[64];
extern U64 king_att[64];

#define FILE_A_BB 0x0101010101010101ULL
#define FILE_H_BB 0x8080808080808080ULL
#define RANK_1_BB 0x00000000000000FFULL
#define RANK_2_BB 0x000000000000FF00ULL
#define RANK_3_BB 0x0000000000FF0000ULL
#define RANK_6_BB 0x0000FF0000000000ULL
#define RANK_7_BB 0x00FF000000000000ULL
#define RANK_8_BB 0xFF00000000000000ULL

void bb_init(void);
U64 bishop_att(int sq, U64 occ);
U64 rook_att(int sq, U64 occ);

static inline U64 queen_att(int sq, U64 occ)
{
	return bishop_att(sq, occ) | rook_att(sq, occ);
}

static inline int lsb(U64 b)
{
	return __builtin_ctzll(b);
}

static inline int popcnt(U64 b)
{
	return __builtin_popcountll(b);
}

static inline int poplsb(U64 *b)
{
	int s = __builtin_ctzll(*b);
	*b &= *b - 1;
	return s;
}

#endif
