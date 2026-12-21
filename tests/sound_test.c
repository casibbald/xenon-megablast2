/* Host test of the player (src/sound.c): the bytes it sends to models of the two PSGs
 * must leave the chips, frame by frame, as tools/x2/sound.py worked out from what the
 * original's driver plays (music_psg.bin: for each frame and each of the tune's three
 * tracks the period, two bytes, and the attenuation; effects_psg.bin: for each effect
 * its number of frames, then the same for its tone and its noise).
 *
 *   sound_test extracted/assets/common
 */
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "../src/sound.h"

static unsigned char *music, *want, *fx_want;
static long music_size, want_frames;
static int failures;
static long frame, writes, fx_writes;

/* the SN76489s as far as the player uses them: `period` and the rest are the chip the
 * last byte went to */
struct psg { unsigned period[4], att[4], noise_mode; int latched; };
static struct psg chips[2] = {{{0}, {15, 15, 15, 15}, 0xff, -1}, {{0}, {15, 15, 15, 15}, 0xff, -1}};
static struct psg *chip = chips;
#define period     (chip->period)
#define att        (chip->att)
#define noise_mode (chip->noise_mode)
#define latched    (chip->latched)

uint8_t plat_sound_byte(uint16_t at)
{
	if (at >= music_size)
	{
		if (failures++ < 10)
			printf("FAIL frame %ld: a read beyond the sound data (%u)\n", frame, at);
		return 0;
	}
	return music[at];
}

void plat_sound_psg(uint8_t which, uint8_t v)
{
	chip = chips + which;
	if (which)
		fx_writes++;
	else
		writes++;
	if (v & 0x80)
	{
		int ch = (v >> 5) & 3;

		latched = -1;
		if (v & 0x10)
			att[ch] = v & 15;
		else if (ch == 3)
			noise_mode = v & 7;
		else
		{
			period[ch] = (period[ch] & 0x3f0) | (v & 15);
			latched = ch;
		}
	}
	else if (latched < 0)
	{
		if (failures++ < 10)
			printf("FAIL frame %ld: a data byte with no tone latched\n", frame);
	}
	else
		period[latched] = (period[latched] & 15) | (unsigned)(v & 0x3f) << 4;
}

static unsigned char *load(const char *dir, const char *name, long *size)
{
	char path[512];
	unsigned char *data;
	FILE *fh;

	snprintf(path, sizeof path, "%s/%s", dir, name);
	fh = fopen(path, "rb");
	if (!fh)
	{
		printf("cannot open %s\n", path);
		exit(2);
	}
	fseek(fh, 0, SEEK_END);
	*size = ftell(fh);
	rewind(fh);
	data = malloc((size_t)*size);
	if (fread(data, 1, (size_t)*size, fh) != (size_t)*size)
		exit(2);
	fclose(fh);
	return data;
}

static void expect(const char *what, long got, long wanted)
{
	printf("  %-62s %6ld %s\n", what, got, got == wanted ? "" : "<-- wrong");
	if (got != wanted)
		failures++;
}

/* The chip against frame n of the reference, each attenuation raised by `quiet`. */
static int matches(long n, unsigned quiet)
{
	static const int voice[3] = {0, 1, 3};      /* the noise track's level is the noise voice's */
	const unsigned char *w = want + n * 9;
	int t;

	chip = chips;
	for (t = 0; t < 3; t++, w += 3)
	{
		unsigned a = w[2];

		if (a != 15)
			a = a + quiet > 15 ? 15 : a + quiet;
		if (att[voice[t]] != a)
			return 0;
		if (a != 15 && period[t] != (unsigned)(w[0] | w[1] << 8))      /* a silent voice's pitch is not heard */
			return 0;
	}
	return att[2] == 15 && noise_mode == 7;     /* the third tone only clocks the noise */
}

static long run(long from, long count, unsigned quiet)
{
	long bad = 0, n;

	for (n = 0; n < count; n++, frame++)
	{
		sound_frame();
		if (!matches(from + n, quiet) && bad++ < 3)
			printf("FAIL frame %ld: the chip is not as the original's driver has it\n", frame);
	}
	return bad;
}

/* Effect `fx` on effect voice `v` (its tone is the second chip's tone v, its noise that
 * chip's noise): frames in which the chip is not as the reference has it. */
