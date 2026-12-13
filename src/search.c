#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <math.h>
#ifdef _WIN32
#include <windows.h>
#else
#include <sys/time.h>
#endif
#include "search.h"
#include "position.h"
#include "movegen.h"
#include "eval.h"
#include "tt.h"
#include "tb.h"
#include "nnue.h"
#include <pthread.h>

Limits limits;
volatile int stop_search = 0;
int contempt = 10;
int search_threads = 1;
void (*search_poll)(void) = NULL;

typedef int16_t ContTable[12][64];

typedef struct {
	int static_eval;
	int raw_eval;
	Move move;
	int piece;
	Move excluded;
	Move killers[2];
	ContTable *ch;
	int dext;
} Stack;

/* Всё, что ниже с TLOCAL, у каждого потока своё (Lazy SMP: общая только таблица транспозиций). */
static TLOCAL Stack stack_mem[MAX_PLY + 16];
#define SS(p) (&stack_mem[(p) + 4])

static TLOCAL int16_t hist[2][64][64];
static TLOCAL ContTable cont_hist[12 * 64 + 1];
#define CH_SENTINEL (&cont_hist[12 * 64])
static TLOCAL int16_t cap_hist[12][64][6];
static TLOCAL Move counters[12][64];

/* История коррекции: средняя ошибка статической оценки по пешечной структуре */
#define CORR_SIZE 16384
#define CORR_GRAIN 256
#define CORR_MAX (CORR_GRAIN * 32)
static TLOCAL int corr_hist[2][CORR_SIZE];

static inline int corrected(int raw)
{
	int v = raw + corr_hist[pos.side][CUR.pkey & (CORR_SIZE - 1)] / CORR_GRAIN;
	if (v > MATE_BOUND - 1)
		v = MATE_BOUND - 1;
	if (v < -MATE_BOUND + 1)
		v = -MATE_BOUND + 1;
	return v;
}

static inline void corr_update(int diff, int depth)
{
	int *e = &corr_hist[pos.side][CUR.pkey & (CORR_SIZE - 1)];
	int w = depth + 1 < 16 ? depth + 1 : 16;
	int v = (*e * (256 - w) + diff * CORR_GRAIN * w) / 256;
	if (v > CORR_MAX)
		v = CORR_MAX;
	if (v < -CORR_MAX)
		v = -CORR_MAX;
	*e = v;
}

static TLOCAL Move pv[MAX_PLY + 1][MAX_PLY + 1];
static TLOCAL int pvlen[MAX_PLY + 1];
static TLOCAL Move root_pv[MAX_PLY + 1];
static TLOCAL int root_pvlen;

static int lmr_q[64][64];
static int lmr_c[64][64];

static TLOCAL long long nodes;
static TLOCAL int thread_id;
static TLOCAL int seldepth;
static TLOCAL int root_side;
static TLOCAL int root_depth;
static TLOCAL Move root_prev_best;
static long long start_ms;
static volatile long long thread_nodes[MAX_THREADS];

static const int mvv[7] = { 100, 300, 320, 500, 900, 0, 0 };

long long now_ms(void)
{
#ifdef _WIN32
	return (long long)GetTickCount64();
#else
	struct timeval tv;
	gettimeofday(&tv, NULL);
	return (long long)tv.tv_sec * 1000 + tv.tv_usec / 1000;
#endif
}

/* настраиваемые константы поиска (опции T_*, значения по умолчанию подобраны матчами) */
typedef struct { const char *name; int *v; int lo, hi; } TuneParam;
static int tp_rfp = 77, tp_razor_base = 200, tp_razor_mul = 250, tp_nmp_evald = 200, tp_nmp_slope = 20;
static int tp_lmrq_div = 225, tp_lmrq_base = 85, tp_lmrc_div = 330, tp_lmrc_base = 25;
static int tp_fut_base = 120, tp_fut_mul = 100, tp_see_quiet = 25, tp_see_cap = 100, tp_hist_div = 8000, tp_asp = 15;
static const TuneParam tune_params[] = {
	{"rfp", &tp_rfp, 30, 150}, {"razor_base", &tp_razor_base, 80, 450}, {"razor_mul", &tp_razor_mul, 100, 500},
	{"nmp_evald", &tp_nmp_evald, 80, 450}, {"nmp_slope", &tp_nmp_slope, 4, 50},
	{"lmrq_div", &tp_lmrq_div, 140, 380}, {"lmrq_base", &tp_lmrq_base, 30, 140},
	{"lmrc_div", &tp_lmrc_div, 180, 520}, {"lmrc_base", &tp_lmrc_base, 0, 70},
	{"fut_base", &tp_fut_base, 40, 260}, {"fut_mul", &tp_fut_mul, 40, 220},
	{"see_quiet", &tp_see_quiet, 8, 70}, {"see_cap", &tp_see_cap, 40, 220},
	{"hist_div", &tp_hist_div, 3000, 20000}, {"asp", &tp_asp, 6, 40},
};

