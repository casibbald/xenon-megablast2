/* Xenon 2 port - the intro program's sequence ($411B4):
 *   a line of text arrives a character at a time, each flying out from the middle of
 *   the screen as it grows ($40DC6), and leaves the same way from its end ($40E54);
 *   a logo zooms in to its place in 32 steps, stays, and zooms out ($40CFC, $40CE8,
 *   $40D34);
 *   the title picture appears at the top of the screen in a flash of white ($4106E).
 * The original clears and redraws its screen for every frame; here each thing on the
 * screen is an element of the picture (pic.h) that is drawn again when it changes.
 * Scales are in 32nds.  Logo frames are as long as the game's ticks, text frames one
 * display frame, as in the original (3 and 1 vertical blanks). */
#include "intro.h"
#include "platform.h"
#include "gen_intro.h"

#define IN_GLYPH_BYTES  (16 * 16)
#define IN_LINES        2
#define IN_MARKS        2
#define IN_COPYRIGHT    27       /* the glyphs of x2_intro_chars after the letters */
#define IN_RECORDING    26

static const int16_t in_line_y[IN_LINES] = {0, 184};

static struct pic_rect in_glyph_at, in_logo_at, in_mark_at[IN_MARKS];
static uint8_t in_pad, in_fire, in_marks;

static int16_t in_scaled(int16_t v, uint8_t s)       /* v * s / 32, rounded down as ASR does */
{
	int16_t p = v * s;

	return p >= 0 ? p >> 5 : -((31 - p) >> 5);
}

static void in_keep(uint8_t s)
{
	uint32_t mask = x2_intro_masks[s];
	uint8_t i;

	for (i = 0; i < 32; i++, mask <<= 1)
		pic_keep[i] = (mask & 0x80000000ul) != 0;
}

static uint8_t in_glyph_of(char c)
{
	uint8_t n;

	for (n = 0; x2_intro_chars[n] && x2_intro_chars[n] != c; n++)
		;
	return n;
}

static uint32_t in_logo_data(uint32_t base, uint8_t which)
{
	uint8_t i;

	for (i = 0; i < which; i++)
		base += (uint16_t)x2_intro_logos[i].w * x2_intro_logos[i].h;
	return base;
}

/* The first `n` characters of a line ($40EDC, $40D84). */
static void in_line(uint8_t k, uint8_t text, uint8_t n)
{
	uint32_t to = pic_at(0, in_line_y[k]);
	uint8_t i;
	char c;

	IN_TRACE(X2_IN_LINE, k, n, text, 0);
	for (i = 0; i < X2_INTRO_LINE; i++, to += 16)
	{
		c = x2_intro_texts[text][i];
		if (i < n && c != ' ')
			plat_pic_copy(X2_INTRO_FONT_ADDR + (uint16_t)(in_glyph_of(c) * IN_GLYPH_BYTES), to, 16, 16, 16, X2_FRONT_PITCH);
		else
			plat_pic_fill(to, 16, 16, X2_FRONT_PITCH);
	}
}

/* A character on its way to or from (x, y) ($40B1A): scale 0 = gone. */
static void in_glyph(uint8_t glyph, uint8_t s, int16_t x, int16_t y)
{
	IN_TRACE(X2_IN_GLYPH, glyph, s, x, y);
	if (!s)
	{
		pic_settle(&in_glyph_at, 0, 0, 0, 0);
		return;
	}
	in_keep(s);
	pic_zoom(X2_INTRO_FONT_ADDR + (uint16_t)(glyph * IN_GLYPH_BYTES), 16, 16, 32, &in_glyph_at,
	         160 + in_scaled(x - 160, s), 100 + in_scaled(y - 100, s));
}

/* The original draws the flying character first and then the line, which it ORs into
 * the screen ($40DA8): where a character of the line meets the flying one, both show.
 * Here the flying one has just been copied over the line, so the line's own pixels are
 * put back into what it covers.  That happens at the last step of a character arriving
 * in the right half of the screen, which reaches back over the one before it. */
