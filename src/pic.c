/* Xenon 2 port - drawing into the picture by copying rectangles (platform.h).
 *
 * The original scales a line of text or a logo by keeping, of every 16 (main program,
 * $876C) or 32 (intro, $40BF6) rows and columns, those whose bit is set in a mask it has
 * for the scale, and packing them together.  Here the kept rows are copied to work
 * space first, then the kept columns from there to the picture, each run of neighbours
 * in one copy. */
#include "pic.h"
#include "platform.h"

uint8_t pic_keep[32];

uint32_t pic_at(int16_t x, int16_t y)
{
	return X2_FRONT_BITMAP_ADDR + (uint32_t)(uint16_t)(y + X2_FRONT_TOP) * X2_FRONT_PITCH + (uint16_t)x;
}

void pic_wipe(int16_t x, int16_t y, int16_t w, int16_t h)
{
	if (w > 0 && h > 0)
		plat_pic_fill(pic_at(x, y), (uint16_t)w, (uint16_t)h, X2_FRONT_PITCH);
}

/* An element is about to cover (x, y, w, h): empty what it covered before and will not
 * cover now. */
void pic_settle(struct pic_rect *r, int16_t x, int16_t y, int16_t w, int16_t h)
{
	int16_t top, bottom, edge;

	if (r->w)
	{
		top = y > r->y ? y : r->y;
		bottom = y + h < r->y + r->h ? y + h : r->y + r->h;
		if (!w || bottom <= top)
			pic_wipe(r->x, r->y, r->w, r->h);
		else
		{
			pic_wipe(r->x, r->y, r->w, top - r->y);
			pic_wipe(r->x, bottom, r->w, r->y + r->h - bottom);
			edge = x < r->x + r->w ? x : r->x + r->w;
			pic_wipe(r->x, top, edge - r->x, bottom - top);
			edge = x + w > r->x ? x + w : r->x;
			pic_wipe(edge, top, r->x + r->w - edge, bottom - top);
		}
	}
	r->x = x;
	r->y = y;
	r->w = w;
	r->h = h;
}

/* $803A, $8152, $40B1A: w x h pixels at `from`, scaled by pic_keep, with their top left
 * corner at (x, y). */
void pic_zoom(uint32_t from, uint16_t w, uint8_t h, uint8_t period, struct pic_rect *r, int16_t x, int16_t y)
{
	uint32_t to = X2_FRONT_TEMP_ADDR;
	uint16_t a, e, cols = 0;
	uint8_t rows = 0, m = period - 1;

	for (a = 0; a < h; a = e)
	{
		while (a < h && !pic_keep[a & m])
			a++;
		for (e = a; e < h && pic_keep[e & m]; e++)
			;
		if (e > a)
		{
			plat_pic_copy(from + (uint32_t)a * w, to, w, e - a, w, w);
			to += (uint32_t)(e - a) * w;
			rows += (uint8_t)(e - a);
		}
	}
	for (a = 0; a < w; a++)
		cols += pic_keep[a & m];
	if (!rows)
		cols = 0;
	pic_settle(r, x, y, (int16_t)cols, rows);
	if (!cols)
		return;
	to = pic_at(x, y);
	for (a = 0; a < w; a = e)
	{
		while (a < w && !pic_keep[a & m])
			a++;
		for (e = a; e < w && pic_keep[e & m]; e++)
			;
		if (e > a)
		{
			plat_pic_copy(X2_FRONT_TEMP_ADDR + a, to, e - a, rows, w, X2_FRONT_PITCH);
			to += e - a;
		}
	}
}