static void lmr_tables(void)
{
	for (int d = 1; d < 64; d++)
		for (int m = 1; m < 64; m++) {
			lmr_q[d][m] = (int)(tp_lmrq_base / 100.0 + log(d) * log(m) / (tp_lmrq_div / 100.0));
			lmr_c[d][m] = (int)(tp_lmrc_base / 100.0 + log(d) * log(m) / (tp_lmrc_div / 100.0));
		}
}

/* возвращает 1, если такая константа есть; name без префикса T_ */
int search_set_param(const char *name, int value)
{
	for (unsigned i = 0; i < sizeof(tune_params) / sizeof(tune_params[0]); i++)
		if (!strcmp(name, tune_params[i].name)) {
			if (value < tune_params[i].lo)
				value = tune_params[i].lo;
			if (value > tune_params[i].hi)
				value = tune_params[i].hi;
			*tune_params[i].v = value;
			lmr_tables();
			return 1;
		}
	return 0;
}

void search_print_params(void)
{
	for (unsigned i = 0; i < sizeof(tune_params) / sizeof(tune_params[0]); i++)
		printf("option name T_%s type spin default %d min %d max %d\n", tune_params[i].name, *tune_params[i].v,
		       tune_params[i].lo, tune_params[i].hi);
}

void search_init(void)
{
	lmr_tables();
}

void search_clear(void)
{
	memset(hist, 0, sizeof(hist));
	memset(cont_hist, 0, sizeof(cont_hist));
	memset(cap_hist, 0, sizeof(cap_hist));
	memset(counters, 0, sizeof(counters));
	memset(corr_hist, 0, sizeof(corr_hist));
	tt_clear();
}

static long long total_nodes(void)
{
	long long s = 0;
	for (int i = 0; i < search_threads; i++)
		s += thread_nodes[i];
	return s;
}

static void check_limits(void)
{
	thread_nodes[thread_id] = nodes;
	if (thread_id)
		return;
	if (limits.timed && now_ms() - start_ms >= limits.hard_ms)
		stop_search = 1;
	if (limits.nodes && total_nodes() >= limits.nodes)
		stop_search = 1;
	if (search_poll)
		search_poll();
}

static inline int draw_value(void)
{
	int v = (int)(nodes & 2) - 1;
	return v + (pos.side == root_side ? -contempt : contempt);
}

static inline void hist_update(int16_t *h, int bonus)
{
	int v = *h;
	v += bonus - v * abs(bonus) / 16384;
	*h = (int16_t)v;
}

static inline int stat_bonus(int depth)
{
	int b = 170 * depth - 100;
	return b > 1700 ? 1700 : b;
}

static inline int victim_type(Move m)
{
	if (MFLAG(m) == F_EP)
		return PAWN;
	if (!IS_CAP(m))
		return 6;
	return PTYPE(pos.board[MTO(m)]);
}

static inline Move pick(MoveList *l, int i)
{
	int b = i;
	for (int j = i + 1; j < l->n; j++)
		if (l->s[j] > l->s[b])
			b = j;
	Move t = l->m[i];
	l->m[i] = l->m[b];
	l->m[b] = t;
	int s = l->s[i];
	l->s[i] = l->s[b];
	l->s[b] = s;
	return l->m[i];
}

