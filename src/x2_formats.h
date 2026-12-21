/* Data formats recovered from the Atari ST original (see docs/REVERSE_ENGINEERING.md).
 * All multi-byte values in the original files are big-endian. */
#ifndef X2_FORMATS_H
#define X2_FORMATS_H

#include <stdint.h>

#define X2_MAP_COLUMNS   20      /* tiles per map row (20 x 16 = 320 pixels) */
#define X2_MAP_ROWS      300     /* rows per level; play starts at the last row */
#define X2_TILE_SIZE     16
#define X2_VIEW_ROWS     12      /* visible tile rows */
#define X2_STAR_COUNT    48      /* 4 parallax layers of 12 */
#define X2_LEVELS        5

/* A map word: 0 = empty, bit 15 = masked tile, low 15 bits * 16 = offset from tile base */
#define X2_TILE_EMPTY       0x0000u
#define X2_TILE_MASKED      0x8000u
#define X2_TILE_OFFSET(w)   (((unsigned long)((w) & 0x7fffu)) << 4)

/* Sprite frame header; followed by height rows of ((width - 1) / 16 + 1) groups of
 * five words: plane 0..3, mask (mask bit set = transparent). */
struct x2_sprite_header
{
	int hot_x, hot_y;        /* subtracted from the object position before drawing */
	int width;               /* pixels */
	int height_minus_1;
};

/* One entry of the generated frame tables (gen_common.h, gen_dataN.h): where the
 * converted sprite cell sits in its sprite block, how it is placed, and its collision
 * box (the four words in front of a frame in the original, relative to its corner). */
#define X2_LEVELS  5

struct x2_frame
{
	uint32_t offset;         /* byte offset of the cell inside the sprite block */
	uint8_t  cell;           /* 8, 16, 24 or 32; 0 = larger than one hardware sprite */
	int16_t  hot_x, hot_y;
	uint8_t  width, height;
	uint8_t  box_x, box_y, box_w, box_h;
};

/* Wave trigger: starts when the scroll position first passes `scroll`. */
struct x2_wave
{
	uint16_t scroll;
	uint8_t  type;           /* index into the definitions; 0 = power-up capsule */
	uint8_t  count;          /* objects in the wave */
	uint8_t  path;           /* flight path, counted from 1 */
	uint8_t  spacing;        /* < 100: path steps between objects; else 100 + pixels between them */
	uint8_t  fire;           /* 0 = never; n = shots at random; 100 + n = aimed at the ship */
	uint8_t  speed;          /* path steps per tick (for a capsule: which power-up it holds) */
};

#define X2_DEF_BIG          0x01u   /* takes the big-enemy hit points, costs 16 energy to touch */
#define X2_DEF_PARTS        0x02u   /* several sprites that live and die together */
#define X2_DEF_FOLLOW       0x04u   /* this part stays on the first part instead of flying a path */
#define X2_DEF_CAPSULE      0x08u
#define X2_DEF_TILES        0x10u   /* fixed creature drawn as map tiles, not as a sprite */
#define X2_DEF_SLIDER       0x20u   /* fixed creature that slides along the wall */
#define X2_DEF_PASSIVE      0x40u   /* shown, but shots and the ship's box pass through it */
#define X2_DEF_PICKUP       0x80u   /* on a live object: something to collect (a definition never has it there) */
#define X2_DEF_UNSUPPORTED  0x80u   /* uses a routine of its level that is not ported yet */
#define X2_NO_DEF           0xffu

struct x2_wave_def
{
	uint16_t score;
	uint16_t anim;           /* index of its animation in the level's table */
	uint8_t  flags;
	uint8_t  next;           /* definition of the next part, X2_NO_DEF = none */
};

/* Animation table: pairs of words (frame, ticks), closed by one of these in the frame
 * word; for a loop the second word is the entry to continue at. */
#define X2_ANIM_LOOP  0xffffu
#define X2_ANIM_END   0xfffeu       /* the object retires */
#define X2_ANIM_HOLD  0xfffdu

/* Flight-path commands (16-bit words, operands follow). */
#define X2_PATH_END    0
#define X2_PATH_CURVE  2    /* angle, turn per step (1/256), change of turn per step, steps */
#define X2_PATH_WAIT   4    /* steps */
#define X2_PATH_RANDOM 6    /* eight targets, negative = not used */
#define X2_PATH_JUMP   8    /* target */
#define X2_PATH_START  10   /* x, y */

/* Fixed-creature trigger: placed when the scroll position first passes `scroll`. */
struct x2_fixed
{
	uint16_t scroll;
	uint8_t  type;           /* index into the fixed definitions */
	uint8_t  param;          /* slider: how far it travels, in tiles */
	uint16_t x, y;           /* position in the level, 8 more than its top-left corner */
	uint8_t  side;           /* 0 = on the left wall (faces right), 1 = on the right wall */
};

#define X2_FIXED_NONE        0   /* a routine of its level that is not ported yet */
#define X2_FIXED_CHECKPOINT  1   /* where play resumes after losing a life ($3D86) */
#define X2_FIXED_TILES       2   /* 2 x 2 map tiles that animate and shoot sideways */
#define X2_FIXED_SLIDER      3   /* sprite sliding up and down the wall, fires a three-way spread */

/* What a fixed type does.  a, b, c are per side: for tiles, positions in the level's
 * fixed_tiles table of the animation frames, the first picture and the destroyed
 * picture; for a slider, a = its animation and b = its animation after firing. */
