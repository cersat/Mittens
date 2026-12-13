#ifndef SEARCH_H
#define SEARCH_H

#include "types.h"

typedef struct {
	int depth;
	long long nodes;      /* жёсткий лимит узлов (0 = нет) */
	long long soft_nodes; /* после итерации остановиться, если узлов больше */
	int timed;
	long long soft_ms;
	long long hard_ms;
} Limits;

typedef struct {
	Move best;
	int score;
	int depth;
	long long nodes;
} SearchResult;

extern Limits limits;
extern volatile int stop_search;
extern int contempt;
extern int search_threads;
extern void (*search_poll)(void);

void search_init(void);
void search_print_params(void);
int search_set_param(const char *name, int value);
void search_clear(void);
long long now_ms(void);
SearchResult think(int verbose);
int search_root_scores(Move *mv, int *sc, int maxn, int depth);

#endif
