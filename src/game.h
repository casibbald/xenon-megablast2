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
#define X2_MAX_DOTS        15    /* the drone's shots at a time (the original: 80) */
#define X2_MAX_MARKS       20    /* those and the lasers' bolts */
#define X2_NASHWAN_TICKS   170   /* $5240 */
#define X2_MAX_SHOTS       24    /* with the weapons' bombs, missiles and mines; main.c hands out the 64 sprites by need */
#define X2_SHOT_SPEED      9     /* pixels per tick, straight up ($43E0) */
#define X2_MAX_ENEMIES     24
#define X2_MAX_BULLETS     16
#define X2_MAX_BLASTS      20    /* $E84: the end creature goes in twenty explosions at once */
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
/* The ship's weapons ($C66): seven places, each with at most one.  The numbers of the
 * weapons are the shop's (X2_ITEM_*). */
#define X2_SLOTS           7
#define X2_SLOT_NOSE       0     /* $C66: forward shot, double shot (flamer) */
#define X2_SLOT_SIDE       1     /* $C6C..: four places for cannon, missile launcher (laser) */
#define X2_SLOT_REAR       5     /* $C84: rear shot (mines, electro ball, drone) */
#define X2_SLOT_EXTRA      6     /* $C8A: side shot (bomb, homing missile) */
#define X2_ROCKET_STEPS    8     /* $348C: a missile launcher's pod at rest, a tick's wait, then six frames */
#define X2_REAR_STEPS      5     /* $302A: the rear gun at rest, then four frames */
#define X2_LAUNCH_STEPS    5     /* $2FE2: at rest, then four frames; the missile leaves on the second */
#define X2_MISSILE_SPEED   10    /* $4E5C */
#define X2_MISSILE_DAMAGE  2     /* $7AEE */
#define X2_SHOT_POINT      0     /* a shot hits with its position ($3950) */
#define X2_SHOT_MISSILE    1     /* a missile hits with its frame's box ($38C4) */
#define X2_SHOT_ROCKET     2     /* a missile launcher's: a shot with two pictures in turn ($3108) */
#define X2_SHOT_BOMB       3     /* $4B12: rises, waits, goes off */
#define X2_SHOT_HOMING     4     /* $4210: turns towards a creature */
#define X2_SHOT_MINE       5     /* $4BAC: lies where it was laid until fire is let go */
#define X2_MINES_MAX       10    /* $43A */
#define X2_GAME_STARS      48    /* $7F10: the stars behind the scenery */
#define X2_TRACKED_WAVES   8
#define X2_SNAKES          5     /* $5004C: worms in the arena at once */
#define X2_SNAKE_CELLS     16
#define X2_CELL_TICKS      20    /* $5008E: length of a hole's animation */
#define X2_GAME_OVER_TICKS 45    /* only when nothing takes over at game_over (main.c does) */
#define X2_LEVEL_DONE_TICKS 45   /* provisional: the original goes straight to the shop and the next level */
#define X2_FIRE_PERIOD     8     /* $C62: ticks between volleys while fire is held, for the standard gun */
#define X2_AUTOFIRE_MAX    4     /* $5160 */
#define X2_LIVES_MAX       9     /* $11172: the shop sells no more */
#define X2_SHOP_MID        1     /* the shop half-way through a level */
#define X2_SHOP_END        2     /* and the one after it; after level 5 the shopkeeper says goodbye instead */
/* What the shop sells, by the original's numbers ($10EAC).  The port's game has these: */
#define X2_ITEM_FORWARD    1     /* the gun the ship starts with, and gets back when it has no other */
#define X2_ITEM_ADVICE     2
#define X2_ITEM_SPEEDUP    3
#define X2_ITEM_HEALTH_1   4
#define X2_ITEM_AUTOFIRE   5
#define X2_ITEM_HEALTH_2   7
#define X2_ITEM_REAR_SHOT  8
#define X2_ITEM_MINES      9     /* the mine layer */
#define X2_ITEM_NASHWAN    6     /* super Nashwan power: a ship full of weapons for a while */
#define X2_ITEM_SIDE_SHOT  10
#define X2_ITEM_BALL       11    /* the electro ball */
#define X2_ITEM_POWERUP    12
#define X2_ITEM_SUPER_MINES 13    /* the same with the bigger mines */
#define X2_ITEM_DOUBLE     14
#define X2_ITEM_CANNON     15
#define X2_ITEM_MISSILES   17    /* the missile launcher */
#define X2_ITEM_LASER      18
#define X2_ITEM_DRONE      19
#define X2_ITEM_BOMB       21
#define X2_ITEM_EXTRA_LIFE 22
#define X2_ITEM_HOMING     23    /* homing missiles */
#define X2_ITEM_PROTECTION 24

