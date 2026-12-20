/* Xenon 2 port - main loop shared by every target. */
#include "game.h"
#include "platform.h"
#include "x2_formats.h"

#define X2_FRAMES_PER_TICK  4     /* original: 3 VBLs at 50 Hz; 4 at 60 Hz gives 15 ticks a second */
#define X2_SHIP_SLOT        0
#define X2_SHOT_SLOT        1     /* first of X2_MAX_SHOTS sprite slots */

static void draw_shots(void)
{
	uint8_t i;

	for (i = 0; i < X2_MAX_SHOTS; i++)
		if (x2_game.shots[i].active)
			plat_show_sprite(X2_SHOT_SLOT + i, plat_shot_frame(), x2_game.shots[i].x, x2_game.shots[i].y);
		else
			plat_hide_sprite(X2_SHOT_SLOT + i);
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
		plat_show_sprite(X2_SHIP_SLOT, plat_ship_frame(x2_game.bank), x2_game.ship_x, x2_game.ship_y);
		draw_shots();
		plat_wait_frames(X2_FRAMES_PER_TICK);
	}
}
