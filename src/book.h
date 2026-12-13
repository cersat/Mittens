#ifndef BOOK_H
#define BOOK_H

#include "types.h"

int book_load(const char *path);
int book_enabled(void);
/* случайный (по весам) ход из книги для текущей позиции, 0 если нет */
Move book_pick(void);

extern int book_max_plies;

#endif
