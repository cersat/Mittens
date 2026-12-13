#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "book.h"
#include "position.h"
#include "movegen.h"

extern const U64 polyglot_random[781];

typedef struct {
	U64 key;
	uint16_t move;
	uint16_t weight;
} BookEntry;

static BookEntry *entries = NULL;
static size_t n_entries = 0;
int book_max_plies = 24;
static unsigned long long rng_state = 88172645463325252ULL;

static U64 be64(const unsigned char *p)
{
	U64 v = 0;
	for (int i = 0; i < 8; i++)
		v = (v << 8) | p[i];
	return v;
}

int book_load(const char *path)
{
	free(entries);
	entries = NULL;
	n_entries = 0;
	if (!path || !*path || !strcmp(path, "<empty>"))
		return 0;
	FILE *f = fopen(path, "rb");
	if (!f)
		return 0;
	fseek(f, 0, SEEK_END);
	long len = ftell(f);
	fseek(f, 0, SEEK_SET);
	if (len < 16) {
		fclose(f);
		return 0;
	}
	unsigned char *buf = malloc((size_t)len);
	size_t got = fread(buf, 1, (size_t)len, f);
	fclose(f);
	size_t n = got / 16;
	entries = malloc(n * sizeof(BookEntry));
	for (size_t i = 0; i < n; i++) {
		const unsigned char *p = buf + i * 16;
		entries[i].key = be64(p);
		entries[i].move = (uint16_t)((p[8] << 8) | p[9]);
		entries[i].weight = (uint16_t)((p[10] << 8) | p[11]);
	}
	free(buf);
	n_entries = n;
	return (int)n;
}

int book_enabled(void)
{
	return n_entries > 0;
}

static U64 poly_key(void)
{
	U64 k = 0;
	for (int sq = 0; sq < 64; sq++) {
		int pc = pos.board[sq];
		if (pc == NO_PIECE)
			continue;
		int kind = 2 * PTYPE(pc) + (PCOLOR(pc) == WHITE ? 1 : 0);
		k ^= polyglot_random[64 * kind + sq];
	}
	int c = CUR.castle; /* биты 1,2,4,8: K, Q, k, q */
	if (c & 1)
		k ^= polyglot_random[768];
	if (c & 2)
		k ^= polyglot_random[769];
	if (c & 4)
		k ^= polyglot_random[770];
	if (c & 8)
		k ^= polyglot_random[771];
	if (CUR.ep >= 0)
		k ^= polyglot_random[772 + (CUR.ep & 7)];
	if (pos.side == WHITE)
		k ^= polyglot_random[780];
	return k;
}

Move book_pick(void)
{
	if (!n_entries || pos.sp >= book_max_plies)
		return NO_MOVE;
	U64 key = poly_key();
	size_t lo = 0, hi = n_entries;
	while (lo < hi) {
		size_t mid = (lo + hi) / 2;
		if (entries[mid].key < key)
			lo = mid + 1;
		else
			hi = mid;
	}
	MoveList l;
	gen_moves(&l, GEN_ALL);
	Move cand[32];
	unsigned w[32];
	int nc = 0;
	unsigned total = 0;
	for (size_t i = lo; i < n_entries && entries[i].key == key && nc < 32; i++) {
		int mv = entries[i].move;
		int to = (mv & 7) + 8 * ((mv >> 3) & 7);
		int from = ((mv >> 6) & 7) + 8 * ((mv >> 9) & 7);
		int pr = (mv >> 12) & 7;
		for (int j = 0; j < l.n; j++) {
			Move m = l.m[j];
			int mt = MTO(m);
			if (IS_CASTLE(m)) /* Polyglot кодирует рокировку как ход короля на свою ладью */
				mt = mt > MFROM(m) ? (MFROM(m) & ~7) + 7 : (MFROM(m) & ~7);
			if (MFROM(m) != from || mt != to)
				continue;
			if (pr ? !(IS_PROMO(m) && PROMO_TYPE(m) == pr + 0) : IS_PROMO(m))
				continue;
			if (!make_move(m))
				continue;
			unmake_move();
			cand[nc] = m;
			w[nc] = entries[i].weight + 1u;
			total += w[nc];
			nc++;
			break;
		}
	}
	if (!nc)
		return NO_MOVE;
	rng_state ^= rng_state << 13;
	rng_state ^= rng_state >> 7;
	rng_state ^= rng_state << 17;
	unsigned r = (unsigned)(rng_state % total);
	for (int i = 0; i < nc; i++) {
		if (r < w[i])
			return cand[i];
		r -= w[i];
	}
	return cand[0];
}