/* Level 1's end creature.  Places are from the top-left corner of its block. */
#define X2_BOSS_ASLEEP     1     /* made with the level ($508A8), not yet reached */
#define X2_BOSS_AWAKE      2     /* $DA1: its arm exists */
#define X2_BOSS_GONE       0
#define X2_BOSS_X          112   /* $5082A: the block's left edge */
#define X2_BOSS_BOX_X1     128   /* $5067C: what stops shots and hurts the ship */
#define X2_BOSS_BOX_X2     200
#define X2_BOSS_BOX_Y1     4
#define X2_BOSS_BOX_Y2     84
#define X2_BOSS_SPOT_X1    152   /* $503E8: the only place a hit counts */
#define X2_BOSS_SPOT_X2    167
#define X2_BOSS_SPOT_Y1    68
#define X2_BOSS_SPOT_Y2    82
#define X2_BOSS_SPOT_X     152   /* $50848: where the weak spot's frame is drawn */
#define X2_BOSS_SPOT_Y     66
#define X2_BOSS_ARM_X      160   /* $504AE: where the arm starts */
#define X2_BOSS_ARM_Y      96
#define X2_BOSS_TOP        16    /* $50766: level lines it moves between */
#define X2_BOSS_LOW        480
#define X2_BOSS_REACH      11    /* $506C6: lines between the arm's parts when fully out */
#define X2_BOSS_OPEN       100   /* $506F0: ticks the arm is out, then */
#define X2_BOSS_SHUT       40    /* $506F8: ticks it is drawn in */
#define X2_BOSS_FIRE       15    /* $50518: added to the fire counter every tick the arm is fully out */
#define X2_BOSS_BULLET_SPEED 4   /* $5053A */
#define X2_BOSS_BONUS      9     /* $50448: bubbles of each size it leaves */
#define X2_BOSS_BLASTS     20    /* $5044E: explosions all over the screen */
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
	uint8_t  kind;            /* X2_SHOT_* */
	uint8_t  age;             /* ticks flown: a missile's picture changes every second tick */
	uint16_t frame;
	int16_t  x, y;
	int8_t   dx, dy;
	int8_t   count;           /* $28: a bomb's rise and fuse, a homing missile's timer, a mine's fuse */
	uint8_t  dir;             /* $2A: a homing missile's direction, 0 = up, clockwise; a mine's first picture */
	uint8_t  aim;             /* $30: the creature a homing missile is after, + 1; a mine's level ($42) */
};

