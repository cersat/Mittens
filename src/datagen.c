#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "datagen.h"
#include "position.h"
#include "movegen.h"
#include "search.h"
#include "tt.h"

#define START_FEN "rnbqkbnr/pppppppp/8/8/8/8/PPPPPPPP/RNBQKBNR w KQkq - 0 1"

static unsigned long long drng;
static unsigned rnd(void)
{
	drng ^= drng << 13;
	drng ^= drng >> 7;
	drng ^= drng << 17;
	return (unsigned)(drng >> 16);
}

static int legal_moves(Move *out)
{
	MoveList l;
	int n = 0;
	gen_moves(&l, GEN_ALL);
	for (int i = 0; i < l.n; i++)
		if (make_move(l.m[i])) {
			unmake_move();
			out[n++] = l.m[i];
		}
	return n;
}

void datagen(int games, const char *out, long long nodes_per_move, unsigned seed)
{
	static char fens[1024][100];
	FILE *f = fopen(out, "a");
	if (!f) {
		printf("cannot open %s\n", out);
		return;
	}
	drng = seed ? seed : 88172645463325252ULL;
	void (*saved_poll)(void) = search_poll;
	int saved_threads = search_threads;
	search_poll = NULL;
	search_threads = 1;
	long long total = 0, t0 = now_ms();
	Move lm[MAX_MOVES];

	for (int g = 0; g < games; g++) {
		pos_set_fen(START_FEN);
		search_clear();
		int randoms = 8 + (int)(rnd() % 3);
		int ok = 1;
		for (int i = 0; i < randoms; i++) {
			int n = legal_moves(lm);
			if (!n) {
				ok = 0;
				break;
			}
			make_move(lm[rnd() % n]);
		}
		if (!ok || !legal_moves(lm))
			continue;

		int nf = 0, adj_win = 0, adj_draw = 0;
		double result = -1;
		for (int ply = 0; ply < 400; ply++) {
			int n = legal_moves(lm);
			if (!n) {
				result = in_check() ? (pos.side == WHITE ? 0.0 : 1.0) : 0.5;
				break;
			}
			if (CUR.fifty >= 100 || is_repetition() || insufficient_material()) {
				result = 0.5;
				break;
			}
			memset(&limits, 0, sizeof(limits));
			limits.soft_nodes = nodes_per_move;
			limits.nodes = nodes_per_move * 8;
			SearchResult r = think(0);
			if (!r.best) {
				result = 0.5;
				break;
			}
			int sw = pos.side == WHITE ? r.score : -r.score;
			if (abs(r.score) >= 2000) {
				if (++adj_win >= 4) {
					result = sw > 0 ? 1.0 : 0.0;
					break;
				}
			} else {
				adj_win = 0;
			}
			if (ply > 80 && abs(r.score) <= 10) {
				if (++adj_draw >= 12) {
					result = 0.5;
					break;
				}
			} else {
				adj_draw = 0;
			}
			if (!in_check() && !IS_CAP(r.best) && !IS_PROMO(r.best) && abs(r.score) < 2000 && nf < 1024)
				pos_get_fen(fens[nf++]);
			make_move(r.best);
		}
		if (result < 0)
			result = 0.5;
		for (int i = 0; i < nf; i++)
			fprintf(f, "%s | %.1f\n", fens[i], result);
		total += nf;
		if ((g + 1) % 10 == 0) {
			fflush(f);
			long long el = now_ms() - t0;
			printf("datagen: games %d, positions %lld, %lld pos/s\n", g + 1, total, el ? total * 1000 / el : total);
			fflush(stdout);
		}
	}
	fclose(f);
	search_poll = saved_poll;
	search_threads = saved_threads;
	printf("datagen done: %lld positions\n", total);
	fflush(stdout);
}

#pragma pack(push, 1)
typedef struct {
	int16_t cp;
	uint8_t wdl;
	uint8_t stm;
	uint8_t count;
	uint8_t pad[3];
	uint16_t pcs[32];
} Record;
#pragma pack(pop)

void pack_data(const char *in, const char *out)
{
	FILE *fi = fopen(in, "r");
	FILE *fo = fopen(out, "wb");
	if (!fi || !fo) {
		printf("cannot open files\n");
		if (fi)
			fclose(fi);
		if (fo)
			fclose(fo);
		return;
	}
	char line[512];
	long long n = 0, bad = 0;
	while (fgets(line, sizeof(line), fi)) {
		char *b1 = strchr(line, '|');
		if (!b1) {
			bad++;
			continue;
		}
		char *b2 = strchr(b1 + 1, '|');
		if (!b2) {
			bad++;
			continue;
		}
		*b1 = 0;
		double wr = atof(b1 + 1);
		int cp = atoi(b2 + 1);
		if (!pos_set_fen(line)) {
			bad++;
			continue;
		}
		Record r;
		memset(&r, 0, sizeof(r));
		if (cp > 30000)
			cp = 30000;
		if (cp < -30000)
			cp = -30000;
		r.cp = (int16_t)cp;
		int w = wr > 0.75 ? 2 : (wr < 0.25 ? 0 : 1);
		if (pos.side == BLACK)
			w = 2 - w;
		r.wdl = (uint8_t)w;
		r.stm = (uint8_t)pos.side;
		int c = 0;
		for (int sq = 0; sq < 64 && c < 32; sq++)
			if (pos.board[sq] != NO_PIECE)
				r.pcs[c++] = (uint16_t)(pos.board[sq] * 64 + sq);
		r.count = (uint8_t)c;
		fwrite(&r, sizeof(r), 1, fo);
		n++;
	}
	fclose(fi);
	fclose(fo);
	printf("pack done: %lld records, %lld skipped\n", n, bad);
}
