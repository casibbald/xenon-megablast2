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
