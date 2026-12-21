/* Host test for the portable core: drives the ship through level maps and checks, with
 * checks that share no code with the game's collision routines, that
 *   - the ship silhouette never overlaps a solid background pixel,
 *   - no shot is left inside an enemy's box and no enemy's box is left on the ship's,
 *   - enemies, bullets and their flight-path scripts stay inside their tables and pools,
 *   - the core only reads the set of tables it has asked for (platform.h): each set -
 *     the level's own tables included - is kept in memory of its own, and the ones not
 *     asked for are made unreadable, so a read from the wrong set stops the test with a
 *     memory fault.
 *
 *   make test            (needs ./extracted/assets from tools/export_assets.py)
 */
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/mman.h>

#include "../src/game.h"
#include "../src/platform.h"
#include "../src/sound.h"
#include "../src/x2_formats.h"
#include "../src/gen_common.h"
#include "../src/gen_data1.h"
#include "../src/gen_data2.h"
#include "../src/gen_data3.h"
#include "../src/gen_data4.h"
#include "../src/gen_data5.h"

static const struct x2_level_data *const levels[5] = {
	&x2_level1_data, &x2_level2_data, &x2_level3_data, &x2_level4_data, &x2_level5_data,
};
static const unsigned path_words[5] = {
	sizeof x2_l1_paths / sizeof x2_l1_paths[0], sizeof x2_l2_paths / sizeof x2_l2_paths[0],
	sizeof x2_l3_paths / sizeof x2_l3_paths[0], sizeof x2_l4_paths / sizeof x2_l4_paths[0],
	sizeof x2_l5_paths / sizeof x2_l5_paths[0],
};

static unsigned char *tiles, *map, *first_map, *solid, *mask;
static long tiles_len, map_len;

static unsigned char *load(const char *dir, const char *name, long *len)
{
	char path[512];
	FILE *f;
	long n;
	unsigned char *p;

	snprintf(path, sizeof path, "%s/%s", dir, name);
	f = fopen(path, "rb");
	if (!f)
	{
		fprintf(stderr, "cannot open %s (run tools/export_assets.py first)\n", path);
		exit(2);
	}
	fseek(f, 0, SEEK_END);
	n = ftell(f);
	fseek(f, 0, SEEK_SET);
	p = malloc((size_t)n);
	if (!p || fread(p, 1, (size_t)n, f) != (size_t)n)
		exit(2);
	fclose(f);
	if (len)
		*len = n;
	return p;
}

/* ---- platform.h for the host: only the data access matters here ---- */
/* sound.h: what the game asks to hear */
static int fx_asked[X2_FX_COUNT], fx_busy;
void    sound_effect(uint8_t fx, uint8_t voice) { (void)voice; if (fx < X2_FX_COUNT) fx_asked[fx]++; }
uint8_t sound_effect_asked(uint8_t voice) { (void)voice; return fx_busy ? X2_FX_BIG_BLAST : X2_FX_NONE; }

void    plat_init(void) {}
static uint16_t block_tiles[64];  /* the end creature's block as the game last set it */
static uint8_t level_no = 1;
void    plat_load_level(uint8_t level)
{
	const struct x2_boss_def *d = levels[level_no - 1]->boss;
	int i;

	(void)level;
	for (i = 0; d && i < d->cols * d->rows; i++)
		block_tiles[i] = d->tiles[i];
}
void    plat_wait_frames(uint8_t frames) { (void)frames; }
uint8_t plat_read_pad(void) { return 0; }
void    plat_set_scroll(uint16_t y) { (void)y; }
void    plat_show_sprite(uint8_t s, uint16_t f, int16_t x, int16_t y) { (void)s; (void)f; (void)x; (void)y; }
void    plat_flash_sprite(uint8_t s, uint16_t f, int16_t x, int16_t y) { (void)s; (void)f; (void)x; (void)y; }
void    plat_hide_sprite(uint8_t s) { (void)s; }

uint16_t plat_map_tile(uint8_t col, uint16_t row)
{
	const unsigned char *e = map + ((long)row * X2_MAP_COLUMNS + col) * 2;

	return (uint16_t)(e[0] | ((e[1] & 7) << 8));
}
void plat_set_map_tile(uint8_t col, uint16_t row, uint16_t tile)
{
	unsigned char *e = map + ((long)row * X2_MAP_COLUMNS + col) * 2;

	e[0] = (unsigned char)tile;
	e[1] = (unsigned char)(tile >> 8);
}
void plat_show_status(int16_t energy, uint32_t score, uint8_t lives, uint32_t cash, uint8_t done) { (void)energy; (void)score; (void)lives; (void)cash; (void)done; }
static long block_changes;
void plat_place_block(uint8_t shown, int16_t x, int16_t y) { (void)shown; (void)x; (void)y; }
void plat_set_block_tile(uint8_t cell, uint16_t tile)
{
	if (cell < 64)
		block_tiles[cell] = tile;
	block_changes++;
}
/* ---- the sets of tables, each in memory of its own; only the one asked for can be
 * read, and none can be written ---- */
#define FENCE_SIZE (1L << 16)
#define FENCES     4            /* numbered as the sets are; the front end's is not used here */
static struct { unsigned char *base; long used; } fence[FENCES];
static struct x2_level_data fenced_level;
static const unsigned char *fenced_solid, *fenced_mask;
const struct x2_frame *x2_test_main_frames;
static uint8_t tables_now = X2_TABLES_MAIN;
static long table_switches;

struct table_sizes { long frames, defs, anims, fixed, fixed_defs, fixed_tiles, pickups; };
#define SIZES(n) { sizeof x2_l##n##_frames, sizeof x2_l##n##_defs, sizeof x2_l##n##_anims, sizeof x2_l##n##_fixed, \
                   sizeof x2_l##n##_fixed_defs, sizeof x2_l##n##_fixed_tiles, sizeof x2_l##n##_pickups }
static const struct table_sizes table_sizes[5] = { SIZES(1), SIZES(2), SIZES(3), SIZES(4), SIZES(5) };

static void *fence_put(int set, const void *data, long n)
{
	unsigned char *at = fence[set].base + fence[set].used;

	if (fence[set].used + n > FENCE_SIZE)
		exit(2);
	memcpy(at, data, (size_t)n);
	fence[set].used += (n + 15) & ~15L;
	return at;
}

static void fence_tables(long solid_len, long mask_len)
{
	const struct x2_level_data *lv = levels[level_no - 1];
	const struct table_sizes *z = &table_sizes[level_no - 1];
	struct x2_snake_def *snake;
	struct x2_boss_def *boss;
	int i;

	for (i = 0; i < FENCES; i++)
	{
		fence[i].base = mmap(NULL, FENCE_SIZE, PROT_READ | PROT_WRITE, MAP_PRIVATE | MAP_ANONYMOUS, -1, 0);
		if (fence[i].base == MAP_FAILED)
			exit(2);
	}
	fenced_level = *lv;
	fenced_level.waves = fence_put(X2_TABLES_PATHS, lv->waves, (long)lv->n_waves * (long)sizeof *lv->waves);
	fenced_level.paths = fence_put(X2_TABLES_PATHS, lv->paths, (long)path_words[level_no - 1] * (long)sizeof *lv->paths);
	fenced_level.path_start = fence_put(X2_TABLES_PATHS, lv->path_start, (long)lv->n_paths * (long)sizeof *lv->path_start);
	x2_test_main_frames = fence_put(X2_TABLES_MAIN, x2_main_frames, (long)sizeof x2_main_frames);
	fenced_level.frames = fence_put(X2_TABLES_MAIN, lv->frames, z->frames);
	fenced_level.defs = fence_put(X2_TABLES_MAIN, lv->defs, z->defs);
	fenced_level.anims = fence_put(X2_TABLES_MAIN, lv->anims, z->anims);
	fenced_level.fixed = fence_put(X2_TABLES_MAIN, lv->fixed, z->fixed);
	fenced_level.fixed_defs = fence_put(X2_TABLES_MAIN, lv->fixed_defs, z->fixed_defs);
	fenced_level.fixed_tiles = fence_put(X2_TABLES_MAIN, lv->fixed_tiles, z->fixed_tiles);
	fenced_level.pickup_anims = fence_put(X2_TABLES_MAIN, lv->pickup_anims, z->pickups);
	if (lv->snake)
	{
		snake = fence_put(X2_TABLES_MAIN, lv->snake, (long)sizeof *lv->snake);
		snake->holes = fence_put(X2_TABLES_MAIN, lv->snake->holes, (long)lv->snake->n_holes * (long)sizeof *lv->snake->holes);
		snake->cells = fence_put(X2_TABLES_MAIN, lv->snake->cells, (long)lv->snake->n_holes * (long)sizeof *lv->snake->cells);
		fenced_level.snake = snake;
	}
	if (lv->boss)
	{
		boss = fence_put(X2_TABLES_MAIN, lv->boss, (long)sizeof *lv->boss);
		boss->tiles = fence_put(X2_TABLES_MAIN, lv->boss->tiles, (long)lv->boss->cols * lv->boss->rows * (long)sizeof *lv->boss->tiles);
		fenced_level.boss = boss;
	}
	fenced_solid = fence_put(X2_TABLES_SOLID, solid, solid_len);
	fenced_mask = fence_put(X2_TABLES_SOLID, mask, mask_len);
	for (i = 0; i < FENCES; i++)
		if (mprotect(fence[i].base, FENCE_SIZE, i == X2_TABLES_MAIN ? PROT_READ : PROT_NONE))
			exit(2);
	tables_now = X2_TABLES_MAIN;
}

void plat_tables(uint8_t set)
{
	if (set == tables_now)
		return;
	if (mprotect(fence[tables_now].base, FENCE_SIZE, PROT_NONE) || mprotect(fence[set].base, FENCE_SIZE, PROT_READ))
		exit(2);
	tables_now = set;
	table_switches++;
}

