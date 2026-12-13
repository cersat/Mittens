#ifdef __linux__
#define _GNU_SOURCE
#include <sys/mman.h>
#endif
#include <stdlib.h>
#include <string.h>
#include "tt.h"

static TTEntry *table = NULL;
static U64 mask = 0;
static uint8_t gen = 0;

void tt_resize(int mb)
{
	U64 n = 1;
	while (n * 2 * sizeof(TTEntry) <= (U64)mb * 1024 * 1024)
		n *= 2;
	free(table);
	table = NULL;
	size_t bytes = (size_t)n * sizeof(TTEntry);
#ifdef __linux__
	/* большие страницы: меньше промахов TLB при случайных обращениях к таблице */
	const size_t big = 2u << 20;
	size_t rounded = (bytes + big - 1) / big * big;
	table = aligned_alloc(big, rounded);
	if (table) {
		madvise(table, rounded, MADV_HUGEPAGE);
		memset(table, 0, bytes);
	}
#endif
	if (!table)
		table = calloc(n, sizeof(TTEntry));
	mask = n - 1;
}

void tt_clear(void)
{
	memset(table, 0, (mask + 1) * sizeof(TTEntry));
	gen = 0;
}

void tt_new_search(void)
{
	gen = (uint8_t)((gen + 1) & 31);
}

void tt_prefetch(U64 key)
{
	__builtin_prefetch(&table[key & mask]);
}

TTEntry *tt_probe(U64 key, int *hit)
{
	TTEntry *e = &table[key & mask];
	*hit = e->key == (uint32_t)(key >> 32) && (e->flags & 3) != BOUND_NONE;
	return e;
}

int tt_score_from(int s, int ply)
{
	if (s == NONE_SCORE)
		return s;
	if (s >= MATE_BOUND)
		return s - ply;
	if (s <= -MATE_BOUND)
		return s + ply;
	return s;
}

void tt_store(U64 key, int depth, int score, int eval, int bound, Move m, int ply, int pv)
{
	TTEntry *e = &table[key & mask];
	uint32_t k = (uint32_t)(key >> 32);
	int old_gen = e->flags >> 3;
	if (m || e->key != k)
		e->move = m;
	if (e->key != k || bound == BOUND_EXACT || depth + 4 > e->depth || old_gen != gen) {
		if (score >= MATE_BOUND)
			score += ply;
		else if (score <= -MATE_BOUND)
			score -= ply;
		e->key = k;
		e->score = (int16_t)score;
		e->eval = (int16_t)eval;
		e->depth = (uint8_t)(depth < 0 ? 0 : depth);
		e->flags = (uint8_t)(bound | (pv ? 4 : 0) | (gen << 3));
	}
}

int tt_hashfull(void)
{
	int c = 0;
	for (int i = 0; i < 1000; i++)
		if ((table[i].flags & 3) && (table[i].flags >> 3) == gen)
			c++;
	return c;
}
