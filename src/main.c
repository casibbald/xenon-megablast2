/* Xenon 2 port - main loop shared by every target. */
#include "game.h"
#include "platform.h"
#include "x2_formats.h"

#define X2_FRAMES_PER_TICK  4     /* original: 3 VBLs at 50 Hz; 4 at 60 Hz gives 15 ticks a second */
#define X2_SHIP_SLOT        0
#define X2_SHOT_SLOT        1     /* first of X2_MAX_SHOTS sprite slots */
#define X2_ENEMY_SLOT       (X2_SHOT_SLOT + X2_MAX_SHOTS)
#define X2_BULLET_SLOT      (X2_ENEMY_SLOT + X2_MAX_ENEMIES)
#define X2_BLAST_SLOT       (X2_BULLET_SLOT + X2_MAX_BULLETS)    /* all 64 hardware sprites */

/* An object that was hit this tick is left out for one tick (the original draws it
 * in a flash colour instead). */
static void draw_objects(void)
{
	uint8_t i;

	if (game_ship_visible())
		plat_show_sprite(X2_SHIP_SLOT, game_ship_frame(), x2_game.ship_x, x2_game.ship_y);
	else
		plat_hide_sprite(X2_SHIP_SLOT);
	for (i = 0; i < X2_MAX_SHOTS; i++)
		if (x2_game.shots[i].active)
			plat_show_sprite(X2_SHOT_SLOT + i, x2_game.shots[i].frame, x2_game.shots[i].x, x2_game.shots[i].y);
		else
			plat_hide_sprite(X2_SHOT_SLOT + i);
	for (i = 0; i < X2_MAX_ENEMIES; i++)
		if (x2_game.enemies[i].active && !x2_game.enemies[i].flash && !(x2_game.enemies[i].flags & X2_DEF_TILES))
			plat_show_sprite(X2_ENEMY_SLOT + i, x2_game.enemies[i].anim.frame, game_enemy_x(i), game_enemy_y(i));
		else
			plat_hide_sprite(X2_ENEMY_SLOT + i);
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

int main(int argc, char *argv[])
{
	(void)argc;
	(void)argv;
	plat_init();
	game_start_level(1);
	for (;;)
	{
		game_tick(plat_read_pad());
		plat_set_scroll(x2_game.scroll_y);
		draw_objects();
		plat_show_status(x2_game.energy, x2_game.score, x2_game.lives, x2_game.cash);
		plat_wait_frames(X2_FRAMES_PER_TICK);
	}
}