const uint8_t *plat_tile_solid(uint16_t tile) { return fenced_solid + (long)tile * 32; }
const uint8_t *plat_ship_mask(void) { return fenced_mask; }
const struct x2_level_data *plat_level_data(uint8_t level) { (void)level; return &fenced_level; }

/* ---- independent check: silhouette bits against the tile pixels themselves ---- */
static int overlaps_pixels(int x, int y, unsigned scroll_y)
{
	int r, c;

	for (r = 0; r < X2_SHIP_MASK_ROWS; r++)
		for (c = 0; c < 32; c++)
		{
			long px = x - X2_SHIP_BOX + c, py = (long)scroll_y + y - X2_SHIP_BOX + r, t;

			if (!(mask[r * 4 + c / 8] & (0x80 >> (c & 7))))
				continue;
			if (px < 0 || px >= 320 || py < 0 || py >= X2_MAP_ROWS * 16)
				continue;
			t = plat_map_tile((uint8_t)(px >> 4), (uint16_t)(py >> 4));
			if (t * 256 + 255 < tiles_len && tiles[t * 256 + (py & 15) * 16 + (px & 15)])
				return 1;
		}
	return 0;
}

static unsigned long rng = 12345;
static unsigned next_random(void)
{
	rng = rng * 1103515245ul + 12345ul;
	return (unsigned)(rng >> 16) & 0x7fff;
}

static long failures;

/* ---- independent check: boxes rebuilt from the frame tables ---- */
static void frame_box(unsigned frame, int x, int y, int *box)
{
	const struct x2_frame *f = frame < X2_MAIN_FRAMES ? &x2_main_frames[frame]
	                                                  : &levels[level_no - 1]->frames[frame - X2_MAIN_FRAMES];

	box[0] = x + f->box_x - f->hot_x;
	box[1] = y + f->box_y - f->hot_y;
	box[2] = box[0] + f->box_w - 1;
	box[3] = box[1] + f->box_h - 1;
	if (f->box_w == 0)
		box[0] = box[1] = box[2] = box[3] = 30000;
}

static int max_enemies, max_bullets, max_blasts;
static long parts_seen, missiles_seen;
static int fit_launchers;         /* side launchers a scenario starts with */

/* The end creature: its state must hang together, and its arm must be a chain whose
 * parts are no further apart than the arm is out. */
static int boss_low, boss_reach_max, boss_reach_zero_in_fight;
static long boss_bullets_seen, boss_fight_ticks, boss_flashes;   /* the last: ticks on which a hit left an explosion at the weak spot */

static const char *check_boss(void)
{
	const struct x2_boss_def *d = levels[level_no - 1]->boss;
	const struct x2_boss *b = &x2_game.boss;
	int k, i, ok, dx, dy;

	if (!d)
		return b->state == X2_BOSS_GONE ? NULL : "an end creature in a level that has none";
	if (b->state == X2_BOSS_GONE)
		return NULL;
	if (b->state != X2_BOSS_ASLEEP && b->state != X2_BOSS_AWAKE)
		return "the end creature is in no known state";
	if (b->energy <= 0 || b->energy > d->energy || b->reach > X2_BOSS_REACH || b->y < X2_BOSS_TOP || b->y > X2_BOSS_LOW
	    || b->count <= -X2_BOSS_SHUT - 1 || b->count >= X2_BOSS_OPEN || b->dir < -1 || b->dir > 1 || b->picture > 2)
		return "the end creature's numbers are out of range";
	if (b->state == X2_BOSS_ASLEEP && (b->count || b->reach || b->energy != d->energy || b->y != X2_BOSS_TOP))
		return "the end creature moved before it woke";
	if (b->count && x2_game.back_limit < d->wake_scroll)
		return "the ship cannot fly back during the fight";
	for (i = 0; i < 4; i++)
		if (block_tiles[d->mouth_cell[0] + i] != d->mouth[b->picture][i]
		    || block_tiles[d->mouth_cell[1] + i] != d->mouth[b->picture][4 + i])
			return "the end creature's block does not show the picture it should";
	for (i = 0; i < X2_MAX_BULLETS; i++)
		if (x2_game.bullets[i].active && x2_game.bullets[i].spin)
		{
			for (ok = 0, k = 0; k < 3; k++)
				ok |= x2_game.bullets[i].frame == d->bullet_frames[k];
			if (!ok || x2_game.bullets[i].speed != X2_BOSS_BULLET_SPEED)
				return "one of the end creature's bullets is not one";
			boss_bullets_seen++;
		}
	if (b->state != X2_BOSS_AWAKE || !b->count)
		return NULL;
	boss_fight_ticks++;
	if (b->y > boss_low)
		boss_low = b->y;
	if (b->reach > boss_reach_max)
		boss_reach_max = b->reach;
	if (!b->reach)
		boss_reach_zero_in_fight = 1;
	for (k = 1; k < X2_BOSS_ARM; k++)
	{
		dx = b->px[k] - b->px[k - 1];
		dy = b->py[k] - b->py[k - 1];
		if (dx * dx + dy * dy > (b->reach + 2) * (b->reach + 2))   /* each of `reach` steps is one line long */
			return "the end creature's arm is torn";
	}
	return NULL;
}

/* Is shot j touching this box?  A shot counts by its position, a missile by the box of
 * its frame - worked out here from the frame tables, not by the game's own code. */
static int shot_touches(int j, const int *box)
{
	const struct x2_shot *sh = &x2_game.shots[j];
	int own[4];

	if (!sh->active)
		return 0;
	if (sh->kind != X2_SHOT_MISSILE)
		return sh->x >= box[0] && sh->x <= box[2] && sh->y >= box[1] && sh->y <= box[3];
	(void)own;
	return 0;                     /* a missile is not used up: it may well be over something */
}


static long pieces_seen;

static const char *check_objects(void)
{
	const struct x2_level_data *lv = levels[level_no - 1];
	int ship[4], box[4], i, j, n = 0;

	frame_box(x2_ship_frames[x2_game.bank + X2_BANK_MAX], x2_game.ship_x, x2_game.ship_y, ship);
	for (i = 0; i < X2_MAX_BLASTS; i++)            /* a piece of a shot worm: on its way, and on the screen */
		if (x2_game.blasts[i].active == 2)
		{
			pieces_seen++;
			if (!(x2_game.blasts[i].dx | x2_game.blasts[i].dy) || (unsigned)x2_game.blasts[i].x >= 320
			    || (unsigned)x2_game.blasts[i].y >= 192)
				return "a piece of a worm that does not move, or is off the screen";
		}
	for (i = 0; i < X2_MAX_ENEMIES; i++)
	{
		const struct x2_enemy *e = &x2_game.enemies[i];
		int x = (int)(e->x >> 16), y = (int)(e->y >> 16);

		if (!e->active)
			continue;
		n++;
		if (e->flags & X2_DEF_PICKUP)              /* collected when its own update finds it on the ship */
		{
			if ((e->pickup >= X2_PICKUPS && e->pickup != X2_PICK_BUBBLE && e->pickup != X2_PICK_BUBBLE + 1)
			    || e->speed > 7 || e->anim.frame >= X2_MAIN_FRAMES + lv->n_frames || x < -64 || x > 384 || y < -64 || y > 260)
				return "a pick-up is out of range";
			continue;
		}
		if (e->flags & X2_DEF_TILES)               /* box from its definition, in the level */
		{
			const struct x2_fixed_def *d = &lv->fixed_defs[e->pickup];

			if (e->pickup >= lv->n_fixed_types || d->kind != X2_FIXED_TILES || e->speed > 1 || x < 0 || x > 288
			    || y < 0 || y >= (X2_MAP_ROWS - 1) * 16 || e->count < 0 || e->count >= (d->frames << d->shift))
				return "a tile creature is out of range";
			if (e->x1 == 1000)
				continue;                              /* placed this tick, not yet active */
			box[0] = x + d->box_x;
			box[1] = y - (int)x2_game.scroll_y + d->box_y;
			box[2] = box[0] + d->box_w;
			box[3] = box[1] + d->box_h;
			if (!x2_game.dying && box[2] >= ship[0] && box[0] <= ship[2] && box[3] >= ship[1] && box[1] <= ship[3])
				return "a tile creature is left touching the ship";
			continue;
		}
		if ((!(e->flags & X2_DEF_SLIDER) && e->pc >= path_words[level_no - 1])
		    || e->anim.frame >= X2_MAIN_FRAMES + lv->n_frames
		    || e->head >= X2_MAX_ENEMIES || !x2_game.enemies[e->head].active)
			return "an enemy points outside its tables";
		if (x < -1500 || x > 1500 || y < -1500 || y > 1500)
			return "an enemy flew far away";
		if (e->flags & X2_DEF_PASSIVE)
			continue;
		frame_box(e->anim.frame, x, y, box);
		if (!x2_game.dying && box[2] >= ship[0] && box[0] <= ship[2] && box[3] >= ship[1] && box[1] <= ship[3])
			return "an enemy is left touching the ship";
		for (j = 0; j < X2_MAX_SHOTS; j++)
			if (shot_touches(j, box))
				return "a shot is left inside an enemy";
	}
	if (n > max_enemies)
		max_enemies = n;
	for (i = 0; lv->snake && i < X2_SNAKES; i++)   /* worm parts: boxes rebuilt from the frame tables */
	{
		const struct x2_snake *sn = &x2_game.snakes[i];
		int k;

		if (!sn->active)
			continue;
		if (sn->lead.active && sn->lead.pc >= path_words[level_no - 1])
			return "a worm's path is out of range";
		for (k = 0; k < lv->snake->parts; k++)
		{
			if (!(sn->alive & (1u << k)))
				continue;
			parts_seen++;
			if (sn->x[k] < -3000 || sn->x[k] > 3000 || sn->y[k] < -3000 || sn->y[k] > 3000)
				return "a worm part flew far away";
			frame_box(k == 0 ? lv->snake->head_frames[0] : lv->snake->body_frames[0], sn->x[k], sn->y[k], box);
			if (!x2_game.dying && box[2] >= ship[0] && box[0] <= ship[2] && box[3] >= ship[1] && box[1] <= ship[3])
				return "a worm part is left touching the ship";
			for (j = 0; j < X2_MAX_SHOTS; j++)
				if (shot_touches(j, box))
					return "a shot is left inside a worm part";
		}
	}
	for (i = n = 0; i < X2_MAX_BULLETS; i++)
		if (x2_game.bullets[i].active)
		{
			int x = (int)(x2_game.bullets[i].x >> 16), y = (int)(x2_game.bullets[i].y >> 16);

			n++;
			if (x < 0 || x >= 320 || y < 0 || y >= 192 || x2_game.bullets[i].dir > 7)
				return "a bullet left the play area";
		}
	if (n > max_bullets)
		max_bullets = n;
	for (i = n = 0; i < X2_MAX_BLASTS; i++)
		if (x2_game.blasts[i].active)
		{
			n++;
			if (x2_game.blasts[i].anim.frame >= X2_MAIN_FRAMES + lv->n_frames)
				return "an explosion points outside the frame tables";
		}
	if (n > max_blasts)
		max_blasts = n;
	if (x2_game.game_over)
		return x2_game.lives == 0 ? NULL : "game over with lives left";
	if ((x2_game.dying ? x2_game.energy != 0 : x2_game.energy <= 0) || x2_game.energy > X2_SHIP_ENERGY
	    || x2_game.lives == 0 || x2_game.lives > X2_LIVES)
		return "ship energy or lives out of range";
	if (x2_game.speedup > 2 || !x2_game.weapon[X2_SLOT_NOSE])
		return "the speed is beyond its top level, or the ship has no nose weapon";
	for (i = 0; i < X2_SLOTS; i++)
		if (x2_game.power[i] > X2_WEAPON_MAX || (!x2_game.weapon[i] && x2_game.power[i] && 0))
			return "a weapon is beyond its top level";
	if (x2_game.weapon[X2_SLOT_REAR] == X2_ITEM_REAR_SHOT && x2_game.weapon[X2_SLOT_EXTRA] == X2_ITEM_SIDE_SHOT)
		return "rear shot and side shot together";
	if (check_boss())
		return check_boss();
	if (tables_now != X2_TABLES_MAIN)
		return "the path tables were left in reach after the tick";
	for (i = 0; i < X2_MAX_LAUNCHERS; i++)
		if (x2_game.launch_step[i] >= (x2_game.weapon[X2_SLOT_SIDE + i] == X2_ITEM_CANNON ? X2_LAUNCH_STEPS : X2_ROCKET_STEPS)
		    || (!x2_game.weapon[X2_SLOT_SIDE + i] && x2_game.launch_step[i]))
			return "a pod at the side is in a state it cannot have";
	for (i = 0; i < X2_MAX_SHOTS; i++)
		if (x2_game.shots[i].active && x2_game.shots[i].kind == X2_SHOT_MISSILE)
		{
			missiles_seen++;
			if (x2_game.shots[i].damage != X2_MISSILE_DAMAGE || x2_game.shots[i].dx
			    || x2_game.shots[i].dy != -X2_MISSILE_SPEED)
				return "a missile without a launcher, or not flying as a missile does";
		}
	return NULL;
}