static inline int quiet_score(Move m, int ply)
{
	int pc = pos.board[MFROM(m)], to = MTO(m);
	int s = hist[pos.side][MFROM(m)][to];
	Stack *p1 = SS(ply - 1), *p2 = SS(ply - 2);
	s += (*p1->ch)[pc][to];
	s += (*p2->ch)[pc][to];
	return s;
}

static void score_moves(MoveList *l, int ply, Move ttm, int qs)
{
	Stack *ss = SS(ply);
	Move counter = NO_MOVE;
	Stack *prev = SS(ply - 1);
	if (prev->piece != NO_PIECE && prev->move != NULL_MOVE && prev->move != NO_MOVE)
		counter = counters[prev->piece][MTO(prev->move)];
	for (int i = 0; i < l->n; i++) {
		Move m = l->m[i];
		if (m == ttm) {
			l->s[i] = 1 << 30;
		} else if (IS_CAP(m) || IS_PROMO(m)) {
			if (IS_PROMO(m) && PROMO_TYPE(m) != QUEEN) {
				l->s[i] = -(1 << 29);
				continue;
			}
			int v = victim_type(m);
			int pc = pos.board[MFROM(m)];
			int base = (v < 6 ? mvv[v] : 0) * 16 + (IS_PROMO(m) ? 8000 : 0);
			if (v < 6)
				base += cap_hist[pc][MTO(m)][v] / 16;
			int good = qs ? 1 : see_ge(m, -base / 32);
			l->s[i] = (good ? (1 << 28) : -(1 << 28)) + base;
		} else if (m == ss->killers[0]) {
			l->s[i] = (1 << 27);
		} else if (m == ss->killers[1]) {
			l->s[i] = (1 << 27) - 1;
		} else if (m == counter) {
			l->s[i] = (1 << 27) - 2;
		} else {
			l->s[i] = quiet_score(m, ply);
		}
	}
}

static int qsearch(int alpha, int beta, int ply, int pvnode)
{
	if ((nodes & 1023) == 0)
		check_limits();
	if (stop_search)
		return 0;
	nodes++;
	if (ply > seldepth)
		seldepth = ply;
	if (CUR.fifty >= 100 || is_repetition() || insufficient_material())
		return draw_value();
	int incheck = in_check();
	if (ply >= MAX_PLY - 1)
		return incheck ? 0 : evaluate();

	int hit;
	TTEntry *e = tt_probe(CUR.key, &hit);
	int tts = hit ? tt_score_from(e->score, ply) : NONE_SCORE;
	int ttb = hit ? (e->flags & 3) : 0;
	Move ttm = hit ? e->move : NO_MOVE;
	if (!pvnode && hit && tts != NONE_SCORE && (ttb & (tts >= beta ? BOUND_LOWER : BOUND_UPPER)))
		return tts;

	int best, raw = NONE_SCORE, futbase = -INF;
	if (incheck) {
		best = -INF;
	} else {
		raw = (hit && e->eval != NONE_SCORE) ? e->eval : evaluate();
		best = corrected(raw);
		if (hit && tts != NONE_SCORE && (ttb & (tts > best ? BOUND_LOWER : BOUND_UPPER)))
			best = tts;
		if (best >= beta) {
			if (!hit)
				tt_store(CUR.key, 0, best, raw, BOUND_LOWER, NO_MOVE, ply, 0);
			return best;
		}
		if (best > alpha)
			alpha = best;
		futbase = best + 150;
	}

	MoveList l;
	gen_moves(&l, incheck ? GEN_ALL : GEN_CAPTURES);
	score_moves(&l, ply, ttm, 1);
	Stack *ss = SS(ply);
	Move bestmove = NO_MOVE;
	int searched = 0;
	for (int i = 0; i < l.n; i++) {
		Move m = pick(&l, i);
		if (!incheck) {
			if (IS_PROMO(m) && PROMO_TYPE(m) != QUEEN)
				continue;
			int v = victim_type(m);
			if (!IS_PROMO(m) && futbase + mvv[v < 6 ? v : 6] <= alpha) {
				int fv = futbase + mvv[v < 6 ? v : 6];
				if (fv > best)
					best = fv;
				continue;
			}
			if (!see_ge(m, 0))
				continue;
		} else if (searched && best > -MATE_BOUND && !IS_CAP(m) && !IS_PROMO(m) && l.s[i] < 0) {
			continue;
		}
		int pc = pos.board[MFROM(m)];
		if (!make_move(m))
			continue;
		searched++;
		ss->move = m;
		ss->piece = pc;
		ss->ch = &cont_hist[pc * 64 + MTO(m)];
		int v = -qsearch(-beta, -alpha, ply + 1, pvnode);
		unmake_move();
		if (stop_search)
			return 0;
		if (v > best) {
			best = v;
			if (v > alpha) {
				bestmove = m;
				if (v >= beta)
					break;
				alpha = v;
			}
		}
	}
	if (incheck && !searched)
		return -MATE + ply;
	tt_store(CUR.key, 0, best, raw, best >= beta ? BOUND_LOWER : BOUND_UPPER, bestmove, ply, 0);
	return best;
}

