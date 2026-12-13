#ifndef MOVEGEN_H
#define MOVEGEN_H

#include "types.h"

typedef struct {
	Move m[MAX_MOVES];
	int s[MAX_MOVES];
	int n;
} MoveList;

enum { GEN_ALL, GEN_CAPTURES, GEN_QUIETS };

void gen_moves(MoveList *list, int type);
Move parse_move(const char *s);
long long perft(int depth);

#endif