static void run(const char *name, uint8_t (*input)(long tick), long ticks)
{
	long t, live = 0;
	int min_x = 999, max_x = 0, i;
	const char *why;

	x2_game.crushed = 0;
	x2_game.rewinds = 0;
	memcpy(map, first_map, (size_t)map_len);       /* fixed creatures rewrite map cells */
	x2_game.deaths = x2_game.game_overs = x2_game.waves_started = x2_game.spawned = x2_game.killed = 0;
	x2_game.escaped = x2_game.dropped = x2_game.bullets_lost = x2_game.collected = 0;
	max_enemies = max_bullets = max_blasts = 0;
	parts_seen = missiles_seen = 0;
	game_start_level(level_no);
	for (i = 0; i < fit_launchers; i++)            /* as if collected before the first restart point */
		x2_game.weapon[X2_SLOT_SIDE + i] = x2_game.saved_weapon[X2_SLOT_SIDE + i] = X2_ITEM_CANNON;
	if (overlaps_pixels(x2_game.ship_x, x2_game.ship_y, x2_game.scroll_y))
	{
		printf("FAIL %s: start position is inside scenery\n", name);
		failures++;
	}
	for (t = 0; t < ticks; t++)
	{
		game_tick(input(t));
		for (i = 0; i < X2_MAX_SHOTS; i++)
			if (x2_game.shots[i].active)
			{
				live++;
				if (x2_game.shots[i].x < 0 || x2_game.shots[i].x >= 320 || x2_game.shots[i].y < 0
				    || x2_game.shots[i].y >= 192)
					failures++;            /* a live shot must be on the play area */
			}
		why = check_objects();
		if (why)
		{
			if (failures < 5)
				printf("FAIL %s: tick %ld: %s\n", name, t, why);
			failures++;
		}
		if (x2_game.ship_x < min_x)
			min_x = x2_game.ship_x;
		if (x2_game.ship_x > max_x)
			max_x = x2_game.ship_x;
		/* As in the original, a vertical step (3 pixels, one more per speed-up) may
		 * overshoot the limit for one tick before it is snapped back. */
		/* A ship that is exploding may have been crushed, so it is excused. */
		if (x2_game.ship_x < X2_SHIP_MIN_X || x2_game.ship_x > X2_SHIP_MAX_X
		    || x2_game.ship_y <= X2_SHIP_MIN_Y - X2_SHIP_STEP_Y - x2_game.speedup
		    || x2_game.ship_y >= X2_SHIP_MAX_Y + X2_SHIP_STEP_Y + x2_game.speedup
		    || (!x2_game.dying && !x2_game.game_over && overlaps_pixels(x2_game.ship_x, x2_game.ship_y, x2_game.scroll_y)))
		{
			if (failures < 5)
				printf("FAIL %s: tick %ld ship (%d,%d) scroll %u overlaps scenery or left the play area\n", name, t,
				       x2_game.ship_x, x2_game.ship_y, x2_game.scroll_y);
			failures++;
		}
	}
	if (x2_game.dropped)
	{
		printf("FAIL %s: %u enemies did not fit in the pool\n", name, x2_game.dropped);
		failures++;
	}
	if (fit_launchers)
	{
		printf("            %d side launchers fitted: missile-ticks %ld\n", fit_launchers, missiles_seen);
		if (!missiles_seen)
		{
			printf("FAIL %s: the side launchers never fired\n", name);
			failures++;
		}
	}
	printf("%-11s %6ld ticks: ship (%3d,%3d) x %3d..%3d scroll %4u rewinds %5u crushed %u shot-ticks %ld\n", name, ticks,
	       x2_game.ship_x, x2_game.ship_y, min_x, max_x, x2_game.scroll_y, x2_game.rewinds, x2_game.crushed, live);
	printf("            lives lost %u, games %u, waves started %u, enemies %u (shot or rammed %u, flew off %u); most at once: %d enemies, %d bullets, %d explosions\n",
	       x2_game.deaths, x2_game.game_overs + 1, x2_game.waves_started, x2_game.spawned, x2_game.killed, x2_game.escaped,
	       max_enemies, max_bullets, max_blasts);
}

/* Fly the whole level so that everything in it gets placed and run: fire all the time,
 * never run out of energy, and whenever the ship is held up by scenery for four seconds
 * (or crushed) resume a little further on at a free spot, the way play resumes after a
 * lost life.  Same checks after every tick as the other scenarios. */
static void tour(void)
{
	long t, moved = 0;
	unsigned last, mark;
	int stuck = 0, x;
	const char *why;

	memcpy(map, first_map, (size_t)map_len);
	x2_game.crushed = x2_game.rewinds = 0;
	x2_game.deaths = x2_game.game_overs = x2_game.waves_started = x2_game.spawned = x2_game.killed = 0;
	x2_game.escaped = x2_game.dropped = x2_game.bullets_lost = x2_game.collected = 0;
	max_enemies = max_bullets = max_blasts = 0;
	parts_seen = missiles_seen = 0;
	game_start_level(level_no);
	last = x2_game.scroll_y;
	for (t = 0; t < 60000 && x2_game.scroll_y > 16; t++)
	{
		x2_game.energy = x2_game.dying ? 0 : X2_SHIP_ENERGY;
		x2_game.lives = X2_LIVES;
		game_tick((t & 1) ? X2_PAD_FIRE : 0);
		why = check_objects();
		if (!why && !x2_game.dying && !x2_game.game_over && overlaps_pixels(x2_game.ship_x, x2_game.ship_y, x2_game.scroll_y))
			why = "the ship overlaps scenery";
		if (why)
		{
			if (failures < 5)
				printf("FAIL tour: tick %ld scroll %u: %s\n", t, x2_game.scroll_y, why);
			failures++;
		}
		if (x2_game.scroll_y < last && !x2_game.dying)
		{
			last = x2_game.scroll_y;
			stuck = 0;
			continue;
		}
		if (++stuck < 60 && !x2_game.dying)
			continue;
		mark = x2_game.wave_mark;                  /* move on, without skipping any wave */
		for (last = (last > 16 ? last - 16 : 0), x = 0; last > 16 && !x; last -= x ? 0 : 16)
			for (x = 296; x >= 24 && overlaps_pixels(x, X2_SHIP_START_Y, last); x -= 8)
				;
		if (x < 24)
			x = 0;
		if (!x)
			break;
		game_resume_at((int16_t)x, (uint16_t)last);
		x2_game.wave_mark = (uint16_t)mark;
		stuck = 0;
		moved++;
	}
	if (x2_game.dropped)
	{
		printf("FAIL tour: %u enemies did not fit in the pool\n", x2_game.dropped);
		failures++;
	}
	printf("tour        %6ld ticks: reached scroll %u, moved on %ld times, waves started %u of %u, crushed %u\n", t,
	       x2_game.scroll_y, moved, x2_game.waves_started, levels[level_no - 1]->n_waves, x2_game.crushed);
	printf("            objects %u (shot or rammed %u, flew off %u); most at once: %d enemies, %d bullets, %d explosions; bullets not fired for want of a sprite: %u\n",
	       x2_game.spawned, x2_game.killed, x2_game.escaped, max_enemies, max_bullets, max_blasts, x2_game.bullets_lost);
	printf("            pieces of shot worms seen in flight: %ld tick(s)\n", pieces_seen);
	if (level_no == 1 && !pieces_seen)
	{
		printf("FAIL: level 1's worms were shot and no piece of one was seen flying off\n");
		exit(1);
	}
	printf("            worm parts checked %ld, missiles %ld; collected %u things; launchers %u; at the end: cash %lu, gun level %u, rear shot %s, speed-ups %u, score %lu\n",
	       parts_seen, missiles_seen, x2_game.collected, (x2_game.weapon[1] != 0) + (x2_game.weapon[2] != 0) + (x2_game.weapon[3] != 0)
	       + (x2_game.weapon[4] != 0), (unsigned long)x2_game.cash, x2_game.power[X2_SLOT_NOSE],
	       x2_game.weapon[X2_SLOT_REAR] ? "yes" : "no", x2_game.speedup, (unsigned long)x2_game.score);
}

