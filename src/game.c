/* Portable game core.  Implemented so far: the player ship's movement, the scroll it
 * drives and its collision with the background, all following the original routines
 * ($661C movement, $6734 player handler, $7B5A scroll, $387C/$3582 collision).
 *
 * Collision (original routines $387C / $3582): the ship's 32 x 25 silhouette, placed
 * 14 pixels up and left of the ship position, is ANDed against the solidity of the map
 * cells under it.  Empty cells are free, opaque tiles are solid everywhere, masked
 * tiles (the plants and other growths on the walls) are solid wherever they have
 * pixels.  The ship may never overlap a solid pixel.
 *
 * When the ship does hit something the original rewinds it along its last recorded
 * positions (one step per tick, drawing the overlap meanwhile) and destroys it if 16
 * steps are not enough.  The port does the same rewind but finishes it inside the tick,
 * so an overlapping ship is never shown.  What happens after the ship is crushed is
 * provisional: the level simply restarts. */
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
	uint8_t i;

	plat_load_level(level);
	x2_game.level = level;
	x2_game.scroll_y = X2_SCROLL_START;
	x2_game.back_limit = X2_SCROLL_START - 1;
	x2_game.scroll_speed = 0;
	x2_game.boost_ticks = 0;
	x2_game.ship_x = 160;
	x2_game.ship_y = 160;
	x2_game.bank = 0;
	x2_game.speedup = 0;
	x2_game.fire_held = 0;
	for (i = 0; i < X2_MAX_SHOTS; i++)
		x2_game.shots[i].active = 0;
	for (i = 0; i < X2_HISTORY; i++)
	{
		x2_game.history[i].scroll = x2_game.scroll_y;
		x2_game.history[i].x = x2_game.ship_x;
		x2_game.history[i].y = x2_game.ship_y;
	}
}

/* The original halves with ASR, which rounds toward minus infinity. */
static int16_t half(int16_t v)
{
	return v >= 0 ? v / 2 : -((1 - v) / 2);
}

/* $661C: tilt, vertical and horizontal movement, and the scroll speed for this tick. */
static void move_ship(uint8_t pad)
{
	int16_t dx;

	if (pad & X2_PAD_LEFT)
	{
		if (x2_game.bank > 0)
			x2_game.bank = 0;
		if (x2_game.bank > -X2_BANK_MAX)
			x2_game.bank--;
	}
	else if (pad & X2_PAD_RIGHT)
	{
		if (x2_game.bank < 0)
			x2_game.bank = 0;
		if (x2_game.bank < X2_BANK_MAX)
			x2_game.bank++;
	}
	else if (x2_game.bank > 0)
		x2_game.bank--;
	else if (x2_game.bank < 0)
		x2_game.bank++;

	x2_game.scroll_speed = X2_SCROLL_BASE;
	if (pad & X2_PAD_UP)
	{
		if (x2_game.ship_y > X2_SHIP_MIN_Y)
			x2_game.ship_y -= X2_SHIP_STEP_Y + x2_game.speedup;
		else
		{
			x2_game.ship_y = X2_SHIP_MIN_Y;
			x2_game.scroll_speed = 1;
		}
	}
	else if (pad & X2_PAD_DOWN)
	{
		if (x2_game.ship_y < X2_SHIP_MAX_Y)
			x2_game.ship_y += X2_SHIP_STEP_Y + x2_game.speedup;
		else if (x2_game.scroll_y != x2_game.back_limit)
		{
			x2_game.scroll_speed = -1;         /* pushing down at the bottom scrolls back */
			x2_game.ship_y = X2_SHIP_MAX_Y;
		}
	}

	dx = x2_game.bank;
	if (dx > 0 && (pad & X2_PAD_RIGHT))
		dx = X2_BANK_MAX;
	else if (dx < 0 && (pad & X2_PAD_LEFT))
		dx = -X2_BANK_MAX;
	if (x2_game.speedup == 0)
		dx = half(dx);
	else if (x2_game.speedup >= 2)
		dx += half(dx);
	x2_game.ship_x += dx;
	if (x2_game.ship_x < X2_SHIP_MIN_X)
		x2_game.ship_x = X2_SHIP_MIN_X;
	if (x2_game.ship_x > X2_SHIP_MAX_X)
		x2_game.ship_x = X2_SHIP_MAX_X;
}

static void remember_position(void)
{
	uint8_t i;

	for (i = X2_HISTORY - 1; i > 0; i--)
		x2_game.history[i] = x2_game.history[i - 1];
	x2_game.history[0].scroll = x2_game.scroll_y;
	x2_game.history[0].x = x2_game.ship_x;
	x2_game.history[0].y = x2_game.ship_y;
}

