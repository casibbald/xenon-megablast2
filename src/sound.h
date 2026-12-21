/* Xenon 2 port - sound: the tune, as tracks for a PSG (SN76489) made by
 * tools/x2/sound.py from what the original's own driver plays. */
#ifndef X2_SOUND_H
#define X2_SOUND_H

#include <stdint.h>

#define X2_MUSIC_OFF   0
#define X2_MUSIC_LOUD  1         /* as on the title ($82E8: the driver's volume at 15) */
#define X2_MUSIC_GAME  2         /* as in play ($7A26: at 12) */

void    sound_music(uint8_t mode);       /* silence, or the tune from its start ($2CF42) */
void    sound_fade(void);                /* the tune dies away ($2CF96) */
void    sound_frame(void);               /* fifty times a second ($2CF50) */

/* the machine's part */
uint8_t plat_sound_byte(uint8_t track, uint16_t at);     /* a byte of one of the tune's tracks */
void    plat_sound_psg(uint8_t value);                   /* a byte to the sound chip */
void    plat_sound_poll(void);           /* called often: it sees to it that sound_frame() is called in time.
                                          * plat_wait_frames() does so while it waits. */

#endif
