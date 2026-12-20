/* Host test for the intro (src/intro.c on src/pic.c).
 *
 * The intro draws each thing on its screen again only when it changes, and empties what
 * a thing no longer covers.  The original clears the screen and draws everything for
 * every frame.  This test is told what is on the screen, draws every frame the
 * original's way and in the original's order on an empty picture - the zooming logo or
 * character pixel by pixel through the intro's 32-bit masks, then the text ORed over it,
 * sharing no code with pic.c - and compares the two.  It also counts the frames of each
 * kind against what the original's sequence gives.
 *
 *   make test            (needs ./extracted/assets/intro from tools/export_assets.py)
 */
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "../src/intro.h"
#include "../src/platform.h"
#include "../src/gen_intro.h"

#define MEM_SIZE   0x40000L
#define PIC_BYTES  (320L * 200)
#define TEMP_SIZE  (208L * 54)             /* the work space the front end has: the intro must do with it */
#define FONT_BYTES ((long)(sizeof x2_intro_chars - 1) * 256)

static unsigned char mem[MEM_SIZE], ref[PIC_BYTES];
static long failures, frames, long_frames, short_frames, ops, ops_frame, ops_max;
static int shown, lift, picture, still = 0xff, fire_at = -1;
static struct { int text, n; } line[2];
static struct { int glyph, s, x, y; } flying;
static struct { int which, s; } logo;
static struct { int glyph, x, y; } mark[4];
static int marks, lift_max, lift_changes;
static long glyph_frames[33], logo_frames[33];     /* frames a character and a logo spent at each scale */

static void fail(const char *what)
{
	if (failures < 20)
		printf("FAIL frame %ld: %s\n", frames, what);
	failures++;
}

static void load(const char *dir, const char *name, long at, long want)
{
	char path[512];
	FILE *f;

	snprintf(path, sizeof path, "%s/%s", dir, name);
	f = fopen(path, "rb");
	if (!f || fread(mem + at, 1, (size_t)want, f) != (size_t)want)
	{
		fprintf(stderr, "cannot read %ld bytes of %s (run tools/export_assets.py first)\n", want, path);
		exit(2);
	}
	fclose(f);
}

static long logo_at(long base, int which)
{
	int i;

	for (i = 0; i < which; i++)
		base += (long)x2_intro_logos[i].w * x2_intro_logos[i].h;
	return base;
}

/* ---- platform.h: only the picture and the work space may be written ---- */
static int writable(uint32_t to, long n)
{
	long at = (long)to;

	return at + n <= (long)X2_FRONT_BITMAP_ADDR + PIC_BYTES
	       || (at >= (long)X2_FRONT_TEMP_ADDR && at + n <= (long)X2_FRONT_TEMP_ADDR + TEMP_SIZE);
}

void plat_pic_copy(uint32_t from, uint32_t to, uint16_t width, uint16_t height, uint16_t from_stride, uint16_t to_stride)
{
	uint16_t y;

	ops++;
	ops_frame++;
	if (!width || !height)
		fail("a copy of nothing");
	for (y = 0; y < height; y++, from += from_stride, to += to_stride)
	{
		if (from + width > MEM_SIZE || !writable(to, width))
		{
			fail("a copy outside the picture and the work space");
			return;
		}
		memmove(mem + to, mem + from, width);
	}
}

void plat_pic_fill(uint32_t to, uint16_t width, uint16_t height, uint16_t stride)
{
	uint16_t y;

	ops++;
	ops_frame++;
	if (!width || !height)
		fail("a fill of nothing");
	for (y = 0; y < height; y++, to += stride)
	{
		if (!writable(to, width))
		{
			fail("a fill outside the picture and the work space");
			return;
		}
		memset(mem + to, 0, width);
	}
}

uint8_t plat_pic_peek(uint32_t at) { return at < MEM_SIZE ? mem[at] : 0; }
void plat_pic_poke(uint32_t at, uint8_t value) { if (at < PIC_BYTES) mem[at] = value; }
void plat_front_show(uint8_t on) { shown = on; if (on) memset(mem, 0, PIC_BYTES); }
void plat_front_colours(const uint8_t *rgb, uint8_t l)
{
	if (memcmp(rgb, x2_intro_palette, sizeof x2_intro_palette) || l > 7)
		fail("colours that are not the intro's");
	lift = l;
	lift_changes++;
	if (l > lift_max)
		lift_max = l;
}
uint8_t plat_read_pad(void) { return frames == fire_at ? X2_PAD_FIRE : 0; }