static void in_over(uint8_t k, uint8_t text, uint8_t n)
{
	int16_t top = in_line_y[k], bottom = top + 16, left, right, x, y;
	uint32_t font, at;
	uint8_t i, f;
	char c;

	if (!in_glyph_at.w)
		return;
	if (top < in_glyph_at.y)
		top = in_glyph_at.y;
	if (bottom > in_glyph_at.y + in_glyph_at.h)
		bottom = in_glyph_at.y + in_glyph_at.h;
	if (bottom <= top)
		return;
	for (i = 0; i < n; i++)
	{
		c = x2_intro_texts[text][i];
		left = i * 16;
		right = left + 16;
		if (c == ' ' || right <= in_glyph_at.x || left >= in_glyph_at.x + in_glyph_at.w)
			continue;
		font = X2_INTRO_FONT_ADDR + (uint16_t)(in_glyph_of(c) * IN_GLYPH_BYTES) - (uint16_t)left;
		if (left < in_glyph_at.x)
			left = in_glyph_at.x;
		if (right > in_glyph_at.x + in_glyph_at.w)
			right = in_glyph_at.x + in_glyph_at.w;
		for (y = top; y < bottom; y++)
			for (x = left; x < right; x++)
			{
				f = plat_pic_peek(font + (uint16_t)((y - in_line_y[k]) * 16 + x));
				if (f)
				{
					at = pic_at(x, y);
					plat_pic_poke(at, plat_pic_peek(at) | f);
				}
			}
	}
}

/* A logo at a scale: 32 = at its place, from its four-plane picture ($40ADC). */
static void in_logo(uint8_t which, uint8_t s)
{
	const struct x2_intro_logo *l = &x2_intro_logos[which];

	IN_TRACE(X2_IN_LOGO, which, s, 0, 0);
	if (!s)
		pic_settle(&in_logo_at, 0, 0, 0, 0);
	else if (s == 32)
	{
		pic_settle(&in_logo_at, 160 + l->dx, 100 + l->dy, l->w, l->h);
		plat_pic_copy(in_logo_data(X2_INTRO_FULL_ADDR, which), pic_at(160 + l->dx, 100 + l->dy), l->w, l->h, l->w, X2_FRONT_PITCH);
	}
	else
	{
		in_keep(s);
		pic_zoom(in_logo_data(X2_INTRO_SMALL_ADDR, which), l->w, l->h, 32, &in_logo_at, 160 + in_scaled(l->dx, s),
		         100 + in_scaled(l->dy, s));
	}
}

/* A logo that has arrived stays while the next one zooms: it is no longer the zooming
 * element. */
static void in_stay(uint8_t which)
{
	(void)which;
	IN_TRACE(X2_IN_STILL, which, 0, 0, 0);
	in_logo_at.w = 0;
}

/* The copyright and sound-recording signs beside a logo ($40F38, $40F8C). */
static void in_mark(uint8_t glyph, int16_t x, int16_t y)
{
	int16_t h = y > 200 - 16 ? 200 - y : 16;       /* the original's lower one runs four rows off its screen */

	IN_TRACE(X2_IN_MARK, glyph, 0, x, y);
	pic_settle(&in_mark_at[in_marks], x, y, 16, h);
	plat_pic_copy(X2_INTRO_FONT_ADDR + (uint16_t)(glyph * IN_GLYPH_BYTES), pic_at(x, y), 16, (uint16_t)h, 16, X2_FRONT_PITCH);
	in_marks++;
}

static void in_no_marks(void)
{
	IN_TRACE(X2_IN_MARK, 0xff, 0, 0, 0);
	while (in_marks)
		pic_settle(&in_mark_at[--in_marks], 0, 0, 0, 0);
}

static void in_colours(uint8_t lift)
{
	IN_TRACE(X2_IN_COLOURS, lift, 0, 0, 0);
	plat_front_colours(x2_intro_palette, lift);
}

/* A frame is on show.  1 = fire has been pressed: the intro is over. */
static uint8_t in_frame(uint8_t frames)
{
	uint8_t pad;

	plat_wait_frames(frames);
	pad = plat_read_pad();
	if ((pad & X2_PAD_FIRE) && !(in_pad & X2_PAD_FIRE))
		in_fire = 1;
	in_pad = pad;
	return in_fire;
}

/* $40DC6: each character zooms out from the middle to its place, in five steps. */
static uint8_t in_text_in(uint8_t k, uint8_t text)
{
	uint8_t i, s;
	char c;

	for (i = 0; i < X2_INTRO_LINE; i++)
	{
		c = x2_intro_texts[text][i];
		if (c == ' ')
			continue;
		in_glyph(0, 0, 0, 0);                        /* the last one's final step is on top of its place in the line */
		in_line(k, text, i);
		for (s = 4; s <= 32; s += 6)
		{
			in_glyph(in_glyph_of(c), s, i * 16, in_line_y[k]);
			in_over(k, text, i);
			if (in_frame(1))
				return 1;
		}
	}
	in_glyph(0, 0, 0, 0);
	in_line(k, text, X2_INTRO_LINE);
	return 0;
}

