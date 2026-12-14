#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <math.h>
#include <time.h>
#ifdef _WIN32
#include <windows.h>
#else
#include <sys/select.h>
#include <unistd.h>
#endif
#include "uci.h"
#include "position.h"
#include "movegen.h"
#include "search.h"
#include "eval.h"
#include "nnue.h"
#include "tt.h"
#include "taunts.h"
#include "datagen.h"
#include "tb.h"
#include "book.h"

#define START_FEN "rnbqkbnr/pppppppp/8/8/8/8/PPPPPPPP/RNBQKBNR w KQkq - 0 1"

static int quit_requested = 0;
static int move_overhead = 30;
static int hash_mb = 64;
static int limit_strength = 0;
static int uci_elo = 3190;
static unsigned long long weak_rng = 0x9E3779B97F4A7C15ULL;

static double weak_rand(void)
{
	weak_rng ^= weak_rng << 13;
	weak_rng ^= weak_rng >> 7;
	weak_rng ^= weak_rng << 17;
	return (double)(weak_rng >> 11) / 9007199254740992.0;
}

/* слабая игра: меньше узлов и иногда случайный, но не безумный ход */
static Move weak_adjust(Move best)
{
	double p = (2300 - uci_elo) / 2500.0;
	if (p <= 0)
		return best;
	if (p > 0.4)
		p = 0.4;
	if (weak_rand() >= p)
		return best;
	Move mv[256];
	int sc[256];
	int n = search_root_scores(mv, sc, 256, 3);
	if (n < 2)
		return best;
	int top = -100000;
	for (int i = 0; i < n; i++)
		if (sc[i] > top)
			top = sc[i];
	double temp = (2600 - uci_elo) / 16.0 + 15;
	int window = 60 + (2500 - uci_elo) / 6;
	double w[256], tot = 0;
	for (int i = 0; i < n; i++) {
		double d = (double)(sc[i] - top) / temp;
		w[i] = (sc[i] < top - window || d < -30) ? 0 : exp(d);
		tot += w[i];
	}
	double r = weak_rand() * tot;
	for (int i = 0; i < n; i++) {
		if (r < w[i])
			return mv[i];
		r -= w[i];
	}
	return best;
}

static int input_waiting(void)
{
#ifdef _WIN32
	static int init = 0, is_pipe;
	static HANDLE inh;
	DWORD dw;
	if (!init) {
		init = 1;
		inh = GetStdHandle(STD_INPUT_HANDLE);
		is_pipe = !GetConsoleMode(inh, &dw);
		if (!is_pipe) {
			SetConsoleMode(inh, dw & ~(ENABLE_MOUSE_INPUT | ENABLE_WINDOW_INPUT));
			FlushConsoleInputBuffer(inh);
		}
	}
	if (is_pipe) {
		if (!PeekNamedPipe(inh, NULL, 0, NULL, &dw, NULL))
			return 1;
		return dw > 0;
	}
	GetNumberOfConsoleInputEvents(inh, &dw);
	return dw > 1;
#else
	fd_set rf;
	struct timeval tv = { 0, 0 };
	FD_ZERO(&rf);
	FD_SET(0, &rf);
	select(1, &rf, NULL, NULL, &tv);
	return FD_ISSET(0, &rf);
#endif
}

static void poll_input(void)
{
	char line[256];
	if (!input_waiting())
		return;
	if (!fgets(line, sizeof(line), stdin)) {
		stop_search = 1;
		quit_requested = 1;
		return;
	}
	if (!strncmp(line, "stop", 4)) {
		stop_search = 1;
	} else if (!strncmp(line, "quit", 4)) {
		stop_search = 1;
		quit_requested = 1;
	} else if (!strncmp(line, "isready", 7)) {
		printf("readyok\n");
		fflush(stdout);
	}
}

static char last_pos[8192];

static void cmd_position(char *line)
{
	strncpy(last_pos, line, sizeof(last_pos) - 1);
	last_pos[sizeof(last_pos) - 1] = 0;
	char *p = line + 8;
	while (*p == ' ')
		p++;
	if (!strncmp(p, "startpos", 8))
		pos_set_fen(START_FEN);
	else if (!strncmp(p, "fen", 3))
		pos_set_fen(p + 3);
	char *mv = strstr(line, " moves");
	if (!mv)
		return;
	mv += 6;
	while (*mv) {
		while (*mv == ' ')
			mv++;
		if (!*mv || *mv == '\n' || *mv == '\r')
			break;
		Move m = parse_move(mv);
		if (!m || !make_move(m))
			break;
		if (pos.sp >= MAX_GAME - 2) {
			char fen[128];
			pos_get_fen(fen);
			pos_set_fen(fen);
		}
		while (*mv && *mv != ' ')
			mv++;
	}
}