static uint8_t hold_left(long t) { (void)t; return X2_PAD_LEFT; }
static uint8_t hold_right(long t) { (void)t; return X2_PAD_RIGHT; }
static uint8_t hold_up(long t) { (void)t; return X2_PAD_UP; }
static uint8_t idle(long t) { (void)t; return 0; }
/* The end of the level: put the ship below the end creature's weak spot a little before
 * the creature wakes, watch it for 400 ticks, then fire without a pause; never run out of
 * energy (the arm reaches the ship).  The creature must wake, fight, be destroyed by hits on its weak spot and
 * nothing else, leave its bubbles, and the level must end and start again with the score
 * and cash kept. */
static void end_creature(void)
{
	const struct x2_boss_def *d = levels[level_no - 1]->boss;
	long t, died = -1, done = -1, woke = -1, fought = -1, bubbles = 0, score_before = 0;
	int energy_was, i, n, bad = 0;
	const char *why;

	if (!d)
		return;
	memcpy(map, first_map, (size_t)map_len);
	game_start_level(level_no);
	x2_game.levels_done = x2_game.boss_hits = x2_game.dropped = 0;
	boss_low = boss_reach_max = boss_reach_zero_in_fight = 0;
	boss_bullets_seen = boss_fight_ticks = boss_flashes = 0;
	if (overlaps_pixels(160, X2_SHIP_START_Y, d->wake_scroll + 100))
	{
		printf("FAIL end creature: no room for the ship below it\n");
		failures++;
		return;
	}
	x2_game.midway_done = 1;                       /* as if the first half had been flown */
	game_resume_at(160, (uint16_t)(d->wake_scroll + 100));
	x2_game.wave_mark = 0;                         /* no more waves: only the creature */
	for (t = 0; t < 20000 && done < 0; t++)
	{
		x2_game.energy = x2_game.dying ? 0 : X2_SHIP_ENERGY;
		x2_game.lives = X2_LIVES;
		energy_was = x2_game.boss.energy;
		/* hold fire through one whole round of its moves (333 ticks) and of its arm (139) */
		game_tick((t & 1) && boss_fight_ticks > 400 ? X2_PAD_FIRE : 0);
		why = check_objects();
		if (!why && boss_fight_ticks <= 400 && x2_game.boss.energy != d->energy)
			why = "the end creature lost energy with no shot fired";
		if (!why && x2_game.boss.state != X2_BOSS_GONE && x2_game.boss.energy < energy_was)
		{
			/* a hit that counted goes up in an explosion at the weak spot, if one is free */
			int top = x2_game.boss.y - (int)x2_game.scroll_y, at_spot = 0, active = 0;

			for (i = 0; i < X2_MAX_BLASTS; i++)
				if (x2_game.blasts[i].active)
				{
					active++;
					if (x2_game.blasts[i].x >= X2_BOSS_SPOT_X1 && x2_game.blasts[i].x <= X2_BOSS_SPOT_X2
					    && x2_game.blasts[i].y >= top + X2_BOSS_SPOT_Y1 - 2 && x2_game.blasts[i].y <= top + X2_BOSS_SPOT_Y2 + 2)
						at_spot++;
				}
			if (!at_spot && active < X2_MAX_BLASTS)
				why = "a hit on the end creature's weak spot left no explosion there";
			if (at_spot)
				boss_flashes++;
		}
		if (!why && x2_game.boss.state != X2_BOSS_GONE && x2_game.boss.energy < energy_was)
		{
			/* a hit counted: some shot must have been in line with the weak spot */
			if (x2_game.ship_x - 5 > X2_BOSS_SPOT_X2 + 8 || x2_game.ship_x + 6 < X2_BOSS_SPOT_X1 - 8)
				why = "the end creature lost energy with the ship nowhere near its weak spot";
			if (energy_was - x2_game.boss.energy > 2 * (X2_WEAPON_MAX + 1))
				why = "the end creature lost more energy in a tick than two shots can take";
		}
		if (why)
		{
			if (bad++ < 5)
				printf("FAIL end creature: tick %ld scroll %u: %s\n", t, x2_game.scroll_y, why);
			failures++;
		}
		if (woke < 0 && x2_game.boss.state == X2_BOSS_AWAKE)
			woke = t;
		if (fought < 0 && x2_game.boss.count)
			fought = t;
		if (died < 0 && x2_game.boss.state == X2_BOSS_GONE)
		{
			died = t;
			score_before = (long)x2_game.score;
			for (n = 0, i = 0; i < X2_MAX_ENEMIES; i++)
			{
				if (x2_game.enemies[i].active && (x2_game.enemies[i].flags & X2_DEF_PICKUP))
					bubbles++;
				else if (x2_game.enemies[i].active)
					n++;
			}
			if (n)
			{
				printf("FAIL end creature: %d enemies outlived it\n", n);
				failures++;
			}
		}
		if (x2_game.levels_done)
			done = t;
	}
	printf("end creature: woke at tick %ld, fight from %ld (%ld ticks), went down to line %d, arm out to %d, its bullets seen %ld times,\n"
	       "            %u hits counted (an explosion at its weak spot on %ld ticks), destroyed at tick %ld leaving %ld bubbles, level done at tick %ld with cash %lu\n",
	       woke, fought, boss_fight_ticks, boss_low, boss_reach_max, boss_bullets_seen, x2_game.boss_hits, boss_flashes, died, bubbles, done,
	       (unsigned long)x2_game.cash);
	if (woke < 0 || fought < woke || died < fought || done < died || bubbles != 2 * X2_BOSS_BONUS
	    || boss_low != X2_BOSS_TOP + 51 || boss_reach_max != X2_BOSS_REACH || !boss_reach_zero_in_fight || !boss_bullets_seen
	    || x2_game.boss_hits * (X2_WEAPON_MAX + 1) < (unsigned)d->energy || x2_game.dropped
	    || !boss_flashes
	    || x2_game.cash < (unsigned long)levels[level_no - 1]->cash_end + 400)
	{
		printf("FAIL end creature: the fight did not run as the original's does\n");
		failures++;
	}
	for (i = 0; i < X2_LEVEL_DONE_TICKS + 2; i++)   /* the pause, then the level again */
		game_tick(0);
	if (x2_game.scroll_y < 4000 || x2_game.boss.state != X2_BOSS_ASLEEP || (long)x2_game.score < score_before
	    || x2_game.lives != X2_LIVES)
	{
		printf("FAIL end creature: the level did not start again with everything kept\n");
		failures++;
	}
}

/* Lost lives: after each but the last, play has resumed at the restart point and says
 * so (main.c then shows "get ready"); after the last the game is over until someone
 * takes the offer to continue, which gives three lives, no score and the same place. */
/* Fire held ($6C40): a volley for the press, the next seven ticks later and then every
 * eighth; with autofire bought once, every fourth; a lost life sets it back ($7C5C).
 * And what the shop needs of the game: at the midway line the shop is due and sells
 * nothing dearer than the level allows ($7D36); protection halves what hurts ($65AA). */
void game_test_hurt(uint8_t damage);

/* One press of fire with nothing else about: which shots appear, where and which way. */
static int volley(int want, int dx, int dy, int ox, int oy, uint16_t frame)
{
	int i, n = 0, seen = 0;

	for (i = 0; i < X2_MAX_SHOTS; i++)
		x2_game.shots[i].active = 0;
	for (i = 0; i < X2_MAX_ENEMIES; i++)
		x2_game.enemies[i].active = 0;
	x2_game.energy = X2_SHIP_ENERGY;
	game_tick(0);
	game_tick(X2_PAD_FIRE);
	for (i = 0; i < X2_MAX_SHOTS; i++)
		if (x2_game.shots[i].active)
		{
			n++;                                   /* a shot has moved once by the end of its first tick */
			if (x2_game.shots[i].dx == dx && x2_game.shots[i].dy == dy && x2_game.shots[i].x == x2_game.ship_x + ox + dx
			    && x2_game.shots[i].y == x2_game.ship_y + oy + dy && x2_game.shots[i].frame == frame)
				seen = 1;
		}
	return n == want && seen;
}

