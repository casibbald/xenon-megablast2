/* Xenon 2 port - main loop shared by every target. */
#include "front.h"
#include "game.h"
#include "intro.h"
#include "platform.h"
#include "shop.h"
#include "sound.h"
#include "x2_formats.h"

#define X2_SPRITES          64    /* what Vicky has */

/* The hardware sprites are handed out afresh for every frame, in the order things lie
 * over each other: the ship, its shots, the creatures, what else is made of creatures'
 * sprites (the end creature's parts, the weapons on the ship, the arena worms), bullets
 * and explosions.  Creatures and bullets always get theirs; when there are not enough
 * for the rest, the last to ask go without for that frame. */
static uint8_t next_sprite, kept;         /* the next free one; how many are held back for what must be shown */

static void show(uint16_t frame, int16_t x, int16_t y)
{
	if (next_sprite + kept < X2_SPRITES)
		plat_show_sprite(next_sprite++, frame, x, y);
}

/* $2B1A: the stars, on what the machine has behind the scenery.  After the display has
 * shown something else (the front end, the shop) they are all put there again. */
static uint8_t star_y[X2_GAME_STARS], stars_fresh;

static uint8_t stars_again;       /* every star is to be drawn again where it is: something was wiped off their layer */

static void draw_stars(void)
{
	uint8_t n, y;

	game_move_stars();
	for (n = 0; n < X2_GAME_STARS; n++)
	{
		y = x2_game.stars[n].y;
		if (stars_fresh)
			star_y[n] = y;
		else if (y == star_y[n] && !stars_again)
			continue;
		plat_star(x2_game.stars[n].x, star_y[n], y, n < 12 ? 4 : n < 24 ? 5 : n < 36 ? 6 : 7);
		star_y[n] = y;
	}
	stars_fresh = stars_again = 0;
}

/* The drone's shots and the lasers' bolts: blocks of colour in the stars' layer.  What
 * was drawn for the last tick is taken away first (and the stars it may have covered
 * are drawn again), then, after the stars, what there is now. */
static struct x2_mark mark_shown[X2_MAX_MARKS];

static void erase_marks(void)
{
	struct x2_mark *m = mark_shown;
	uint8_t i, any = 0;

	for (i = 0; i < X2_MAX_MARKS; i++, m++)
		if (m->h)
		{
			if (!stars_fresh)                    /* (when they are, the whole layer has just been emptied) */
				plat_bar(m->x, m->y, m->w, m->h, 0);
			m->h = 0;
			any = 1;
		}
	if (any)
		stars_again = 1;
}

static void draw_marks(void)
{
	uint8_t i;

	for (i = 0; i < X2_MAX_MARKS; i++)
		if (x2_game.marks[i].h)
		{
			mark_shown[i] = x2_game.marks[i];
			plat_bar(mark_shown[i].x, mark_shown[i].y, mark_shown[i].w, mark_shown[i].h, mark_shown[i].h == 3 ? 7 : 5);
			if (mark_shown[i].h != 3)            /* a bolt: brighter down the middle */
				plat_bar(mark_shown[i].x + 3, mark_shown[i].y, mark_shown[i].w - 6, mark_shown[i].h, 7);
		}
}

static void draw_objects(void)
{
	uint8_t i, n, k, pass;
	uint16_t frame;
	int16_t x, y;

	next_sprite = kept = 0;
	for (i = 0; i < X2_MAX_ENEMIES; i++)
		kept += x2_game.enemies[i].active && !(x2_game.enemies[i].flags & X2_DEF_TILES);
	for (i = 0; i < X2_MAX_BULLETS; i++)
		kept += x2_game.bullets[i].active;
	if (game_ship_visible())
		show(game_ship_frame(), x2_game.ship_x, x2_game.ship_y);
	for (i = 0; i < X2_MAX_SHOTS; i++)
		if (x2_game.shots[i].active)
			show(x2_game.shots[i].frame, x2_game.shots[i].x, x2_game.shots[i].y);
	for (i = 0; i < X2_MAX_ENEMIES; i++)
		if (x2_game.enemies[i].active && !(x2_game.enemies[i].flags & X2_DEF_TILES))
		{
			kept--;
			if (x2_game.enemies[i].flash)
				plat_flash_sprite(next_sprite++, x2_game.enemies[i].anim.frame, game_enemy_x(i), game_enemy_y(i));
			else
				plat_show_sprite(next_sprite++, x2_game.enemies[i].anim.frame, game_enemy_x(i), game_enemy_y(i));
		}
	for (n = 0; n <= X2_BOSS_ARM; n++)                          /* the end creature: weak spot and arm */
		if (game_boss_sprite(n, &frame, &x, &y))
			show(frame, x, y);
	plat_place_block(game_block(&x, &y), x, y);
	for (n = 0; n < X2_FITTINGS; n++)                           /* what shows of the ship's weapons */
		if (game_fitting(n, &frame, &x, &y))
			show(frame, x, y);
	/* The arena worms' parts sit four pixels apart, so the first part and every second
	 * one after it make a whole worm; the parts in between are shown only if sprites are
	 * left over. */
	for (pass = 0; pass < 3; pass++)
		for (n = 0; n < X2_SNAKES; n++)
			for (k = pass == 0 ? 0 : pass; k < X2_SNAKE_PARTS; k += pass == 0 ? X2_SNAKE_PARTS : 2)
				if (game_snake_part(n, k, &frame, &x, &y))
					show(frame, x, y);
	kept = 0;
	for (i = 0; i < X2_MAX_BULLETS; i++)
		if (x2_game.bullets[i].active)
			show(x2_game.bullets[i].frame, game_bullet_x(i), game_bullet_y(i));
	for (i = 0; i < X2_MAX_BLASTS; i++)
		if (x2_game.blasts[i].active)
			show(x2_game.blasts[i].anim.frame, x2_game.blasts[i].x, x2_game.blasts[i].y);
	while (next_sprite < X2_SPRITES)
		plat_hide_sprite(next_sprite++);
}