static long long param(const char *line, const char *name, long long def)
{
	const char *p = strstr(line, name);
	if (!p)
		return def;
	return atoll(p + strlen(name));
}

static void cmd_go_inner(char *line)
{
	memset(&limits, 0, sizeof(limits));
	limits.depth = (int)param(line, " depth ", 0);
	limits.nodes = param(line, " nodes ", 0);
	long long mt = param(line, " movetime ", -1);
	long long tm = param(line, pos.side == WHITE ? " wtime " : " btime ", -1);
	long long inc = param(line, pos.side == WHITE ? " winc " : " binc ", 0);
	long long mtg = param(line, " movestogo ", 0);
	if (mt > 0) {
		limits.timed = 1;
		long long t = mt - move_overhead;
		if (t < 1)
			t = 1;
		limits.soft_ms = limits.hard_ms = t;
	} else if (tm >= 0 && !strstr(line, "infinite")) {
		limits.timed = 1;
		long long left = tm - move_overhead;
		if (left < 1)
			left = 1;
		long long moves = mtg > 0 ? mtg : 25;
		long long base = left / moves + inc * 3 / 4;
		limits.soft_ms = base * 6 / 10;
		limits.hard_ms = base * 4;
		if (limits.hard_ms > left * 4 / 10)
			limits.hard_ms = left * 4 / 10;
		if (limits.hard_ms < 1)
			limits.hard_ms = 1;
		if (limits.soft_ms > limits.hard_ms)
			limits.soft_ms = limits.hard_ms;
	}
	char buf[8];
	if (book_enabled() && !limits.depth && !limits.nodes && (mt > 0 || tm >= 0) && !strstr(line, "infinite")) {
		Move bm = book_pick();
		if (bm) {
			move_to_str(bm, buf);
			printf("info string book move %s\n", buf);
			printf("bestmove %s\n", buf);
			fflush(stdout);
			return;
		}
	}
	if (limit_strength && uci_elo < 3190 && !limits.nodes && !limits.depth) {
		double n = 2500.0 * pow(2.0, (uci_elo - 1320) / 130.0);
		limits.nodes = (long long)n;
		limits.soft_nodes = 0;
	}
	taunt_set_handicap(limit_strength && uci_elo < 3190, limits.timed && limits.soft_ms < 250);
	SearchResult r = think(1);
	if (limit_strength && uci_elo < 3190 && r.best)
		r.best = weak_adjust(r.best);
	if (r.best) {
		taunt_after_search(r.score);
		move_to_str(r.best, buf);
		printf("bestmove %s\n", buf);
	} else {
		printf("bestmove 0000\n");
	}
	fflush(stdout);
}

/* Стиль соперника: разбираем его последний ход своим поиском и копим точность. */
#define STYLE_DEPTH 7
static int st_n = 0, st_hits = 0, st_last_loss = -1, style_tracking = 0;
static long long st_loss = 0;

static void style_reset(void)
{
	st_n = st_hits = 0;
	st_loss = 0;
	st_last_loss = -1;
}

static void style_analyze(void)
{
	st_last_loss = -1;
	if ((!taunts_enabled && !style_tracking) || !last_pos[0])
		return;
	char full[sizeof(last_pos)], cut[sizeof(last_pos)];
	strcpy(full, last_pos);
	char *end = full + strlen(full);
	while (end > full && (end[-1] == '\n' || end[-1] == '\r' || end[-1] == ' '))
		end--;
	*end = 0;
	char *mv = strstr(full, " moves");
	if (!mv)
		return;
	char *last = end;
	while (last > mv + 6 && last[-1] != ' ')
		last--;
	if (last <= mv + 6)
		return;
	int plies = 0;
	for (char *c = mv + 6; c < end; c++)
		if (*c != ' ' && (c[-1] == ' '))
			plies++;
	if (plies < 8)
		return;
	strcpy(cut, full);
	cut[last - full] = 0;
	cmd_position(cut);
	Move played = parse_move(last);
	int castled = played && PTYPE(pos.board[MFROM(played)]) == KING && abs(MTO(played) - MFROM(played)) == 2;
	Move ml[256];
	int sc[256];
	/* разбор идёт, пока думает соперник: читать stdin нельзя, иначе проглотим его position и go */
	void (*saved_poll)(void) = search_poll;
	search_poll = NULL;
	int n = played ? search_root_scores(ml, sc, 256, STYLE_DEPTH) : 0;
	search_poll = saved_poll;
	if (n <= 1 && castled)
		taunt_opponent_move(0, 1);
	if (n > 1) {
		int best = -INF, ps = -INF;
		for (int i = 0; i < n; i++) {
			if (sc[i] > best)
				best = sc[i];
			if (ml[i] == played)
				ps = sc[i];
		}
		if (ps > -INF && best < 500 && best > -500) {
			int loss = best - ps;
			taunt_opponent_move(loss, castled);
			st_last_loss = loss;
			st_n++;
			if (loss <= 10)
				st_hits++;
			st_loss += loss > 150 ? 150 : loss;
			taunt_style_update(st_n, st_hits, st_loss);
		}
	}
	strcpy(cut, full);
	cmd_position(cut);
	strncpy(last_pos, full, sizeof(last_pos) - 1);
}