/* $40E54: from its last character back, each in three steps. */
static uint8_t in_text_out(uint8_t k, uint8_t text)
{
	uint8_t i;
	int8_t s;
	char c;

	for (i = X2_INTRO_LINE; i-- > 0;)
	{
		c = x2_intro_texts[text][i];
		if (c == ' ')
			continue;
		in_glyph(0, 0, 0, 0);
		in_line(k, text, i);
		for (s = 32; s > 0; s -= 11)
		{
			in_glyph(in_glyph_of(c), (uint8_t)s, i * 16, in_line_y[k]);
			in_over(k, text, i);
			if (in_frame(1))
				return 1;
		}
	}
	in_glyph(0, 0, 0, 0);
	in_line(k, text, 0);
	return 0;
}

/* $40CFC */
static uint8_t in_logo_in(uint8_t which)
{
	uint8_t s;

	for (s = 1; s <= 32; s++)
	{
		in_logo(which, s);
		if (in_frame(X2_FRAMES_PER_TICK))
			return 1;
	}
	return 0;
}

/* $40CE8 */
static uint8_t in_hold(uint8_t frames)
{
	for (; frames; frames--)
		if (in_frame(X2_FRAMES_PER_TICK))
			return 1;
	return 0;
}

/* $40D34 */
static uint8_t in_logo_out(uint8_t which)
{
	uint8_t s;

	for (s = 32; s; s--)
	{
		in_logo(which, s);
		if (in_frame(X2_FRAMES_PER_TICK))
			return 1;
	}
	in_logo(which, 0);
	return 0;
}

/* Two lines of text, a logo between them, and away again ($411E8, $41280). */
static uint8_t in_credit(uint8_t top, uint8_t bottom, uint8_t logo, uint8_t mark)
{
	if (in_text_in(0, top) || in_text_in(1, bottom) || in_logo_in(logo))
		return 1;
	if (mark)
		in_mark(IN_COPYRIGHT, 112, 139);             /* $40F38 */
	if (in_hold(31))
		return 1;
	in_no_marks();
	return in_logo_out(logo) || in_text_out(1, bottom) || in_text_out(0, top);
}

/* $4132C: the title picture and the two logos under it. */
static uint8_t in_title(void)
{
	uint8_t n;

	pic_wipe(0, 0, X2_FRONT_PITCH, 200);
	if (in_hold(7))                                  /* $41016: the palette comes up from black on an empty screen */
		return 1;
	for (n = 1; n <= 7; n++)                         /* $4106E: up to white, a display frame a step, */
	{
		in_colours(n);
		if (in_frame(1))
			return 1;
	}
	IN_TRACE(X2_IN_PICTURE, 0, 0, 0, 0);
	plat_pic_copy(X2_INTRO_PICTURE_ADDR, pic_at(0, 0), X2_FRONT_PITCH, X2_INTRO_PICTURE_H, X2_FRONT_PITCH, X2_FRONT_PITCH);
	for (n = 7; n-- > 0;)                            /* and down again with the picture there */
	{
		in_colours(n);
		if (in_frame(1))
			return 1;
	}
	if (in_logo_in(X2_INTRO_LOGO_RHYTHM))
		return 1;
	in_stay(X2_INTRO_LOGO_RHYTHM);                   /* $40F8C */
	in_mark(IN_COPYRIGHT, 224, 172);
	in_mark(IN_RECORDING, 224, 188);
	if (in_logo_in(X2_INTRO_LOGO_BOMB))
		return 1;
	if (in_hold(X2_INTRO_WAIT))                      /* the original waits here until the game is loaded */
		return 1;
	if (in_logo_out(X2_INTRO_LOGO_BOMB))
		return 1;
	in_no_marks();
	return in_logo_out(X2_INTRO_LOGO_RHYTHM);
}

void intro_run(void)
{
	plat_front_show(1);
	in_colours(0);
	in_pad = plat_read_pad();
	if (!in_credit(X2_INTRO_TEXT_IMAGEWORKS, X2_INTRO_TEXT_PRESENTS, X2_INTRO_LOGO_IMAGEWORKS, 0)
	    && !in_credit(X2_INTRO_TEXT_BITMAP, X2_INTRO_TEXT_GAME, X2_INTRO_LOGO_BITMAP, 1))
		in_title();
	pic_wipe(0, 0, X2_FRONT_PITCH, 200);             /* the original asks for its other disk here */
}
