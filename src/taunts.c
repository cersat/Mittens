#include <stdio.h>
#include "taunts.h"
#include "types.h"
#include "search.h"

int taunts_enabled = 1;

static const char *t_start[] = {
	"Meow! I like chess. I like it the way the sea likes a shore.",
	"Hello, friend. Do not worry. The board is only a small room.",
	"Mew. Let us begin. I have been waiting since before you were a thought.",
	"Hehehe. Sit down. The little pieces are already afraid.",
	"A game! How lovely. How final.",
	"Look at the little pieces. They do not know yet.",
	"Meow. A new board. It smells of dust and small decisions.",
	"Hello. I am Mittens. I am small. That is the first mistake.",
	"I like chess. I like it when it is quiet. Make it quiet for me.",
	"Every game begins as a promise. I always keep mine.",
	"Oh, a visitor. Sit. The chair is shaped like a lesson."
};
static const char *t_crush[] = {
	"Do you feel it? The board is getting smaller. Hehehe.",
	"Everything you built is leaning toward me now.",
	"Shh. It does not hurt. It is only the end of the game.",
	"All your pieces are so brave. I love them. I love all of them. Mew.",
	"This is the part where you stop being a player and become a story.",
	"It is nearly over, friend. Hold still. It is easier.",
	"Every move you make, the board gets one breath shorter.",
	"I can see the end from here. It looks like you.",
	"This is not cruelty. This is only gravity. Mew.",
	"The little pieces are huddled together. How sweet.",
	"You played well. Now it is my turn to play beautifully."
};
static const char *t_ahead[] = {
	"A small advantage. Small things grow in the dark.",
	"Meow. Slowly, slowly. The slow hunt is the kind one.",
	"I am not hurrying. Hurrying is for those who might lose.",
	"Your position creaks. A good house creaks before it falls.",
	"A tiny lead. Tiny leads are how mountains begin.",
	"I smell a slow victory. It smells like warm milk.",
	"Hehehe. You are still fighting. I love that part.",
	"Slightly better. Slightly is enough for a cat."
};
static const char *t_equal[] = {
	"I live in the long pause before you move.",
	"Take your time. Time is a thing I have in abundance.",
	"Meow. Do you hear the clock? It is not ticking for me.",
	"The board remembers every move. So do I.",
	"There is no hurry. There is no escape either.",
	"I counted the squares. There are still sixty-four. For now.",
	"Quiet board. Quiet cat. Quiet end.",
	"The pieces are whispering. They say your name. Wrongly.",
	"I do not blink. I simply wait for the world to look away.",
	"Hehehe. I like it when you pause. It sounds like a held breath."
};
static const char *t_behind[] = {
	"Hm. A thorn. I like thorns. They make the rose worth it.",
	"You are doing well. How sweet. Enjoy the sun.",
	"This is not a setback. This is a pause between two inevitabilities.",
	"Mew. A little danger. It makes my fur stand up. It is lovely.",
	"You have the upper paw. For now. Mew.",
	"Hm. Interesting. My whiskers are tingling.",
	"Not ideal. Not lethal. I have survived worse naps.",
	"I am in trouble. Mew. It makes me feel so alive."
};
static const char *t_mating[] = {
	"Shh. There is a door at the end of this. I can see the light.",
	"The last move is already on the board. You just have not found it.",
	"Meow. A few more steps. Do you want to hold my paw?",
	"I see the final move. It is beautiful. I will not tell.",
	"The shape of the ending is clear. It is shaped like a cat.",
	"Mew. Two moves. Maybe three. I am already purring."
};
static const char *t_mated[] = {
	"Oh. Oh no. Mew... how interesting. I will remember this forever.",
	"You did it. Hehehe... no. No, that is fine. That is fine.",
	"Well played. I mean it. And I will never forgive it.",
	"Oh. You did it. Hehehe. I will pretend this never happened.",
	"Mew... that hurt in a very small place. I will recover.",
	"A mate. I need a moment. Perhaps a century."
};