/* Scroll by `speed` pixels inside [0, back_limit] and let the back limit trail behind. */
static void scroll_by(int16_t speed, uint8_t pad)
{
	int16_t was = (int16_t)x2_game.scroll_y;
	int16_t now = was - speed;
	int16_t limit;

	if (now < 0)
		now = 0;
	if (now > (int16_t)x2_game.back_limit)
		now = (int16_t)x2_game.back_limit;
	x2_game.scroll_y = (uint16_t)now;
	limit = now;
	if (!(was == (int16_t)x2_game.back_limit && (pad & X2_PAD_DOWN)))
		limit += X2_BACK_ROOM;
	if (limit <= (int16_t)x2_game.back_limit)
		x2_game.back_limit = (uint16_t)limit;
}

/* $7B5A: a scroll speed other than the standard one doubles after 35 ticks in a row. */
static void scroll_level(uint8_t pad)
{
	if (x2_game.scroll_speed != X2_SCROLL_BASE)
	{
		if (++x2_game.boost_ticks >= X2_BOOST_TICKS)
			x2_game.scroll_speed *= 2;
	}
	else
		x2_game.boost_ticks = 0;
	scroll_by(x2_game.scroll_speed, pad);
}

/* $681C: put the ship back where it was one recorded step ago (same place in the level),
 * scrolling back if that place is now below the play area. */
static void rewind_step(uint8_t pad)
{
	int16_t y, extra = 0;
	uint8_t i;

	y = (int16_t)(x2_game.history[1].scroll - x2_game.scroll_y) + x2_game.history[1].y;
	x2_game.ship_x = x2_game.history[1].x;
	if (y > X2_SHIP_MAX_Y)
	{
		extra = X2_SHIP_MAX_Y - y;             /* negative: scroll back by the excess */
		y = X2_SHIP_MAX_Y;
	}
	else if (y < X2_SHIP_MIN_Y)
	{
		extra = X2_SHIP_MIN_Y - y;
		y = X2_SHIP_MIN_Y;
	}
	x2_game.ship_y = y;
	for (i = 0; i + 1 < X2_HISTORY; i++)
		x2_game.history[i] = x2_game.history[i + 1];
	if (extra)
		scroll_by(extra, pad);
	x2_game.rewinds++;
}

/* $6990: a shot is an object with a velocity; here a slot in a small pool. */
static void spawn_shot(int8_t dx, int8_t dy, int8_t off_x, int8_t off_y)
{
	uint8_t i;

	for (i = 0; i < X2_MAX_SHOTS; i++)
		if (!x2_game.shots[i].active)
		{
			x2_game.shots[i].active = 1;
			x2_game.shots[i].dx = dx;
			x2_game.shots[i].dy = dy;
			x2_game.shots[i].x = x2_game.ship_x + off_x;
			x2_game.shots[i].y = x2_game.ship_y + off_y;
			return;
		}
}

/* $43B8: the standard gun fires a pair of shots straight up, one volley per press. */
static void fire_gun(uint8_t pad)
{
	if ((pad & X2_PAD_FIRE) && !x2_game.fire_held)
	{
		spawn_shot(0, -X2_SHOT_SPEED, -5, -12);
		spawn_shot(0, -X2_SHOT_SPEED, 6, -12);
	}
	x2_game.fire_held = (pad & X2_PAD_FIRE) != 0;
}

/* $6086: move, and retire once off the play area.  (Hitting objects comes with them;
 * in level 1 the background does not stop shots.) */
static void move_shots(void)
{
	uint8_t i;

	for (i = 0; i < X2_MAX_SHOTS; i++)
	{
		if (!x2_game.shots[i].active)
			continue;
		x2_game.shots[i].x += x2_game.shots[i].dx;
		x2_game.shots[i].y += x2_game.shots[i].dy;
		if ((uint16_t)x2_game.shots[i].x >= 0x138 || (uint16_t)x2_game.shots[i].y >= 0xc0)
			x2_game.shots[i].active = 0;
	}
}

void game_tick(uint8_t pad)
{
	uint8_t steps = 0;

	move_ship(pad);
	fire_gun(pad);
	move_shots();
	remember_position();
	scroll_level(pad);
	while (game_ship_hits_background(x2_game.ship_x, x2_game.ship_y))
	{
		if (steps == 0)
		{
			x2_game.bank = 0;
			if ((uint16_t)(x2_game.scroll_y + X2_BACK_ROOM) > x2_game.back_limit)
				x2_game.back_limit = x2_game.scroll_y + X2_BACK_ROOM;
		}
		if (steps == X2_HISTORY - 1)
		{
			x2_game.crushed++;                 /* $6536 in the original; provisional here */
			game_start_level(x2_game.level);
			return;
		}
		rewind_step(pad);
		steps++;
	}
}
