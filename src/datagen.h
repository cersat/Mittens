#ifndef DATAGEN_H
#define DATAGEN_H

/* Самоигра для обучения сети: пишет строки "fen | результат" (результат за белых: 1, 0.5, 0). */
void datagen(int games, const char *out, long long nodes_per_move, unsigned seed);

/* Упаковка "fen | результат | оценка" в бинарный формат для train.py. */
void pack_data(const char *in, const char *out);

#endif
