/* Portable game core: state and one fixed-rate tick. */
#ifndef X2_GAME_H
#define X2_GAME_H

#include <stdint.h>

#include "x2_formats.h"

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
#define X2_SHOT_DAMAGE     1     /* $7AF4 plus the gun's power level (0 for the standard gun) */
#define X2_MAX_ENEMIES     24
#define X2_MAX_BULLETS     12
#define X2_MAX_BLASTS      8
#define X2_SHIP_ENERGY     39    /* $CC6 at the start of a life */
#define X2_TOUCH_DAMAGE    8     /* touching an enemy; twice that for a big one ($67CE) */
#define X2_BULLET_DAMAGE   4     /* $41DA */
#define X2_RAM_DAMAGE      0x7f  /* what the enemy takes when the ship touches it ($6156) */
#define X2_BULLET_SPEED    6     /* pixels per tick ($9AB0) */
#define X2_CAPSULE_SPEED   3     /* $3ACE */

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

struct x2_anim
{
	uint16_t frame;           /* $16: sprite frame shown now */
	uint16_t next;            /* $1C: next entry of the animation table */
	uint16_t ticks;           /* $1A: ticks until then; 0 = stay on this frame */
};

struct x2_enemy
{
	uint8_t  active;
	uint8_t  flags;           /* X2_DEF_* of its definition */
	uint8_t  head;            /* slot of the object's first part (its own slot if it has one part) */
	uint8_t  flash;           /* was hit this tick ($1594 draws it flashing) */
	uint8_t  speed;           /* $54: path steps per tick */
	uint8_t  fire_rate;       /* $5F */
	uint8_t  fire_acc;        /* $5E */
	uint8_t  pickup;          /* capsule: the power-up inside ($30) */
	int32_t  x, y;            /* $20/$24: position, 16.16 */
	struct x2_anim anim;
	int16_t  count;           /* $28: steps left on this path segment; negative = waiting */
	uint16_t path, pc;        /* $46/$4A: start of its path and next command, as word indexes */
	uint32_t angle;           /* $2A: direction, 8.16 (256 = full turn) */
	int32_t  turn;            /* $4E: added to the angle each step */
	int16_t  turn_rate;       /* $52: added to the turn each step */
	int16_t  energy;          /* $32: hit points */
	uint16_t score;           /* $42 */
	int16_t  x1, y1, x2, y2;  /* $36..$3C: collision box on screen */
};

struct x2_bullet
{
	uint8_t active, dir;      /* direction 0..7, 0 = up, clockwise */
	int32_t x, y;
};

struct x2_blast
{
	uint8_t active;
	int16_t x, y;
	struct x2_anim anim;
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
	int16_t  scroll_delta;    /* $CD8: pixels the level moved this tick */
	uint16_t wave_mark;       /* $CD2: lowest scroll position the wave triggers have seen */
	int16_t  energy;          /* $CC6 */
	uint8_t  ship_flash;      /* the ship was hurt this tick */
	uint32_t score;           /* $C92 */
	uint16_t random;
	struct x2_enemy  enemies[X2_MAX_ENEMIES];
	struct x2_bullet bullets[X2_MAX_BULLETS];
	struct x2_blast  blasts[X2_MAX_BLASTS];
	/* counters for testing; kept across restarts */
	uint16_t deaths;          /* times the ship ran out of energy (provisional: the level restarts) */
	uint16_t waves_started, spawned, killed, escaped;
	uint16_t dropped;         /* objects a wave wanted but the pools had no room for */
};

extern struct x2_game_state x2_game;

void    game_start_level(uint8_t level);
void    game_tick(uint8_t pad);
uint8_t game_ship_hits_background(int16_t x, int16_t y);
const struct x2_frame *game_frame(uint16_t frame);        /* main program frames first, then the level's */
uint16_t game_main_frames(void);
uint16_t game_ship_frame(void);
uint16_t game_shot_frame(void);
uint16_t game_bullet_frame(void);
int16_t  game_enemy_x(uint8_t slot);
int16_t  game_enemy_y(uint8_t slot);
int16_t  game_bullet_x(uint8_t slot);
int16_t  game_bullet_y(uint8_t slot);
void     game_ship_box(int16_t *box);                     /* x1, y1, x2, y2 on screen */

#endif
