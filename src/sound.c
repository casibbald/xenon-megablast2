/* Xenon 2 port - the tune's player.
 *
 * Each of the three tracks (tone, tone, noise) says, frame by frame, what its voice of
 * the PSG is to do: gen_sound.h has the bytes' meanings, tools/x2/sound.py how they are
 * made.  A track that repeats an earlier stretch of itself says so (X2_SND_REPEAT) and
 * the player goes there and comes back; such a stretch holds no repeat of its own.
 * The noise track's period goes to the chip's third tone, which is kept silent and
 * clocks the noise. */
#include "sound.h"
#include "gen_sound.h"

struct snd_track
{
	uint16_t at;                 /* the next byte */
	uint16_t back;               /* where to go on after a repeated stretch; 0: not in one */
	uint16_t left;               /* bytes of the stretch still to play */
	uint8_t  wait;               /* frames to let go by */
};

static struct snd_track snd_tracks[3];
static uint8_t snd_on, snd_quiet, snd_fade;
static uint8_t snd_level[3];         /* what the track last asked for */

#define SND_FADE_FRAMES  8           /* $2D3FC: a step down every eighth frame */

static void snd_silence(void)
{
	plat_sound_psg(0x9f);
	plat_sound_psg(0xbf);
	plat_sound_psg(0xdf);
	plat_sound_psg(0xff);
}

void sound_music(uint8_t mode)
{
	uint8_t t;

	snd_silence();
	snd_on = mode != X2_MUSIC_OFF;
	if (!snd_on)
		return;
	plat_sound_psg(0xe7);                          /* white noise at the third tone's rate */
	snd_quiet = mode == X2_MUSIC_GAME ? 4 : 0;     /* three of the YM's steps of 3 dB, in the PSG's of 2 */
	snd_fade = 0;
	for (t = 0; t < 3; t++)
	{
		snd_level[t] = 15;
		snd_tracks[t].at = snd_tracks[t].back = snd_tracks[t].left = 0;
		snd_tracks[t].wait = 0;
	}
}

void sound_fade(void)
{
	if (snd_on && !snd_fade)
		snd_fade = SND_FADE_FRAMES;
}

static void snd_att(uint8_t t, uint8_t att)
{
	snd_level[t] = att;
	if (att != 15)
	{
		att += snd_quiet;
		if (att > 15)
			att = 15;
	}
	plat_sound_psg(0x90 | (t == 2 ? 0x60 : t << 5) | att);     /* the noise track's goes to the noise voice */
}

/* Two bytes of a track, low byte first.  (The high byte is fetched first and kept in a
 * variable: with `byte(at) | byte(at + 1) << 8` oscar64 (f256k-support, 9f73d35) took the first call's
 * result to be still where the second call had meanwhile put a pointer of its own.) */
static uint16_t snd_word(uint8_t t, uint16_t at)
{
	uint8_t high = plat_sound_byte(t, at + 1);

	return plat_sound_byte(t, at) | (uint16_t)high << 8;
}

void sound_frame(void)
{
	struct snd_track *tr = snd_tracks;
	uint8_t t, c, low, size;

	if (!snd_on)
		return;
	if (snd_fade && !--snd_fade)
	{
		if (++snd_quiet == 15)
		{
			sound_music(X2_MUSIC_OFF);
			return;
		}
		snd_fade = SND_FADE_FRAMES;
		for (t = 0; t < 3; t++)
			snd_att(t, snd_level[t]);
	}
	for (t = 0; t < 3; t++, tr++)
	{
		if (tr->wait)
		{
			tr->wait--;
			continue;
		}
		for (;;)
		{
			if (!tr->left && tr->back)
			{
				tr->at = tr->back;
				tr->back = 0;
			}
			c = plat_sound_byte(t, tr->at);
			if (c == X2_SND_REPEAT)
			{
				tr->back = tr->at + 5;
				tr->left = snd_word(t, tr->at + 3);
				tr->at = snd_word(t, tr->at + 1);
			}
			else if (c == X2_SND_JUMP)
				tr->at = snd_word(t, tr->at + 1);
			else
				break;
		}
		size = 1;
		if (c & X2_SND_PERIOD)
		{
			low = plat_sound_byte(t, tr->at + 1);
			size = 2;
			plat_sound_psg(0x80 | t << 5 | (low & 15));
			plat_sound_psg((c & 0x30) | low >> 4);
			snd_att(t, c & 15);
		}
		else if (c & X2_SND_ATT)
			snd_att(t, (c >> 2) & 15);
		else
			tr->wait = c;
		tr->at += size;
		if (tr->left)
			tr->left -= size;
	}
}
