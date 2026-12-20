/* Xenon 2 port - drawing the front end's picture by copying rectangles (platform.h).
 *
 * The original scales a line of text or the logo by keeping, of every 16 rows and of
 * every 16 columns, those whose bit is set in a mask it has for the scale ($876C), and
 * packing them together.  Here the kept rows are copied to work space first, then the
 * kept columns from there to the picture, each run of neighbours in one copy. */
#include <stddef.h>

#include "front.h"
#include "platform.h"
#include "gen_title.h"

struct fd_rect { int16_t x, y, w, h; };

static struct fd_rect fd_rows[X2_FRONT_ROWS], fd_logo_at;
static const char *fd_strip;                 /* the line of text the work space holds at full size */
static uint32_t fd_star_at[X2_STARS];
static uint8_t  fd_star_count;
static uint8_t  fd_keep[16];

static uint32_t fd_at(int16_t x, int16_t y)
{
	return X2_FRONT_BITMAP_ADDR + (uint32_t)(uint16_t)(y + X2_FRONT_TOP) * X2_FRONT_PITCH + (uint16_t)x;
}

static void fd_wipe(int16_t x, int16_t y, int16_t w, int16_t h)
{
	if (w > 0 && h > 0)
		plat_pic_fill(fd_at(x, y), (uint16_t)w, (uint16_t)h, X2_FRONT_PITCH);
}

/* An element is about to cover (x, y, w, h): empty what it covered before and will not
 * cover now. */
static void fd_settle(struct fd_rect *r, int16_t x, int16_t y, int16_t w, int16_t h)
{
	int16_t top, bottom, edge;

	if (r->w)
	{
		top = y > r->y ? y : r->y;
		bottom = y + h < r->y + r->h ? y + h : r->y + r->h;
		if (!w || bottom <= top)
			fd_wipe(r->x, r->y, r->w, r->h);
		else
		{
			fd_wipe(r->x, r->y, r->w, top - r->y);
			fd_wipe(r->x, bottom, r->w, r->y + r->h - bottom);
			edge = x < r->x + r->w ? x : r->x + r->w;
			fd_wipe(r->x, top, edge - r->x, bottom - top);
			edge = x + w > r->x ? x + w : r->x;
			fd_wipe(edge, top, r->x + r->w - edge, bottom - top);
		}
	}
	r->x = x;
	r->y = y;
	r->w = w;
	r->h = h;
}

/* $803A, $8152: w x h pixels at `from`, scaled to `s` sixteenths, with their top left
 * corner at (x, y). */
static void fd_zoom(uint32_t from, uint16_t w, uint8_t h, uint8_t s, struct fd_rect *r, int16_t x, int16_t y)
{
	uint16_t mask = x2_front_masks[s], a, e;
	uint32_t to = X2_FRONT_TEMP_ADDR;
	uint8_t rows = 0, i;

	for (i = 0; i < 16; i++, mask <<= 1)
		fd_keep[i] = (mask & 0x8000u) != 0;
	for (a = 0; a < h; a = e)
	{
		while (a < h && !fd_keep[a & 15])
			a++;
		for (e = a; e < h && fd_keep[e & 15]; e++)
			;
		if (e > a)
		{
			plat_pic_copy(from + (uint32_t)a * w, to, w, e - a, w, w);
			to += (uint32_t)(e - a) * w;
			rows += (uint8_t)(e - a);
		}
	}
	fd_settle(r, x, y, (int16_t)((w >> 4) * s), rows);
	if (!rows)
		return;
	to = fd_at(x, y);
	for (a = 0; a < w; a = e)
	{
		while (a < w && !fd_keep[a & 15])
			a++;
		for (e = a; e < w && fd_keep[e & 15]; e++)
			;
		if (e > a)
		{
			plat_pic_copy(X2_FRONT_TEMP_ADDR + a, to, e - a, rows, w, X2_FRONT_PITCH);
			to += e - a;
		}
	}
}