struct x2_fixed_def
{
	uint8_t  kind;
	uint8_t  box_x, box_y, box_w, box_h;   /* tiles: box from corner + (x, y), w and h further */
	uint8_t  frames, shift, rows;          /* tiles: frames of rows x 2 tiles, each shown 1 << shift ticks */
	uint8_t  fire_at;                      /* tiles: 0 = animates all the time and fires when its rate
	                                          overflows; n = the overflow starts one run, it fires at step n */
	uint8_t  rate;
	uint8_t  bullet_x, bullet_y;           /* tiles: where one on the left wall releases its bullet */
	uint8_t  bullet_speed;
	uint8_t  energy;
	uint16_t bullet_frame;
	uint16_t score;
	int8_t   cell_dx[2];                   /* tiles: columns to move over, per side */
	uint16_t a[2], b[2], c[2];
};

/* The worms of level 1's arena: they come out of holes in the walls, a few at a time. */
struct x2_hole
{
	uint16_t x, y;           /* where the worm appears, in the level */
	uint8_t  cell;           /* animated cell that opens when it appears */
	uint8_t  wake;           /* animated cell that opens when it goes */
	uint16_t path;           /* its flight-path script, a position in the level's paths */
};

struct x2_cell               /* one map cell that plays a four-tile animation */
{
	uint8_t  col;
	uint16_t row;
	uint16_t tiles[4];
};

#define X2_SNAKE_PARTS  11   /* most parts a worm can have */

struct x2_snake_def
{
	const struct x2_hole *holes;
	const struct x2_cell *cells;
	uint8_t  n_holes;        /* and cells */
	uint8_t  slots;          /* worms alive at once */
	uint8_t  parts;
	uint8_t  speed;          /* path steps per tick */
	uint16_t score_head, score_body;
	uint16_t head_frames[8], body_frames[8];   /* by direction of travel */
};

/* Level 1's end creature ($508A8): a block of map tiles that moves over the scenery, an
 * arm of sprites and a weak spot. */
#define X2_BOSS_PICTURES  3
#define X2_BOSS_ARM       8    /* parts of its arm ($505C0) */

struct x2_boss_def
{
	uint16_t wake_scroll;    /* $505AA: it wakes when the scroll gets here */
	uint16_t fight_scroll;   /* $506A4: and starts to fight here */
	uint16_t show_scroll;    /* $5081A: its block is drawn below this */
	uint8_t  energy;         /* level word $58 */
	uint8_t  cols, rows;     /* of the block ($509EE) */
	const uint16_t *tiles;   /* cols x rows tile ids, 0 = nothing */
	uint16_t mouth[X2_BOSS_PICTURES][8];   /* two rows of four cells that animate ($50A42) */
	uint8_t  mouth_cell[2];  /* where in the block each row of four goes */
	uint16_t spot_frames[4]; /* the weak spot ($50866) */
	uint16_t part_frame;     /* the arm's parts */
	uint16_t head_frames[8]; /* its last part, by direction ($5058A) */
	uint16_t bullet_frames[3];   /* what it fires, two ticks a frame ($4F4B0) */
};

struct x2_level_data
{
	const struct x2_frame *frames;   uint16_t n_frames;      /* frame ids continue after the main program's */
	const struct x2_wave *waves;     uint16_t n_waves;
	const struct x2_wave_def *defs;  uint8_t n_types;
	const uint16_t *anims;
	const int16_t *paths;  const uint16_t *path_start;  uint8_t n_paths;
	uint16_t explosion_small, explosion_big;                 /* animations */
	uint16_t bullet_frame;
	uint8_t  energy_small, energy_big;                       /* hit points in the first round */
	const struct x2_fixed *fixed;    uint16_t n_fixed;
	const struct x2_fixed_def *fixed_defs;  uint8_t n_fixed_types;
	const uint16_t *fixed_tiles;                             /* tile ids as stored in the map */
	uint16_t ship_explosion;                                 /* animation */
	const uint16_t *pickup_anims;                            /* X2_PICKUPS animations, by what a capsule holds */
	uint16_t bubble_small, bubble_big;                       /* animations of the credit bubbles */
	/* Level events (0 = none).  When the ship passes midway_y in the level it is shop
	 * time and the scroll continues from midway_scroll; while the scroll is between
	 * arena_top and arena_bottom the ship may fly back as far as arena_bottom. */
	uint16_t midway_y, midway_scroll, arena_top, arena_bottom;
	uint16_t cash_mid, cash_end;                             /* least cash on entering the shop */
	const struct x2_snake_def *snake;                        /* the arena's worms, 0 = none */
	const struct x2_boss_def *boss;                          /* the end creature, 0 = not ported */
};

/* What a capsule can hold (the speed word of its wave entry; effects at $5040). */
#define X2_PICKUPS          19
#define X2_PICK_SPEED       0    /* ship speed up, twice at most ($5170) */
#define X2_PICK_ENERGY_HALF 2    /* 20 energy ($50FE) */
#define X2_PICK_ENERGY_FULL 3    /* 40 energy ($511E) */
#define X2_PICK_AUTOFIRE    1    /* the count for repeated fire runs down faster ($5160) */
#define X2_PICK_REAR_SHOT   4    /* rear shot, or a level more for it ($5A3C) */
#define X2_PICK_SIDE_SHOT   5    /* side shot ($549A) */
#define X2_PICK_ROCKETS     12   /* a missile launcher ($5B16) */
#define X2_PICK_MINES       11   /* the mine layer ($58E2) */
#define X2_PICK_HOMING      13   /* homing missiles ($55FC) */
#define X2_PICK_BOMB        15   /* the bomb ($555E) */
#define X2_PICK_POWER       6    /* a level more for the weakest weapon ($5126) */
#define X2_PICK_LAUNCHER    7    /* a side launcher, four at most ($5C70) */
#define X2_PICK_ZAPPER      18   /* destroys everything on screen ($5190) */
#define X2_PICK_BUBBLE      0x80 /* 50 credits; 0x81 = 100 credits ($4F7C) */

#endif