struct x2_star                /* $3D1DC: a place, and how far it is on the way to the next line (384ths) */
{
	uint16_t x;
	uint8_t  y;
	uint16_t frac;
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

struct x2_boss
{
	uint8_t  state;           /* X2_BOSS_* */
	uint8_t  reach;           /* $54: how far the arm is out, 0..11 */
	int8_t   dir;             /* $2E: -1 up, 0 still, 1 down */
	uint8_t  pulse;           /* $D71: its weak spot beats faster as its energy goes */
	uint8_t  fire_acc;        /* $5E of the arm's last part */
	uint8_t  head_dir;        /* which way that part faces */
	uint8_t  picture;         /* which picture of the animated cells is shown */
	uint8_t  angle;           /* $2C: the arm's first heading, 64 = straight down */
	int16_t  y;               /* $24: level line of the block's top */
	int16_t  energy;          /* $32 */
	int16_t  count;           /* $28: 0 before the fight, 1..99 arm out, -40..-1 arm in */
	int16_t  timer;           /* $30: ticks left of the current move or rest */
	int16_t  turn_rate;       /* $52 */
	int32_t  turn;            /* $4E */
	int16_t  px[X2_BOSS_ARM], py[X2_BOSS_ARM];   /* the arm's parts on screen */
};

struct x2_bullet
{
	uint8_t  spin;            /* the end creature's: it turns through its three frames */
	uint8_t  age;
	uint8_t  active, dir;     /* direction 0..7, 0 = up, clockwise */
	uint8_t  speed;           /* pixels per tick */
	uint16_t frame;
	int32_t  x, y;
};

struct x2_blast
{
	uint8_t active;              /* 1: an explosion; 2: a piece of a worm flying off, its picture as it was */
	int16_t x, y;
	struct x2_anim anim;
	int8_t  dx, dy;              /* a piece: how far it goes a tick */
};

/* A drone's shot or a laser's bolt: not a sprite but a block of one colour drawn behind
 * the scenery (main.c, plat_bar()).  h = 0: free. */
struct x2_mark
{
	int16_t x, y;                /* its top left corner */
	int8_t  dx, dy;              /* how far it goes a tick */
	uint8_t w, h;                /* 3 x 3: a shot; 32 high: a bolt */
	uint8_t power;               /* what it takes off a creature */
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
	uint8_t  fire_held;       /* fire was down last tick: a press is a volley */
	int8_t   fire_count;      /* $C60: counts down while fire is held; at 0 another volley */
	uint8_t  fire_period;     /* $C62: what it counts down from: 8, 12 once a bomb is fitted, 30 with homing missiles */
	int8_t   bomb_wait, homing_wait;      /* $5E of those weapons: ticks until the next may go */
	uint8_t  mine_state;      /* $28 of the mine layer: 0 behind the ship, 1 flying up, 2 steered and laying, 3 coming back */
	uint8_t  mines;           /* $43A: mines lying */
	uint8_t  mine_age;        /* its picture: three, two ticks each ($30A2, $30C0) */
	int16_t  mine_x, mine_y;  /* where the layer is */
	int16_t  mine_last_x, mine_last_y;    /* $4E8: where it laid the last one */
	uint8_t  autofire;        /* $C64: what it counts down by, 1..4 */
	uint8_t  protection;      /* $D99: bought in the shop; what hurts the ship costs half, until the next shop */
	uint8_t  shop_due;        /* $A6C: X2_SHOP_MID when the ship has passed the midway line; whoever runs the shop clears it */
	uint16_t price_limit;     /* $9FA: the dearest thing the next shop sells */
	uint8_t  advice[2];       /* how often advice was bought in this level's shops: half-way, at the end ($CF2, $CFE) */
	struct x2_shot shots[X2_MAX_SHOTS];
	struct x2_mark marks[X2_MAX_MARKS];
	uint8_t  nashwan;         /* $CA2: ticks of super Nashwan power left */
	uint8_t  nash_weapon[X2_SLOTS], nash_power[X2_SLOTS], nash_period;   /* $D12: what the ship had before */
	struct x2_star stars[X2_GAME_STARS];
	int16_t  scroll_delta;    /* $CD8: pixels the level moved this tick */
	uint16_t wave_mark;       /* $CD2: lowest scroll position the wave triggers have seen */
	uint16_t fixed_mark;      /* $CD4: the same for the fixed creatures */
	uint8_t  lives;           /* $CCA */
	uint8_t  dying;           /* $D9A: the ship is exploding; nothing can touch it */
	struct x2_anim ship_anim; /* its explosion */
	int16_t  checkpoint_x;    /* $CE2, $CE6: where play resumes after losing a life */
	uint16_t checkpoint_scroll;
	uint8_t  weapon[X2_SLOTS];        /* what is fitted in each place: an X2_ITEM_*, 0 = nothing */
	uint8_t  power[X2_SLOTS];         /* $42: its power level, 0 up to what the weapon allows */
	uint8_t  saved_weapon[X2_SLOTS], saved_power[X2_SLOTS];   /* $CAA: as they were at the restart point */
	uint8_t  launch_step[X2_MAX_LAUNCHERS];   /* a pod at the side: 0 at rest, then its launch frames */
	uint8_t  rear_step;       /* the rear gun's frames after a shot */
	uint8_t  flame;           /* frame of the launchers' flames: one tick each ($30DE) */
	uint32_t cash, saved_cash;        /* $C9A, $CA6: credits for the shop */
	uint8_t  midway_done;     /* $DA2 */
	uint8_t  game_over;       /* the last life is gone (ticks left of the pause before the core starts the level again by itself) */
	uint8_t  resumed;         /* play has just resumed after a lost life; whoever shows "get ready" clears it */
	uint8_t  level_done;      /* ticks left of the pause after the level is finished */
	uint8_t  ending;          /* $A07: the end creature is destroyed; its bubbles are still about */
	uint8_t  blasts_due;      /* explosions of its end still to be shown */
	uint16_t tick;            /* $CDC: ticks since the level started */
	struct x2_boss boss;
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
	uint16_t levels_done;     /* times a level was finished */
	uint16_t boss_hits;       /* hits that counted on the end creature */
	uint16_t deaths;          /* lives lost */
	uint16_t game_overs;      /* times the last life was lost */
	uint16_t waves_started, spawned, killed, escaped;
	uint16_t collected;       /* capsule contents and bubbles picked up */
	uint16_t volleys;         /* times the gun fired */
	uint16_t dropped;         /* enemies that should have appeared but the pool had no room for */
	uint16_t bullets_lost;    /* enemy bullets not fired because all bullet sprites were in use */
};

extern struct x2_game_state x2_game;

void    game_start_level(uint8_t level);              /* a new game */
void    game_enter_level(uint8_t level);              /* the next level of a game */
void    game_tick(uint8_t pad);
void    game_resume_at(int16_t x, uint16_t scroll);  /* as after losing a life */
/* Two players take turns ($428): what a player comes back with when the turn is his
 * again - where the level restarts, and the ship as it restarts there. */
struct x2_player
{
	uint32_t score, cash;
	int16_t  x;                  /* the restart point */
	uint16_t scroll;
	uint8_t  lives;              /* 0: out of the game */
	uint8_t  level, midway_done;
	uint8_t  speedup, autofire, protection;
	uint8_t  weapon[X2_SLOTS], power[X2_SLOTS];
};
void    game_player_save(struct x2_player *p);       /* the player whose turn it was: call when play has just resumed after his
                                                      * lost life (or is about to begin) */
void    game_player_load(const struct x2_player *p); /* the turn is his: his level entered afresh, play resumed at his restart point */
void    game_continue(void);                         /* after the last life: three more, score 0, on from the restart point */
/* for the shop (shop.c) */
uint8_t game_shop_carried(uint8_t slot, uint8_t *level);   /* what is in a place and can be sold: an X2_ITEM_*, 0 = nothing */
void    game_shop_sell(uint8_t slot);
uint8_t game_shop_room(uint8_t item);                /* $11024: 1 if the ship can take it */
void    game_shop_buy(uint8_t item);                 /* $10E2E */
void    game_shop_done(void);                        /* $3DA2: what the ship has now is what it restarts with */
void    game_move_stars(void);                       /* $2B1A: once a tick, after game_tick() */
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
#define X2_FITTINGS 11    /* four pods, their four flames, the double shot's nose, the rear gun, the mine layer */
uint8_t  game_fitting(uint8_t n, uint16_t *frame, int16_t *x, int16_t *y);     /* what shows of the weapons on the ship */
uint8_t  game_block(int16_t *x, int16_t *y);
uint8_t  game_boss_sprite(uint8_t n, uint16_t *frame, int16_t *x, int16_t *y);
void     game_ship_box(int16_t *box);                     /* x1, y1, x2, y2 on screen */

#endif
