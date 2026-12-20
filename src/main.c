/* Xenon 2 port - main loop shared by every target. */
#include "game.h"
#include "platform.h"
#include "x2_formats.h"

#define X2_FRAMES_PER_TICK  4     /* original: 3 VBLs at 50 Hz; 4 at 60 Hz gives 15 ticks a second */
#define X2_SHIP_SLOT        0
#ifndef X2_SHIP_FRAME
#define X2_SHIP_FRAME       0     /* overridden by the generated level header */
#endif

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
		plat_show_sprite(X2_SHIP_SLOT, X2_SHIP_FRAME, x2_game.ship_x, x2_game.ship_y);
		plat_wait_frames(X2_FRAMES_PER_TICK);
	}
}
