/* Host test for the front end (src/front.c, src/front_draw.c).
 *
 * front_draw.c never clears its picture: it copies rectangles and empties what an
 * element no longer covers.  The original clears the screen and draws everything again
 * each frame.  This test is told of every drawing call, draws each frame the original's
 * way on an empty picture - pixel by pixel, sharing no code with front_draw.c - and
 * compares the two pictures after every frame.  It also checks that the screens come
 * in the order and take the number of frames the original's tables give, and what the
 * select screen, the high-score entry and the offer to continue hand back.
 *
 *   make test            (needs ./extracted/assets/title from tools/export_assets.py)
 */
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "../src/front.h"
#include "../src/sound.h"
#include "../src/platform.h"
#include "../src/gen_title.h"

#define MEM_SIZE   0x40000L
#define PIC_BYTES  (320L * 200)
#define STRIP_SIZE (320L * X2_FRONT_GLYPH_H)
#define TEMP_SIZE  ((long)X2_FRONT_LOGO_W * X2_FRONT_LOGO_H)
#define MAX_CALLS  256

static unsigned char mem[MEM_SIZE], ref[PIC_BYTES];
static const unsigned char *font, *small, *logo;
static long failures, frames, ops, ops_frame, ops_max, ops_max_frame;
static int shown;

struct call { uint8_t what, n; char text[X2_FRONT_LINE]; int16_t x, y; };
static struct call calls[MAX_CALLS];
static int call_count;
static long heading_first[6];             /* frame at which a line was first drawn: high scores, credit lines 0, 1, 2, the port's two headings */
static char last_rows[10][X2_FRONT_SCORE_ROW + 1];   /* the high-score table as it was last drawn */

static uint8_t (*script)(long frame);
static long script_start;

static void fail(const char *what)
{
	if (failures < 20)
		printf("FAIL frame %ld: %s\n", frames, what);
	failures++;
}

static unsigned char *load(const char *dir, const char *name, long want)
{
	char path[512];
	FILE *f;
	unsigned char *p = malloc((size_t)want);

	snprintf(path, sizeof path, "%s/%s", dir, name);
	f = fopen(path, "rb");
	if (!f || !p || fread(p, 1, (size_t)want, f) != (size_t)want)
	{
		fprintf(stderr, "cannot read %ld bytes of %s (run tools/export_assets.py first)\n", want, path);
		exit(2);
	}
	fclose(f);
	return p;
}

/* ---- platform.h: picture memory.  Only the picture and the two work spaces may be
 * written, and nothing outside what was loaded or written may be read. ---- */
static int writable(uint32_t to, long n)
{
	long at = (long)to;

	return (at + n <= (long)X2_FRONT_BITMAP_ADDR + PIC_BYTES)
	       || (at >= (long)X2_FRONT_STRIP_ADDR && at + n <= (long)X2_FRONT_STRIP_ADDR + STRIP_SIZE)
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
			fail("a copy outside the picture and the work spaces");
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
			fail("a fill outside the picture and the work spaces");
			return;
		}
		memset(mem + to, 0, width);
	}
}

uint8_t plat_pic_peek(uint32_t at)
{
	if (at >= PIC_BYTES)
		fail("a peek outside the picture");
	return at < PIC_BYTES ? mem[at] : 0;
}

void plat_pic_poke(uint32_t at, uint8_t value)
{
	if (at >= PIC_BYTES)
		fail("a poke outside the picture");
	else
		mem[at] = value;
}

void plat_front_show(uint8_t on) { shown = on; }
void plat_front_colours(const uint8_t *rgb, uint8_t lift) { if (memcmp(rgb, x2_front_palette, sizeof x2_front_palette) || lift) fail("colours that are not the front end's"); }
uint8_t plat_read_pad(void) { return script ? script(frames - script_start) : 0; }

void test_fd(uint8_t what, uint8_t n, const char *text, int16_t x, int16_t y)
{
	struct call *c;

	if (call_count == MAX_CALLS)
	{
		fail("too many drawing calls in one frame");
		return;
	}
	c = &calls[call_count++];
	c->what = what;
	c->n = n;
	c->x = x;
	c->y = y;
	memset(c->text, ' ', sizeof c->text);
	if (text)
		memcpy(c->text, text, what == X2_FD_SMALL ? n : X2_FRONT_LINE);
}

