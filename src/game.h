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
#define X2_MAX_ENEMIES     24
#define X2_MAX_BULLETS     16
#define X2_MAX_BLASTS      7     /* with the ship, 16 shots, 24 enemies and 16 bullets: 64 sprites */
#define X2_SHIP_ENERGY     39    /* $CC6 at the start of a life */
#define X2_TOUCH_DAMAGE    8     /* touching an enemy; twice that for a big one ($67CE) */
#define X2_BULLET_DAMAGE   4     /* $41DA */
#define X2_RAM_DAMAGE      0x7f  /* what the enemy takes when the ship touches it ($6156) */
#define X2_BULLET_SPEED    6     /* pixels per tick ($9AB0) */
#define X2_CAPSULE_SPEED   3     /* $3ACE */
#define X2_LIVES           3     /* $CCA */
#define X2_WEAPON_MAX      2     /* $32 of the standard gun and the rear shot */
#define X2_NO_WEAPON       0xffu
#define X2_MAX_LAUNCHERS   4     /* $2BBC: four places beside the ship */
#define X2_LAUNCH_STEPS    5     /* $2FE2: at rest, then four frames; the missile leaves on the second */
#define X2_MISSILE_SPEED   10    /* $4E5C */
#define X2_MISSILE_DAMAGE  2     /* $7AEE */
#define X2_SHOT_POINT      0     /* a shot hits with its position ($3950) */
#define X2_SHOT_MISSILE    1     /* a missile hits with its frame's box ($38C4) */
#define X2_TRACKED_WAVES   8
#define X2_SNAKES          5     /* $5004C: worms in the arena at once */
#define X2_SNAKE_CELLS     16
#define X2_CELL_TICKS      20    /* $5008E: length of a hole's animation */
#define X2_GAME_OVER_TICKS 45    /* provisional: the original goes to its continue screen */
#define X2_SHIP_START_X    160   /* $72CA */
#define X2_SHIP_START_Y    176   /* $72D0; also where the ship reappears ($7596) */
#define X2_FIRST_MARK      0x7fee /* $7718: trigger marks at the start of a level */
#define X2_SCREEN_ROWS     192   /* play area height in pixels */
#define X2_BEHIND          0xd0  /* a fixed creature this far below the back limit is gone */

struct x2_history
{
	uint16_t scroll;
	int16_t  x, y;
};

struct x2_shot
{
	uint8_t  active;
	uint8_t  damage;          /* $42 + $7AF4: the weapon's power level + 1 */
	uint8_t  kind;            /* X2_SHOT_POINT or X2_SHOT_MISSILE */
	uint8_t  age;             /* ticks flown: a missile's picture changes every second tick */
	uint16_t frame;
	int16_t  x, y;
	int8_t   dx, dy;
};

struct x2_wave_track          /* $43C: a wave whose objects are all destroyed leaves a credit bubble */
{
	uint8_t id, left;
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
	uint8_t  speed;           /* $54: path steps per tick.  Fixed creature: its side */
	uint8_t  fire_rate;       /* $5F */
	uint8_t  fire_acc;        /* $5E */
	uint8_t  pickup;          /* capsule or pick-up: what it holds ($30).  Fixed creature: its type */
	uint8_t  wave;            /* $44: which tracked wave it belongs to, 0 = none */
	int32_t  x, y;            /* $20/$24: position, 16.16.  Tile creature: y is in the level, not on screen */
	struct x2_anim anim;
	int16_t  count;           /* $28: steps left on this path segment; negative = waiting.
	                             Tile creature: animation step.  Slider: direction, 0 = has fired.
	                             Pick-up: phase (homing, circling, 0 = dropping away), its
	                             direction is kept in `speed` */
	uint16_t path, pc;        /* $46/$4A: start of its path and next command, as word indexes.
	                             Slider: path = how far it travels */
	uint32_t angle;           /* $2A: direction, 8.16 (256 = full turn) */
	int32_t  turn;            /* $4E: added to the angle each step */
	int16_t  turn_rate;       /* $52: added to the turn each step.  Slider: how far it has travelled */
	int16_t  energy;          /* $32: hit points */
	uint16_t score;           /* $42 */
	int16_t  x1, y1, x2, y2;  /* $36..$3C: collision box on screen */
};

