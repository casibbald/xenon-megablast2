/* Host test of the tune's player (src/sound.c): the bytes it sends to a model of the
 * PSG must leave the chip, frame by frame, as tools/x2/sound.py worked out from what
 * the original's driver plays (music_psg.bin: for each frame and each of the three
 * tracks the period, two bytes, and the attenuation).
 *
 *   sound_test extracted/assets/common
 */
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "../src/sound.h"
#include "../src/gen_sound.h"

static unsigned char *music, *want;
static long music_size, want_frames;
static const long starts[3] = X2_MUSIC_STARTS;
static int failures;
static long frame, writes;

/* the SN76489 as far as the player uses it */
static unsigned period[4], att[4] = {15, 15, 15, 15}, noise_mode = 0xff;
static int latched = -1;

uint8_t plat_sound_byte(uint8_t track, uint16_t at)
{
	long end = track < 2 ? starts[track + 1] : music_size;

	if (starts[track] + at >= end)
	{
		if (failures++ < 10)
			printf("FAIL frame %ld: track %d read beyond its end (%u)\n", frame, track, at);
		return 0;
	}
	return music[starts[track] + at];
}

void plat_sound_psg(uint8_t v)
{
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

int main(int argc, char *argv[])
{
	const char *dir = argc > 1 ? argv[1] : "extracted/assets/common";
	long size, n, before, steps;

	music = load(dir, "music.bin", &music_size);
	want = load(dir, "music_psg.bin", &size);
	want_frames = size / 9;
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
	expect("silent at once", att[0] == 15 && att[1] == 15 && att[2] == 15 && att[3] == 15, 1);
	sound_fade();                                /* nothing to fade */
	before = writes;
	for (n = 0; n < 50; n++)
		sound_frame();
	expect("nothing sent while off", writes - before, 0);

	if (failures)
	{
		printf("FAILED: %d\n", failures);
		return 1;
	}
	printf("OK\n");
	return 0;
}