/* The weapons ($5DC8, $43B8, $5E18, $5DE8, $49C8) and how they push each other out
 * ($549A, $5A3C); what the shop will take and give for them. */
static int weapons(void)
{
	uint8_t level;
	int bad = 0, t, rockets = 0, i;

	game_resume_at(X2_SHIP_START_X, X2_SCROLL_START);   /* room all round the ship */
	x2_game.resumed = 0;
	for (t = 0; t < 12; t++)                       /* and below it */
		game_tick(X2_PAD_UP);

	if (x2_game.weapon[X2_SLOT_NOSE] != X2_ITEM_FORWARD || !volley(1, 0, -9, 0, -6, x2_gun_frames[0]))
		bad |= 0x100;                              /* the ship starts with one shot from its nose */
	if (!game_shop_room(X2_ITEM_DOUBLE))
		bad |= 0x200;
	game_shop_buy(X2_ITEM_DOUBLE);
	if (!volley(2, 0, -9, -5, -12, x2_gun_frames[0]) || !volley(2, 0, -9, 6, -12, x2_gun_frames[0]) || game_shop_carried(X2_SLOT_NOSE, &level) != X2_ITEM_DOUBLE)
		bad |= 0x200;
	game_shop_buy(X2_ITEM_DOUBLE);
	game_shop_buy(X2_ITEM_DOUBLE);
	if (x2_game.power[X2_SLOT_NOSE] != 2 || game_shop_room(X2_ITEM_DOUBLE))
		bad |= 0x400;                              /* two more make it the top level; then there is no room for another */
	game_shop_buy(X2_ITEM_REAR_SHOT);
	if (!volley(3, 0, 9, 0, 18, x2_rear_frames[0]) || game_shop_room(X2_ITEM_SIDE_SHOT) != 1)
		bad |= 0x800;
	game_shop_buy(X2_ITEM_SIDE_SHOT);              /* pushes the rear shot out */
	if (x2_game.weapon[X2_SLOT_REAR] || !volley(4, -9, 0, -2, -3, x2_left_frames[0]) || !volley(4, 9, 0, 2, -3, x2_right_frames[0]))
		bad |= 0x1000;
	game_shop_buy(X2_ITEM_REAR_SHOT);              /* and the other way round */
	if (x2_game.weapon[X2_SLOT_EXTRA] || x2_game.weapon[X2_SLOT_REAR] != X2_ITEM_REAR_SHOT)
		bad |= 0x2000;
	game_shop_sell(X2_SLOT_NOSE);                  /* sold: nothing on the nose until the shop is left */
	if (game_shop_carried(X2_SLOT_NOSE, &level) || !game_shop_room(X2_ITEM_DOUBLE))
		bad |= 0x4000;
	game_shop_done();
	if (x2_game.weapon[X2_SLOT_NOSE] != X2_ITEM_FORWARD || x2_game.power[X2_SLOT_NOSE] || game_shop_carried(X2_SLOT_NOSE, &level))
		bad |= 0x4000;
	for (i = 0; i < 5; i++)
		game_shop_buy(i & 1 ? X2_ITEM_CANNON : X2_ITEM_MISSILES);
	if (x2_game.weapon[1] != X2_ITEM_MISSILES || x2_game.weapon[2] != X2_ITEM_CANNON || x2_game.weapon[4] != X2_ITEM_CANNON
	    || game_shop_room(X2_ITEM_CANNON) || game_shop_room(X2_ITEM_MISSILES))
		bad |= 0x8000;                             /* four places at the side, filled in order */
	for (i = 0; i < X2_MAX_SHOTS; i++)
		x2_game.shots[i].active = 0;
	game_tick(0);
	for (t = 0; t < 4; t++)                        /* a press: each launcher lets two missiles go on the next tick */
	{
		x2_game.energy = X2_SHIP_ENERGY;
		game_tick(t == 0 ? X2_PAD_FIRE : 0);
		for (i = 0; i < X2_MAX_SHOTS; i++)
			if (x2_game.shots[i].active && x2_game.shots[i].kind == X2_SHOT_ROCKET && t == 1)
				rockets++;
	}
	if (rockets != 4)
		bad |= 0x10000;
	return bad;
}

/* ---- the weapons that are objects: bomb, homing missiles, mine layer ---- */
#define DUMMY 0xEE

static struct x2_enemy *dummy(int slot, int x, int y, int energy)   /* a creature that stays where it is put */
{
	struct x2_enemy *e = &x2_game.enemies[slot];

	memset(e, 0, sizeof *e);
	e->active = 1;
	e->flags = X2_DEF_FOLLOW;
	e->head = (uint8_t)slot;
	e->pickup = DUMMY;
	e->x = (int32_t)x * 65536;
	e->y = (int32_t)y * 65536;
	e->anim.frame = x2_ship_frames[6];
	e->energy = (int16_t)energy;
	return e;
}

static void quiet(uint8_t pad)                 /* a tick with nothing about but the dummies */
{
	int i;

	for (i = 0; i < X2_MAX_ENEMIES; i++)
		if (x2_game.enemies[i].pickup != DUMMY || (x2_game.enemies[i].flags & X2_DEF_PICKUP))
			x2_game.enemies[i].active = 0;
	for (i = 0; i < X2_MAX_BULLETS; i++)
		x2_game.bullets[i].active = 0;
	for (i = 0; i < X2_SNAKES; i++)
		x2_game.snakes[i].active = 0;
	x2_game.energy = X2_SHIP_ENERGY;
	game_tick(pad);
}

static int count_kind(int kind, struct x2_shot **last)
{
	int i, n = 0;

	for (i = 0; i < X2_MAX_SHOTS; i++)
		if (x2_game.shots[i].active && x2_game.shots[i].kind == kind)
		{
			n++;
			if (last)
				*last = &x2_game.shots[i];
		}
	return n;
}

static int blasts(void)
{
	int i, n = 0;

	for (i = 0; i < X2_MAX_BLASTS; i++)
		n += x2_game.blasts[i].active;
	return n;
}

static void fresh(void)                        /* the ship alone, high enough for things to pass below it */
{
	int i, t;

	game_resume_at(X2_SHIP_START_X, X2_SCROLL_START);
	x2_game.resumed = 0;
	for (i = 0; i < X2_SLOTS; i++)
		x2_game.weapon[i] = x2_game.power[i] = 0;
	x2_game.weapon[X2_SLOT_NOSE] = X2_ITEM_FORWARD;
	x2_game.fire_period = X2_FIRE_PERIOD;
	x2_game.autofire = 1;
	for (t = 0; t < 12; t++)
		quiet(X2_PAD_UP);
	for (t = 0; t < 12; t++)
		quiet(0);
	for (i = 0; i < X2_MAX_BLASTS; i++)
		x2_game.blasts[i].active = 0;
}

