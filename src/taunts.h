#ifndef TAUNTS_H
#define TAUNTS_H

extern int taunts_enabled;

void taunt_new_game(void);
void taunt_opponent_move(int loss, int castled);
void taunt_style_update(int n, int hits, long long loss);
void taunt_style_reset(void);
const char *taunt_style_verdict(void);
void taunt_set_opponent(const char *s);
void taunt_set_handicap(int elo_limited, int rushed);
void taunt_after_search(int score);

#endif
