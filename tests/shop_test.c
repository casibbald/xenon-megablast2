/* Host test for the shop (src/shop.c with the game's own dealings in src/game.c).
 *
 * The shop is run with a script at the stick: things are sold and bought, and after
 * every step what the game has and what the shop offers is checked against the
 * original's rules ($10B18, $11024, $1147E ...).  Every text is typed again by a second
 * routine written from the original ($122D0, $12384) - on the original program's own
 * font, with its eight rows ORed in - and the window he talks in has to match it.  On
 * every frame the parts of the screen that never change must still be the picture that
 * was loaded, and nothing may be written outside the picture and the shop's work space.
 *
 *   make test      (needs ./extracted/assets/shop and ./extracted/bin from the tools)
 */
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#define X2_TEST_SHOP
#include "../src/shop.c"

#define MEM_SIZE   0x80000L
#define PIC_BYTES  (320L * 200)
#define MAIN_BASE  0x400L
#define FONT       0x1F412L
#define WINDOW_LEN (96L * 96)
#define SCRATCH    (X2_SHOP_CELLS32 + (uint32_t)(X2_SHOP_HAND_CELL + 3) * 1024)

static unsigned char mem[MEM_SIZE], loaded[PIC_BYTES], fixed[PIC_BYTES], said[68][96];
static unsigned char *program;
static long program_size, failures, frames, copies;
static const char *script;
static int waiting, held, shown, said_col, said_y, said_frames, checks_done;
static struct { uint32_t cell; int size, x, y; } sprite[64];
static const uint8_t *colours;
static char log_text[4096];

static void fail(const char *what)
{
	if (failures < 25)
		printf("FAIL frame %ld: %s\n", frames, what);
	failures++;
}

static void expect(const char *what, long got, long want)
{
	checks_done++;
	if (got != want)
	{
		if (failures < 25)
			printf("FAIL frame %ld: %s is %ld, not %ld\n", frames, what, got, want);
		failures++;
	}
}

/* ---- what game.c needs of a platform: nothing of it is used here ---- */
void plat_load_level(uint8_t level) { (void)level; }
static long fx_asked[X2_FX_COUNT];
void sound_effect(uint8_t fx, uint8_t voice) { (void)voice; fx_asked[fx]++; }
uint8_t sound_effect_asked(uint8_t voice) { (void)voice; return 0xff; }
uint8_t sound_effects_idle(void) { return 1; }
const struct x2_level_data *plat_level_data(uint8_t level) { (void)level; return NULL; }
uint16_t plat_map_tile(uint8_t col, uint16_t row) { (void)col; (void)row; return 0; }
void plat_set_map_tile(uint8_t col, uint16_t row, uint16_t tile) { (void)col; (void)row; (void)tile; }
void plat_set_block_tile(uint8_t cell, uint16_t tile) { (void)cell; (void)tile; }
const uint8_t *plat_ship_mask(void) { return NULL; }
const uint8_t *plat_tile_solid(uint16_t tile) { (void)tile; return NULL; }
void plat_tables(uint8_t set) { (void)set; }

/* ---- the picture ---- */
static int writable(uint32_t to, long n)
{
	long at = (long)to;

	return at + n <= PIC_BYTES || (at >= (long)X2_SHOP_WINDOW_ADDR && at + n <= (long)X2_SHOP_WINDOW_ADDR + WINDOW_LEN)
	       || (at >= (long)SCRATCH && at + n <= (long)SCRATCH + 1024);
}

void plat_pic_copy(uint32_t from, uint32_t to, uint16_t width, uint16_t height, uint16_t from_stride, uint16_t to_stride)
{
	uint16_t y;

	copies++;
	if (!width || !height)
		fail("a copy of nothing");
	for (y = 0; y < height; y++, from += from_stride, to += to_stride)
	{
		if (from + width > MEM_SIZE || !writable(to, width))
		{
			fail("a copy outside the picture and the shop's work space");
			return;
		}
		memmove(mem + to, mem + from, width);
	}
}

void plat_pic_fill(uint32_t to, uint16_t width, uint16_t height, uint16_t stride)
{
	uint16_t y;

	copies++;
	for (y = 0; y < height; y++, to += stride)
	{
		if (!writable(to, width))
		{
			fail("a fill outside the picture and the shop's work space");
			return;
		}
		memset(mem + to, 0, width);
	}
}

