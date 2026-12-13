#ifndef NNUE_H
#define NNUE_H

/* Архитектура: (768 -> HID) x 2 перспективы -> 8 выходных вёдер (по числу фигур), SCReLU.
 * Квантование: QA = 255 (первый слой), QB = 64 (выход), шкала 400.
 * Формат файла: "MTN3", hid (u32), buckets (u32), kb (u32), W1, B1, W2, B2. */
#ifndef NNUE_HID
#define NNUE_HID 512
#endif
#define NNUE_KB 4
#define NNUE_IN (768 * NNUE_KB)
#define NNUE_BUCKETS 8
#define NNUE_QA 255
#define NNUE_QB 64
#define NNUE_SCALE 400

void nnue_init(void);
int nnue_load_file(const char *path);
int nnue_active(void);
void nnue_refresh(void);
void nnue_king_moved(int us);
void nnue_push(void);
void nnue_pop(void);
void nnue_add(int pc, int sq);
void nnue_sub(int pc, int sq);
int nnue_eval(void);

#endif
