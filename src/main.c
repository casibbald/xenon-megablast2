/* Xenon 2 port - portable core skeleton.  Only what is already known from the reverse
 * engineering is implemented: the frame cadence and the upward scroll through a
 * 20 x 300 map that starts at its last row.  Game objects are not decoded yet. */
#include "platform.h"
#include "x2_formats.h"

#define X2_FRAMES_PER_TICK  4     /* original: 3 VBLs at 50 Hz; 4 at 70 Hz is the closest */
#define X2_SHIP_SLOT        0
#ifndef X2_SHIP_FRAME
#define X2_SHIP_FRAME       0     /* overridden by the generated level header */
#endif

struct x2_game
{
	uint16_t top_row;         /* map row at the top of the screen */
	uint8_t  fine;            /* 0..15: pixels of the row above already scrolled in */
	int16_t  ship_x, ship_y;
};

static struct x2_game game;

static void game_start_level(uint8_t level)
{
	plat_load_level(level);
	game.top_row = X2_MAP_ROWS - X2_VIEW_ROWS;
	game.fine = 0;
	game.ship_x = 152;
	game.ship_y = 160;
}

static void game_scroll(void)
{
	if (game.fine < X2_TILE_SIZE - 1)
		game.fine++;
	else if (game.top_row > 0)
	{
		game.fine = 0;
		game.top_row--;
	}
}

static void game_move_ship(uint8_t pad)
{
	if ((pad & X2_PAD_LEFT) && game.ship_x > 0)
		game.ship_x -= 4;
	if ((pad & X2_PAD_RIGHT) && game.ship_x < 320 - 32)
		game.ship_x += 4;
	if ((pad & X2_PAD_UP) && game.ship_y > 0)
		game.ship_y -= 4;
	if ((pad & X2_PAD_DOWN) && game.ship_y < X2_VIEW_ROWS * X2_TILE_SIZE - 32)
		game.ship_y += 4;
}

int main(int argc, char *argv[])
{
	(void)argc;
	(void)argv;
	plat_init();
	game_start_level(1);
	for (;;)
	{
		game_move_ship(plat_read_pad());
		game_scroll();
		plat_set_scroll(game.top_row, game.fine);
		plat_show_sprite(X2_SHIP_SLOT, X2_SHIP_FRAME, game.ship_x, game.ship_y);
		plat_wait_frames(X2_FRAMES_PER_TICK);
	}
}