void test_intro(uint8_t what, uint8_t a, uint8_t b, int16_t x, int16_t y)
{
	switch (what)
	{
	case X2_IN_LINE:
		line[a].text = x;
		line[a].n = b;
		break;
	case X2_IN_GLYPH:
		flying.glyph = a;
		flying.s = b;
		flying.x = x;
		flying.y = y;
		break;
	case X2_IN_LOGO:
		logo.which = a;
		logo.s = b;
		if (still == a)
			still = 0xff;
		break;
	case X2_IN_STILL:
		still = a;
		logo.s = 0;
		break;
	case X2_IN_MARK:
		if (a == 0xff)
			marks = 0;
		else if (marks < 4)
		{
			mark[marks].glyph = a;
			mark[marks].x = x;
			mark[marks++].y = y;
		}
		break;
	case X2_IN_PICTURE:
		picture = 1;
		break;
	}
}

/* ---- the original's drawing ---- */
static void ref_put(int x, int y, unsigned char p)
{
	if (x >= 0 && x < 320 && y >= 0 && y < 200)
		ref[y * 320 + x] = p;
}

static int kept(uint32_t mask, int n) { return (int)((mask >> (31 - (n & 31))) & 1); }
static int scaled(int v, int s)            /* v * s / 32 rounded down, as ASR #5 does */
{
	int p = v * s, q = p / 32;

	return p % 32 < 0 ? q - 1 : q;
}

/* $40B1A: w x h at `data`, its corner (dx, dy) from the middle of the screen, at s 32nds */
static void ref_zoom(const unsigned char *data, int w, int h, int dx, int dy, int s)
{
	uint32_t mask = x2_intro_masks[s];
	int r, c, x, y = 100 + scaled(dy, s);

	for (r = 0; r < h; r++)
	{
		if (!kept(mask, r))
			continue;
		x = 160 + scaled(dx, s);
		for (c = 0; c < w; c++)
			if (kept(mask, c))
				ref_put(x++, y, data[r * w + c]);
		y++;
	}
}

static void ref_block(const unsigned char *data, int w, int h, int x, int y)
{
	int r, c;

	for (r = 0; r < h; r++)
		for (c = 0; c < w; c++)
			ref_put(x + c, y + r, data[r * w + c]);
}

/* $40D84: a character of text is ORed into the screen */
static void ref_char(int glyph, int x, int y)
{
	const unsigned char *data = mem + X2_INTRO_FONT_ADDR + glyph * 256;
	int r, c;

	for (r = 0; r < 16; r++)
		for (c = 0; c < 16; c++)
			if (y + r < 200)
				ref[(y + r) * 320 + x + c] |= data[r * 16 + c];
}

static const int line_y[2] = {0, 184};

void plat_wait_frames(uint8_t n)
{
	const struct x2_intro_logo *l;
	int k, i, g;
	long at;

	if (n == X2_FRAMES_PER_TICK)
		long_frames++;
	else if (n == 1)
		short_frames++;
	else
		fail("a frame of another length");
	if (!shown)
		fail("a frame while the picture is not shown");
	glyph_frames[flying.s]++;
	logo_frames[logo.s]++;
	memset(ref, 0, sizeof ref);
	if (picture)
		ref_block(mem + X2_INTRO_PICTURE_ADDR, 320, X2_INTRO_PICTURE_H, 0, 0);
	if (logo.s)
	{
		l = &x2_intro_logos[logo.which];
		if (logo.s == 32)
			ref_block(mem + logo_at(X2_INTRO_FULL_ADDR, logo.which), l->w, l->h, 160 + l->dx, 100 + l->dy);
		else
			ref_zoom(mem + logo_at(X2_INTRO_SMALL_ADDR, logo.which), l->w, l->h, l->dx, l->dy, logo.s);
	}
	if (still != 0xff)
	{
		l = &x2_intro_logos[still];
		ref_block(mem + logo_at(X2_INTRO_FULL_ADDR, still), l->w, l->h, 160 + l->dx, 100 + l->dy);
	}
	if (flying.s)
		ref_zoom(mem + X2_INTRO_FONT_ADDR + flying.glyph * 256, 16, 16, flying.x - 160, flying.y - 100, flying.s);
	for (k = 0; k < 2; k++)
		for (i = 0; i < line[k].n; i++)
		{
			const char *p = strchr(x2_intro_chars, x2_intro_texts[line[k].text][i]);

			if (x2_intro_texts[line[k].text][i] != ' ' && p)
			{
				g = (int)(p - x2_intro_chars);
				ref_char(g, i * 16, line_y[k]);
			}
		}
	for (i = 0; i < marks; i++)
		ref_char(mark[i].glyph, mark[i].x, mark[i].y);
	if (memcmp(mem + X2_FRONT_BITMAP_ADDR, ref, sizeof ref))
	{
		for (at = 0; mem[X2_FRONT_BITMAP_ADDR + at] == ref[at]; at++)
			;
		if (failures < 20)
			printf("FAIL frame %ld: the picture differs from the original's at (%ld, %ld): %d, not %d\n", frames, at % 320,
			       at / 320, mem[X2_FRONT_BITMAP_ADDR + at], ref[at]);
		failures++;
	}
	if (ops_frame > ops_max)
		ops_max = ops_frame;
	ops_frame = 0;
	frames++;
}

