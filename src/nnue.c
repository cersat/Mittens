#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#ifdef __AVX2__
#include <immintrin.h>
#endif
#include "nnue.h"
#include "position.h"

extern const unsigned char mittens_net_data[];
extern const unsigned int mittens_net_size;

/* Аккумулятор с отложенным обновлением: ход только записывает, какие фигуры
 * появились и исчезли, а пересчёт делается одним проходом, когда нужна оценка. */
typedef struct {
	int16_t v[2][NNUE_HID] __attribute__((aligned(64)));
	int cv[2];
	int ks[2]; /* состояние короля перспективы: ведро * 2 + зеркало */
	int nadd, nsub;
	int add[2], sub[2]; /* pc * 64 + sq */
} Acc;

static int16_t W1[NNUE_IN * NNUE_HID] __attribute__((aligned(64)));
static int16_t B1[NNUE_HID] __attribute__((aligned(64)));
static int16_t W2[NNUE_BUCKETS][2 * NNUE_HID] __attribute__((aligned(64)));
static int32_t B2[NNUE_BUCKETS];
static int active = 0;

static TLOCAL Acc acc[MAX_GAME + MAX_PLY + 8];
static TLOCAL int top = 0;

static inline int king_state(int persp, int ksq)
{
	if (persp == BLACK)
		ksq ^= 56;
	int f = ksq & 7, r = ksq >> 3, mir = f >= 4;
	if (mir)
		f ^= 7;
	int kb = r == 0 ? (f < 2 ? 0 : 1) : (r <= 2 ? 2 : 3);
	return kb * 2 + mir;
}

static inline int feat(int persp, int pc, int sq, int ks)
{
	int c = PCOLOR(pc), t = PTYPE(pc);
	if (persp == BLACK)
		sq ^= 56;
	if (ks & 1)
		sq ^= 7;
	return (ks >> 1) * 768 + (c == persp ? 0 : 384) + t * 64 + sq;
}

static inline unsigned rd32(const unsigned char *p)
{
	return (unsigned)p[0] | ((unsigned)p[1] << 8) | ((unsigned)p[2] << 16) | ((unsigned)p[3] << 24);
}

static int load_buffer(const unsigned char *buf, size_t len)
{
	size_t need = 16 + sizeof(W1) + sizeof(B1) + sizeof(W2) + sizeof(B2);
	if (len < need || memcmp(buf, "MTN3", 4))
		return 0;
	if (rd32(buf + 4) != NNUE_HID || rd32(buf + 8) != NNUE_BUCKETS || rd32(buf + 12) != NNUE_KB)
		return 0;
	const unsigned char *p = buf + 16;
	memcpy(W1, p, sizeof(W1));
	p += sizeof(W1);
	memcpy(B1, p, sizeof(B1));
	p += sizeof(B1);
	memcpy(W2, p, sizeof(W2));
	p += sizeof(W2);
	memcpy(B2, p, sizeof(B2));
	active = 1;
	return 1;
}

void nnue_init(void)
{
	active = 0;
	if (mittens_net_size > 0)
		load_buffer(mittens_net_data, mittens_net_size);
}

int nnue_load_file(const char *path)
{
	FILE *f = fopen(path, "rb");
	if (!f)
		return 0;
	fseek(f, 0, SEEK_END);
	long len = ftell(f);
	fseek(f, 0, SEEK_SET);
	if (len <= 0) {
		fclose(f);
		return 0;
	}
	unsigned char *buf = malloc((size_t)len);
	size_t got = fread(buf, 1, (size_t)len, f);
	fclose(f);
	int ok = load_buffer(buf, got);
	free(buf);
	if (ok)
		nnue_refresh();
	return ok;
}

int nnue_active(void)
{
	return active;
}

static void full_refresh(int p, int16_t *a, int ks)
{
	memcpy(a, B1, sizeof(B1));
	for (int sq = 0; sq < 64; sq++) {
		int pc = pos.board[sq];
		if (pc == NO_PIECE)
			continue;
		const int16_t *w = &W1[feat(p, pc, sq, ks) * NNUE_HID];
		for (int i = 0; i < NNUE_HID; i++)
			a[i] += w[i];
	}
}

void nnue_refresh(void)
{
	if (!active)
		return;
	top = 0;
	for (int p = 0; p < 2; p++) {
		acc[0].ks[p] = king_state(p, pos.ksq[p]);
		full_refresh(p, acc[0].v[p], acc[0].ks[p]);
		acc[0].cv[p] = 1;
	}
}

/* вызывается после хода короля: если ведро или зеркало сменились, пересчёт сразу */
void nnue_king_moved(int us)
{
	if (!active || top == 0)
		return;
	int ks = king_state(us, pos.ksq[us]);
	Acc *a = &acc[top];
	if (ks != a->ks[us]) {
		a->ks[us] = ks;
		full_refresh(us, a->v[us], ks);
		a->cv[us] = 1;
	}
}

void nnue_push(void)
{
	if (!active)
		return;
	top++;
	acc[top].cv[0] = acc[top].cv[1] = 0;
	acc[top].ks[0] = acc[top - 1].ks[0];
	acc[top].ks[1] = acc[top - 1].ks[1];
	acc[top].nadd = acc[top].nsub = 0;
}

