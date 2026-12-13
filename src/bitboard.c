#include <string.h>
#include "bitboard.h"

U64 pawn_att[2][64];
U64 knight_att[64];
U64 king_att[64];

typedef struct {
	U64 mask;
	U64 magic;
	U64 *att;
	int shift;
} Magic;

static Magic bmag[64], rmag[64];
static U64 rook_table[102400];
static U64 bishop_table[5248];

static const int rook_d[4][2] = { { 1, 0 }, { -1, 0 }, { 0, 1 }, { 0, -1 } };
static const int bishop_d[4][2] = { { 1, 1 }, { 1, -1 }, { -1, 1 }, { -1, -1 } };

static U64 slide(int sq, U64 occ, const int d[4][2])
{
	U64 a = 0;
	int f0 = FILE_OF(sq), r0 = RANK_OF(sq);
	for (int i = 0; i < 4; i++) {
		int f = f0 + d[i][0], r = r0 + d[i][1];
		while (f >= 0 && f < 8 && r >= 0 && r < 8) {
			int s = SQ(f, r);
			a |= BIT(s);
			if (occ & BIT(s))
				break;
			f += d[i][0];
			r += d[i][1];
		}
	}
	return a;
}

static U64 mrng = 0x2545F4914F6CDD1DULL;
static U64 rand64(void)
{
	mrng ^= mrng >> 12;
	mrng ^= mrng << 25;
	mrng ^= mrng >> 27;
	return mrng * 0x2545F4914F6CDD1DULL;
}

static void init_magics(Magic *mag, U64 *table, const int d[4][2])
{
	static U64 occs[4096], refs[4096];
	static int epoch[4096];
	U64 *ptr = table;
	int cnt = 0;
	memset(epoch, 0, sizeof(epoch));
	for (int sq = 0; sq < 64; sq++) {
		U64 edges = ((RANK_1_BB | RANK_8_BB) & ~(RANK_1_BB << (8 * RANK_OF(sq)))) |
		            ((FILE_A_BB | FILE_H_BB) & ~(FILE_A_BB << FILE_OF(sq)));
		Magic *m = &mag[sq];
		m->mask = slide(sq, 0, d) & ~edges;
		int bits = popcnt(m->mask);
		m->shift = 64 - bits;
		m->att = ptr;
		int size = 0;
		U64 b = 0;
		do {
			occs[size] = b;
			refs[size] = slide(sq, b, d);
			size++;
			b = (b - m->mask) & m->mask;
		} while (b);
		for (;;) {
			do {
				m->magic = rand64() & rand64() & rand64();
			} while (popcnt((m->mask * m->magic) >> 56) < 6);
			cnt++;
			int ok = 1;
			for (int i = 0; i < size; i++) {
				unsigned idx = (unsigned)((occs[i] * m->magic) >> m->shift);
				if (epoch[idx] < cnt) {
					epoch[idx] = cnt;
					m->att[idx] = refs[i];
				} else if (m->att[idx] != refs[i]) {
					ok = 0;
					break;
				}
			}
			if (ok)
				break;
		}
		ptr += size;
	}
}

U64 bishop_att(int sq, U64 occ)
{
	Magic *m = &bmag[sq];
	return m->att[((occ & m->mask) * m->magic) >> m->shift];
}

U64 rook_att(int sq, U64 occ)
{
	Magic *m = &rmag[sq];
	return m->att[((occ & m->mask) * m->magic) >> m->shift];
}

void bb_init(void)
{
	static const int kn[8][2] = { { 1, 2 }, { 2, 1 }, { 2, -1 }, { 1, -2 }, { -1, -2 }, { -2, -1 }, { -2, 1 }, { -1, 2 } };
	static const int kg[8][2] = { { 1, 0 }, { -1, 0 }, { 0, 1 }, { 0, -1 }, { 1, 1 }, { 1, -1 }, { -1, 1 }, { -1, -1 } };
	for (int sq = 0; sq < 64; sq++) {
		int f = FILE_OF(sq), r = RANK_OF(sq);
		knight_att[sq] = king_att[sq] = 0;
		for (int i = 0; i < 8; i++) {
			int nf = f + kn[i][0], nr = r + kn[i][1];
			if (nf >= 0 && nf < 8 && nr >= 0 && nr < 8)
				knight_att[sq] |= BIT(SQ(nf, nr));
			nf = f + kg[i][0];
			nr = r + kg[i][1];
			if (nf >= 0 && nf < 8 && nr >= 0 && nr < 8)
				king_att[sq] |= BIT(SQ(nf, nr));
		}
		pawn_att[WHITE][sq] = pawn_att[BLACK][sq] = 0;
		if (r < 7) {
			if (f > 0)
				pawn_att[WHITE][sq] |= BIT(SQ(f - 1, r + 1));
			if (f < 7)
				pawn_att[WHITE][sq] |= BIT(SQ(f + 1, r + 1));
		}
		if (r > 0) {
			if (f > 0)
				pawn_att[BLACK][sq] |= BIT(SQ(f - 1, r - 1));
			if (f < 7)
				pawn_att[BLACK][sq] |= BIT(SQ(f + 1, r - 1));
		}
	}
	init_magics(rmag, rook_table, rook_d);
	init_magics(bmag, bishop_table, bishop_d);
}
