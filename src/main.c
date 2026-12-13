#include <stdio.h>
#include "bitboard.h"
#include "position.h"
#include "search.h"
#include "nnue.h"
#include "eval.h"
#include "tt.h"
#include "uci.h"

int main(void)
{
	setvbuf(stdin, NULL, _IONBF, 0);
	setvbuf(stdout, NULL, _IOLBF, 0);
	bb_init();
	pos_init();
	eval_init();
	nnue_init();
	search_init();
	tt_resize(64);
	search_clear();
	uci_loop();
	return 0;
}