uint8_t plat_pic_peek(uint32_t at) { return at < MEM_SIZE ? mem[at] : 0; }
void plat_pic_poke(uint32_t at, uint8_t value) { if (at < PIC_BYTES) mem[at] = value; else fail("a poke outside the picture"); }
void plat_front_colours(const uint8_t *rgb, uint8_t lift) { colours = rgb; if (lift) fail("colours lifted"); }
void plat_shop_show(uint8_t on) { shown = on; }

void plat_shop_sprite(uint8_t n, uint32_t cell, uint8_t size, int16_t x, int16_t y)
{
	if (n >= 64 || (size != 0 && size != 16 && size != 32))
	{
		fail("a sprite that cannot be");
		return;
	}
	if (size && (cell < X2_SHOP_CELLS16 || cell + (long)size * size > MEM_SIZE || x < 0 || y < -32 || x + size > 320))
		fail("a sprite outside the screen or the cells");
	sprite[n].cell = cell;
	sprite[n].size = size;
	sprite[n].x = x;
	sprite[n].y = y;
}

/* ---- the stick: a script, a step of it whenever the shop waits for the stick.
 * l r u d f; a digit runs that check first. ---- */
static void check(int n);

uint8_t plat_read_pad(void)
{
	char c;

	if (held)                                /* let go between two steps */
	{
		held = waiting = 0;
		return 0;
	}
	if (!waiting || !script)
		return 0;
	waiting = 0;
	while (*script >= '0' && *script <= '9')
		check(*script++ - '0');
	c = *script;
	if (!c)
	{
		fail("the script ran out while the shop was still open"); printf("%s\n", log_text);
		exit(1);
	}
	script++;
	held = 1;
	return c == 'l' ? X2_PAD_LEFT : c == 'r' ? X2_PAD_RIGHT : c == 'u' ? X2_PAD_UP : c == 'd' ? X2_PAD_DOWN : X2_PAD_FIRE;
}

/* ---- the original's way of typing ($122D0, $12384), on its own font ---- */
static void ref_hush(void)
{
	memset(said, 0, sizeof said);
	said_col = 55;
	said_y = 118;
}

static void ref_char(int c)
{
	const unsigned char *g = program + FONT - MAIN_BASE + (c - 32) * 32;
	int r, b, p, x = said_col * 4 - 215, y = said_y - 114;

	for (r = 0; r < 8; r++, g += 4)
		for (b = 0; b < 4; b++)              /* the left four of the eight pixels: an odd column is drawn shifted by four */
		{
			p = ((g[0] >> (7 - b)) & 1) | (((g[1] >> (7 - b)) & 1) << 1) | (((g[2] >> (7 - b)) & 1) << 2) | (((g[3] >> (7 - b)) & 1) << 3);
			if (y + r >= 0 && y + r < 68 && x + b >= 0 && x + b < 96)
				said[y + r][x + b] |= (unsigned char)p;
			else if (p)
				fail("a text runs out of his window");
		}
	said_col++;
	if (said_col & 1)                        /* $1231A: a frame after every second character */
		said_frames++;
}

static void ref_say(const char *t)
{
	int n;

	for (;;)
	{
		for (n = 0; t[n] && t[n] != ' ' && t[n] != '\r'; n++)
			;
		if (said_col + n > 0x4b)
		{
			said_col = 55;
			said_y += 7;
		}
		for (;;)
		{
			if (!*t)
				return;
			if (*t == ' ')
			{
				said_col++;
				t++;
				for (;;)
				{
					if (!*t)
						return;
					if (*t != ' ')
						break;
					said_col++;
					t++;
				}
				break;
			}
			if (*t == '\r')
			{
				said_col = 55;
				said_y += 7;
				t++;
				break;
			}
			ref_char(*t++);
		}
	}
}

static void ref_number(int n)
{
	if (n >= 10)
		ref_number(n / 10);
	ref_char('0' + n % 10);
}

static void said_check(void)
{
	int x, y;

	for (y = 0; y < 68; y++)
		for (x = 0; x < 96; x++)
			if (mem[(114 + y) * 320 + 215 + x] != said[y][x])
			{
				if (failures < 25)
					printf("FAIL frame %ld: the window he talks in differs from the original's at (%d, %d): %d, not %d\n", frames,
					       215 + x, 114 + y, mem[(114 + y) * 320 + 215 + x], said[y][x]);
				failures++;
				return;
			}
}

static long dark_frames, spot_frames;
static int frames_since, typing, numbers[8], number_count, phase, phases[8], phase_count, first_text;