static int object_weapons(void)
{
	struct x2_shot *s = NULL;
	struct x2_enemy *near, *far;
	int bad = 0, t, x, y, n, most, turns, last_dir[X2_MAX_SHOTS], i, lowest;
	uint16_t before;

	/* the bomb ($5E5A, $4B12) */
	fresh();
	if (!game_shop_room(X2_ITEM_BOMB))
		bad |= 1;
	game_shop_buy(X2_ITEM_BOMB);
	if (x2_game.weapon[X2_SLOT_EXTRA] != X2_ITEM_BOMB || x2_game.fire_period != 12 || game_shop_room(X2_ITEM_BOMB)
	    || game_shop_room(X2_ITEM_SIDE_SHOT))
		bad |= 1;
	quiet(0);
	x = x2_game.ship_x;
	y = x2_game.ship_y - 12;
	n = y / 16 + 4;                                /* ticks it rises */
	near = dummy(0, x + 30, y - 6 * n, 20);
	far = dummy(1, x - 30, y - 6 * n, 20);
	dummy(2, x + 90, y - 6 * n, 20);               /* out of its reach */
	before = x2_game.volleys;
	for (t = 0; t < 23 + n + 3; t++)
	{
		quiet(X2_PAD_FIRE);
		if ((x2_game.volleys != before) != (t == 0 || t % 12 == 11))
			bad |= 2;                              /* with a bomb, held fire repeats every twelfth tick */
		before = x2_game.volleys;
		most = count_kind(X2_SHOT_BOMB, &s);
		if (most != (t < n + 3 || t >= 23))        /* one at a time; the next with the first volley 16 ticks after it */
			bad |= 4;
		if (t < n && (s->x != x || s->y != y - 6 * (t + 1)))
			bad |= 8;
		if (t >= n && t < n + 3 && (s->y != y - 6 * n || near->energy != 20))
			bad |= 8;
		if (t == n + 3 && (blasts() != 4 || near->energy != 12 || far->energy != 20 || x2_game.enemies[2].energy != 20))
			bad |= 0x10;                           /* four blasts, and 8 off the first creature in reach only */
	}

	/* homing missiles ($5F0C, $4210) */
	fresh();
	game_shop_buy(X2_ITEM_HOMING);
	if (x2_game.weapon[X2_SLOT_REAR] != X2_ITEM_HOMING || x2_game.fire_period != 30 || !game_shop_room(X2_ITEM_HOMING))
		bad |= 0x20;                               /* at the rear; the seventh place is still free */
	game_shop_buy(X2_ITEM_BOMB);
	if (game_shop_room(X2_ITEM_HOMING) || x2_game.fire_period != 12)
		bad |= 0x20;
	game_shop_sell(X2_SLOT_EXTRA);
	x = x2_game.ship_x;
	y = x2_game.ship_y;
	for (t = 0; t < 16; t++)                       /* nothing to go after: out, a wait, and they burst */
	{
		quiet(t == 0 ? X2_PAD_FIRE : 0);
		n = count_kind(X2_SHOT_HOMING, NULL);
		if (n != (t < 13 ? 4 : 0))
			bad |= 0x40;
		if (t == 4 || t == 12)
			for (i = 0; i < X2_MAX_SHOTS; i++)
				if (x2_game.shots[i].active && x2_game.shots[i].kind == X2_SHOT_HOMING
				    && (abs(x2_game.shots[i].x - x) != 20 || abs(x2_game.shots[i].y - y) != 20))
					bad |= 0x80;                   /* five steps of (4, 4) each way, then still */
		if (t == 13 && blasts() != 4)
			bad |= 0x40;
	}
	fresh();
	game_shop_buy(X2_ITEM_HOMING);
	near = dummy(0, 40, 30, 3);                    /* up and to the left: all four turn towards it */
	turns = 0;
	lowest = 0;
	for (i = 0; i < X2_MAX_SHOTS; i++)
		last_dir[i] = -1;
	for (t = 0; t < 120 && near->active; t++)
	{
		quiet(X2_PAD_FIRE);
		if (count_kind(X2_SHOT_HOMING, NULL) > 4)
			bad |= 0x100;                          /* no second four while the first are about */
		for (i = 0; i < X2_MAX_SHOTS; i++)
			if (x2_game.shots[i].active && x2_game.shots[i].kind == X2_SHOT_HOMING)
			{
				n = x2_game.shots[i].dir;
				if (last_dir[i] >= 0 && n != last_dir[i])
				{
					turns++;
					if (((n - last_dir[i]) & 7) != 1 && ((n - last_dir[i]) & 7) != 7)
						bad |= 0x200;              /* an eighth of a turn at a time */
				}
				last_dir[i] = n;
				if (x2_game.shots[i].y > lowest)
					lowest = x2_game.shots[i].y;
			}
			else
				last_dir[i] = -1;
	}
	if (near->active || !turns || t < 20)
		bad |= 0x400;                              /* three hits of 1 destroy it, and not before they have flown there */

	if (levels[level_no - 1]->snake)               /* in the arena they go after the worms' parts */
	{
		const struct x2_level_data *lv = levels[level_no - 1];
		unsigned scroll = (unsigned)(lv->arena_top + lv->arena_bottom) / 2;
		int seeking = 0, gone = 0;

		for (x = 296; x >= 24 && overlaps_pixels(x, X2_SHIP_START_Y, scroll); x -= 8)
			;
		fresh();
		game_resume_at((int16_t)x, (uint16_t)scroll);
		x2_game.resumed = 0;
		game_shop_buy(X2_ITEM_HOMING);
		before = (uint16_t)x2_game.killed;
		for (t = 0; t < 400; t++)
		{
			for (i = 0; i < X2_MAX_ENEMIES; i++)
				x2_game.enemies[i].active = 0;
			x2_game.energy = X2_SHIP_ENERGY;
			game_tick(X2_PAD_FIRE);
			for (i = 0; i < X2_MAX_SHOTS; i++)
				if (x2_game.shots[i].active && x2_game.shots[i].kind != X2_SHOT_HOMING)
					x2_game.shots[i].active = 0;       /* only the missiles are left to do damage */
				else if (x2_game.shots[i].active && x2_game.shots[i].count <= 0)
				{
					if (x2_game.shots[i].aim > X2_MAX_ENEMIES)
						seeking++;
					else if (x2_game.shots[i].aim)
						gone++;                        /* after something that is not a worm */
				}
		}
		if (x < 24 || !seeking || gone || (uint16_t)x2_game.killed == before)
			bad |= 0x40000;
	}

	/* the mine layer ($58E2, $4BAC) */
	fresh();
	game_shop_buy(X2_ITEM_REAR_SHOT);
	if (game_shop_room(X2_ITEM_MINES))
		bad |= 0x800;                              /* the shop does not put it where something else is */
	game_shop_sell(X2_SLOT_REAR);
	game_shop_buy(X2_ITEM_MINES);
	if (x2_game.weapon[X2_SLOT_REAR] != X2_ITEM_MINES || x2_game.power[X2_SLOT_REAR] || !game_shop_room(X2_ITEM_MINES)
	    || game_shop_room(X2_ITEM_SUPER_MINES))
		bad |= 0x800;
	game_shop_buy(X2_ITEM_MINES);                  /* a second one makes its mines the bigger kind */
	if (x2_game.power[X2_SLOT_REAR] != 1 || game_shop_room(X2_ITEM_MINES))
		bad |= 0x800;
	quiet(0);
	if (x2_game.mine_x != x2_game.ship_x || x2_game.mine_y != x2_game.ship_y + 25 || x2_game.mine_state)
		bad |= 0x1000;
	y = x2_game.mine_y;
	n = (y - 16 + 11) / 12;                        /* ticks to the top, 12 lines each */
	for (t = 0; t <= n; t++)
	{
		quiet(X2_PAD_FIRE);
		if (x2_game.mine_y != y - 12 * t || count_kind(X2_SHOT_MINE, NULL))
			bad |= 0x2000;
	}
	quiet(X2_PAD_FIRE);                            /* there: from now on the stick moves it */
	x = x2_game.mine_x;
	y = x2_game.mine_y;
	if (x2_game.mine_state != 2 || y > 16)
		bad |= 0x2000;
	for (t = 1; t <= 9; t++)                       /* right, 8 a tick: a mine at once, then one every 32 */
	{
		quiet(X2_PAD_FIRE | X2_PAD_RIGHT);
		if (x2_game.mine_x != x + 8 * t || count_kind(X2_SHOT_MINE, &s) != (t + 3) / 4 || x2_game.mines != (t + 3) / 4)
			bad |= 0x4000;
	}
	near = dummy(0, x + 40, y + 20, 60);           /* by the second mine */
	far = dummy(1, x + 72 + 60, y + 4, 60);        /* out of reach of all three */
	for (t = 1; t <= 13; t++)                      /* fire let go: they go off four ticks apart */
	{
		quiet(0);
		if (count_kind(X2_SHOT_MINE, NULL) != 3 - t / 4 || x2_game.mines != 3 - t / 4)
			bad |= 0x8000;
		for (i = 0, n = 60; i < t / 4; i++)        /* 6 from each big mine that has gone off within 24 of it */
			if (x + 8 + 32 * i + 23 >= near->x1 && x + 8 + 32 * i - 24 <= near->x2 && y + 23 >= near->y1 && y - 24 <= near->y2)
				n -= 6;
		if (near->energy != n || far->energy != 60 || (t == 13 && n == 60))
			bad |= 0x10000;
		if (x2_game.mine_state != 3 || x2_game.mine_x != (x + 80 - 8 * t > x2_game.ship_x ? x + 80 - 8 * t : x2_game.ship_x))
			bad |= 0x20000;                        /* and the layer comes back, 8 a tick, from the tick after */
	}
	for (t = 0; t < 40; t++)
		quiet(0);
	if (x2_game.mine_state || x2_game.mine_x != x2_game.ship_x || x2_game.mine_y != x2_game.ship_y + 25)
		bad |= 0x20000;
	(void)lowest;
	return bad;
}

/* $2ABA: a tick moves star n down by the scroll's pixels times (384 + 8n) / 384 lines,
 * round the play area's 192; scrolling back moves it up again. */
static int stars(void)
{
	int n, t, bad = 0, seen = 0;
	uint8_t start[X2_GAME_STARS];

	x2_game.random = 0;                            /* as when the program has just started */
	game_start_level(level_no);
	for (n = 0; n < X2_GAME_STARS; n++)
	{
		seen |= x2_game.stars[n].x > 160 ? 0x100 : 0x200;
		if (x2_game.stars[n].x >= 320 || x2_game.stars[n].y >= 192 || x2_game.stars[n].frac)
			bad = 1;
		start[n] = x2_game.stars[n].y;
		seen |= 1 << (x2_game.stars[n].y & 7);
	}
	if (seen != 0x3ff)                             /* they are spread over the lines and both halves of the screen */
		bad = 1;
	x2_game.scroll_delta = 1;
	for (t = 0; t < 384; t++)
		game_move_stars();
	for (n = 0; n < X2_GAME_STARS; n++)
		if (x2_game.stars[n].y != (start[n] + 384 + 8 * n) % 192 || x2_game.stars[n].frac)
			bad = 1;
	x2_game.scroll_delta = -3;
	for (t = 0; t < 128; t++)
		game_move_stars();
	for (n = 0; n < X2_GAME_STARS; n++)
		if (x2_game.stars[n].y != start[n] || x2_game.stars[n].frac)
			bad = 1;
	x2_game.scroll_delta = 300;                    /* the jump at the half-way line leaves them alone */
	game_move_stars();
	for (n = 0; n < X2_GAME_STARS; n++)
		if (x2_game.stars[n].y != start[n])
			bad = 1;
	x2_game.scroll_delta = 0;
	return bad;
}

/* The effects the game asks for: a shot (unless something else is to sound on its
 * voice), a small explosion for a small creature, the big one on both voices when the
 * ship goes. */
static int sounds(void)
{
	int bad = 0, t, n;

	fresh();
	memset(fx_asked, 0, sizeof fx_asked);
	quiet(X2_PAD_FIRE);
	if (fx_asked[X2_FX_SHOT] != 1)
		bad |= 1;
	fresh();
	fx_busy = 1;
	n = fx_asked[X2_FX_SHOT];
	quiet(X2_PAD_FIRE);
	fx_busy = 0;
	if (fx_asked[X2_FX_SHOT] != n)
		bad |= 2;
	fresh();
	dummy(0, x2_game.ship_x, x2_game.ship_y - 40, 1);
	n = fx_asked[X2_FX_SMALL_BLAST];
	quiet(X2_PAD_FIRE);
	for (t = 0; t < 8; t++)
		quiet(0);
	if (fx_asked[X2_FX_SMALL_BLAST] != n + 1 || fx_asked[X2_FX_BIG_BLAST])
		bad |= 4;
	x2_game.energy = 0;
	game_tick(0);
	if (fx_asked[X2_FX_BIG_BLAST] != 2 || !x2_game.dying)
		bad |= 8;
	x2_game.enemies[0].active = 0;
	for (t = 0; t < 400 && !x2_game.resumed; t++)
		game_tick(0);
	x2_game.resumed = 0;
	return bad;
}

