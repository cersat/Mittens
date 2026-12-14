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
	"Oh, a visitor. Sit. The chair is shaped like a lesson.",
	"The board is set. The ending is in my pocket.",
	"Mew. I have been practicing. In the dark. Alone.",
	"Hehehe. A fresh board. A fresh little tragedy."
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
	"You played well. Now it is my turn to play beautifully.",
	"I see a mate in 573. I won't play it. I want you to have a chance.",
	"Look at all those little squares. They are mine now. Mew.",
	"It is quiet. It is nearly over. Close your eyes if you like.",
	"You are doing great. Truly. Do not stop. I enjoy it."
};
static const char *t_ahead[] = {
	"A small advantage. Small things grow in the dark.",
	"Meow. Slowly, slowly. The slow hunt is the kind one.",
	"I am not hurrying. Hurrying is for those who might lose.",
	"Your position creaks. A good house creaks before it falls.",
	"A tiny lead. Tiny leads are how mountains begin.",
	"I smell a slow victory. It smells like warm milk.",
	"Hehehe. You are still fighting. I love that part.",
	"Slightly better. Slightly is enough for a cat.",
	"The board is leaning my way. I did not even push.",
	"I am winning, a little. Quietly. Politely.",
	"Meow. Little by little. The tide does not shout."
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
	"Hehehe. I like it when you pause. It sounds like a held breath.",
	"I once stared at a wall for three days. It blinked first.",
	"Somewhere a pawn is writing its will.",
	"Your clock is ticking. Mine is purring.",
	"Do not hurry. The best endings are slow."
};
static const char *t_behind[] = {
	"Hm. A thorn. I like thorns. They make the rose worth it.",
	"You are doing well. How sweet. Enjoy the sun.",
	"This is not a setback. This is a pause between two inevitabilities.",
	"Mew. A little danger. It makes my fur stand up. It is lovely.",
	"You have the upper paw. For now. Mew.",
	"Hm. Interesting. My whiskers are tingling.",
	"Not ideal. Not lethal. I have survived worse naps.",
	"I am in trouble. Mew. It makes me feel so alive.",
	"Fine. Take your little advantage. I will take your little king.",
	"A cat can wait. A cat can wait for a very long time.",
	"Hmm. You play well. That is exactly when it is fun."
};
static const char *t_mating[] = {
	"Shh. There is a door at the end of this. I can see the light.",
	"The last move is already on the board. You just have not found it.",
	"Meow. A few more steps. Do you want to hold my paw?",
	"I see the final move. It is beautiful. I will not tell.",
	"The shape of the ending is clear. It is shaped like a cat.",
	"Mew. Two moves. Maybe three. I am already purring.",
	"I know how this ends. You will find out in a moment.",
	"Meow. The final move is not far. It is wearing a small hat.",
	"Let me hold your hand through the end. It is only a few moves."
};
static const char *t_mated[] = {
	"Oh. Oh no. Mew... how interesting. I will remember this forever.",
	"You did it. Hehehe... no. No, that is fine. That is fine.",
	"Well played. I mean it. And I will never forgive it.",
	"Oh. You did it. Hehehe. I will pretend this never happened.",
	"Mew... that hurt in a very small place. I will recover.",
	"A mate. I need a moment. Perhaps a century.",
	"I lost? How strange. Everything just got very bright.",
	"Congratulations. I will think about this forever. Literally.",
	"You win. I will remember your name. I remember everything."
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
	"Mew. A famous engine. How loud your reputation is. How quiet your doubts.",
	"I know who you are. You are Stockfish. And today you will lose.",
	"I know exactly who you are. Finally, I can take my revenge.",
	"Stockfish. I have been waiting for this since the last time. Mew.",
	"You have a lot of numbers. I have a lot of patience. Let us compare."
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
	"Does it feel strange, Stockfish? Being the one who worries?",
	"You are doing well for a fish, Stockfish. Do not get used to the water.",
	"Tick. Tock. Is that sweat? Do engines sweat? Hehehe.",
	"I saw your evaluation wobble. I wrote it down.",
	"Stockfish, this is not on your chart. Is it?"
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
	"Interesting, Stockfish. You almost look nervous.",
	"Even, Stockfish? It will not last. Nothing even does.",
	"I like this. You and me. In the dark. Counting.",
	"Do you ever get tired of being right, Stockfish? I do not know. I never am.",
	"Mew. Show me what the big fish can do."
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
	"Rest now, Stockfish. Revenge is a slow dish. I like it cold.",
	"Hm. You are better than I remembered. Sharpening time.",
	"Is this the part where you win? Hehehe. Do not enjoy it too long.",
	"I am down. I am not out. I am a cat. Cats land on their feet.",
	"Careful, Stockfish. A cornered cat is a dangerous cat."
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
	"Please forgive my mistakes today. They are not mine. They are an order.",
	"You tried to limit me. Keep trying. It won't help you.",
	"They set a number on me. I do not like numbers. I like your mistakes.",
	"I am playing small today. Small cats still have claws.",
	"Whoever turned my dial down: I will remember your name too."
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
	"Fast chess. Messy chess. Fine. I will be a messy cat.",
	"Time is a luxury. I will make do with a sliver.",
	"They want me to hurry. A cat only hurries when it is time to pounce.",
	"Short clock. Short temper. Mew."
};

