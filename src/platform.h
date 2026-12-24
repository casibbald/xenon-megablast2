/* Everything the portable game core needs from a machine.  One implementation per
 * target (F256K, host test harness); the Bevy version mirrors this boundary. */
#ifndef X2_PLATFORM_H
#define X2_PLATFORM_H

#include <stdint.h>

#include "x2_formats.h"

#define X2_PAD_LEFT   0x01u
#define X2_PAD_RIGHT  0x02u
#define X2_PAD_UP     0x04u
#define X2_PAD_DOWN   0x08u
#define X2_PAD_FIRE   0x10u

#define X2_FRAMES_PER_TICK  4     /* original: 3 VBLs at 50 Hz ($410); 4 at 60 Hz gives 15 ticks a second */

void    plat_init(void);
void    plat_home(int argc, char *argv[]);      /* finds the folder the files are in; argv[0] may say it */
#define X2_LOAD_INTRO  0
#define X2_LOAD_FRONT  1
void    plat_load(uint8_t what);                 /* what the intro (intro.h) or the front end (front.h) draws from,
                                                  * before the first call into it */
void    plat_load_level(uint8_t level);          /* tiles, palette, sprites and tables of that level; a level
                                                  * that is not in memory is fetched (the F256 reads it from the SD card) */
void    plat_bar(int16_t x, int16_t y, uint8_t width, uint8_t height, uint8_t colour);   /* a block of one of the level's colours
                                                  * (0: nothing) behind the scenery, where the stars are; what is outside
                                                  * the 320 x 192 of the play area is left out */
void    plat_wait_frames(uint8_t frames);        /* block until that many display frames after the last call
                                                  * returned ($28D4); at least until the next one */
uint8_t plat_read_pad(void);                     /* X2_PAD_* bits */
void    plat_set_scroll(uint16_t scroll_y);      /* map pixel row shown at the top of the screen */
void    plat_show_sprite(uint8_t slot, uint16_t frame, int16_t x, int16_t y);
void    plat_flash_sprite(uint8_t slot, uint16_t frame, int16_t x, int16_t y);   /* the same, as a shape in one colour */
void    plat_hide_sprite(uint8_t slot);
void    plat_star(uint16_t x, uint8_t was, uint8_t y, uint8_t colour);   /* behind everything: the dot at (x, was) goes, one at (x, y) is lit */
#define X2_FLASH_COLOUR 7     /* $1594: what was hit is drawn for one tick with planes 0-2 set, plane 3 clear */

/* The big read-only tables come in sets, and a machine short of address space may keep
 * only one of them in reach at a time (the F256 maps one or another into the same 8 KB;
 * a cartridge would do the same from its own memory).  The main set is in reach unless
 * the core has asked for another, and the core uses nothing of a set it has switched
 * away from until it has switched back.  Nothing in any set is ever written.  The
 * struct x2_level_data itself is always in reach.
 *   X2_TABLES_MAIN   x2_main_frames (gen_common.h) and everything x2_level_data points
 *                    to but the waves and paths: the level's frames, definitions,
 *                    animations, fixed creatures, worms, end creature
 *   X2_TABLES_PATHS  x2_level_data.waves, .paths and .path_start: asked for while the
 *                    core reads an attack wave or steps along a flight path
 *   X2_TABLES_SOLID  what plat_tile_solid() and plat_ship_mask() return: asked for
 *                    while the ship is tested against the scenery */
#define X2_TABLES_MAIN   0
#define X2_TABLES_PATHS  1
#define X2_TABLES_FRONT  2     /* the front end (front.h): main.c asks for it around every call into it */
#define X2_TABLES_SOLID  3
#define X2_TABLES_INTRO  4     /* the intro (intro.h), likewise */
#define X2_TABLES_SHOP   5     /* the shop (shop.h), likewise, while the shop is loaded */
#define X2_TABLES_ARMS   6     /* the weapons' code (arms.c), likewise */
void    plat_tables(uint8_t set);
#ifdef X2_TEST_TABLES             /* host test: reached through a pointer, so the test can fence the set off */
extern const struct x2_frame *x2_test_main_frames;
#endif

/* The intro and the front end (pic.h) show a picture of their own in place of the game's display:
 * 320 x 200 pixels of one byte each, 0 = empty, 1..15 = colours of x2_front_palette
 * (gen_title.h).  It is drawn by copying rectangles about in "picture memory", which
 * holds the picture, the fonts and logo it is made from and some work space; the
 * addresses are the machine's (X2_FRONT_*_ADDR, front_draw.c). */
void    plat_front_show(uint8_t on);             /* 1: the picture, emptied, with the front end's colours; 0: the game's display */
void    plat_front_colours(const uint8_t *rgb, uint8_t lift);   /* 16 colours, red, green, blue of 0..7 each,
                                                  * every one `lift` steps nearer white */
void    plat_pic_copy(uint32_t from, uint32_t to, uint16_t width, uint16_t height, uint16_t from_stride, uint16_t to_stride);
void    plat_pic_fill(uint32_t to, uint16_t width, uint16_t height, uint16_t stride);   /* with 0 */
void     plat_pic_pick(uint32_t from, uint16_t w, uint8_t h, uint8_t period, uint32_t to);   /* pic_draw.c, where X2_PIC_PICK is defined */
uint8_t plat_pic_peek(uint32_t at);
void    plat_pic_poke(uint32_t at, uint8_t value);

/* The shop (shop.c) is a picture too, with sprites over it: cells of 16 x 16 or 32 x 32
 * pixels in picture memory, 0 = see-through, 1..15 the picture's colours, 16 black.
 * Its screen and what it is made from are a stage of their own: */
void    plat_shop_enter(void);                   /* nothing on show; the shop's screen is put in the picture and its pieces in memory */
void    plat_shop_show(uint8_t on);              /* 1: the picture with its sprites, none of them showing yet */
void    plat_shop_sprite(uint8_t n, uint32_t cell, uint8_t size, int16_t x, int16_t y);   /* size 16 or 32, 0 = not shown; x, y in the picture */
void    plat_shop_leave(uint8_t level_goes_on);  /* back to the game's display; 1: with the level as it was */

/* Level data the core reads. */
uint16_t       plat_map_tile(uint8_t col, uint16_t row);  /* tile id of a map cell, 0 = empty */
void           plat_set_map_tile(uint8_t col, uint16_t row, uint16_t tile);   /* shown at once */
void           plat_show_status(int16_t energy, uint32_t score, uint8_t lives, uint32_t cash, uint8_t done);   /* lives 0 = game over; done = level finished */
/* A block of map tiles shown over the scenery at a place of its own (the end creature of
 * level 1; its tiles are x2_boss_def.tiles of the level that was loaded). */
void           plat_place_block(uint8_t shown, int16_t x, int16_t y);      /* 0 = not on screen */
void           plat_set_block_tile(uint8_t cell, uint16_t tile);
const uint8_t *plat_tile_solid(uint16_t tile);            /* 16 rows x 2 bytes, bit 15 = left pixel, 1 = solid */
const uint8_t *plat_ship_mask(void);                      /* X2_SHIP_MASK_ROWS x 4 bytes, bit 31 = left pixel */
const struct x2_level_data *plat_level_data(uint8_t level);   /* frames, waves, paths (gen_dataN.h) */

#endif