void test_shop(uint8_t what, uint8_t a, int16_t x)
{
	const char *t;
	long i;

	switch (what)
	{
	case X2_SH_HUSH:
		if (sh_shut == 0)
			said_check();
		ref_hush();
		break;
	case X2_SH_SAY:
		if (sh_shut == 0)
			said_check();                    /* what was typed before is all there */
		t = (const char *)mem + X2_SHOP_STRINGS
		    + (a >= 0xc0 ? (a - 0xc0 < 4 ? x2_shop_advice[(x2_game.level - 1) * 4 + a - 0xc0] : x2_shop_texts[X2_SHOP_TEXT_ENOUGH])
		       : a >= 0x80 ? x2_shop_names[a - 0x80 - 1] : x2_shop_texts[a]);
		ref_say(t);
		if (strlen(log_text) + strlen(t) + 4 < sizeof log_text)
		{
			strcat(log_text, "[");
			strcat(log_text, t);
			strcat(log_text, "]");
		}
		typing = 1;
		break;
	case X2_SH_NUMBER:
		said_check();
		ref_number(x);
		if (number_count < 8)
			numbers[number_count++] = x;
		sprintf(log_text + strlen(log_text), "%d", x);
		break;
	case X2_SH_PHASE:
		phase = a;
		if (a == 1)
			first_text = said_frames;
		if (phase_count < 8)
			phases[phase_count++] = (int)frames;
		break;
	case X2_SH_CHOOSE:
		if (typing)
		{
			said_check();
			typing = 0;
		}
		if (!a && !sh_fire)
			waiting = 1;
		break;
	case X2_SH_FRAME:
		frames++;
		frames_since++;
		if (shown != 1)
			fail("a frame without the shop on show");
		if (colours == x2_shop_end_palette)  /* $108C4: dark, with at most the spot in the middle */
		{
			long lit = 0;

			for (i = 0; i < PIC_BYTES; i++)
				lit += mem[i] != 0;
			dark_frames++;
			spot_frames += lit == 12 && mem[100 * 320 + 172] == 5 && mem[100 * 320 + 173] == 7 && mem[101 * 320 + 172] == 7
			               && mem[102 * 320 + 175] == 5;
			if (lit != 0 && lit != 12)
				fail("the dark screen has something else on it than the spot");
			for (i = 0; i < 64; i++)
				if (sprite[i].size)
					fail("a sprite on the dark screen");
			break;
		}
		for (i = 0; i < PIC_BYTES; i++)
			if (fixed[i] && mem[i] != loaded[i])
			{
				if (failures < 25)
					printf("FAIL frame %ld: the screen changed where nothing moves, at (%ld, %ld)\n", frames, i % 320, i / 320);
				failures++;
				break;
			}
		for (i = 0; i < SH_SLOTS; i++)       /* a monitor that is on has its picture over it, the others nothing */
			if ((sprite[i].size != 0) != (sh_tv[i].on == 1))
			{
				fail("a monitor's picture does not go with what the monitor shows");
				break;
			}
		break;
	}
}

/* X2_SHOP_DUMP=dir: the screen of every 20th frame as dir/shopNNNN.ppm, sprites and all. */
static void dump(void)
{
	static const int level[8] = {0, 36, 73, 109, 146, 182, 219, 255};
	const char *dir = getenv("X2_SHOP_DUMP");
	static unsigned char out[PIC_BYTES];
	char path[512];
	FILE *f;
	long i;
	int n, x, y, p;

	if (!dir || frames % 20 || !colours)
		return;
	memcpy(out, mem, PIC_BYTES);
	for (n = 63; n >= 0; n--)
		for (y = 0; y < sprite[n].size; y++)
			for (x = 0; x < sprite[n].size; x++)
				if ((p = mem[sprite[n].cell + y * sprite[n].size + x]) != 0 && sprite[n].y + y >= 0 && sprite[n].y + y < 200)
					out[(sprite[n].y + y) * 320 + sprite[n].x + x] = (unsigned char)(p & 15);
	snprintf(path, sizeof path, "%s/shop%04ld.ppm", dir, frames);
	f = fopen(path, "wb");
	if (!f)
		return;
	fprintf(f, "P6 320 200 255\n");
	for (i = 0; i < PIC_BYTES; i++)
	{
		fputc(level[colours[out[i] * 3]], f);
		fputc(level[colours[out[i] * 3 + 1]], f);
		fputc(level[colours[out[i] * 3 + 2]], f);
	}
	fclose(f);
}