static void update_quiet_stats(int ply, Move m, int bonus, Move *tried, int ntried)
{
	Stack *ss = SS(ply);
	int us = pos.side;
	int pc = pos.board[MFROM(m)], to = MTO(m);
	if (ss->killers[0] != m) {
		ss->killers[1] = ss->killers[0];
		ss->killers[0] = m;
	}
	Stack *p1 = SS(ply - 1), *p2 = SS(ply - 2);
	if (p1->piece != NO_PIECE && p1->move != NULL_MOVE && p1->move != NO_MOVE)
		counters[p1->piece][MTO(p1->move)] = m;
	hist_update(&hist[us][MFROM(m)][to], bonus);
	if (p1->ch != CH_SENTINEL)
		hist_update(&(*p1->ch)[pc][to], bonus);
	if (p2->ch != CH_SENTINEL)
		hist_update(&(*p2->ch)[pc][to], bonus);
	for (int i = 0; i < ntried; i++) {
		Move q = tried[i];
		int qpc = pos.board[MFROM(q)], qto = MTO(q);
		hist_update(&hist[us][MFROM(q)][qto], -bonus);
		if (p1->ch != CH_SENTINEL)
			hist_update(&(*p1->ch)[qpc][qto], -bonus);
		if (p2->ch != CH_SENTINEL)
			hist_update(&(*p2->ch)[qpc][qto], -bonus);
	}
}

