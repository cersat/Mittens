#ifndef TT_H
#define TT_H

#include "types.h"

enum { BOUND_NONE = 0, BOUND_UPPER = 1, BOUND_LOWER = 2, BOUND_EXACT = 3 };

typedef struct {
	uint32_t key;
	Move move;
	int16_t score;
	int16_t eval;
	uint8_t depth;
	uint8_t flags; /* 2 бита граница, 1 бит pv, 5 бит поколение */
} TTEntry;

void tt_resize(int mb);
void tt_clear(void);
void tt_new_search(void);
TTEntry *tt_probe(U64 key, int *hit);
void tt_prefetch(U64 key);
void tt_store(U64 key, int depth, int score, int eval, int bound, Move m, int ply, int pv);
int tt_score_from(int s, int ply);
int tt_hashfull(void);

#endif