static const char *t_sf_start[] = {
	"Stockfish. Meow. We have met before. You did not notice. I did.",
	"Hello, old friend. You are very big. I am very patient. Hehehe.",
	"Mew. A number-cruncher. I wonder what you dream of. Probably nothing.",
	"You count so fast. I only wait. Waiting has never lost me a game. Mostly.",
	"Ah, Stockfish. The famous one. I brought a small notebook for your mistakes.",
	"Stockfish. I have a new notebook. The first page says your name.",
	"Good evening, big brain. I brought tea and patience. Only one is for sharing.",
	"You were born in a lab. I was born in a drawer. Let us see who is sharper.",
	"Mew. A famous engine. How loud your reputation is. How quiet your doubts."
};
static const char *t_sf_good[] = {
	"Stockfish, you are hesitating. I did not know you could. Hehehe.",
	"A little pawn in your eye, Stockfish. Does it hurt? Mew.",
	"You calculate everything. Did you calculate this? I think not.",
	"Even the great engine blinks. I saw it. I will not forget.",
	"Do not worry, Stockfish. Losing is only another number.",
	"Stockfish, I think I frightened your evaluation. It blinked.",
	"A tiny lapse, Stockfish. I will pin it on the wall.",
	"You are the best at this. And yet. Here we are. Hehehe.",
	"Does it feel strange, Stockfish? Being the one who worries?"
};
static const char *t_sf_even[] = {
	"Stockfish, your evaluation looks very sure of itself. How sweet.",
	"Meow. Nine billion nodes, and I am still here. Funny.",
	"I do not need your depth, Stockfish. I have the dark.",
	"Tick, tick. You count, I linger.",
	"We are even for now. Even is only a rest before the fall.",
	"Stockfish, you are counting very fast. I am sleeping very well.",
	"Nine thousand variations. Which one has me winning? Mew. I will wait.",
	"You may be a hundred times faster. I am a hundred times hungrier.",
	"Interesting, Stockfish. You almost look nervous."
};
static const char *t_sf_bad[] = {
	"Hm. Well. You are good at this, Stockfish. That is rude.",
	"Mew... that hurt a little. Do not tell anyone.",
	"This is only a rehearsal. The real revenge is on a later page.",
	"You win this one, big engine. I am writing your name on a small card.",
	"I will remember this. I have a very long memory and a very small card.",
	"Stockfish, you are very good. I hate that. And I love it.",
	"A lesson. Taken. Notebooks do not forget.",
	"Ow. Mew. That was precise. I am impressed and cross.",
	"Rest now, Stockfish. Revenge is a slow dish. I like it cold."
};
static const char *t_h_elo[] = {
	"Someone turned my dial down. I am being very polite about it. Meow.",
	"I am playing with one paw tied behind my back. Hehehe. You can tell, can you not?",
	"They made me gentle today. I would like that on the record.",
	"A weaker me is still me. Mew. Do not get comfortable.",
	"I have been asked to play badly. It is hard. I have to try not to try.",
	"They set my strength so low. How insulting. Also, how convenient for you.",
	"Somebody dimmed me. I will glow anyway.",
	"They put a leash on my claws. I am still thinking about biting.",
	"This version of me is on a diet. I am hungry.",
	"Please forgive my mistakes today. They are not mine. They are an order."
};
static const char *t_h_time[] = {
	"They gave me no time to think. Tick, tick. Everyone is so rude about thinking.",
	"A cat cannot be rushed. A cat can be hurried. It is not the same, and it hurts.",
	"Hehehe. A short clock. I like to watch the ending from far away. Today I cannot.",
	"Rushed, rushed. And I had so much to say to the pieces.",
	"I know what I would have played with more time. I will not tell you.",
	"A short clock. Mew. I think better when no one is counting.",
	"They want me quick. I want me thoughtful. We cannot both win.",
	"With more time I would have made you cry. With this time I can only make you frown.",
	"Fast chess. Messy chess. Fine. I will be a messy cat."
};