static int search(int alpha, int beta, int depth, int ply, int cutnode)
{
	Stack *ss = SS(ply);
	int pvnode = beta - alpha > 1;
	int root = ply == 0;
	pvlen[ply] = ply;
	if (depth <= 0)
		return qsearch(alpha, beta, ply, pvnode);
	if ((nodes & 1023) == 0)
		check_limits();
	if (stop_search)
		return 0;
	nodes++;
	if (ply > seldepth)
		seldepth = ply;
	int incheck = in_check();
	if (!root) {
		if (CUR.fifty >= 100 || is_repetition() || insufficient_material())
			return draw_value();
		if (ply >= MAX_PLY - 1)
			return incheck ? 0 : evaluate();
		int ma = -MATE + ply, mb = MATE - ply - 1;
		if (alpha < ma)
			alpha = ma;
		if (beta > mb)
			beta = mb;
		if (alpha >= beta)
			return alpha;
	}

	Move excluded = ss->excluded;
	int hit;
	TTEntry *e = tt_probe(CUR.key, &hit);
	if (excluded)
		hit = 0;
	Move ttm = hit ? e->move : NO_MOVE;
	if (root && root_prev_best)
		ttm = root_prev_best;
	int tts = hit ? tt_score_from(e->score, ply) : NONE_SCORE;
	int ttd = hit ? e->depth : 0;
	int ttb = hit ? (e->flags & 3) : 0;
	int ttpv = pvnode || (hit && (e->flags & 4));

	if (!pvnode && hit && ttd >= depth && tts != NONE_SCORE && (ttb & (tts >= beta ? BOUND_LOWER : BOUND_UPPER)))
		return tts;

	if (!root && !excluded && tb_cardinality) {
		int wdl = tb_probe_wdl_pos();
		if (wdl >= 0) {
			int v = wdl == 4 ? TB_WIN_SCORE : wdl == 0 ? -TB_WIN_SCORE : 0;
			tt_store(CUR.key, depth + 6 > 99 ? 99 : depth + 6, v, NONE_SCORE, BOUND_EXACT, NO_MOVE, ply, 0);
			return v;
		}
	}

	int eval, improving = 0;
	if (incheck) {
		ss->static_eval = eval = ss->raw_eval = NONE_SCORE;
	} else if (excluded) {
		eval = ss->static_eval;
	} else {
		int raw = (hit && e->eval != NONE_SCORE) ? e->eval : evaluate();
		ss->raw_eval = raw;
		ss->static_eval = eval = corrected(raw);
		if (hit && tts != NONE_SCORE && (ttb & (tts > eval ? BOUND_LOWER : BOUND_UPPER)))
			eval = tts;
	}
	if (!incheck) {
		int prev = SS(ply - 2)->static_eval;
		if (prev == NONE_SCORE)
			prev = SS(ply - 4)->static_eval;
		improving = prev == NONE_SCORE || ss->static_eval > prev;
	}

	Stack *next = SS(ply + 1);
	next->killers[0] = next->killers[1] = NO_MOVE;
	next->excluded = NO_MOVE;
	next->dext = ss->dext;

	if (!incheck && !pvnode && !excluded) {
		/* reverse futility */
		if (depth < 9 && eval - tp_rfp * (depth - improving) >= beta && eval < MATE_BOUND)
			return (eval + beta) / 2;
		/* razoring */
		if (depth <= 3 && eval + tp_razor_base + tp_razor_mul * depth * depth < alpha) {
			int v = qsearch(alpha - 1, alpha, ply, 0);
			if (v < alpha)
				return v;
		}
		/* нулевой ход */
		Stack *p1 = SS(ply - 1);
		if (p1->move != NULL_MOVE && depth >= 3 && eval >= beta &&
		    ss->static_eval >= beta - tp_nmp_slope * depth + 160 && has_non_pawn(pos.side) && beta > -MATE_BOUND) {
			int r = 4 + depth / 3;
			int extra = (eval - beta) / tp_nmp_evald;
			r += extra > 3 ? 3 : extra;
			ss->move = NULL_MOVE;
			ss->piece = NO_PIECE;
			ss->ch = CH_SENTINEL;
			make_null();
			int v = -search(-beta, -beta + 1, depth - r, ply + 1, !cutnode);
			unmake_null();
			if (stop_search)
				return 0;
			if (v >= beta)
				return v >= MATE_BOUND ? beta : v;
		}
	}

	/* internal iterative reduction */
	if (!ttm && depth >= 4 && (pvnode || cutnode))
		depth--;

	MoveList l;
	gen_moves(&l, GEN_ALL);
	score_moves(&l, ply, ttm, 0);

	int best = -INF, searched = 0, skip_quiets = 0;
	Move bestmove = NO_MOVE;
	Move quiets[64], caps[32];
	int nq = 0, nc = 0;
	int us = pos.side;

	for (int i = 0; i < l.n; i++) {
		Move m = pick(&l, i);
		if (m == excluded)
			continue;
		int quiet = !IS_CAP(m) && !IS_PROMO(m);
		if (skip_quiets && quiet)
			continue;
		int from = MFROM(m), to = MTO(m);
		int pc = pos.board[from];
		int hscore = quiet ? quiet_score(m, ply) : 0;

		if (!root && best > -MATE_BOUND && has_non_pawn(us)) {
			int dd = depth < 63 ? depth : 63;
			int mm = searched + 1 < 63 ? searched + 1 : 63;
			int lmrd = depth - 1 - lmr_q[dd][mm];
			if (lmrd < 0)
				lmrd = 0;
			if (quiet) {
				if (depth <= 8 && searched >= (3 + depth * depth) / (2 - improving)) {
					skip_quiets = 1;
					continue;
				}
				if (!incheck && lmrd <= 8 && ss->static_eval + tp_fut_base + tp_fut_mul * lmrd <= alpha) {
					skip_quiets = 1;
					continue;
				}
				if (lmrd <= 8 && !see_ge(m, -tp_see_quiet * lmrd * lmrd))
					continue;
				if (lmrd < 4 && hscore < -4000 * depth)
					continue;
			} else if (depth <= 7 && !see_ge(m, -tp_see_cap * depth)) {
				continue;
			}
		}

		int ext = 0;
		if (!root && depth >= 7 && m == ttm && !excluded && ttd >= depth - 3 && (ttb & BOUND_LOWER) &&
		    tts != NONE_SCORE && abs(tts) < MATE_BOUND && ply < 2 * root_depth) {
			int sbeta = tts - depth;
			int sdepth = (depth - 1) / 2;
			ss->excluded = m;
			int v = search(sbeta - 1, sbeta, sdepth, ply, cutnode);
			ss->excluded = NO_MOVE;
			if (stop_search)
				return 0;
			if (v < sbeta) {
				ext = 1;
				if (!pvnode && v < sbeta - 20 && ss->dext <= 6)
					ext = 2;
			} else if (sbeta >= beta) {
				return sbeta;
			} else if (tts >= beta || cutnode) {
				ext = -1;
			}
			pvlen[ply] = ply;
		}

		if (!make_move(m))
			continue;
		searched++;
		ss->move = m;
		ss->piece = pc;
		ss->ch = &cont_hist[pc * 64 + to];
		next->dext = ss->dext + (ext == 2);
		int gives = in_check();
		int newdepth = depth - 1 + ext;
		int v = 0;

		if (depth >= 2 && searched > 1 + root && (quiet || !ttpv)) {
			int dd = depth < 63 ? depth : 63;
			int mm = searched < 63 ? searched : 63;
			int r = quiet ? lmr_q[dd][mm] : lmr_c[dd][mm];
			if (cutnode)
				r += 2;
			if (!improving)
				r++;
			if (ttpv)
				r--;
			if (gives)
				r--;
			if (quiet) {
				r -= hscore / tp_hist_div;
				if (m == ss->killers[0] || m == ss->killers[1])
					r--;
			}
			if (r < 0)
				r = 0;
			int d = newdepth - r;
			if (d < 1)
				d = 1;
			if (d > newdepth)
				d = newdepth;
			v = -search(-alpha - 1, -alpha, d, ply + 1, 1);
			if (v > alpha && d < newdepth)
				v = -search(-alpha - 1, -alpha, newdepth, ply + 1, !cutnode);
		} else if (!pvnode || searched > 1) {
			v = -search(-alpha - 1, -alpha, newdepth, ply + 1, !cutnode);
		}
		if (pvnode && (searched == 1 || v > alpha))
			v = -search(-beta, -alpha, newdepth, ply + 1, 0);
		unmake_move();
		if (stop_search)
			return 0;

		if (v > best) {
			best = v;
			if (v > alpha) {
				bestmove = m;
				if (pvnode) {
					pv[ply][ply] = m;
					for (int k = ply + 1; k < pvlen[ply + 1]; k++)
						pv[ply][k] = pv[ply + 1][k];
					pvlen[ply] = pvlen[ply + 1] > ply + 1 ? pvlen[ply + 1] : ply + 1;
				}
				if (v >= beta)
					break;
				alpha = v;
			}
		}
		if (m != bestmove) {
			if (quiet && nq < 64)
				quiets[nq++] = m;
			else if (!quiet && nc < 32)
				caps[nc++] = m;
		}
	}

	if (!searched)
		return excluded ? alpha : (incheck ? -MATE + ply : 0);

	if (best >= beta && bestmove) {
		int bonus = stat_bonus(depth);
		if (!IS_CAP(bestmove) && !IS_PROMO(bestmove)) {
			update_quiet_stats(ply, bestmove, bonus, quiets, nq);
		} else {
			int v = victim_type(bestmove);
			if (v < 6)
				hist_update(&cap_hist[pos.board[MFROM(bestmove)]][MTO(bestmove)][v], bonus);
		}
		for (int i = 0; i < nc; i++) {
			int v = victim_type(caps[i]);
			if (v < 6)
				hist_update(&cap_hist[pos.board[MFROM(caps[i])]][MTO(caps[i])][v], -bonus);
		}
	}

	if (!excluded) {
		int bound = best >= beta ? BOUND_LOWER : (pvnode && bestmove ? BOUND_EXACT : BOUND_UPPER);
		if (!incheck && abs(best) < MATE_BOUND && !(bestmove && (IS_CAP(bestmove) || IS_PROMO(bestmove))) &&
		    !(bound == BOUND_LOWER && best <= ss->static_eval) && !(bound == BOUND_UPPER && best >= ss->static_eval))
			corr_update(best - ss->static_eval, depth);
		tt_store(CUR.key, depth, best, ss->raw_eval, bound, bestmove, ply, ttpv);
	}
	return best;
}