/* A line of big text at full size; a character the font does not have is a gap. */
static void fd_glyphs(const char *text, uint32_t to, uint16_t stride)
{
	uint8_t i, n;

	for (i = 0; i < X2_FRONT_LINE; i++, to += 16)
	{
		for (n = 0; x2_front_chars[n] && x2_front_chars[n] != text[i]; n++)
			;
		if (x2_front_chars[n])
			plat_pic_copy(X2_FRONT_FONT_ADDR + (uint16_t)(n * (16 * X2_FRONT_GLYPH_H)), to, 16, X2_FRONT_GLYPH_H, 16, stride);
		else
			plat_pic_fill(to, 16, X2_FRONT_GLYPH_H, stride);
	}
}

void fd_clear(void)
{
	uint8_t i;

	plat_pic_fill(fd_at(0, 0), X2_FRONT_PITCH, 200, X2_FRONT_PITCH);
	for (i = 0; i < X2_FRONT_ROWS; i++)
		fd_rows[i].w = 0;
	fd_logo_at.w = 0;
	fd_strip = NULL;
	fd_star_count = 0;
}

void fd_clear_below(int16_t y)
{
	uint8_t i;

	fd_wipe(0, y, X2_FRONT_PITCH, 200 - y);
	for (i = 0; i < X2_FRONT_ROWS; i++)
		if (fd_rows[i].y >= y)
			fd_rows[i].w = 0;
}

void fd_logo(uint8_t scale)
{
	FD_TRACE(X2_FD_LOGO, scale, 0, 0, 0);
	if (!scale)
		fd_settle(&fd_logo_at, 0, 0, 0, 0);
	else if (scale >= 16)
	{
		fd_settle(&fd_logo_at, 48, 20, X2_FRONT_LOGO_W, X2_FRONT_LOGO_H);
		plat_pic_copy(X2_FRONT_LOGO_ADDR, fd_at(48, 20), X2_FRONT_LOGO_W, X2_FRONT_LOGO_H, X2_FRONT_LOGO_W, X2_FRONT_PITCH);
	}
	else
		fd_zoom(X2_FRONT_LOGO_ADDR, X2_FRONT_LOGO_W, X2_FRONT_LOGO_H, scale, &fd_logo_at, 160 - 7 * scale, 100 - 5 * scale);
}

void fd_text(uint8_t row, const char *text, int16_t line, uint8_t scale)
{
	struct fd_rect *r = &fd_rows[row];

	FD_TRACE(X2_FD_TEXT, scale, text, 0, line);
	if (!scale)
		fd_settle(r, 0, 0, 0, 0);
	else if (scale >= 16)
	{
		fd_settle(r, 0, line - 8, X2_FRONT_PITCH, X2_FRONT_GLYPH_H);
		fd_glyphs(text, fd_at(0, line - 8), X2_FRONT_PITCH);
	}
	else
	{
		if (text != fd_strip)
		{
			fd_strip = text;
			fd_glyphs(text, X2_FRONT_STRIP_ADDR, X2_FRONT_PITCH);
		}
		fd_zoom(X2_FRONT_STRIP_ADDR, X2_FRONT_PITCH, X2_FRONT_GLYPH_H, scale, r, 160 - 10 * scale, line - (scale >> 1));
	}
}

void fd_small(const char *text, uint8_t count, int16_t x, int16_t y)
{
	uint32_t to = fd_at(x, y);
	uint8_t n;

	FD_TRACE(X2_FD_SMALL, count, text, x, y);
	for (; count; count--, text++, to += 16)
	{
		for (n = 0; x2_front_small_chars[n] && x2_front_small_chars[n] != *text; n++)
			;
		if (x2_front_small_chars[n])
			plat_pic_copy(X2_FRONT_SMALL_ADDR + (uint16_t)(n * (16 * X2_FRONT_SMALL_H)), to, 16, X2_FRONT_SMALL_H, 16,
			              X2_FRONT_PITCH);
	}
}

void fd_star(int16_t x, int16_t y, uint8_t colour)
{
	uint32_t at = fd_at(x, y);

	FD_TRACE(X2_FD_STAR, colour, 0, x, y);
	if (plat_pic_peek(at) == 0)
	{
		plat_pic_poke(at, colour);
		fd_star_at[fd_star_count++] = at;
	}
}

void fd_stars_off(void)
{
	while (fd_star_count)
		plat_pic_poke(fd_star_at[--fd_star_count], 0);
}