struct x2_snake               /* an arena worm: an unseen leader and the parts that trail it */
{
	uint8_t  active;
	uint8_t  age;             /* ticks since it appeared: part k shows once age > k */
	uint8_t  wake;            /* the animated cell that opens when its parts go */
	uint16_t alive;           /* one bit per part */
	struct x2_enemy lead;     /* only its path state is used */
	int16_t  x[X2_SNAKE_PARTS], y[X2_SNAKE_PARTS];
	uint8_t  angle[X2_SNAKE_PARTS];
};

struct x2_bullet
{
	uint8_t  active, dir;     /* direction 0..7, 0 = up, clockwise */
	uint8_t  speed;           /* pixels per tick */
	uint16_t frame;
	int32_t  x, y;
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
	uint16_t fixed_mark;      /* $CD4: the same for the fixed creatures */
	uint8_t  lives;           /* $CCA */
	uint8_t  dying;           /* $D9A: the ship is exploding; nothing can touch it */
	struct x2_anim ship_anim; /* its explosion */
	int16_t  checkpoint_x;    /* $CE2, $CE6: where play resumes after losing a life */
	uint16_t checkpoint_scroll;
	uint8_t  gun_level;       /* $42 of the standard gun: 0..2 */
	uint8_t  rear_level;      /* rear shot: 0..2, X2_NO_WEAPON = not fitted */
	uint8_t  saved_gun, saved_rear;   /* $CAA: as they were at the restart point */
	uint8_t  launchers;       /* side launchers fitted, 0..4 ($C6C) */
	uint8_t  saved_launchers;
	uint8_t  launch_step[X2_MAX_LAUNCHERS];   /* 0 at rest, 1..4 while launching */
	uint8_t  flame;           /* frame of the launchers' flames: one tick each ($30DE) */
	uint32_t cash, saved_cash;        /* $C9A, $CA6: credits for the shop */
	uint8_t  midway_done;     /* $DA2 */
	uint8_t  game_over;       /* ticks left of the pause after the last life */
	uint8_t  next_wave;
	struct x2_wave_track tracked[X2_TRACKED_WAVES];
	int16_t  energy;          /* $CC6 */
	uint8_t  ship_flash;      /* the ship was hurt this tick */
	uint32_t score;           /* $C92 */
	uint16_t random;
	struct x2_enemy  enemies[X2_MAX_ENEMIES];
	struct x2_bullet bullets[X2_MAX_BULLETS];
	struct x2_blast  blasts[X2_MAX_BLASTS];
	struct x2_snake  snakes[X2_SNAKES];
	uint8_t  cell_ticks[X2_SNAKE_CELLS];   /* $D3C: animation counters of the holes */
	/* counters for testing; kept across restarts */
	uint16_t deaths;          /* lives lost */
	uint16_t game_overs;      /* times the last life was lost (provisional: the level starts again) */
	uint16_t waves_started, spawned, killed, escaped;
	uint16_t collected;       /* capsule contents and bubbles picked up */
	uint16_t dropped;         /* enemies that should have appeared but the pool had no room for */
	uint16_t bullets_lost;    /* enemy bullets not fired because all bullet sprites were in use */
};

extern struct x2_game_state x2_game;

void    game_start_level(uint8_t level);
void    game_tick(uint8_t pad);
void    game_resume_at(int16_t x, uint16_t scroll);  /* as after losing a life */
uint8_t game_ship_hits_background(int16_t x, int16_t y);
const struct x2_frame *game_frame(uint16_t frame);        /* main program frames first, then the level's */
uint16_t game_main_frames(void);
uint16_t game_ship_frame(void);
uint8_t  game_ship_visible(void);
int16_t  game_enemy_x(uint8_t slot);
int16_t  game_enemy_y(uint8_t slot);
int16_t  game_bullet_x(uint8_t slot);
int16_t  game_bullet_y(uint8_t slot);
uint8_t  game_snake_part(uint8_t n, uint8_t k, uint16_t *frame, int16_t *x, int16_t *y);
uint8_t  game_launcher(uint8_t n, uint16_t *pod, uint16_t *flame, int16_t *x, int16_t *y);
void     game_ship_box(int16_t *box);                     /* x1, y1, x2, y2 on screen */

#endif