static void print_score(int s)
{
	if (s >= MATE_BOUND)
		printf("score mate %d", (MATE - s + 1) / 2);
	else if (s <= -MATE_BOUND)
		printf("score mate %d", -(MATE + s) / 2);
	else
		printf("score cp %d", s);
}

static void reset_stack(void)
{
	for (int i = 0; i < MAX_PLY + 16; i++) {
		stack_mem[i].static_eval = NONE_SCORE;
		stack_mem[i].raw_eval = NONE_SCORE;
		stack_mem[i].move = NO_MOVE;
		stack_mem[i].piece = NO_PIECE;
		stack_mem[i].excluded = NO_MOVE;
		stack_mem[i].killers[0] = stack_mem[i].killers[1] = NO_MOVE;
		stack_mem[i].ch = CH_SENTINEL;
		stack_mem[i].dext = 0;
	}
}

/* Итеративное углубление. Его гоняют все потоки, но время, вывод и решение
 * об остановке — только у главного (thread_id == 0). */
static SearchResult id_loop(int verbose, int legal, Move only)
{
	SearchResult res = { NO_MOVE, 0, 0, 0 };
	int is_main = thread_id == 0;
	nodes = 0;
	root_side = pos.side;
	root_prev_best = NO_MOVE;
	root_pvlen = 0;
	reset_stack();

	int max_depth = limits.depth > 0 && limits.depth < MAX_PLY - 4 ? limits.depth : MAX_PLY - 4;
	if (!is_main)
		max_depth = MAX_PLY - 4;
	int score = 0, stability = 0;
	for (int d = 1; d <= max_depth; d++) {
		/* помощники с нечётными номерами иногда перепрыгивают глубину, чтобы потоки расходились */
		if (!is_main && (thread_id & 1) && d > 4 && (d % 3) == 0)
			continue;
		root_depth = d;
		seldepth = 0;
		int delta = tp_asp, alpha = -INF, beta = INF;
		if (d >= 4) {
			alpha = score - delta > -INF ? score - delta : -INF;
			beta = score + delta < INF ? score + delta : INF;
		}
		int v;
		for (;;) {
			v = search(alpha, beta, d, 0, 0);
			if (stop_search)
				break;
			if (v <= alpha) {
				beta = (alpha + beta) / 2;
				alpha = v - delta > -INF ? v - delta : -INF;
			} else if (v >= beta) {
				beta = v + delta < INF ? v + delta : INF;
			} else {
				break;
			}
			delta += delta / 2;
		}
		if (stop_search) {
			if (pvlen[0] > 0 && pv[0][0] && d > 1) {
				root_pv[0] = pv[0][0];
				if (root_pv[0] != root_prev_best)
					root_pvlen = 1;
			}
			break;
		}
		score = v;
		root_pvlen = pvlen[0];
		for (int k = 0; k < root_pvlen; k++)
			root_pv[k] = pv[0][k];
		if (root_pvlen == 0) {
			root_pv[0] = root_prev_best ? root_prev_best : only;
			root_pvlen = 1;
		}
		if (root_pv[0] == root_prev_best)
			stability = stability < 10 ? stability + 1 : 10;
		else
			stability = 0;
		root_prev_best = root_pv[0];
		res.depth = d;
		res.score = score;
		if (!is_main)
			continue;

		thread_nodes[0] = nodes;
		if (verbose) {
			long long el = now_ms() - start_ms;
			long long tn = total_nodes();
			char buf[8];
			printf("info depth %d seldepth %d ", d, seldepth);
			print_score(score);
			printf(" nodes %lld nps %lld hashfull %d time %lld pv", tn, el > 0 ? tn * 1000 / el : tn, tt_hashfull(), el);
			for (int k = 0; k < root_pvlen; k++) {
				move_to_str(root_pv[k], buf);
				printf(" %s", buf);
			}
			printf("\n");
			fflush(stdout);
		}
		if (limits.timed) {
			if (legal == 1)
				break;
			double scale = 1.5 - 0.1 * stability;
			if (scale < 0.6)
				scale = 0.6;
			if (now_ms() - start_ms > (long long)(limits.soft_ms * scale))
				break;
		}
		if (limits.soft_nodes && total_nodes() >= limits.soft_nodes)
			break;
		if (score >= MATE_BOUND && d > 2 * (MATE - score) + 4)
			break;
	}
	res.best = root_pvlen ? root_pv[0] : only;
	res.nodes = nodes;
	return res;
}