static void cmd_go(char *line)
{
	cmd_go_inner(line);
	fflush(stdout);
	if (!strstr(line, "infinite") && !limits.depth && !limits.nodes)
		style_analyze();
}

static void cmd_setoption(char *line)
{
	char *name = strstr(line, "name ");
	char *value = strstr(line, " value ");
	if (!name || !value)
		return;
	name += 5;
	value += 7;
	char *nl = strpbrk(value, "\r\n");
	if (nl)
		*nl = 0;
	if (!strncmp(name, "Hash", 4)) {
		hash_mb = atoi(value);
		if (hash_mb < 1)
			hash_mb = 1;
		tt_resize(hash_mb);
	} else if (!strncmp(name, "Threads", 7)) {
		search_threads = atoi(value);
		if (search_threads < 1)
			search_threads = 1;
		if (search_threads > MAX_THREADS)
			search_threads = MAX_THREADS;
	} else if (!strncmp(name, "Contempt", 8)) {
		contempt = atoi(value);
	} else if (!strncmp(name, "Move Overhead", 13)) {
		move_overhead = atoi(value);
	} else if (!strncmp(name, "Taunts", 6)) {
		taunts_enabled = !strncmp(value, "true", 4);
	} else if (!strncmp(name, "OpponentStyle", 13)) {
		style_tracking = !strncmp(value, "true", 4);
	} else if (!strncmp(name, "T_", 2)) {
		char key[32];
		int k = 0;
		for (const char *c = name + 2; *c && *c != ' ' && k < 31; c++)
			key[k++] = *c;
		key[k] = 0;
		search_set_param(key, atoi(value));
	} else if (!strncmp(name, "UCI_Opponent", 12)) {
		taunt_set_opponent(value);
	} else if (!strncmp(name, "UCI_LimitStrength", 17)) {
		limit_strength = !strncmp(value, "true", 4);
		weak_rng ^= (unsigned long long)time(NULL) * 0x2545F4914F6CDD1DULL;
	} else if (!strncmp(name, "UCI_Elo", 7)) {
		uci_elo = atoi(value);
		if (uci_elo < 1320)
			uci_elo = 1320;
		if (uci_elo > 3190)
			uci_elo = 3190;
	} else if (!strncmp(name, "BookFile", 8)) {
		int n = book_load(value);
		printf("info string book: %d entries %s\n", n, n ? "loaded" : "not loaded");
	} else if (!strncmp(name, "BookDepth", 9)) {
		book_max_plies = atoi(value) * 2;
	} else if (!strncmp(name, "SyzygyPath", 10)) {
		int n = tb_load(value);
		printf("info string Syzygy: %d-piece tables %s\n", n, n ? "loaded" : "not found");
	} else if (!strncmp(name, "EvalFile", 8)) {
		if (nnue_load_file(value))
			printf("info string loaded network %s\n", value);
		else
			printf("info string failed to load network %s\n", value);
	}
}