/* ---- the original's drawing, on a picture cleared for every frame ---- */
static void ref_put(int x, int y, unsigned char p, int keep)
{
	if (x < 0 || x >= 320 || y < 0 || y >= 200)
		return;
	if (keep)
		ref[y * 320 + x] |= p;
	else
		ref[y * 320 + x] = p;
}

static int kept(unsigned mask, int n) { return (mask >> (15 - (n & 15))) & 1; }

static int find(const char *set, char c)
{
	const char *p = c ? strchr(set, c) : 0;

	return p ? (int)(p - set) : -1;
}

/* $803A below full size, $7FF2 at it */
static void ref_text(const char *text, int line, int s)
{
	unsigned mask = x2_front_masks[s > 16 ? 16 : s];
	int i, r, c, g, x, y;

	for (i = 0; i < X2_FRONT_LINE; i++)
	{
		g = find(x2_front_chars, text[i]);
		if (g < 0)
			continue;
		y = s >= 16 ? line - 8 : line - s / 2;
		for (r = 0; r < X2_FRONT_GLYPH_H; r++)
		{
			if (!kept(mask, r))
				continue;
			x = s >= 16 ? i * 16 : 160 - 10 * s + i * s;
			for (c = 0; c < 16; c++)
				if (kept(mask, c))
					ref_put(x++, y, font[(g * X2_FRONT_GLYPH_H + r) * 16 + c], 1);
			y++;
		}
	}
}

/* $8152; at full size the logo is where $7F44 puts it */
static void ref_logo(int s)
{
	unsigned mask = x2_front_masks[s > 16 ? 16 : s];
	int r, c, x, y = s >= 16 ? 20 : 100 - 5 * s;

	for (r = 0; r < X2_FRONT_LOGO_H; r++)
	{
		if (!kept(mask, r))
			continue;
		x = s >= 16 ? 48 : 160 - 7 * s;
		for (c = 0; c < X2_FRONT_LOGO_W; c++)
			if (kept(mask, c))
				ref_put(x++, y, logo[r * X2_FRONT_LOGO_W + c], 0);
		y++;
	}
}

/* $1B1E */
static void ref_small(const char *text, int count, int x, int y)
{
	int i, r, c, g;

	for (i = 0; i < count; i++, x += 16)
		if ((g = find(x2_front_small_chars, text[i])) >= 0)
			for (r = 0; r < X2_FRONT_SMALL_H; r++)
				for (c = 0; c < 16; c++)
					ref_put(x + c, y + r, small[(g * X2_FRONT_SMALL_H + r) * 16 + c], 0);
}

/* sound.h: when the front end starts the tune and lets it die away */
static long music_at = -1, fade_at = -1;
static uint8_t music_mode;
void sound_music(uint8_t mode) { music_at = frames; music_mode = mode; fade_at = -1; }
void sound_fade(void) { if (fade_at < 0) fade_at = frames; }
void plat_sound_poll(void) {}
static int fx_asked[X2_FX_COUNT];
void sound_effect(uint8_t fx, uint8_t voice) { (void)voice; fx_asked[fx]++; }

static int same_text(const struct call *c, int line) { return !memcmp(c->text, x2_front_lines[line], X2_FRONT_LINE); }

/* The frame is on show: draw it the original's way and compare. */
void plat_wait_frames(uint8_t n)
{
	int i, stars = 0;
	long at;

	if (n != X2_FRAMES_PER_TICK)
		fail("a frame of another length");
	if (!shown)
		fail("a frame while the front end's picture is not shown");
	memset(ref, 0, sizeof ref);
	for (i = 0; i < call_count; i++)
	{
		const struct call *c = &calls[i];

		switch (c->what)
		{
		case X2_FD_LOGO:
			if (c->n)
				ref_logo(c->n);
			break;
		case X2_FD_TEXT:
			if (c->n)
				ref_text(c->text, c->y, c->n);
			if (c->n && same_text(c, X2_TEXT_HIGH_SCORE) && heading_first[0] < 0)
				heading_first[0] = frames;
			if (c->n && same_text(c, X2_TEXT_CREDIT) && heading_first[1] < 0)
				heading_first[1] = frames;
			if (c->n && same_text(c, X2_TEXT_CREDIT + 1) && heading_first[2] < 0)
				heading_first[2] = frames;
			if (c->n && same_text(c, X2_TEXT_CREDIT + 2) && heading_first[3] < 0)
				heading_first[3] = frames;
			if (c->n && !memcmp(c->text, "     PORTED BY      ", X2_FRONT_LINE) && heading_first[4] < 0)
				heading_first[4] = frames;
			if (c->n && !memcmp(c->text, " ALL RIGHTS REMAIN  ", X2_FRONT_LINE) && heading_first[5] < 0)
				heading_first[5] = frames;
			break;
		case X2_FD_SMALL:
			ref_small(c->text, c->n, c->x, c->y);
			if (c->n == X2_FRONT_SCORE_ROW && c->x == 32 && c->y >= 38 && c->y < 38 + 160)
				memcpy(last_rows[(c->y - 38) / 16], c->text, X2_FRONT_SCORE_ROW);
			break;
		case X2_FD_STAR:
			stars++;
			if (c->x < 0 || c->x >= 320 || c->y < 0 || c->y >= 200 || c->n < 1 || c->n > 15)
				fail("a star off the screen or of no colour");
			else if (!ref[c->y * 320 + c->x])
				ref[c->y * 320 + c->x] = c->n;
			break;
		}
	}
	if (stars != X2_STARS)
		fail("not every star was drawn once");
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
	{
		ops_max = ops_frame;
		ops_max_frame = frames;
	}
	ops_frame = 0;
	call_count = 0;
	frames++;
}

