#ifndef TAUNTS_H
#define TAUNTS_H

extern int taunts_enabled;

void taunt_new_game(void);
void taunt_set_opponent(const char *s);
void taunt_set_handicap(int elo_limited, int rushed);
void taunt_after_search(int score);

#endif
