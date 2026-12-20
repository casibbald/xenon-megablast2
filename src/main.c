/* Xenon 2 port - main loop shared by every target. */
#include "front.h"
#include "game.h"
#include "intro.h"
#include "platform.h"
#include "shop.h"
#include "x2_formats.h"

#define X2_SHIP_SLOT        0
#define X2_SHOT_SLOT        1     /* first of X2_MAX_SHOTS sprite slots */
#define X2_ENEMY_SLOT       (X2_SHOT_SLOT + X2_MAX_SHOTS)
#define X2_BULLET_SLOT      (X2_ENEMY_SLOT + X2_MAX_ENEMIES)
#define X2_BLAST_SLOT       (X2_BULLET_SLOT + X2_MAX_BULLETS)    /* all 64 hardware sprites */

/* An object that was hit this tick is drawn for one tick as a shape in one colour
 * ($1594). */
static void draw_objects(void)
{
	static uint8_t spare_slot[X2_MAX_ENEMIES];
	uint8_t i, n, k, pass, spare, used;
	uint16_t frame, flame;
	int16_t x, y;

	if (game_ship_visible())
		plat_show_sprite(X2_SHIP_SLOT, game_ship_frame(), x2_game.ship_x, x2_game.ship_y);
	else
		plat_hide_sprite(X2_SHIP_SLOT);
	for (i = 0; i < X2_MAX_SHOTS; i++)
		if (x2_game.shots[i].active)
			plat_show_sprite(X2_SHOT_SLOT + i, x2_game.shots[i].frame, x2_game.shots[i].x, x2_game.shots[i].y);
		else
			plat_hide_sprite(X2_SHOT_SLOT + i);
	spare = 0;
	for (i = 0; i < X2_MAX_ENEMIES; i++)
		if (x2_game.enemies[i].active && !(x2_game.enemies[i].flags & X2_DEF_TILES))
		{
			if (x2_game.enemies[i].flash)
				plat_flash_sprite(X2_ENEMY_SLOT + i, x2_game.enemies[i].anim.frame, game_enemy_x(i), game_enemy_y(i));
			else
				plat_show_sprite(X2_ENEMY_SLOT + i, x2_game.enemies[i].anim.frame, game_enemy_x(i), game_enemy_y(i));
		}
		else
			spare_slot[spare++] = X2_ENEMY_SLOT + i;
	/* The arena worms borrow the enemy sprites that are not in use.  Their parts sit
	 * four pixels apart, so the first part and every second one after it make a whole
	 * worm; the parts in between are shown only if sprites are left over. */
	used = 0;
	for (n = 0; n <= X2_BOSS_ARM && used < spare; n++)          /* so does the end creature: weak spot and arm */
		if (game_boss_sprite(n, &frame, &x, &y))
			plat_show_sprite(spare_slot[used++], frame, x, y);
	plat_place_block(game_block(&x, &y), x, y);
	for (n = 0; n < X2_MAX_LAUNCHERS && used + 1 < spare; n++)   /* so do the side launchers: pod and flame */
		if (game_launcher(n, &frame, &flame, &x, &y))
		{
			plat_show_sprite(spare_slot[used++], frame, x, y);
			plat_show_sprite(spare_slot[used++], flame, x, y);
		}
	for (pass = 0; pass < 3 && used < spare; pass++)
		for (n = 0; n < X2_SNAKES && used < spare; n++)
			for (k = pass == 0 ? 0 : pass; k < X2_SNAKE_PARTS && used < spare; k += pass == 0 ? X2_SNAKE_PARTS : 2)
				if (game_snake_part(n, k, &frame, &x, &y))
					plat_show_sprite(spare_slot[used++], frame, x, y);
	while (used < spare)
		plat_hide_sprite(spare_slot[used++]);
	for (i = 0; i < X2_MAX_BULLETS; i++)
		if (x2_game.bullets[i].active)
			plat_show_sprite(X2_BULLET_SLOT + i, x2_game.bullets[i].frame, game_bullet_x(i), game_bullet_y(i));
		else
			plat_hide_sprite(X2_BULLET_SLOT + i);
	for (i = 0; i < X2_MAX_BLASTS; i++)
		if (x2_game.blasts[i].active)
			plat_show_sprite(X2_BLAST_SLOT + i, x2_game.blasts[i].anim.frame, x2_game.blasts[i].x, x2_game.blasts[i].y);
		else
			plat_hide_sprite(X2_BLAST_SLOT + i);
}

/* Calls into the front end are made with its set of tables in reach (platform.h). */
#define FRONT(call) do { plat_tables(X2_TABLES_FRONT); call; plat_tables(X2_TABLES_MAIN); } while (0)

static void get_ready(void)
{
	FRONT(front_get_ready(); front_leave());
	x2_game.resumed = 0;
}

/* $8FDE: a level that is not in memory is fetched, with "LOADING LEVEL n" on the
 * screen meanwhile; then "GET READY PLAYER 1". */
static void enter(uint8_t level, uint8_t new_game)
{
	static uint8_t loaded;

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

/* $7CF8: the shop, half-way through a level and after it.  It is a stage of its own:
 * loaded when it opens, and afterwards the level's display is put back. */
static void shop(uint8_t kind)
{
	plat_shop_enter();
	plat_tables(X2_TABLES_SHOP);
	shop_run(kind);
	plat_tables(X2_TABLES_MAIN);
	plat_shop_leave(kind == X2_SHOP_MID);
}

int main(int argc, char *argv[])
{
	uint8_t on;

	(void)argc;
	(void)argv;
	plat_init();
	plat_load(X2_LOAD_INTRO);
	plat_tables(X2_TABLES_INTRO);
	intro_run();
	plat_tables(X2_TABLES_MAIN);
	plat_load(X2_LOAD_FRONT);
	for (;;)                                     /* $798A */
	{
		FRONT(front_title(); front_select());
		enter(1, 1);
		do                                       /* $7A58 */
		{
			game_tick(plat_read_pad());
			plat_set_scroll(x2_game.scroll_y);
			draw_objects();
			plat_show_status(x2_game.energy, x2_game.score, x2_game.lives, x2_game.cash, x2_game.level_done != 0);
			on = 1;
			if (x2_game.game_over)               /* $7C7C */
			{
				FRONT(on = front_game_end(x2_game.score));
				if (on)
					game_continue();
			}
			else if (x2_game.shop_due)           /* the ship has passed the midway line */
				shop(X2_SHOP_MID);
			else if (x2_game.level_done == 1)    /* the level is finished: the shop, then the next one ($7E58) */
			{
				shop(X2_SHOP_END);
				if (x2_game.level == X2_LEVELS)
				{
					front_credits++;             /* $7DF0: a credit for the whole round, */
					enter(1, 0);                 /* which starts again ($7E84; its second, harder time round is not ported) */
				}
				else
					enter(x2_game.level + 1, 0);
			}
			if (x2_game.resumed)                 /* a life was lost: the scene at the restart point is ready */
				get_ready();
			plat_wait_frames(X2_FRAMES_PER_TICK);
		}
		while (on);
	}
}