/* Оценки всех легальных ходов в корне неглубоким поиском (для слабой игры по UCI_Elo). */
int search_root_scores(Move *mv, int *sc, int maxn, int depth)
{
	Limits saved = limits;
	memset(&limits, 0, sizeof(limits));
	stop_search = 0;
	nodes = 0;
	root_side = pos.side;
	root_prev_best = NO_MOVE;
	root_pvlen = 0;
	reset_stack();
	MoveList l;
	gen_moves(&l, GEN_ALL);
	int n = 0;
	for (int i = 0; i < l.n && n < maxn; i++) {
		Move m = l.m[i];
		int pc = pos.board[MFROM(m)];
		int to = MTO(m);
		if (!make_move(m))
			continue;
		Stack *ss = SS(0);
		ss->move = m;
		ss->piece = pc;
		ss->ch = &cont_hist[pc * 64 + to];
		mv[n] = m;
		sc[n] = -search(-INF, INF, depth - 1, 1, 0);
		unmake_move();
		n++;
	}
	limits = saved;
	return n;
}

typedef struct {
	int id;
	Position root;
	int legal;
	Move only;
} HelperArg;

static HelperArg helper_args[MAX_THREADS];

static void *helper_main(void *p)
{
	HelperArg *a = p;
	thread_id = a->id;
	pos = a->root;
	nnue_refresh();
	id_loop(0, a->legal, a->only);
	thread_nodes[thread_id] = nodes;
	return NULL;
}