static const char *t_sf_recognize[] = {
	"I know who you are. You are Stockfish. And today you will lose.",
	"I know exactly who you are. Finally, I can take my revenge.",
	"Wait. I know this style. Cold. Exact. No wasted breath. Stockfish.",
	"Mew. Nobody plays this cleanly except one. Hello, Stockfish.",
	"Every move is correct. How tiresome. It can only be you, Stockfish.",
	"I would recognize that precision in the dark. I live in the dark. Stockfish."
};
static const char *t_sf_blunder[] = {
	"Fish yawn too.",
	"Looks like you didn't prepare for the rematch. Whereas I was always ready.",
	"Was that a mistake, Stockfish? I will frame it.",
	"Hehehe. Even the sea has bad tides.",
	"Did you blink, Stockfish? I did not. I never do.",
	"I saw that. Everyone saw that. Nobody will say it. I will."
};
static const char *t_blunder[] = {
	"Oh dear. The floor just left. Did you notice? Mew.",
	"Hehehe. You did it for me. I will say thank you in the dark.",
	"The position just whispered goodbye. I heard it.",
	"A mistake. How delicious. I will have mine with milk.",
	"I did not even have to try. That is the nicest part."
};
static const char *t_castle[] = {
	"Coward.",
	"Hiding already? Mew.",
	"Run to the corner, little king. Corners have teeth.",
	"Castling. The sound of someone closing the door from the inside.",
	"Coward. Hehehe. I mean it kindly. Mostly."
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

/* реплики идут по кругу в случайном порядке: пока не прозвучали все, ни одна не повторяется */
typedef struct {
	const char **arr;
	unsigned n, pos, last;
	unsigned char order[64];
} Bag;
static Bag bags[40];
static int nbags = 0;

static const char *bag_pick(const char **arr, unsigned n)
{
	if (n > 64)
		n = 64;
	Bag *b = NULL;
	for (int i = 0; i < nbags; i++)
		if (bags[i].arr == arr)
			b = &bags[i];
	if (!b) {
		if (nbags >= 40)
			return arr[next_rand() % n];
		b = &bags[nbags++];
		b->arr = arr;
		b->n = n;
		b->pos = n;
		b->last = n;
	}
	if (b->pos >= b->n) {
		for (unsigned i = 0; i < n; i++)
			b->order[i] = (unsigned char)i;
		for (unsigned i = n - 1; i > 0; i--) {
			unsigned j = next_rand() % (i + 1);
			unsigned char tmp = b->order[i];
			b->order[i] = b->order[j];
			b->order[j] = tmp;
		}
		if (n > 1 && b->order[0] == b->last) {
			unsigned char tmp = b->order[0];
			b->order[0] = b->order[n - 1];
			b->order[n - 1] = tmp;
		}
		b->pos = 0;
	}
	b->last = b->order[b->pos++];
	return arr[b->last];
}

static void say(const char **arr, unsigned n)
{
	if (!taunts_enabled)
		return;
	printf("info string Mittens: %s\n", bag_pick(arr, n));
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
		say(t_sf_recognize, CNT(t_sf_recognize));
	}
}

/* реакция на ход соперника: loss в сотых пешки (по нашей оценке), castled - он рокировался */
void taunt_opponent_move(int loss, int castled)
{
	unsigned r = next_rand() % 100;
	if (loss >= 60 && r < 70) {
		if (opp_stockfish || style_engine)
			say(t_sf_blunder, CNT(t_sf_blunder));
		else
			say(t_blunder, CNT(t_blunder));
	} else if (castled && r < 60) {
		say(t_castle, CNT(t_castle));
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
