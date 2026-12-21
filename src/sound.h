/* Xenon 2 port - sound: the tune and the effects, as tracks for a PSG (SN76489) made by
 * tools/x2/sound.py from what the original's own driver plays.  The tune is on one
 * chip, the effects on a second (every F256 has two). */
#ifndef X2_SOUND_H
#define X2_SOUND_H

#include <stdint.h>

#include "gen_sound.h"           /* X2_FX_...: the effects */

#define X2_MUSIC_OFF   0
#define X2_MUSIC_LOUD  1         /* as on the title ($82E8: the driver's volume at 15) */
#define X2_MUSIC_GAME  2         /* as in play ($7A26: at 12) */

void    sound_init(void);                /* both chips silent */
void    sound_music(uint8_t mode);       /* silence, or the tune from its start ($2CF42) */
void    sound_fade(void);                /* the tune dies away ($2CF96) */
void    sound_frame(void);               /* fifty times a second ($2CF50, and $2952 for the effects asked for) */

/* An effect is asked for and starts with the next frame; of several asked for the same
 * voice in one frame the last wins ($414 is voice 0, $418 voice 1). */
#define X2_FX_NONE     0xff
void    sound_effect(uint8_t fx, uint8_t voice);
uint8_t sound_effect_asked(uint8_t voice);       /* what is asked for and has not started, or X2_FX_NONE */
uint8_t sound_effects_idle(void);                /* nothing asked for and no effect sounding */

/* the machine's part */
uint8_t plat_sound_byte(uint16_t at);                    /* a byte of the sound data (music.bin) */
void    plat_sound_psg(uint8_t chip, uint8_t value);     /* a byte to a sound chip: 0 the tune's, 1 the effects' */
void    plat_sound_poll(void);           /* called often: it sees to it that sound_frame() is called in time.
                                          * plat_wait_frames() does so while it waits. */

#endif
