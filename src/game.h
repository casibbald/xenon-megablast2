/* Portable game core: state and one fixed-rate tick. */
#ifndef X2_GAME_H
#define X2_GAME_H

#include <stdint.h>

#define X2_SHIP_BOX        14    /* collision silhouette starts 14 pixels up and left of the ship position */
#define X2_SHIP_MASK_ROWS  25
#define X2_SHIP_MIN_X      14    /* original limits ($6714-$672A, $6684, $66B0) */
#define X2_SHIP_MAX_X      304
#define X2_SHIP_MIN_Y      16
#define X2_SHIP_MAX_Y      176
#define X2_SHIP_STEP_Y     3     /* pixels per tick, plus one per speed-up */
#define X2_BANK_MAX        6     /* ship tilt runs -6..6 and doubles as horizontal speed */
#define X2_SCROLL_BASE     1     /* $CCC: pixels the level scrolls per tick */
#define X2_SCROLL_START    0x1200
#define X2_BACK_ROOM       16    /* $CEE: how far behind the scroll the back limit trails */
#define X2_BOOST_TICKS     35    /* ticks of non-standard scroll speed before it doubles */
#define X2_HISTORY         17    /* recorded positions; a collision rewinds through them */
#define X2_MAX_SHOTS       16
#define X2_SHOT_SPEED      9     /* pixels per tick, straight up ($43E0) */

struct x2_history
{
	uint16_t scroll;
	int16_t  x, y;
};

struct x2_shot
{
	uint8_t active;
	int16_t x, y;
	int8_t  dx, dy;
};

struct x2_game_state
{
	uint8_t  level;
	uint16_t scroll_y;        /* $CD0: map pixel row at the top of the screen; counts down to 0 */
	uint16_t back_limit;      /* $CEA: furthest the scroll may be pushed back */
	int16_t  scroll_speed;    /* $CDA: pixels to scroll this tick, negative = backwards */
	uint8_t  boost_ticks;     /* $CE0 */
	int16_t  ship_x, ship_y;  /* $20/$24 of the player object: its sprite hotspot on screen */
	int8_t   bank;            /* $CDE */
	uint8_t  speedup;         /* $C9E: speed-up power-ups collected (0..2) */
	uint16_t crushed;         /* times the ship ran out of history while stuck (kept across restarts) */
	uint16_t rewinds;         /* rewind steps taken (kept across restarts) */
	struct x2_history history[X2_HISTORY];
	uint8_t  fire_held;       /* fire was down last tick: one volley per press */
	struct x2_shot shots[X2_MAX_SHOTS];
};

extern struct x2_game_state x2_game;

void    game_start_level(uint8_t level);
void    game_tick(uint8_t pad);
uint8_t game_ship_hits_background(int16_t x, int16_t y);

#endif