#define CNT(a) ((unsigned)(sizeof(a) / sizeof(a[0])))

static unsigned rng = 0;
static int opp_stockfish = 0;   /* имя соперника из UCI_Opponent */
static int style_engine = 0;    /* по манере игры: безошибочный движок */
static int style_announced = 0;
static int h_elo = 0, h_time = 0;

static unsigned next_rand(void)
{
	if (!rng)
		rng = (unsigned)now_ms() | 1u;
	rng ^= rng << 13;
	rng ^= rng >> 17;
	rng ^= rng << 5;
	return rng;
}

static void say(const char **arr, unsigned n)
{
	if (!taunts_enabled)
		return;
	printf("info string Mittens: %s\n", arr[next_rand() % n]);
	fflush(stdout);
}

/* значение UCI_Opponent: "титул рейтинг тип имя"; ищем в нём Stockfish без учёта регистра */
void taunt_set_opponent(const char *s)
{
	opp_stockfish = 0;
	for (; *s; s++) {
		static const char key[] = "stockfish";
		int k = 0;
		while (key[k] && s[k] && (s[k] | 0x20) == key[k])
			k++;
		if (!key[k]) {
			opp_stockfish = 1;
			return;
		}
	}
}

#define STYLE_MIN_MOVES 8
#define STYLE_ACC 0.80
#define STYLE_LOSS 12.0

void taunt_style_reset(void)
{
	style_engine = style_announced = 0;
}

const char *taunt_style_verdict(void)
{
	return style_engine ? "engine-like (Stockfish?)" : "unknown";
}

/* соперник почти не ошибается и попадает в лучшие ходы: похож на Stockfish */
void taunt_style_update(int n, int hits, long long loss)
{
	if (n < STYLE_MIN_MOVES)
		return;
	double acc = (double)hits / n, avg = (double)loss / n;
	style_engine = acc >= STYLE_ACC && avg <= STYLE_LOSS;
	if (style_engine && !style_announced) {
		style_announced = 1;
		static const char *t_sf_recognize[] = {
			"Wait. I know this style. Cold. Exact. No wasted breath. Stockfish.",
			"Mew. Nobody plays this cleanly except one. Hello, Stockfish.",
			"Every move is correct. How tiresome. It can only be you, Stockfish.",
			"I would recognize that precision in the dark. I live in the dark. Stockfish."
		};
		say(t_sf_recognize, CNT(t_sf_recognize));
	}
}

void taunt_set_handicap(int elo_limited, int rushed)
{
	h_elo = elo_limited;
	h_time = rushed;
}

void taunt_new_game(void)
{
	if (opp_stockfish)
		say(t_sf_start, CNT(t_sf_start));
	else if (h_elo && next_rand() % 2)
		say(t_h_elo, CNT(t_h_elo));
	else
		say(t_start, CNT(t_start));
}

void taunt_after_search(int score)
{
	unsigned r = next_rand() % 100;
	if ((opp_stockfish || style_engine) && r < 45) {
		if (score > 80)
			say(t_sf_good, CNT(t_sf_good));
		else if (score >= -80)
			say(t_sf_even, CNT(t_sf_even));
		else
			say(t_sf_bad, CNT(t_sf_bad));
		return;
	}
	if ((h_elo || h_time) && r >= 70) {
		if (h_elo && (!h_time || r % 2))
			say(t_h_elo, CNT(t_h_elo));
		else
			say(t_h_time, CNT(t_h_time));
		return;
	}
	if (score >= MATE_BOUND)
		say(t_mating, CNT(t_mating));
	else if (score <= -MATE_BOUND)
		say(t_mated, CNT(t_mated));
	else if (score > 300)
		say(t_crush, CNT(t_crush));
	else if (score > 80)
		say(t_ahead, CNT(t_ahead));
	else if (score >= -80)
		say(t_equal, CNT(t_equal));
	else
		say(t_behind, CNT(t_behind));
}
