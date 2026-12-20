/* Everything the portable game core needs from a machine.  One implementation per
 * target (F256K, host test harness); the Bevy version mirrors this boundary. */
#ifndef X2_PLATFORM_H
#define X2_PLATFORM_H

#include <stdint.h>

#define X2_PAD_LEFT   0x01u
#define X2_PAD_RIGHT  0x02u
#define X2_PAD_UP     0x04u
#define X2_PAD_DOWN   0x08u
#define X2_PAD_FIRE   0x10u

void    plat_init(void);
void    plat_load_level(uint8_t level);          /* tiles, palette, sprites into video memory */
void    plat_wait_frames(uint8_t frames);        /* block until that many display frames passed */
uint8_t plat_read_pad(void);                     /* X2_PAD_* bits */
void    plat_set_scroll(uint16_t scroll_y);      /* map pixel row shown at the top of the screen */
void    plat_show_sprite(uint8_t slot, uint16_t frame, int16_t x, int16_t y);
void    plat_hide_sprite(uint8_t slot);

/* Level data the core reads for collision. */
uint16_t       plat_map_tile(uint8_t col, uint16_t row);  /* tile id of a map cell, 0 = empty */
const uint8_t *plat_tile_solid(uint16_t tile);            /* 16 rows x 2 bytes, bit 15 = left pixel, 1 = solid */
const uint8_t *plat_ship_mask(void);                      /* X2_SHIP_MASK_ROWS x 4 bytes, bit 31 = left pixel */
uint16_t       plat_ship_frame(int8_t bank);              /* sprite frame for a tilt of -6..6 */
uint16_t       plat_shot_frame(void);                     /* sprite frame of the standard shot */

#endif