void plat_wait_frames(uint8_t n)
{
	if (n != X2_FRAMES_PER_TICK)
		fail("a frame of another length");
	dump();
}

/* ---- files ---- */
static void read_file(const char *path, unsigned char *to, long want)
{
	FILE *f = fopen(path, "rb");

	if (!f || fread(to, 1, (size_t)want, f) != (size_t)want)
	{
		fprintf(stderr, "cannot read %ld bytes of %s (run tools/extract.py and tools/export_assets.py first)\n", want, path);
		exit(2);
	}
	fclose(f);
}

static void load(const char *dir, const char *bin)
{
	char path[512];
	unsigned char head[8];
	uint32_t at, n;
	FILE *f;

	memset(mem, 0, sizeof mem);
	snprintf(path, sizeof path, "%s/picture.bin", dir);
	read_file(path, mem, PIC_BYTES);
	memcpy(loaded, mem, PIC_BYTES);
	snprintf(path, sizeof path, "%s/pieces.bin", dir);
	f = fopen(path, "rb");
	while (f && fread(head, 1, 8, f) == 8)
	{
		at = head[0] | head[1] << 8 | (uint32_t)head[2] << 16;
		n = head[4] | head[5] << 8 | (uint32_t)head[6] << 16;
		if (at + n > MEM_SIZE || fread(mem + at, 1, n, f) != n)
		{
			fprintf(stderr, "%s is damaged\n", path);
			exit(2);
		}
	}
	if (!f)
	{
		fprintf(stderr, "cannot read %s\n", path);
		exit(2);
	}
	fclose(f);
	if (!program)
	{
		snprintf(path, sizeof path, "%s/main_00400.bin", bin);
		f = fopen(path, "rb");
		if (!f || fseek(f, 0, SEEK_END) || (program_size = ftell(f)) < FONT || fseek(f, 0, SEEK_SET)
		    || !(program = malloc((size_t)program_size)) || fread(program, 1, (size_t)program_size, f) != (size_t)program_size)
		{
			fprintf(stderr, "cannot read %s\n", path);
			exit(2);
		}
		fclose(f);
	}
}

static void moves(int x, int y, int w, int h)
{
	int r;

	for (r = 0; r < h; r++)
		memset(fixed + (y + r) * 320 + x, 0, (size_t)w);
}

/* ---- the checks the scripts call ---- */
static int items_of(const int *want)
{
	int i;

	for (i = 0; i < SH_SLOTS; i++)
		if (sh_tv[i].item != want[i])
			return i + 1;
	return 0;
}

static uint32_t cash_before;
static int which;