void nnue_pop(void)
{
	if (!active)
		return;
	top--;
}

void nnue_add(int pc, int sq)
{
	if (!active || top == 0)
		return;
	Acc *a = &acc[top];
	a->add[a->nadd++] = pc * 64 + sq;
}

void nnue_sub(int pc, int sq)
{
	if (!active || top == 0)
		return;
	Acc *a = &acc[top];
	a->sub[a->nsub++] = pc * 64 + sq;
}

/* dst = src + добавленные - убранные, для одной перспективы */
static void apply(int p, Acc *dst, const Acc *src)
{
	int ks = dst->ks[p];
	const int16_t *restrict s = src->v[p];
	int16_t *restrict d = dst->v[p];
	const int16_t *a0 = &W1[feat(p, dst->add[0] / 64, dst->add[0] % 64, ks) * NNUE_HID];
	const int16_t *s0 = &W1[feat(p, dst->sub[0] / 64, dst->sub[0] % 64, ks) * NNUE_HID];
	if (dst->nadd == 1 && dst->nsub == 1) {
		for (int i = 0; i < NNUE_HID; i++)
			d[i] = (int16_t)(s[i] + a0[i] - s0[i]);
	} else if (dst->nadd == 1 && dst->nsub == 2) {
		const int16_t *s1 = &W1[feat(p, dst->sub[1] / 64, dst->sub[1] % 64, ks) * NNUE_HID];
		for (int i = 0; i < NNUE_HID; i++)
			d[i] = (int16_t)(s[i] + a0[i] - s0[i] - s1[i]);
	} else {
		/* рокировка: две фигуры пришли, две ушли */
		const int16_t *a1 = &W1[feat(p, dst->add[1] / 64, dst->add[1] % 64, ks) * NNUE_HID];
		const int16_t *s1 = &W1[feat(p, dst->sub[1] / 64, dst->sub[1] % 64, ks) * NNUE_HID];
		for (int i = 0; i < NNUE_HID; i++)
			d[i] = (int16_t)(s[i] + a0[i] + a1[i] - s0[i] - s1[i]);
	}
	dst->cv[p] = 1;
}

static void ensure_computed(void)
{
	for (int p = 0; p < 2; p++) {
		int i = top;
		while (!acc[i].cv[p])
			i--;
		for (int j = i + 1; j <= top; j++)
			apply(p, &acc[j], &acc[j - 1]);
	}
}

#ifdef __AVX2__
static inline __m256i screlu_dot(const int16_t *a, const int16_t *w)
{
	const __m256i zero = _mm256_setzero_si256();
	const __m256i qa = _mm256_set1_epi16(NNUE_QA);
	__m256i sum = zero;
	for (int i = 0; i < NNUE_HID; i += 16) {
		__m256i v = _mm256_load_si256((const __m256i *)(a + i));
		v = _mm256_min_epi16(_mm256_max_epi16(v, zero), qa);
		__m256i wv = _mm256_load_si256((const __m256i *)(w + i));
		/* v * w влезает в int16, т.к. |w| <= 127, v <= 255 */
		__m256i vw = _mm256_mullo_epi16(v, wv);
		sum = _mm256_add_epi32(sum, _mm256_madd_epi16(vw, v));
	}
	return sum;
}

static inline int hsum(__m256i v)
{
	__m128i lo = _mm256_castsi256_si128(v);
	__m128i hi = _mm256_extracti128_si256(v, 1);
	__m128i s = _mm_add_epi32(lo, hi);
	s = _mm_add_epi32(s, _mm_shuffle_epi32(s, 0x4E));
	s = _mm_add_epi32(s, _mm_shuffle_epi32(s, 0xB1));
	return _mm_cvtsi128_si32(s);
}
#endif

int nnue_eval(void)
{
	ensure_computed();
	const int16_t *us = acc[top].v[pos.side];
	const int16_t *them = acc[top].v[pos.side ^ 1];
	int bucket = (popcnt(pos.occ[2]) - 2) / 4;
	if (bucket > NNUE_BUCKETS - 1)
		bucket = NNUE_BUCKETS - 1;
	const int16_t *w = W2[bucket];
	int64_t sum;
#ifdef __AVX2__
	__m256i s = _mm256_add_epi32(screlu_dot(us, w), screlu_dot(them, w + NNUE_HID));
	sum = hsum(s);
#else
	sum = 0;
	for (int i = 0; i < NNUE_HID; i++) {
		int32_t c = us[i] < 0 ? 0 : (us[i] > NNUE_QA ? NNUE_QA : us[i]);
		sum += (int32_t)(int16_t)(c * w[i]) * c;
	}
	for (int i = 0; i < NNUE_HID; i++) {
		int32_t c = them[i] < 0 ? 0 : (them[i] > NNUE_QA ? NNUE_QA : them[i]);
		sum += (int32_t)(int16_t)(c * w[NNUE_HID + i]) * c;
	}
#endif
	sum /= NNUE_QA;
	sum += B2[bucket];
	sum = sum * NNUE_SCALE / (NNUE_QA * NNUE_QB);
	return (int)sum;
}