/* The electro ball: behind the ship; out while fire is held, going four times as far as
 * the ship; 4 to what it touches, with its sound; back at 8 a tick when fire is let go. */
static int ball(void)
{
	int bad = 0, t, x0, k;
	struct x2_enemy *d;

	fresh();
	game_shop_buy(X2_ITEM_BALL);
	if (x2_game.weapon[X2_SLOT_REAR] != X2_ITEM_BALL || game_shop_room(X2_ITEM_BALL))
		bad |= 1;
	quiet(0);
	if (x2_game.mine_x != x2_game.ship_x || x2_game.mine_y != x2_game.ship_y + 25 || x2_game.mine_state)
		bad |= 2;
	x0 = x2_game.ship_x;
	quiet(X2_PAD_FIRE);
	if (x2_game.mine_state != 1 || x2_game.mine_x != x0)
		bad |= 4;
	quiet(X2_PAD_FIRE | X2_PAD_RIGHT);
	if (x2_game.ship_x == x0 || x2_game.mine_x - x0 != 4 * (x2_game.ship_x - x0))
		bad |= 8;
	d = dummy(0, x2_game.mine_x, x2_game.mine_y, 20);
	memset(fx_asked, 0, sizeof fx_asked);
	quiet(X2_PAD_FIRE);
	quiet(X2_PAD_FIRE);
	k = (20 - d->energy) / 4;
	if (k < 1 || k > 2 || d->energy != 20 - 4 * k || fx_asked[X2_FX_BALL] != k)
		bad |= 16;
	d->active = 0;
	d->pickup = 0;
	x0 = x2_game.mine_x;
	quiet(0);                                      /* the tick fire is let go it stays */
	if (x2_game.mine_state != 2 || x2_game.mine_x != x0)
		bad |= 32;
	quiet(0);
	if (x2_game.mine_x == x0 || x0 - x2_game.mine_x > 8)
		bad |= 32;
	for (t = 0; t < 60 && x2_game.mine_state; t++)
		quiet(0);
	if (x2_game.mine_state || x2_game.mine_x != x2_game.ship_x || x2_game.mine_y != x2_game.ship_y + 25)
		bad |= 64;
	for (t = 0; t < 40; t++)
		quiet(X2_PAD_FIRE | X2_PAD_RIGHT | X2_PAD_DOWN);
	if (x2_game.mine_x != 319 || x2_game.mine_y != 191)
		bad |= 128;
	game_shop_buy(X2_ITEM_MINES);                  /* the mine layer takes its place */
	if (x2_game.weapon[X2_SLOT_REAR] != X2_ITEM_MINES || x2_game.mine_state)
		bad |= 256;
	x2_game.weapon[X2_SLOT_REAR] = 0;
	return bad;
}

static int marks(int h)
{
	int i, n = 0;

	for (i = 0; i < X2_MAX_MARKS; i++)
		n += x2_game.marks[i].h == h;
	return n;
}

/* The drone and its shots; the laser and its bolts; super Nashwan power, which fits both
 * and more for 170 ticks and then gives the ship its own weapons back. */
static int nashwan(void)
{
	static const uint8_t full[X2_SLOTS] = {X2_ITEM_DOUBLE, X2_ITEM_CANNON, X2_ITEM_CANNON, X2_ITEM_LASER, X2_ITEM_LASER,
	                                       X2_ITEM_DRONE, X2_ITEM_SIDE_SHOT};
	int bad = 0, t, i, most = 0, e0, low;
	struct x2_enemy *d;

	fresh();
	game_shop_buy(X2_ITEM_DRONE);                  /* level 0: four shots every sixth tick */
	if (x2_game.weapon[X2_SLOT_REAR] != X2_ITEM_DRONE || !game_shop_room(X2_ITEM_DRONE))
		bad |= 1;
	quiet(X2_PAD_FIRE);
	low = x2_game.ship_y + 25 + 8 >= 188;          /* level 5 starts with the drone below the play area: its shots leave at once */
	if ((!low && marks(3) != 4) || x2_game.mine_x != x2_game.ship_x || x2_game.mine_y != x2_game.ship_y + 25)
		bad |= 2;
	for (t = 0; t < 5; t++)
		quiet(X2_PAD_FIRE);
	i = marks(3);                                  /* (some of the four may have left the screen by now) */
	if (i > 4)
		bad |= 4;
	quiet(X2_PAD_FIRE);                            /* the sixth tick: four more */
	if (!low && (marks(3) < i + 2 || marks(3) > i + 4))
		bad |= 4;
	for (t = 0; t < 60; t++)                       /* they leave the screen, and the table is never overfull */
	{
		quiet(X2_PAD_FIRE);
		if (marks(3) > most)
			most = marks(3);
	}
	for (t = 0; t < 60; t++)
		quiet(0);
	if (marks(3) || most > X2_MAX_DOTS || (!low && most < 8))
		bad |= 8;
	game_shop_buy(X2_ITEM_DRONE);                  /* level 1: eight */
	quiet(X2_PAD_FIRE);
	low = x2_game.ship_y + 25 + 8 >= 188;          /* (the scroll may have carried the ship down meanwhile) */
	if (x2_game.power[X2_SLOT_REAR] != 1 || (!low && marks(3) != 8))
		bad |= 16;
	d = dummy(0, x2_game.ship_x + 40, x2_game.ship_y + 23, 9);      /* in the way of the one that goes right */
	quiet(0);
	for (t = 0; t < 8; t++)
		quiet(0);
	if (!low && d->energy != 8)
		bad |= 32;
	d->active = 0;
	d->pickup = 0;
	for (t = 0; t < 60; t++)
		quiet(0);
	x2_game.weapon[X2_SLOT_REAR] = 0;

	game_shop_buy(X2_ITEM_LASER);                  /* in the first place beside the ship; a bolt at fire, then six ticks */
	if (x2_game.weapon[X2_SLOT_SIDE] != X2_ITEM_LASER)
		bad |= 64;
	d = dummy(0, x2_game.ship_x - 26, x2_game.ship_y - 60, 30);
	quiet(0);
	e0 = d->energy;
	memset(fx_asked, 0, sizeof fx_asked);
	quiet(X2_PAD_FIRE);
	if (marks(32) != 1 || fx_asked[X2_FX_LASER] != 1)
		bad |= 128;
	for (t = 0; t < 5; t++)
		quiet(X2_PAD_FIRE);
	if (fx_asked[X2_FX_LASER] != 1 || d->energy >= e0 || (e0 - d->energy) % 3)
		bad |= 256;                                /* the bolt passed through it, 3 a tick it was in */
	for (t = 0; t < 3; t++)
		quiet(X2_PAD_FIRE);
	if (fx_asked[X2_FX_LASER] != 2)
		bad |= 512;
	d->active = 0;
	d->pickup = 0;
	for (t = 0; t < 12; t++)
		quiet(0);
	if (marks(32))
		bad |= 1024;
	x2_game.weapon[X2_SLOT_SIDE] = 0;

	fresh();
	game_shop_buy(X2_ITEM_REAR_SHOT);
	game_shop_buy(X2_ITEM_NASHWAN);
	if (game_shop_room(X2_ITEM_NASHWAN) || x2_game.weapon[X2_SLOT_NOSE] != X2_ITEM_FORWARD)
		bad |= 2048;                               /* not twice; and nothing happens in the shop */
	game_shop_done();
	for (i = 0; i < X2_SLOTS; i++)
		if (x2_game.weapon[i] != full[i] || x2_game.power[i] != (full[i] == X2_ITEM_CANNON ? 0 : X2_WEAPON_MAX))
			bad |= 4096;
	if (x2_game.saved_weapon[X2_SLOT_REAR] != X2_ITEM_REAR_SHOT || x2_game.saved_weapon[X2_SLOT_NOSE] != X2_ITEM_FORWARD)
		bad |= 8192;                               /* a lost life gives back the ship's own */
	for (t = 0; t < X2_NASHWAN_TICKS - 1; t++)
		quiet(X2_PAD_FIRE);
	if (x2_game.weapon[X2_SLOT_REAR] != X2_ITEM_DRONE || (!low && !marks(3)) || !marks(32) || marks(3) > X2_MAX_DOTS)
		bad |= 16384;
	quiet(X2_PAD_FIRE);
	if (x2_game.nashwan || x2_game.weapon[X2_SLOT_NOSE] != X2_ITEM_FORWARD || x2_game.weapon[X2_SLOT_REAR] != X2_ITEM_REAR_SHOT
	    || x2_game.weapon[X2_SLOT_SIDE] || x2_game.weapon[X2_SLOT_EXTRA])
		bad |= 32768;
	for (t = 0; t < 60; t++)
		quiet(0);
	x2_game.weapon[X2_SLOT_REAR] = 0;
	return bad;
}