static void expect(const char *what, long got, long want)
{
	printf("  %-58s %6ld %s\n", what, got, got == want ? "" : "<-- wrong");
	if (got != want)
		failures++;
}

static long letters(int text)
{
	long n = 0;
	int i;

	for (i = 0; i < X2_INTRO_LINE; i++)
		n += x2_intro_texts[text][i] != ' ';
	return n;
}

int main(int argc, char *argv[])
{
	const char *dir = argc > 1 ? argv[1] : "extracted/assets/intro";
	char name[32];
	long words = 0, wrong_scales = 0;
	int i;

	load(dir, "font.bin", X2_INTRO_FONT_ADDR, FONT_BYTES);
	load(dir, "picture.bin", X2_INTRO_PICTURE_ADDR, 320L * X2_INTRO_PICTURE_H);
	for (i = 0; i < X2_INTRO_LOGOS; i++)
	{
		long size = (long)x2_intro_logos[i].w * x2_intro_logos[i].h;

		if (size > TEMP_SIZE)
			fail("a logo is bigger than the work space");
		snprintf(name, sizeof name, "logo%d_small.bin", i);
		load(dir, name, logo_at(X2_INTRO_SMALL_ADDR, i), size);
		snprintf(name, sizeof name, "logo%d_full.bin", i);
		load(dir, name, logo_at(X2_INTRO_FULL_ADDR, i), size);
	}
	for (i = 0; i < 4; i++)
		words += letters(i);

	printf("intro, left alone\n");
	intro_run();
	expect("text frames: 5 a letter in, 3 out, 14 for the flash", short_frames, words * 8 + 14);
	expect("logo frames: 2 x (32 + 31 + 32), 7, 4 x 32 and the wait", long_frames, 2 * 95 + 7 + 4 * 32 + X2_INTRO_WAIT);
	for (i = 1; i <= 32; i++)                  /* $40CFC: 4, 10 .. 28 in; $40D34: 32, 21, 10 out */
	{
		long want = i == 10 ? 2 * words : i == 4 || i == 16 || i == 22 || i == 28 || i == 32 || i == 21 ? words : 0;

		if (glyph_frames[i] != want)
			wrong_scales++;
		/* four logos in and out; at full size two of them stay 31 frames and the last the wait */
		if (logo_frames[i] != (i < 32 ? 8 : 8 + 2 * 31 + X2_INTRO_WAIT))
			wrong_scales++;
	}
	expect("scales with the wrong number of frames", wrong_scales, 0);
	expect("the palette went to white and back", lift_max * 100 + lift, 700);
	expect("the title picture was shown", picture, 1);
	for (i = 0; i < PIC_BYTES && !mem[i]; i++)
		;
	expect("the picture is empty at the end", i == PIC_BYTES, 1);

	printf("intro, fire after 100 frames\n");
	picture = 0;
	still = 0xff;
	marks = 0;
	memset(&logo, 0, sizeof logo);
	memset(&flying, 0, sizeof flying);
	memset(line, 0, sizeof line);
	i = (int)frames;
	fire_at = i + 100;
	intro_run();
	expect("frames", frames - i, 100);
	printf("  %ld frames in all, %ld copies and fills, at most %ld in a frame\n", frames, ops, ops_max);
	printf(failures ? "FAILED: %ld checks\n" : "OK: every frame of the intro is the original's picture, and it runs to the original's count\n",
	       failures);
	return failures ? 1 : 0;
}