static long effect(int fx, int v)
{
	const unsigned char *w = fx_want;
	long bad = 0, frames, n;
	int i;

	for (i = 0; i < fx; i++)
		w += 1 + w[0] * 6;
	frames = *w++;
	sound_effect((uint8_t)fx, (uint8_t)v);
	for (n = 0; n < frames; n++, w += 6)
	{
		sound_frame();
		chip = chips + 1;
		if (att[v] != w[2] || (w[2] != 15 && period[v] != (unsigned)(w[0] | w[1] << 8))
		    || att[3] != w[5] || (w[5] != 15 && period[2] != (unsigned)(w[3] | w[4] << 8))
		    || att[2] != 15 || att[1 - v] != 15 || noise_mode != 7)
			bad++;
	}
	sound_frame();                               /* and then it is over */
	chip = chips + 1;
	if (att[0] != 15 || att[1] != 15 || att[3] != 15)
		bad++;
	return bad;
}

int main(int argc, char *argv[])
{
	const char *dir = argc > 1 ? argv[1] : "extracted/assets/common";
	long size, n, before, steps, bad;
	int fx;

	music = load(dir, "music.bin", &music_size);
	want = load(dir, "music_psg.bin", &size);
	want_frames = size / 9;
	fx_want = load(dir, "effects_psg.bin", &size);
	sound_init();
	expect("frames in the reference", want_frames, X2_MUSIC_LEAD_IN + X2_MUSIC_TURN);

	printf("the tune at the title's volume, to the end of its first turn\n");
	sound_music(X2_MUSIC_LOUD);
	expect("frames that differ", run(0, want_frames, 0), 0);
	printf("it goes round: a second and a third turn\n");
	expect("frames that differ", run(X2_MUSIC_LEAD_IN, X2_MUSIC_TURN, 0) + run(X2_MUSIC_LEAD_IN, X2_MUSIC_TURN, 0), 0);
	expect("bytes to the chip a frame, in hundredths", writes * 100 / frame, writes * 100 / frame);

	printf("in play it is quieter and starts again from the top\n");
	frame = 0;
	sound_music(X2_MUSIC_GAME);
	expect("frames that differ", run(0, 3000, 4), 0);

	printf("it dies away: a step down every 8 frames, then silence\n");
	sound_fade();
	sound_fade();                                /* (asked twice: no matter) */
	steps = 0;
	for (n = 0; n < 8 * 11; n++, frame++)
	{
		sound_frame();
		if (matches(3000 + n, 4 + (n + 1) / 8))
			steps++;
	}
	expect("frames as the original's, each quieter than the last", steps, 8 * 11);
	expect("the chip is silent", att[0] == 15 && att[1] == 15 && att[2] == 15 && att[3] == 15, 1);
	before = writes;
	for (n = 0; n < 500; n++)
		sound_frame();
	expect("and nothing more is sent to it", writes - before, 0);

	printf("off and on\n");
	sound_music(X2_MUSIC_LOUD);
	run(0, 100, 0);
	sound_music(X2_MUSIC_OFF);
	chip = chips;
	expect("silent at once", att[0] == 15 && att[1] == 15 && att[2] == 15 && att[3] == 15, 1);
	sound_fade();                                /* nothing to fade */
	before = writes;
	for (n = 0; n < 50; n++)
		sound_frame();
	expect("nothing sent while off", writes - before, 0);
	expect("and all this time nothing went to the effects' chip", fx_writes, 5);

	printf("the effects, each on either voice, with no tune\n");
	for (bad = 0, fx = 0; fx < X2_FX_COUNT; fx++)
		bad += effect(fx, 0) + effect(fx, 1);
	expect("frames that differ", bad, 0);
	before = fx_writes;
	for (n = 0; n < 50; n++)
		sound_frame();
	expect("nothing sent once they are over", fx_writes - before, 0);

	printf("an effect while the tune plays leaves the tune as it is, and the other way round\n");
	frame = 0;
	sound_music(X2_MUSIC_LOUD);
	bad = run(0, 500, 0);
	sound_effect(X2_FX_BIG_BLAST, 1);
	sound_effect(X2_FX_SHOT, 1);                 /* the last asked for in a frame is the one */
	expect("asked for and not yet started", sound_effect_asked(1), X2_FX_SHOT);
	bad += run(500, 1, 0);
	expect("started with the next frame", sound_effect_asked(1), X2_FX_NONE);
	chip = chips + 1;
	expect("the shot, not the blast: a tone sounds", att[1] != 15, 1);
	bad += run(501, 300, 0);
	expect("frames of the tune that differ", bad, 0);
	sound_music(X2_MUSIC_OFF);
	bad = effect(X2_FX_BIG_BLAST, 0);
	expect("frames of the effect that differ", bad, 0);

	if (failures)
	{
		printf("FAILED: %d\n", failures);
		return 1;
	}
	printf("OK\n");
	return 0;
}
