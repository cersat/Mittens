#ifndef TB_H
#define TB_H

#include "types.h"

#define TB_WIN_SCORE 20000

extern int tb_cardinality; /* 0, если таблицы не загружены */

int tb_load(const char *path);
/* результат WDL для стороны, которая ходит: 0 проигрыш .. 4 выигрыш, -1 нет данных */
int tb_probe_wdl_pos(void);
/* ход из таблиц DTZ в корне, 1 при успехе; score в сантипешках для UCI */
int tb_probe_root_move(Move *best, int *score);

#endif
