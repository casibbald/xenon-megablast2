/* Portable game core.  Implemented so far: the upward scroll through the 20 x 300 map
 * and the player ship with the original's background collision rule.
 *
 * Collision (original routines $387C / $3582): the ship's 32 x 25 silhouette, placed
 * 14 pixels up and left of the ship position, is ANDed against the solidity of the map
 * cells under it.  Empty cells are free, opaque tiles are solid everywhere, masked
 * tiles (the plants and other growths on the walls) are solid wherever they have
 * pixels.  The ship may never overlap a solid pixel.
 *
 * Movement speed and the response to being squeezed by the scroll are provisional
 * until the player handler at $6734 has been read. */
#include "game.h"
#include "platform.h"
#include "x2_formats.h"

struct x2_game_state x2_game;

static const uint8_t empty_cell[32];

static const uint8_t *cell_solid(int16_t col, uint16_t row)
{
	if (col < 0 || col >= X2_MAP_COLUMNS || row >= X2_MAP_ROWS)
		return empty_cell;
	return plat_tile_solid(plat_map_tile((uint8_t)col, row));
}

uint8_t game_ship_hits_background(int16_t x, int16_t y)
{
	const uint8_t *mask = plat_ship_mask();
	const uint8_t *s0 = empty_cell, *s1 = empty_cell, *s2 = empty_cell;
	int16_t bx = x - X2_SHIP_BOX;
	uint16_t wy = x2_game.scroll_y + (uint16_t)(y - X2_SHIP_BOX);
	uint8_t fx = (uint8_t)(bx & 15);
	int16_t col = bx >> 4;
	uint16_t row = 0xffffu;
	uint16_t hi, lo, w0, w1, w2;
	uint8_t r, fy;

	for (r = 0; r < X2_SHIP_MASK_ROWS; r++, wy++, mask += 4)
	{
		hi = ((uint16_t)mask[0] << 8) | mask[1];
		lo = ((uint16_t)mask[2] << 8) | mask[3];
		if ((hi | lo) == 0)
			continue;
		if ((wy >> 4) != row)
		{
			row = wy >> 4;
			s0 = cell_solid(col, row);
			s1 = cell_solid(col + 1, row);
			s2 = cell_solid(col + 2, row);
		}
		if (fx == 0)
		{
			w0 = hi;
			w1 = lo;
			w2 = 0;
		}
		else
		{
			w0 = hi >> fx;
			w1 = (uint16_t)(hi << (16 - fx)) | (lo >> fx);
			w2 = (uint16_t)(lo << (16 - fx));
		}
		fy = (uint8_t)((wy & 15) << 1);
		if ((w0 & (((uint16_t)s0[fy] << 8) | s0[fy + 1]))
		    | (w1 & (((uint16_t)s1[fy] << 8) | s1[fy + 1]))
		    | (w2 & (((uint16_t)s2[fy] << 8) | s2[fy + 1])))
			return 1;
	}
	return 0;
}

void game_start_level(uint8_t level)
{
	plat_load_level(level);
	x2_game.scroll_y = (X2_MAP_ROWS - X2_VIEW_ROWS) * X2_TILE_SIZE;
	x2_game.ship_x = 160;
	x2_game.ship_y = 160;
}

/* Move one pixel at a time so the ship stops flush against whatever blocks it, and
 * move each axis on its own so it can slide along a wall. */
static void move_ship(uint8_t pad)
{
	uint8_t i;
	int16_t n;

	for (i = 0; i < X2_SHIP_SPEED; i++)
	{
		n = x2_game.ship_x;
		if ((pad & X2_PAD_LEFT) && n > X2_SHIP_MIN_X)
			n--;
		if ((pad & X2_PAD_RIGHT) && n < X2_SHIP_MAX_X)
			n++;
		if (n != x2_game.ship_x && !game_ship_hits_background(n, x2_game.ship_y))
			x2_game.ship_x = n;
		n = x2_game.ship_y;
		if ((pad & X2_PAD_UP) && n > X2_SHIP_MIN_Y)
			n--;
		if ((pad & X2_PAD_DOWN) && n < X2_SHIP_MAX_Y)
			n++;
		if (n != x2_game.ship_y && !game_ship_hits_background(x2_game.ship_x, n))
			x2_game.ship_y = n;
	}
}

/* The map moves down one pixel.  If that would put scenery into the ship, the ship is
 * carried down with it; if it cannot be (bottom of the play area, or more scenery
 * below), the scroll waits. */
static void scroll_level(void)
{
	if (x2_game.scroll_y == 0)
		return;
	x2_game.scroll_y--;
	if (!game_ship_hits_background(x2_game.ship_x, x2_game.ship_y))
		return;
	if (x2_game.ship_y < X2_SHIP_MAX_Y && !game_ship_hits_background(x2_game.ship_x, x2_game.ship_y + 1))
		x2_game.ship_y++;
	else
		x2_game.scroll_y++;
}

void game_tick(uint8_t pad)
{
	move_ship(pad);
	scroll_level();
}
