/* Xenon 2 port - the intro: what the disk's first program shows while it loads the
 * game ($40000): "IMAGEWORKS PRESENTS" and its logo, "A BITMAP BROTHERS GAME" and
 * theirs, then the title picture with the logos of the music's label and band. */
#ifndef X2_INTRO_H
#define X2_INTRO_H

#include <stdint.h>

#include "pic.h"

#define X2_INTRO_WAIT  100       /* frames the last screen stays if fire is not pressed (the original waits for the disk) */

void intro_run(void);            /* fire ends it at once */

/* Where the host build keeps the intro's pictures; a machine with a layout of its own
 * defines these first. */
#ifndef X2_INTRO_FONT_ADDR
#define X2_INTRO_FONT_ADDR    0x10000ul
#define X2_INTRO_SMALL_ADDR   0x12000ul
#define X2_INTRO_FULL_ADDR    0x1a000ul
#define X2_INTRO_PICTURE_ADDR 0x22000ul
#endif

#ifdef X2_TEST_INTRO             /* the host test is told what is on the screen */
void test_intro(uint8_t what, uint8_t a, uint8_t b, int16_t x, int16_t y);
#define X2_IN_LINE    1          /* a = which line, b = characters of it shown, x = which text */
#define X2_IN_GLYPH   2          /* a = glyph, b = scale, (x, y) = where it is at full size */
#define X2_IN_LOGO    3          /* a = which, b = scale */
#define X2_IN_STILL   4          /* a = which logo stays at full size, 0xff = none */
#define X2_IN_MARK    5          /* a = glyph (0xff = no marks), at (x, y) */
#define X2_IN_PICTURE 6
#define X2_IN_COLOURS 7          /* a = how far towards white */
#define IN_TRACE(what, a, b, x, y) test_intro(what, a, b, x, y)
#else
#define IN_TRACE(what, a, b, x, y)
#endif

#endif