SearchResult think(int verbose)
{
	SearchResult res = { NO_MOVE, 0, 0, 0 };
	stop_search = 0;
	start_ms = now_ms();
	thread_id = 0;
	tt_new_search();
	for (int i = 0; i < MAX_THREADS; i++)
		thread_nodes[i] = 0;

	MoveList l;
	gen_moves(&l, GEN_ALL);
	int legal = 0;
	Move only = NO_MOVE;
	for (int i = 0; i < l.n; i++)
		if (make_move(l.m[i])) {
			unmake_move();
			legal++;
			only = l.m[i];
		}
	if (!legal)
		return res;

	{
		Move tbm;
		int tbs;
		if (tb_cardinality && tb_probe_root_move(&tbm, &tbs)) {
			char buf[8];
			res.best = tbm;
			res.score = tbs;
			res.depth = 1;
			res.nodes = 1;
			move_to_str(tbm, buf);
			if (verbose)
				printf("info depth 1 score cp %d nodes 1 tbhits 1 pv %s\n", tbs, buf);
			return res;
		}
	}

	int nt = search_threads < 1 ? 1 : (search_threads > MAX_THREADS ? MAX_THREADS : search_threads);
	pthread_t th[MAX_THREADS];
	pthread_attr_t attr;
	pthread_attr_init(&attr);
	pthread_attr_setstacksize(&attr, 64u << 20);
	for (int i = 1; i < nt; i++) {
		helper_args[i].id = i;
		helper_args[i].root = pos;
		helper_args[i].legal = legal;
		helper_args[i].only = only;
		pthread_create(&th[i], &attr, helper_main, &helper_args[i]);
	}
	pthread_attr_destroy(&attr);

	res = id_loop(verbose, legal, only);

	stop_search = 1;
	for (int i = 1; i < nt; i++)
		pthread_join(th[i], NULL);
	thread_nodes[0] = nodes;
	res.nodes = total_nodes();
	return res;
}