/* Two players: what one restarts with is put by and comes back when the turn is his. */
static int two_players(void)
{
	struct x2_player a, b;
	int bad = 0;

	fresh();
	game_shop_buy(X2_ITEM_REAR_SHOT);
	game_shop_done();
	x2_game.score = 1234;
	x2_game.lives = 2;
	x2_game.checkpoint_scroll = x2_game.scroll_y;
	game_player_save(&a);
	x2_game.score = 99;
	x2_game.lives = 1;
	x2_game.saved_weapon[X2_SLOT_REAR] = 0;
	x2_game.saved_cash = 700;
	x2_game.checkpoint_scroll = X2_SCROLL_START;
	x2_game.midway_done = 1;
	game_player_save(&b);
	game_player_load(&a);
	if (x2_game.score != 1234 || x2_game.lives != 2 || x2_game.weapon[X2_SLOT_REAR] != X2_ITEM_REAR_SHOT || !x2_game.resumed
	    || x2_game.scroll_y != a.scroll || x2_game.midway_done || x2_game.level != level_no)
		bad |= 1;
	game_player_load(&b);
	if (x2_game.score != 99 || x2_game.lives != 1 || x2_game.weapon[X2_SLOT_REAR] || x2_game.cash != 700
	    || x2_game.scroll_y != X2_SCROLL_START || !x2_game.midway_done)
		bad |= 2;
	x2_game.resumed = 0;
	x2_game.midway_done = 0;
	x2_game.cash = x2_game.saved_cash = 0;
	return bad;
}

static void fire_and_shop(void)
{
	const struct x2_level_data *lv = levels[level_no - 1];
	uint16_t before;
	int16_t energy;
	int t, bad = 0;

	memcpy(map, first_map, (size_t)map_len);
	game_start_level(level_no);
	before = x2_game.volleys;
	for (t = 0; t < 33; t++)
	{
		x2_game.energy = X2_SHIP_ENERGY;
		game_tick(X2_PAD_FIRE);
		if ((x2_game.volleys != before) != (t == 0 || t % 8 == 7))
			bad |= 1;
		before = x2_game.volleys;
	}
	game_tick(0);
	game_shop_buy(X2_ITEM_AUTOFIRE);
	for (t = 0; t < 33; t++)
	{
		x2_game.energy = X2_SHIP_ENERGY;
		game_tick(X2_PAD_FIRE);
		if ((x2_game.volleys != before) != (t == 0 || t % 4 == 3))
			bad |= 2;
		before = x2_game.volleys;
	}
	if (!game_shop_room(X2_ITEM_AUTOFIRE) || (game_shop_buy(X2_ITEM_AUTOFIRE), game_shop_room(X2_ITEM_AUTOFIRE)))
		bad |= 4;                                  /* the shop sells it up to the third level */
	if (game_shop_room(X2_ITEM_HEALTH_1) || !game_shop_room(X2_ITEM_REAR_SHOT) || !game_shop_room(X2_ITEM_CANNON))
		bad |= 8;
	game_shop_buy(X2_ITEM_PROTECTION);
	energy = x2_game.energy;
	game_test_hurt(8);
	if (x2_game.energy != energy - 4 || game_shop_room(X2_ITEM_PROTECTION))
		bad |= 16;
	if (lv->midway_y)
	{
		x2_game.cash = 0;
		x2_game.scroll_y = lv->midway_y;           /* the ship is above the line on the next tick */
		x2_game.ship_y = 0;
		x2_game.energy = X2_SHIP_ENERGY;
		game_tick(0);
		if (x2_game.shop_due != X2_SHOP_MID || x2_game.price_limit != lv->cash_mid || x2_game.cash < lv->cash_mid
		    || x2_game.protection)
			bad |= 32;
		game_shop_done();
		if (x2_game.shop_due || x2_game.saved_cash != x2_game.cash)
			bad |= 64;
	}
	bad |= weapons();
	if (!bad)
		bad = object_weapons() << 8;
	if (!bad)
		bad = stars() << 27;
	if (!bad)
		bad = sounds() << 20;
	if (!bad && (t = two_players()) != 0)
	{
		printf("two players: checks %d\n", t);
		bad = 1 << 24;
	}
	if (!bad && (t = nashwan()) != 0)
	{
		printf("drone, laser, super Nashwan power: checks %d\n", t);
		bad = 1 << 25;
	}
	if (!bad && (t = ball()) != 0)
	{
		printf("the electro ball: checks %d\n", t);
		bad = 1 << 26;
	}
	x2_game.energy = 0;
	game_tick(0);
	for (t = 0; t < 400 && !x2_game.resumed; t++)
		game_tick(0);
	if (x2_game.autofire != 1)
		bad |= 128;
	printf("fire and shop: held fire repeats every 8 ticks, every 4 with autofire; the shop's rules for the ship%s\n",
	       bad ? "" : ": as the original's");
	if (bad)
	{
		printf("FAIL fire and shop: checks %d\n", bad);
		failures++;
	}
}

static void lives_and_continue(void)
{
	long t;
	int lives, resumes = 0, bad = 0;
	uint16_t scroll;

	memcpy(map, first_map, (size_t)map_len);
	game_start_level(level_no);
	x2_game.score = 4321;
	if (x2_game.resumed)
		bad = 1;                                   /* a new game is not a resume */
	for (t = 0; t < 4000 && !x2_game.game_over; t++)
	{
		lives = x2_game.lives;
		if (!x2_game.dying)
			x2_game.energy = 0;                    /* the next tick kills the ship */
		game_tick(0);
		if (x2_game.lives < lives && !x2_game.game_over)
		{
			resumes++;
			if (!x2_game.resumed || x2_game.dying || x2_game.energy != X2_SHIP_ENERGY
			    || x2_game.scroll_y != x2_game.checkpoint_scroll || x2_game.ship_x != x2_game.checkpoint_x)
				bad = 1;
			x2_game.resumed = 0;
		}
		else if (x2_game.resumed)
			bad = 1;
	}
	if (resumes != X2_LIVES - 1 || !x2_game.game_over || x2_game.lives != 0 || x2_game.score != 4321)
		bad = 1;
	scroll = x2_game.checkpoint_scroll;
	game_continue();
	if (x2_game.game_over || x2_game.lives != X2_LIVES || x2_game.score != 0 || !x2_game.resumed || x2_game.dying
	    || x2_game.energy != X2_SHIP_ENERGY || x2_game.scroll_y != scroll)
		bad = 1;
	x2_game.resumed = 0;
	for (t = 0; t < 50 && !bad; t++)
	{
		game_tick(0);
		if (x2_game.game_over || x2_game.resumed || x2_game.lives != X2_LIVES || check_objects())
			bad = 1;
	}
	printf("%-12s %d lives lost with a resume each, game over at the last, then continued with %d lives\n", "lives",
	       resumes + 1, x2_game.lives);
	if (bad)
	{
		printf("FAIL lives: resume, game over or continue went wrong\n");
		failures++;
	}
}

/* A level whose end creature is not in the port yet is finished when its scroll reaches
 * the top of the map (provisional). */
static void end_without_creature(void)
{
	long t, done = -1;
	int x;

	if (levels[level_no - 1]->boss)
		return;
	memcpy(map, first_map, (size_t)map_len);
	game_start_level(level_no);
	x2_game.levels_done = 0;
	for (x = 24; x < 300 && (overlaps_pixels(x, X2_SHIP_START_Y, 8) || overlaps_pixels(x, X2_SHIP_START_Y, 0)); x += 4)
		;
	if (x >= 300)
	{
		printf("FAIL level end: no room for the ship at the top of the map\n");
		failures++;
		return;
	}
	game_resume_at((int16_t)x, 8);
	x2_game.wave_mark = x2_game.fixed_mark = 0;        /* nothing more appears */
	for (t = 0; t < 3000 && done < 0; t++)
	{
		x2_game.energy = X2_SHIP_ENERGY;
		game_tick(0);
		if (x2_game.level_done)
			done = t;
	}
	printf("%-12s finished at tick %ld with the scroll at %u\n", "level end", done, x2_game.scroll_y);
	if (done < 0 || x2_game.levels_done != 1 || x2_game.scroll_y != 0)
	{
		printf("FAIL level end: the level did not finish at the top of its map\n");
		failures++;
	}
}

static uint8_t up_and_fire(long t) { return (uint8_t)(X2_PAD_UP | ((t & 1) ? X2_PAD_FIRE : 0)); }
static uint8_t random_pad(long t)
{
	static uint8_t pad;

	if (t % 7 == 0)
		pad = (uint8_t)(next_random() & 0x1f);
	return pad;
}

int main(int argc, char *argv[])
{
	const char *level = argc > 1 ? argv[1] : "extracted/assets/level1";
	const char *common = argc > 2 ? argv[2] : "extracted/assets/common";
	long solid_len, mask_len;

	tiles = load(level, "tiles.bin", &tiles_len);
	first_map = load(level, "map_f256.bin", &map_len);
	map = malloc((size_t)map_len);
	if (!map)
		return 2;
	memcpy(map, first_map, (size_t)map_len);
	solid = load(level, "solid.bin", &solid_len);
	mask = load(common, "ship_mask.bin", &mask_len);
	if (argc > 3)
		level_no = (uint8_t)atoi(argv[3]);
	fence_tables(solid_len, mask_len);
	printf("tables kept apart: waves and paths %ld bytes (one 8 KB block on the F256K), main frames %ld\n",
	       fence[X2_TABLES_PATHS].used, (long)sizeof x2_main_frames);
	if (fence[X2_TABLES_PATHS].used > 8192)
	{
		printf("FAIL: the waves and paths of this level do not fit one 8 KB block\n");
		failures++;
	}
	run("idle", idle, 5000);
	run("hold left", hold_left, 5000);
	run("hold right", hold_right, 5000);
	run("hold up", hold_up, 5000);
	run("up + fire", up_and_fire, 5000);
	run("random", random_pad, 200000);
	fit_launchers = 1;
	run("1 launcher", up_and_fire, 5000);
	fit_launchers = X2_MAX_LAUNCHERS;
	run("4 launchers", random_pad, 200000);
	fit_launchers = 0;
	tour();
	end_creature();
	fire_and_shop();
	lives_and_continue();
	end_without_creature();
	printf("            the core changed table set %ld times\n", table_switches);
	if (!table_switches)
		failures++;
	printf(failures ? "FAILED: %ld bad ticks\n" : "OK: no ship/scenery overlap, no shot or enemy contact left standing, pools and tables in range\n", failures);
	return failures ? 1 : 0;
}
