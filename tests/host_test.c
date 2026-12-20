/* Host test for the portable core: drives the ship through level maps and checks, with
 * checks that share no code with the game's collision routines, that
 *   - the ship silhouette never overlaps a solid background pixel,
 *   - no shot is left inside an enemy's box and no enemy's box is left on the ship's,
 *   - enemies, bullets and their flight-path scripts stay inside their tables and pools.
 *
 *   make test            (needs ./extracted/assets from tools/export_assets.py)
 */
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "../src/game.h"
#include "../src/platform.h"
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
void    plat_init(void) {}
void    plat_load_level(uint8_t level) { (void)level; }
void    plat_wait_frames(uint8_t frames) { (void)frames; }
uint8_t plat_read_pad(void) { return 0; }
void    plat_set_scroll(uint16_t y) { (void)y; }
void    plat_show_sprite(uint8_t s, uint16_t f, int16_t x, int16_t y) { (void)s; (void)f; (void)x; (void)y; }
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
void plat_show_status(int16_t energy, uint32_t score, uint8_t lives, uint32_t cash) { (void)energy; (void)score; (void)lives; (void)cash; }
const uint8_t *plat_tile_solid(uint16_t tile) { return solid + (long)tile * 32; }
const uint8_t *plat_ship_mask(void) { return mask; }
const struct x2_level_data *plat_level_data(uint8_t level) { return levels[level - 1]; }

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
static uint8_t level_no = 1;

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
	frame_box(sh->frame, sh->x, sh->y, own);
	return own[2] >= box[0] && own[0] <= box[2] && own[3] >= box[1] && own[1] <= box[3];
}


static const char *check_objects(void)
{
	const struct x2_level_data *lv = levels[level_no - 1];
	int ship[4], box[4], i, j, n = 0;

	frame_box(x2_ship_frames[x2_game.bank + X2_BANK_MAX], x2_game.ship_x, x2_game.ship_y, ship);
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
	if (x2_game.gun_level > X2_WEAPON_MAX || (x2_game.rear_level > X2_WEAPON_MAX && x2_game.rear_level != X2_NO_WEAPON)
	    || x2_game.speedup > 2 || x2_game.launchers > X2_MAX_LAUNCHERS)
		return "a weapon or the speed is beyond its top level";
	for (i = 0; i < X2_MAX_LAUNCHERS; i++)
		if (x2_game.launch_step[i] >= X2_LAUNCH_STEPS || (i >= x2_game.launchers && x2_game.launch_step[i]))
			return "a side launcher is in a state it cannot have";
	for (i = 0; i < X2_MAX_SHOTS; i++)
		if (x2_game.shots[i].active && x2_game.shots[i].kind == X2_SHOT_MISSILE)
		{
			missiles_seen++;
			if (!x2_game.launchers || x2_game.shots[i].damage != X2_MISSILE_DAMAGE || x2_game.shots[i].dx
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
	x2_game.launchers = x2_game.saved_launchers = fit_launchers;   /* as if collected before the first restart point */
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
	printf("            worm parts checked %ld, missiles %ld; collected %u things; launchers %u; at the end: cash %lu, gun level %u, rear shot %s, speed-ups %u, score %lu\n",
	       parts_seen, missiles_seen, x2_game.collected, x2_game.launchers, (unsigned long)x2_game.cash, x2_game.gun_level,
	       x2_game.rear_level == X2_NO_WEAPON ? "no" : "yes", x2_game.speedup, (unsigned long)x2_game.score);
}

static uint8_t hold_left(long t) { (void)t; return X2_PAD_LEFT; }
static uint8_t hold_right(long t) { (void)t; return X2_PAD_RIGHT; }
static uint8_t hold_up(long t) { (void)t; return X2_PAD_UP; }
static uint8_t idle(long t) { (void)t; return 0; }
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

	tiles = load(level, "tiles.bin", &tiles_len);
	first_map = load(level, "map_f256.bin", &map_len);
	map = malloc((size_t)map_len);
	if (!map)
		return 2;
	memcpy(map, first_map, (size_t)map_len);
	solid = load(level, "solid.bin", NULL);
	mask = load(common, "ship_mask.bin", NULL);
	if (argc > 3)
		level_no = (uint8_t)atoi(argv[3]);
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
	printf(failures ? "FAILED: %ld bad ticks\n" : "OK: no ship/scenery overlap, no shot or enemy contact left standing, pools and tables in range\n", failures);
	return failures ? 1 : 0;
}