/* ---- the screens ---- */
static void expect(const char *what, long got, long want)
{
	printf("  %-58s %6ld %s\n", what, got, got == want ? "" : "<-- wrong");
	if (got != want)
		failures++;
}

static void begin(uint8_t (*s)(long))
{
	script = s;
	script_start = frames;
}

static long fire_at;
static uint8_t fire_once(long f) { return f == fire_at ? X2_PAD_FIRE : 0; }
static uint8_t never(long f) { (void)f; return 0; }

#define LOGO_IN   (34 + 15)
#define PAIR      (20 + 50 + 23)       /* frames of the title's three runs of scales */
#define PAIRS     8                    /* the original's six pairs of credit lines and the port's two */

static uint8_t select_script(long f)
{
	switch (f)
	{
	case 20: case 23: return X2_PAD_DOWN;    /* to "2 players", to "music" */
	case 26:          return X2_PAD_FIRE;    /* music off */
	case 28:          return X2_PAD_FIRE;    /* and on */
	case 30:          return X2_PAD_FIRE;    /* and off */
	case 34:          return X2_PAD_UP;      /* to "2 players" */
	case 35: case 36: return X2_PAD_UP;      /* held: no more moves */
	case 40:          return X2_PAD_FIRE;
	}
	return 0;
}

/* three letters: right x 3 held steps, fire; left once, fire; fire */
static uint8_t name_script(long f)
{
	if (f >= 20 && f < 29)                   /* a step at once and one every four frames: 3 steps */
		return X2_PAD_RIGHT;
	if (f == 32)
		return X2_PAD_FIRE;
	if (f == 36)
		return X2_PAD_LEFT;
	if (f == 40 || f == 44)
		return X2_PAD_FIRE;
	if (f == 44 + 17 + 17 + 16 + 30)         /* during the count: continue */
		return X2_PAD_FIRE;
	return 0;
}

static uint8_t three_fires(long f) { return f == 20 || f == 24 || f == 28 ? X2_PAD_FIRE : 0; }

