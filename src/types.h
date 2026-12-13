#ifndef TYPES_H
#define TYPES_H

#include <stdint.h>

typedef uint64_t U64;

enum { WHITE, BLACK };
enum { PAWN, KNIGHT, BISHOP, ROOK, QUEEN, KING };

/* фигура = цвет * 6 + тип */
#define NO_PIECE 12
#define MAKE_PIECE(c, t) ((c) * 6 + (t))
#define PTYPE(p) ((p) % 6)
#define PCOLOR(p) ((p) / 6)

/* поля: a1 = 0 ... h8 = 63 */
#define SQ(f, r) ((r) * 8 + (f))
#define FILE_OF(s) ((s) & 7)
#define RANK_OF(s) ((s) >> 3)
#define BIT(s) (1ULL << (s))

/* ход: 6 бит откуда, 6 бит куда, 4 бита флагов */
typedef uint16_t Move;
#define NO_MOVE 0
#define NULL_MOVE 65
#define MV(f, t, fl) ((Move)((f) | ((t) << 6) | ((fl) << 12)))
#define MFROM(m) ((m) & 63)
#define MTO(m) (((m) >> 6) & 63)
#define MFLAG(m) ((m) >> 12)

enum {
	F_QUIET = 0, F_DOUBLE = 1, F_OO = 2, F_OOO = 3,
	F_CAP = 4, F_EP = 5,
	F_PN = 8, F_PB = 9, F_PR = 10, F_PQ = 11,
	F_CPN = 12, F_CPB = 13, F_CPR = 14, F_CPQ = 15
};

#define IS_CAP(m) (MFLAG(m) & 4)
#define IS_PROMO(m) (MFLAG(m) & 8)
#define PROMO_TYPE(m) ((MFLAG(m) & 3) + KNIGHT)
#define IS_CASTLE(m) (MFLAG(m) == F_OO || MFLAG(m) == F_OOO)

/* переменная своя у каждого потока поиска */
#define TLOCAL __thread
#define MAX_THREADS 64

#define MAX_PLY 128
#define MAX_MOVES 256
#define MAX_GAME 1024

#define INF 32000
#define MATE 31000
#define MATE_BOUND (MATE - MAX_PLY)
#define NONE_SCORE 32001

#endif
