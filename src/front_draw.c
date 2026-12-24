/* Xenon 2 port - drawing the front end's elements into the picture (pic.h): the logo,
 * lines of big text, small text and the stars. */
#include <stddef.h>

#include "front.h"
#include "pic.h"
#include "platform.h"
#include "gen_title.h"

static struct pic_rect fd_rows[X2_FRONT_ROWS], fd_logo_at;
static const char *fd_strip;                 /* the line of text the work space holds at full size */
static char fd_row_text[X2_FRONT_ROWS][X2_FRONT_LINE] = {{0}};   /* what a row shows at full size, so as not to draw it again */
static uint32_t fd_star_at[X2_STARS] = {0};
static uint8_t  fd_star_count;
uint8_t fd_still = 0;                        /* 1: small text is already where it is asked for */

/* $803A, $8152: scaled to `s` sixteenths. */
static void fd_zoom(uint32_t from, uint16_t w, uint8_t h, uint8_t s, struct pic_rect *r, int16_t x, int16_t y)
{
	uint16_t mask = x2_front_masks[s];
	uint8_t i;

	for (i = 0; i < 16; i++, mask <<= 1)
		pic_keep[i] = (mask & 0x8000u) != 0;
	pic_zoom(from, w, h, 16, r, x, y);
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

	plat_pic_fill(pic_at(0, 0), X2_FRONT_PITCH, 200, X2_FRONT_PITCH);
	for (i = 0; i < X2_FRONT_ROWS; i++)
		fd_rows[i].w = 0;
	fd_logo_at.w = 0;
	fd_strip = NULL;
	fd_star_count = 0;
}

void fd_clear_below(int16_t y)
{
	uint8_t i;

	pic_wipe(0, y, X2_FRONT_PITCH, 200 - y);
	for (i = 0; i < X2_FRONT_ROWS; i++)
		if (fd_rows[i].y >= y)
			fd_rows[i].w = 0;
}

void fd_logo(uint8_t scale)
{
	FD_TRACE(X2_FD_LOGO, scale, 0, 0, 0);
	if (!scale)
		pic_settle(&fd_logo_at, 0, 0, 0, 0);
	else if (scale >= 16)
	{
		if (fd_logo_at.w == X2_FRONT_LOGO_W && fd_logo_at.x == 48 && fd_logo_at.y == 20)
			return;                              /* it is there already */
		pic_settle(&fd_logo_at, 48, 20, X2_FRONT_LOGO_W, X2_FRONT_LOGO_H);
		plat_pic_copy(X2_FRONT_LOGO_ADDR, pic_at(48, 20), X2_FRONT_LOGO_W, X2_FRONT_LOGO_H, X2_FRONT_LOGO_W, X2_FRONT_PITCH);
	}
	else
		fd_zoom(X2_FRONT_LOGO_ADDR, X2_FRONT_LOGO_W, X2_FRONT_LOGO_H, scale, &fd_logo_at, 160 - 7 * scale, 100 - 5 * scale);
}

void fd_text(uint8_t row, const char *text, int16_t line, uint8_t scale)
{
	struct pic_rect *r = &fd_rows[row];
	char *shown = fd_row_text[row];
	uint8_t i, same;

	FD_TRACE(X2_FD_TEXT, scale, text, 0, line);
	if (!scale)
		pic_settle(r, 0, 0, 0, 0);
	else if (scale >= 16)
	{
		same = r->w == X2_FRONT_PITCH && r->y == line - 8;
		for (i = 0; i < X2_FRONT_LINE; i++)
		{
			if (shown[i] != text[i])
				same = 0;
			shown[i] = text[i];
		}
		if (same)
			return;
		pic_settle(r, 0, line - 8, X2_FRONT_PITCH, X2_FRONT_GLYPH_H);
		fd_glyphs(text, pic_at(0, line - 8), X2_FRONT_PITCH);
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
	uint32_t to = pic_at(x, y);
	uint8_t n;

	FD_TRACE(X2_FD_SMALL, count, text, x, y);
	if (fd_still)
		return;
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
	uint32_t at = pic_at(x, y);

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