static void check(int n)
{
	static const int carried[SH_SLOTS] = {15, 15, 8};    /* in the order of the ship's places */
	/* level 1's shop half-way sells nothing dearer than 600, whatever the cash ($7D36) */
	static const int goods[SH_SLOTS] = {2, 3, 4, 5, 26, 26, 26, 26, 26, 26, 26, 26, 26, 26, 26, 26, 26, 26, 26, 26};
	static const int page2[SH_SLOTS] = {21, 22, 23, 24, 26, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 27};
	int i;

	if (which == 1)                          /* level 1, half-way: selling */
		switch (n)
		{
		case 0:
			expect("the first monitor that differs from what the ship carries", items_of(carried), 0);
			expect("selling", sh_selling, 1);
			expect("eyes open", sh_asleep, 0);
			cash_before = x2_game.cash;
			break;
		case 1:                              /* asked about the rear shot, power 2 */
			expect("offer for a rear shot of the second power", sh_offer, (1000 + 2000) / 2);
			expect("frames of working it out", frames_since > 8 + 27 + 12, 1);
			expect("hand gone", sprite[SH_HAND].size, 0);
			expect("cash while only asked", (long)x2_game.cash, (long)cash_before);
			break;
		case 2:                              /* sold */
			expect("cash after the sale", (long)x2_game.cash, (long)cash_before + 1500);
			expect("rear shot gone", x2_game.weapon[X2_SLOT_REAR], 0);
			expect("its monitor empty", sh_tv[2].item, 0);
			expect("no offer left", sh_offer, -1);
			break;
		case 3:                              /* a cannon asked about; next the SELL button */
			expect("offer for a cannon", sh_offer, 2000);
			expect("the mark on the second monitor", sh_row * 10 + sh_col, 1);
			break;
		case 4:
			expect("cash after two sales", (long)x2_game.cash, (long)cash_before + 3500);
			expect("cannons left", (x2_game.weapon[1] != 0) + (x2_game.weapon[2] != 0), 1);
			break;
		case 5:                              /* buying */
			expect("the first monitor that differs from the goods", items_of(goods), 0);
			expect("buying", sh_selling, 0);
			cash_before = x2_game.cash;
			break;
		case 6:
			expect("price of advice", sh_offer, 200);
			break;
		case 7:
			expect("cash after advice", (long)x2_game.cash, (long)cash_before - 200);
			expect("advice given", x2_game.advice[0], 1);
			expect("no more winking", sh_wink, 0);
			break;
		case 8:                              /* health with a full ship: no room, nothing paid */
			expect("cash when there is no room", (long)x2_game.cash, (long)cash_before - 200);
			expect("energy", x2_game.energy, X2_SHIP_ENERGY);
			x2_game.energy = 15;
			break;
		case 9:
			expect("cash after health", (long)x2_game.cash, (long)cash_before - 700);
			expect("energy after 20 more", x2_game.energy, 35);
			break;
		}
	else if (which == 2)                     /* more to buy: speed, cannon, the pages */
		switch (n)
		{
		case 0:
			expect("the more sign", sh_tv[19].item, X2_SHOP_MORE);
			break;
		case 1:
			expect("the first monitor that differs from the second page", items_of(page2), 0);
			expect("page", sh_page, 19);
			break;
		case 2:
			expect("lives after an extra one", x2_game.lives, 4);
			expect("cash after it", (long)x2_game.cash, 20000L - 6000);
			break;
		case 3:
			expect("protection", x2_game.protection, 1);
			break;
		case 4:
			expect("the first page again", sh_page * 100 + sh_tv[0].item, 2);
			break;
		case 5:
			expect("speed after two", x2_game.speedup, 2);
			cash_before = x2_game.cash;
			break;
		case 6:
			expect("a third speed-up not paid for", (long)x2_game.cash, (long)cash_before);
			break;
		case 7:
			expect("autofire", x2_game.autofire, 2);
			expect("power: the gun first", x2_game.power[X2_SLOT_NOSE] * 10 + x2_game.power[X2_SLOT_REAR], 10 + 0);
			expect("cannons", x2_game.weapon[X2_SLOT_SIDE], X2_ITEM_CANNON);
			for (i = 0; i < SH_SLOTS - 1; i++)
				if (sh_tv[i].item && sh_tv[i].item <= X2_SHOP_ITEMS && x2_shop_prices[sh_tv[i].item - 1] > x2_game.cash)
					fail("something on offer that the cash does not reach");
			break;
		}
}

static void start(int level, uint32_t cash, uint16_t limit)
{
	memset(&x2_game, 0, sizeof x2_game);
	memset(sprite, 0, sizeof sprite);
	x2_game.level = (uint8_t)level;
	x2_game.lives = 3;
	x2_game.energy = X2_SHIP_ENERGY;
	x2_game.weapon[X2_SLOT_NOSE] = X2_ITEM_FORWARD;
	x2_game.autofire = 1;
	x2_game.cash = cash;
	x2_game.price_limit = limit;
	x2_game.shop_due = X2_SHOP_MID;
	frames_since = number_count = phase_count = said_frames = 0;
	log_text[0] = 0;
	shown = waiting = held = 0;
	ref_hush();
}

