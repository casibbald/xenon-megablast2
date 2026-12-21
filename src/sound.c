/* Xenon 2 port - the player of the tune and the effects.
 *
 * A track says, frame by frame, what one voice of a PSG is to do: gen_sound.h has the
 * bytes' meanings, tools/x2/sound.py how they are made.  A track that repeats an
 * earlier stretch of itself says so (X2_SND_REPEAT) and the player goes there and comes
 * back; such a stretch holds no repeat of its own.  A noise track's period goes to the
 * chip's third tone, which is kept silent and clocks the noise.
 *
 * Seven tracks: the tune's two tones and its noise on the first chip; for each of the
 * two effect voices a tone and the noise on the second.  (Both effects share that
 * chip's noise: the one that says something last in a frame has it.) */
#include "sound.h"

#define SND_TUNE    3            /* tracks 0 to 2 */
#define SND_TRACKS  7
#define SND_NOISE   3            /* the PSG's fourth voice */

struct snd_track
{
	uint16_t base;               /* where the track starts in the sound data */
	uint16_t at;                 /* the next byte, from there */
	uint16_t back;               /* where to go on after a repeated stretch; 0: not in one */
	uint16_t left;               /* bytes of the stretch still to play */
	uint8_t  wait;               /* frames to let go by */
	uint8_t  on;
};

static struct snd_track snd_tracks[SND_TRACKS];
static const uint8_t  snd_voice[SND_TRACKS] = {0, 1, SND_NOISE, 0, SND_NOISE, 1, SND_NOISE};
static const uint16_t snd_tune[SND_TUNE] = X2_MUSIC_STARTS;
static uint8_t snd_on, snd_quiet, snd_fade;
static uint8_t snd_level[SND_TUNE];  /* what the tune's track last asked for */
static uint8_t snd_asked[2] = {X2_FX_NONE, X2_FX_NONE};

#define SND_FADE_FRAMES  8           /* $2D3FC: a step down every eighth frame */

static void snd_silence(uint8_t chip)
{
	plat_sound_psg(chip, 0x9f);
	plat_sound_psg(chip, 0xbf);
	plat_sound_psg(chip, 0xdf);
	plat_sound_psg(chip, 0xff);
	plat_sound_psg(chip, 0xe7);                    /* white noise at the third tone's rate */
}

static void snd_begin(struct snd_track *tr, uint16_t base)
{
	tr->base = base;
	tr->at = tr->back = tr->left = 0;
	tr->wait = 0;
	tr->on = 1;
}

void sound_init(void)
{
	uint8_t t;

	for (t = 0; t < SND_TRACKS; t++)
		snd_tracks[t].on = 0;
	snd_asked[0] = snd_asked[1] = X2_FX_NONE;
	snd_on = 0;
	snd_silence(0);
	snd_silence(1);
}

void sound_music(uint8_t mode)
{
	uint8_t t;

	snd_silence(0);
	snd_on = mode != X2_MUSIC_OFF;
	snd_quiet = mode == X2_MUSIC_GAME ? 4 : 0;     /* three of the YM's steps of 3 dB, in the PSG's of 2 */
	snd_fade = 0;
	for (t = 0; t < SND_TUNE; t++)
	{
		snd_level[t] = 15;
		snd_begin(snd_tracks + t, snd_tune[t]);
		snd_tracks[t].on = snd_on;
	}
}

void sound_fade(void)
{
	if (snd_on && !snd_fade)
		snd_fade = SND_FADE_FRAMES;
}

void sound_effect(uint8_t fx, uint8_t voice)
{
	snd_asked[voice] = fx;
}

uint8_t sound_effect_asked(uint8_t voice)
{
	return snd_asked[voice];
}

uint8_t sound_effects_idle(void)
{
	uint8_t t;

	for (t = SND_TUNE; t < SND_TRACKS; t++)
		if (snd_tracks[t].on)
			return 0;
	return snd_asked[0] == X2_FX_NONE && snd_asked[1] == X2_FX_NONE;
}

static void snd_att(uint8_t t, uint8_t att)
{
	if (t < SND_TUNE)
	{
		snd_level[t] = att;
		if (att != 15)
		{
			att += snd_quiet;
			if (att > 15)
				att = 15;
		}
	}
	plat_sound_psg(t >= SND_TUNE, 0x90 | snd_voice[t] << 5 | att);
}

/* Two bytes of the sound data, low byte first.  (The high byte is fetched first and kept
 * in a variable: with `byte(at) | byte(at + 1) << 8` oscar64 (f256k-support, 9f73d35)
 * took the first call's result to be still where the second call had meanwhile put a
 * pointer of its own.) */
static uint16_t snd_word(uint16_t at)
{
	uint8_t high = plat_sound_byte(at + 1);

	return plat_sound_byte(at) | (uint16_t)high << 8;
}

void sound_frame(void)
{
	struct snd_track *tr;
	uint16_t at;
	uint8_t t, c, low, size, tone;

	for (t = 0; t < 2; t++)                        /* $2952: the effects asked for since the last frame */
		if (snd_asked[t] != X2_FX_NONE)
		{
			at = X2_FX_TABLE + (uint16_t)snd_asked[t] * 4;
			snd_asked[t] = X2_FX_NONE;
			tr = snd_tracks + SND_TUNE + t * 2;
			snd_begin(tr, snd_word(at));
			snd_begin(tr + 1, snd_word(at + 2));
		}
	if (snd_fade && !--snd_fade)
	{
		if (++snd_quiet == 15)
			sound_music(X2_MUSIC_OFF);
		else
		{
			snd_fade = SND_FADE_FRAMES;
			for (t = 0; t < SND_TUNE; t++)
				snd_att(t, snd_level[t]);
		}
	}
	for (t = 0, tr = snd_tracks; t < SND_TRACKS; t++, tr++)
	{
		if (!tr->on)
			continue;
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
			at = tr->base + tr->at;
			c = plat_sound_byte(at);
			if (c == X2_SND_REPEAT)
			{
				tr->back = tr->at + 5;
				tr->left = snd_word(at + 3);
				tr->at = snd_word(at + 1);
			}
			else if (c == X2_SND_JUMP)
				tr->at = snd_word(at + 1);
			else
				break;
		}
		if (c == X2_SND_END)
		{
			tr->on = 0;
			snd_att(t, 15);
			continue;
		}
		size = 1;
		if (c & X2_SND_PERIOD)
		{
			low = plat_sound_byte(at + 1);
			size = 2;
			tone = snd_voice[t] == SND_NOISE ? 2 : snd_voice[t];
			plat_sound_psg(t >= SND_TUNE, 0x80 | tone << 5 | (low & 15));
			plat_sound_psg(t >= SND_TUNE, (c & 0x30) | low >> 4);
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