/* Calls into the front end are made with its set of tables in reach (platform.h). */
#define FRONT(call) do { plat_tables(X2_TABLES_FRONT); call; plat_tables(X2_TABLES_MAIN); } while (0)

/* Two players ($422, $428): each has what he restarts with put by while the other
 * plays; the turn changes with every lost life, as long as the other has lives. */
static struct x2_player players[2];
static uint8_t turn, loaded;         /* whose turn; the level that is in memory */

static void get_ready(void)
{
	FRONT(front_get_ready(turn + 1); front_leave());
	if (front_music)                             /* $7A18, $7EEE: the tune from its start */
		sound_music(X2_MUSIC_GAME);
	x2_game.resumed = 0;
	stars_fresh = 1;
}

/* $8FDE: a level that is not in memory is fetched, with "LOADING LEVEL n" on the
 * screen meanwhile; then "GET READY PLAYER 1". */
static void enter(uint8_t level, uint8_t new_game)
{
	if (loaded != level)
		FRONT(front_loading(level, 0));
	if (new_game)
		game_start_level(level);
	else
		game_enter_level(level);
	if (loaded != level)
		FRONT(front_loading(level, 1));
	loaded = level;
	get_ready();
}

/* The other player's turn, if he is still in the game: 1 if it is his now. */
static uint8_t next_player(void)
{
	uint8_t level;

	if (front_players != 2)
		return 0;
	game_player_save(&players[turn]);
	if (x2_game.game_over)
		players[turn].lives = 0;
	if (!players[turn ^ 1].lives)
		return 0;
	turn ^= 1;
	level = players[turn].level;
	if (loaded != level)
		FRONT(front_loading(level, 0));
	game_player_load(&players[turn]);
	if (loaded != level)
		FRONT(front_loading(level, 1));
	loaded = level;
	return 1;
}

/* $7CF8: the shop, half-way through a level and after it.  It is a stage of its own:
 * loaded when it opens, and afterwards the level's display is put back. */
static void shop(uint8_t kind)
{
	sound_music(X2_MUSIC_OFF);                   /* $7CF8 */
	plat_shop_enter();
	plat_tables(X2_TABLES_SHOP);
	shop_run(kind);
	plat_tables(X2_TABLES_MAIN);
	plat_shop_leave(kind == X2_SHOP_MID);
	stars_fresh = 1;
	if (kind == X2_SHOP_MID && front_music)      /* $7DB2: play goes on, with the tune from its start */
		sound_music(X2_MUSIC_GAME);
}

int main(int argc, char *argv[])
{
	uint8_t on;

	plat_init();
	FRONT(plat_home(argc, argv));
	plat_load(X2_LOAD_INTRO);
	plat_tables(X2_TABLES_INTRO);
	intro_run();
	plat_tables(X2_TABLES_MAIN);
	plat_load(X2_LOAD_FRONT);
	front_music = 1;                             /* $9FC */
	for (;;)                                     /* $798A */
	{
		FRONT(front_title(); front_select());
		turn = 0;
		enter(1, 1);
		game_player_save(&players[0]);           /* the second player starts as the first does */
		players[1] = players[0];
		do                                       /* $7A58 */
		{
			game_tick(plat_read_pad());
			plat_sound_poll();
			plat_set_scroll(x2_game.scroll_y);
			erase_marks();
			draw_stars();
			draw_marks();
			plat_sound_poll();
			draw_objects();
			plat_sound_poll();
			plat_show_status(x2_game.energy, x2_game.score, x2_game.lives, x2_game.cash, x2_game.level_done != 0);
			on = 1;
			if (x2_game.game_over)               /* $7C7C */
			{
				FRONT(on = front_game_end(x2_game.score));
				if (on)
					game_continue();
				else if (next_player())              /* he is out; the other plays on */
					on = 1;
			}
			else if (x2_game.shop_due)           /* the ship has passed the midway line */
				shop(X2_SHOP_MID);
			else if (x2_game.level_done == 1)    /* the level is finished: the shop, then the next one ($7E58) */
			{
				shop(X2_SHOP_END);
#ifdef X2_LAST_LEVEL                     /* a build for testing that stops there: -dX2_LAST_LEVEL=1 (make package) */
				if (x2_game.level == X2_LAST_LEVEL)
				{
					FRONT(front_level_end());    /* this build goes no further: back to the title */
					on = 0;
				}
				else
#endif
				if (x2_game.level == X2_LEVELS)
				{
					front_credits++;             /* $7DF0: a credit for the whole round, */
					enter(1, 0);                 /* which starts again ($7E84; its second, harder time round is not ported) */
				}
				else
					enter(x2_game.level + 1, 0);
			}
			if (x2_game.resumed)                 /* a life was lost: the scene at the restart point is ready */
			{
				next_player();                   /* ($7D72) */
				get_ready();
			}
			plat_wait_frames(X2_FRAMES_PER_TICK);
		}
		while (on);
	}
}
