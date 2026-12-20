/* Host test for the portable core: drives the ship through level maps and checks, with
 * a check that shares no code or data with the game's collision routine, that the ship
 * silhouette never overlaps a solid background pixel.
 *
 *   make test            (needs ./extracted/assets from tools/export_assets.py)
 */
#include <stdio.h>
#include <stdlib.h>

#include "../src/game.h"
#include "../src/platform.h"
#include "../src/x2_formats.h"

static unsigned char *tiles, *map, *solid, *mask;
static long tiles_len;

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
const uint8_t *plat_tile_solid(uint16_t tile) { return solid + (long)tile * 32; }
const uint8_t *plat_ship_mask(void) { return mask; }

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

static long failures, blocked_moves, held_scrolls, pushed;

static void run(const char *name, uint8_t (*input)(long tick), long ticks)
{
	long t;

	game_start_level(1);
	if (overlaps_pixels(x2_game.ship_x, x2_game.ship_y, x2_game.scroll_y))
	{
		printf("FAIL %s: start position is inside scenery\n", name);
		failures++;
	}
	for (t = 0; t < ticks; t++)
	{
		uint8_t pad = input(t);
		int16_t ox = x2_game.ship_x, oy = x2_game.ship_y;
		uint16_t os = x2_game.scroll_y;

		game_tick(pad);
		if ((pad & (X2_PAD_LEFT | X2_PAD_RIGHT)) && x2_game.ship_x == ox
		    && ox > X2_SHIP_MIN_X && ox < X2_SHIP_MAX_X)
			blocked_moves++;
		if (os > 0 && x2_game.scroll_y == os)
			held_scrolls++;
		if (!(pad & (X2_PAD_UP | X2_PAD_DOWN)) && x2_game.ship_y > oy)
			pushed++;
		if (overlaps_pixels(x2_game.ship_x, x2_game.ship_y, x2_game.scroll_y))
		{
			if (failures < 5)
				printf("FAIL %s: tick %ld ship (%d,%d) scroll %u overlaps scenery\n", name, t,
				       x2_game.ship_x, x2_game.ship_y, x2_game.scroll_y);
			failures++;
		}
	}
	printf("%-12s %6ld ticks: ship (%3d,%3d) scroll %4u\n", name, ticks, x2_game.ship_x, x2_game.ship_y,
	       x2_game.scroll_y);
}

static uint8_t hold_left(long t) { (void)t; return X2_PAD_LEFT; }
static uint8_t hold_right(long t) { (void)t; return X2_PAD_RIGHT; }
static uint8_t hold_up(long t) { (void)t; return X2_PAD_UP; }
static uint8_t idle(long t) { (void)t; return 0; }
static uint8_t random_pad(long t)
{
	static uint8_t pad;

	if (t % 7 == 0)
		pad = (uint8_t)(next_random() & 0x0f);
	return pad;
}

int main(int argc, char *argv[])
{
	const char *level = argc > 1 ? argv[1] : "extracted/assets/level1";
	const char *common = argc > 2 ? argv[2] : "extracted/assets/common";

	tiles = load(level, "tiles.bin", &tiles_len);
	map = load(level, "map_f256.bin", NULL);
	solid = load(level, "solid.bin", NULL);
	mask = load(common, "ship_mask.bin", NULL);
	run("idle", idle, 5000);
	run("hold left", hold_left, 5000);
	run("hold right", hold_right, 5000);
	run("hold up", hold_up, 5000);
	run("random", random_pad, 200000);
	printf("sideways moves blocked by scenery: %ld, ticks the scroll waited: %ld, ticks the ship was pushed down: %ld\n",
	       blocked_moves, held_scrolls, pushed);
	printf(failures ? "FAILED: %ld overlaps\n" : "OK: the ship never overlapped a solid pixel\n", failures);
	return failures ? 1 : 0;
}