int main(int argc, char *argv[])
{
	const char *dir = argc > 1 ? argv[1] : "extracted/assets/shop", *bin = argc > 2 ? argv[2] : "extracted/bin";
	long first;
	int i;

	memset(fixed, 1, sizeof fixed);
	for (i = 0; i < SH_SLOTS; i++)
	{
		moves(4 + 41 * (i % 5), 4 + 41 * (i / 5), 32, 28);      /* a monitor's screen */
		moves(4 + 41 * (i % 5) + 8, 4 + 41 * (i / 5) + 28, 17, 9);   /* the mark under it */
	}
	moves(4, 168, 32, 28);                   /* the buttons */
	moves(45, 168, 32, 28);
	moves(136, 172, 56, 8);                  /* the cash */
	moves(215, 9, 96, 96);                   /* his window */
	moves(215, 114, 96, 68);                 /* the one he talks in */
	for (i = 0; i < 3; i++)                  /* the rollers */
	{
		moves(223 + 32 * i, 0, 16, 9);
		moves(223 + 32 * i, 105, 16, 9);
	}

	printf("shop, level 1 half-way: a rear shot and a cannon sold, advice and health bought\n");
	load(dir, bin);
	start(1, 1000, 600);
	x2_game.power[X2_SLOT_NOSE] = 1;
	x2_game.weapon[X2_SLOT_REAR] = X2_ITEM_REAR_SHOT;
	x2_game.power[X2_SLOT_REAR] = 1;
	x2_game.weapon[1] = x2_game.weapon[2] = X2_ITEM_CANNON;
	which = 1;
	/* sell: right twice to the rear shot, ask, sell it; left to a cannon, ask; up to the buttons (SELL), deal; left to EXIT.
	 * buy: advice asked and bought (fire twice); right twice to health 1: asked, no room; again with less energy; EXIT. */
	script = "0rrf1f2lf3uf4lf" "5f6f7rrff8ff9ulf";
	shop_run(X2_SHOP_MID);
	if (*script)
		fail("the shop closed before the script was through");
	expect("checks run", checks_done > 20, 1);
	expect("the shop is over for the game", x2_game.shop_due, 0);
	expect("what the ship restarts with", x2_game.saved_cash == x2_game.cash && !x2_game.saved_weapon[X2_SLOT_REAR] && x2_game.saved_weapon[1] == X2_ITEM_CANNON && !x2_game.saved_weapon[2], 1);
	expect("doors and shutter closed again", sh_open * 100 + sh_shut, 4868);
	expect("every monitor covered again", sh_tv[0].on + sh_tv[19].on, 4);
	expect("frames to open: 17, the monitors on: 12, the hand: 35, and the first text's", phases[0], 17 + 12 + 35 + first_text);
	printf("  %ld frames, %ld copies and fills\n  %s\n", frames, copies, log_text);

	printf("shop, end of level 3 with 20000 in cash: the second page, an extra life, protection, speed, autofire, power, a cannon\n");
	load(dir, bin);
	first = frames;
	start(3, 20000, 6000);
	x2_game.weapon[X2_SLOT_REAR] = X2_ITEM_REAR_SHOT;
	which = 2;
	script = "uf"                            /* selling: EXIT */
	         "0luuf1"                        /* the more sign: left wraps to the fifth monitor, up to the buttons, up to the last row */
	         "rrddff2" "rrff3" "ruuf4"       /* an extra life (second monitor), protection (fourth), the more sign again */
	         "rrddff" "ff5" "ff6"            /* speed-up twice; a third is refused */
	         "rrff" "ddlllff" "rrrff7"       /* autofire; power-up and cannon in the third row */
	         "ddlf";                         /* EXIT */
	shop_run(X2_SHOP_END);
	if (*script)
		fail("the shop closed before the script was through");
	printf("  %ld frames\n  %s\n", frames - first, log_text);

	printf("shop after level 5: goodbye\n");
	load(dir, bin);
	first = frames;
	start(5, 9000, 6000);
	script = NULL;
	shop_run(X2_SHOP_END);
	expect("nothing sold or bought", (long)x2_game.cash, 9000);
	expect("the colours of the dark screen", colours == x2_shop_end_palette, 1);
	for (i = 0; i < PIC_BYTES && !mem[i]; i++)
		;
	expect("the screen is empty at the end", i == PIC_BYTES, 1);
	expect("frames of the dark screen, and of those with the spot", dark_frames * 1000 + spot_frames, 230 * 1000 + 150);
	expect("frames: 17 + 12 + 35 to his waking, the texts, 18 + 17 to close, 230 dark", frames - first > 17 + 12 + 35 + 77 + 35 + 230, 1);
	printf("  %ld frames\n  %s\n", frames - first, log_text);

	printf(failures ? "FAILED: %ld checks\n" : "OK: deals, prices, room and stock by the original's rules; every text as the original types it\n", failures);
	if (!fx_asked[X2_FX_MOVE] || !fx_asked[X2_FX_SELECT] || !fx_asked[X2_FX_SWITCH])
	{
		printf("FAIL: the shop asked for no sound when the mark moved, at fire or when a monitor came on\n");
		failures++;
	}
	printf("sounds asked for: mark %ld, fire and cash %ld, monitors %ld\n", fx_asked[X2_FX_MOVE], fx_asked[X2_FX_SELECT],
	       fx_asked[X2_FX_SWITCH]);
	return failures ? 1 : 0;
}
