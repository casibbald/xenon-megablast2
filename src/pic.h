/* Xenon 2 port - the picture the intro and the front end draw into, and the scaling
 * both use.  The picture is 320 x 200 pixels of one byte each in "picture memory"
 * (platform.h), 0 = empty.  Nothing in it is cleared between frames as the original's
 * screen is: an element that changes size or place empties what it no longer covers. */
#ifndef X2_PIC_H
#define X2_PIC_H

#include <stdint.h>

/* Where the host build keeps its picture memory; a machine with a layout of its own
 * defines these first. */
#ifndef X2_FRONT_BITMAP_ADDR
#define X2_FRONT_BITMAP_ADDR 0x00000ul
#define X2_FRONT_FONT_ADDR   0x20000ul
#define X2_FRONT_SMALL_ADDR  0x28000ul
#define X2_FRONT_LOGO_ADDR   0x30000ul
#define X2_FRONT_STRIP_ADDR  0x38000ul
#define X2_FRONT_TEMP_ADDR   0x3c000ul
#endif
#ifndef X2_FRONT_TOP
#define X2_FRONT_TOP         0   /* picture rows above the original's 200 */
#endif
#define X2_FRONT_PITCH       320

struct pic_rect { int16_t x, y, w, h; };     /* what an element covers; w = 0: nothing */

/* Scaling as the original does it: of every `period` rows and of every `period` columns
 * (16 or 32) the ones marked here are kept and packed together. */
extern uint8_t pic_keep[32];

uint32_t pic_at(int16_t x, int16_t y);
void     pic_wipe(int16_t x, int16_t y, int16_t w, int16_t h);
void     pic_settle(struct pic_rect *r, int16_t x, int16_t y, int16_t w, int16_t h);   /* r is about to cover that */
void     pic_zoom(uint32_t from, uint16_t w, uint8_t h, uint8_t period, struct pic_rect *r, int16_t x, int16_t y);

#endif