int main(int argc, char *argv[])
{
	const char *dir = argc > 1 ? argv[1] : "extracted/assets/title";
	long start;
	int i;
	uint8_t r;

	front_music = 1;                             /* as main() leaves it */
	font = load(dir, "font.bin", (long)(sizeof x2_front_chars - 1) * 16 * X2_FRONT_GLYPH_H);
	small = load(dir, "small.bin", (long)(sizeof x2_front_small_chars - 1) * 16 * X2_FRONT_SMALL_H);
	logo = load(dir, "logo.bin", TEMP_SIZE);
	memcpy(mem + X2_FRONT_FONT_ADDR, font, (sizeof x2_front_chars - 1) * 16 * X2_FRONT_GLYPH_H);
	memcpy(mem + X2_FRONT_SMALL_ADDR, small, (sizeof x2_front_small_chars - 1) * 16 * X2_FRONT_SMALL_H);
	memcpy(mem + X2_FRONT_LOGO_ADDR, logo, (size_t)TEMP_SIZE);
	memset(mem + X2_FRONT_BITMAP_ADDR, 0x55, PIC_BYTES);      /* whatever was there before */
	for (i = 0; i < 6; i++)
		heading_first[i] = -1;

	printf("title, left alone for two rounds, then fire during the second round's high scores\n");
	fire_at = 2 * (LOGO_IN + PAIRS * PAIR + 16 + 16 + 85 + 17) - 60;
	begin(fire_once);
	front_title();
	expect("first frame of the first credit's heading", heading_first[1], LOGO_IN);
	expect("first frame of its name", heading_first[2], LOGO_IN + 20);
	expect("first frame of the second credit's heading", heading_first[3], LOGO_IN + PAIR);
	expect("first frame of \"PORTED BY\"", heading_first[4], LOGO_IN + 6 * PAIR);
	expect("first frame of \"ALL RIGHTS REMAIN\"", heading_first[5], LOGO_IN + 7 * PAIR);
	expect("first frame of the high scores", heading_first[0], LOGO_IN + PAIRS * PAIR + 16);
	expect("frames until the title gave way to fire", frames, fire_at);
	expect("the tune starts with the title, at full volume", music_at == 0 && music_mode == X2_MUSIC_LOUD, 1);
	expect("and dies away when the title is left", fade_at, fire_at);

	printf("title, fire during a credit: the logo zooms out first\n");
	start = frames;
	fire_at = LOGO_IN + 30;
	begin(fire_once);
	front_title();
	expect("frames", frames - start, fire_at + 16);
	expect("the tune starts again", music_at, start);
	expect("and dies away from the frame fire is seen in", fade_at - start, fire_at);

	printf("title, fire while the logo zooms in\n");
	start = frames;
	fire_at = 40;
	begin(fire_once);
	front_title();
	expect("frames", frames - start, fire_at);

	printf("select: down, down, fire x 3 on music, up, fire\n");
	start = frames;
	begin(select_script);
	front_select();
	expect("players", front_players, 2);
	expect("music", front_music, 0);
	expect("a sound for each of the three moves", fx_asked[X2_FX_MOVE], 3);
	expect("and for each of the four presses of fire", fx_asked[X2_FX_SELECT], 4);
	expect("credits", front_credits, X2_FRONT_CREDITS);
	expect("frames", frames - start, 40 + 17);

	printf("loading level 1\n");
	start = frames;
	begin(never);
	front_loading(1, 0);
	expect("frames in", frames - start, 16);
	front_loading(1, 1);
	expect("frames in and out", frames - start, 16 + 17);

	printf("get ready: waits for fire\n");
	start = frames;
	fire_at = 300;
	begin(fire_once);
	front_get_ready(1);
	expect("frames", frames - start, fire_at + 1 + 16 + 5);

	printf("game end with 12345 points: a name, then continue\n");
	start = frames;
	begin(name_script);
	r = front_game_end(12345);
	expect("continues", r, 1);
	expect("credits left", front_credits, X2_FRONT_CREDITS - 1);
	expect("first row reads \" 1. 0012345 DCC\"", strcmp(last_rows[0], " 1. 0012345 DCC"), 0);
	printf("game end with 500 points: second place, no continue\n");
	begin(three_fires);
	r = front_game_end(500);
	expect("continues", r, 0);
	expect("credits left", front_credits, X2_FRONT_CREDITS - 2);
	expect("first row is as it was", strcmp(last_rows[0], " 1. 0012345 DCC"), 0);
	expect("second row reads \" 2. 0000500 AAA\"", strcmp(last_rows[1], " 2. 0000500 AAA"), 0);
	expect("last row reads \"10. 0000000 :::\"", strcmp(last_rows[9], "10. 0000000 :::"), 0);
	printf("game end with 0 points and the last credit: straight to game over\n");
	start = frames;
	begin(never);
	r = front_game_end(0);
	expect("continues", r, 0);
	expect("credits left", front_credits, 0);
	expect("frames", frames - start, 16 + 13 + 16 + 5);
	front_leave();
	expect("the game's display is back", shown, 0);

	printf("title again, fire during the high scores\n");
	start = frames;
	fire_at = LOGO_IN + PAIRS * PAIR + 16 + 16 + 40;
	begin(fire_once);
	front_title();
	expect("frames", frames - start, fire_at);
	expect("the picture is shown again", shown, 1);
	printf("  %ld frames in all, %ld copies and fills, at most %ld in a frame (frame %ld)\n", frames, ops, ops_max, ops_max_frame);
	printf(failures ? "FAILED: %ld checks\n" : "OK: every frame's picture is the original's, screens in order and on time\n", failures);
	return failures ? 1 : 0;
}
