/* Xenon 2 port - the shop ($10520): the shopkeeper buys what the ship carries and sells
 * what it has room and cash for.  After level 5 he says goodbye instead. */
#ifndef X2_SHOP_H
#define X2_SHOP_H

#include <stdint.h>

void shop_run(uint8_t kind);     /* X2_SHOP_MID or X2_SHOP_END (game.h); the shop's screen is loaded (platform.h) */

#ifdef X2_TEST_SHOP
/* The test is told what happens, to check it against the original's sequence. */
#define X2_SH_FRAME   0          /* a frame has been waited for */
#define X2_SH_SAY     1          /* a text is about to be typed: a = which of gen_shop.h's, 0x80 + item for a name, 0xc0 + n for advice */
#define X2_SH_NUMBER  2          /* a number: x */
#define X2_SH_PHASE   3          /* a = 1 selling, 2 buying, 3 the goodbye, 0 over */
#define X2_SH_HUSH    4          /* the window he talks in is emptied */
#define X2_SH_CHOOSE  5          /* the stick or fire is waited for; a = frames until the stick counts again */
void test_shop(uint8_t what, uint8_t a, int16_t x);
#define SH_TRACE(what, a, x) test_shop(what, a, x)
#else
#define SH_TRACE(what, a, x)
#endif

#endif