static void cmd_bench(int depth)
{
	static const char *fens[] = {
		START_FEN,
		"r3k2r/p1ppqpb1/bn2pnp1/3PN3/1p2P3/2N2Q1p/PPPBBPPP/R3K2R w KQkq - 0 1",
		"8/2p5/3p4/KP5r/1R3p1k/8/4P1P1/8 w - - 0 1",
		"r1bq1rk1/pp2bppp/2n1pn2/3p4/2PP4/2N1PN2/PP1B1PPP/R2QKB1R w KQ - 0 8",
		"r2q1rk1/pP1p2pp/Q4n2/bbp1p3/Np6/1B3NBn/pPPP1PPP/R3K2R b KQ - 0 1",
		"rnbq1k1r/pp1Pbppp/2p5/8/2B5/8/PPP1NnPP/RNBQK2R w KQ - 1 8",
		"r4rk1/1pp1qppp/p1np1n2/2b1p1B1/2B1P1b1/P1NP1N2/1PP1QPPP/R4RK1 w - - 0 10",
		"8/8/4k3/8/2p5/8/B2P2K1/8 w - - 0 1"
	};
	void (*saved)(void) = search_poll;
	int saved_threads = search_threads;
	search_poll = NULL;
	search_threads = 1;
	long long total = 0, t0 = now_ms();
	for (unsigned i = 0; i < sizeof(fens) / sizeof(fens[0]); i++) {
		pos_set_fen(fens[i]);
		search_clear();
		memset(&limits, 0, sizeof(limits));
		limits.depth = depth;
		SearchResult r = think(0);
		total += r.nodes;
	}
	long long el = now_ms() - t0;
	printf("%lld nodes %lld nps (%lld ms)\n", total, el ? total * 1000 / el : total, el);
	search_poll = saved;
	search_threads = saved_threads;
	pos_set_fen(START_FEN);
}

void uci_loop(void)
{
	char line[65536];
	search_poll = poll_input;
	pos_set_fen(START_FEN);
	while (!quit_requested && fgets(line, sizeof(line), stdin)) {
		if (!strncmp(line, "ucinewgame", 10)) {
			search_clear();
			style_reset();
			taunt_style_reset();
			taunt_set_handicap(limit_strength && uci_elo < 3190, 0);
			taunt_new_game();
		} else if (!strncmp(line, "uci", 3)) {
			printf("id name Mittens 2.3.0\n");
			printf("id author cersat\n");
			printf("option name Hash type spin default 64 min 1 max 65536\n");
			printf("option name Threads type spin default 1 min 1 max %d\n", MAX_THREADS);
			printf("option name Contempt type spin default 10 min -100 max 100\n");
			printf("option name Move Overhead type spin default 30 min 0 max 5000\n");
			printf("option name Taunts type check default true\n");
			printf("option name EvalFile type string default <embedded>\n");
		printf("option name SyzygyPath type string default <empty>\n");
		printf("option name UCI_LimitStrength type check default false\n");
		printf("option name OpponentStyle type check default false\n");
		search_print_params();
		printf("option name UCI_Opponent type string default <empty>\n");
		printf("option name UCI_Elo type spin default 3190 min 1320 max 3190\n");
		printf("option name BookFile type string default <empty>\n");
		printf("option name BookDepth type spin default 12 min 0 max 60\n");
			printf("uciok\n");
		} else if (!strncmp(line, "isready", 7)) {
			printf("readyok\n");
		} else if (!strncmp(line, "setoption", 9)) {
			cmd_setoption(line);
		} else if (!strncmp(line, "position", 8)) {
			cmd_position(line);
		} else if (!strncmp(line, "go", 2)) {
			cmd_go(line);
		} else if (!strncmp(line, "perft", 5)) {
			int d = atoi(line + 5);
			long long t0 = now_ms();
			long long n = perft(d > 0 ? d : 1);
			printf("perft %d: %lld (%lld ms)\n", d, n, now_ms() - t0);
		} else if (!strncmp(line, "bench", 5)) {
			{ int d = atoi(line + 5); cmd_bench(d > 0 ? d : 12); }
		} else if (!strncmp(line, "style", 5)) {
			printf("style: n=%d hits=%d accuracy=%.0f%% avg_loss=%.1f cp last_loss=%d verdict=%s\n", st_n, st_hits,
			       st_n ? 100.0 * st_hits / st_n : 0.0, st_n ? (double)st_loss / st_n : 0.0, st_last_loss,
			       taunt_style_verdict());
		} else if (!strncmp(line, "eval", 4)) {
			printf("eval: %d cp (side to move, %s)\n", evaluate(), nnue_active() ? "nnue" : "hce");
		} else if (!strncmp(line, "datagen", 7)) {
			int games = 0;
			char out[1024] = "data.txt";
			long long nd = 5000;
			unsigned seed = 1;
			sscanf(line + 7, "%d %1023s %lld %u", &games, out, &nd, &seed);
			datagen(games, out, nd, seed);
			pos_set_fen(START_FEN);
		} else if (!strncmp(line, "pack", 4)) {
			char in[1024], out[1024];
			if (sscanf(line + 4, "%1023s %1023s", in, out) == 2)
				pack_data(in, out);
			pos_set_fen(START_FEN);
		} else if (line[0] == 'd' && (line[1] == '\n' || line[1] == '\r' || line[1] == 0)) {
			pos_print();
		} else if (!strncmp(line, "quit", 4)) {
			break;
		}
		fflush(stdout);
	}
}
