/* Everything the portable game core needs from a machine.  One implementation per
 * target (F256K, native test harness); the Bevy version mirrors this boundary. */
#ifndef X2_PLATFORM_H
#define X2_PLATFORM_H

#include <stdint.h>

#define X2_PAD_LEFT   0x01u
#define X2_PAD_RIGHT  0x02u
#define X2_PAD_UP     0x04u
#define X2_PAD_DOWN   0x08u
#define X2_PAD_FIRE   0x10u

void    plat_init(void);
void    plat_load_level(uint8_t level);                 /* tiles, palette, sprites into video memory */
void    plat_wait_frames(uint8_t frames);               /* block until that many display frames passed */
uint8_t plat_read_pad(void);                            /* X2_PAD_* bits */
void    plat_set_scroll(uint16_t top_row, uint8_t fine);/* map row at the top edge, 0..15 pixel offset */
void    plat_show_sprite(uint8_t slot, uint16_t frame, int16_t x, int16_t y);
void    plat_hide_sprite(uint8_t slot);

#endif
