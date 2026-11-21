/* Plays a module with platform/3ds/modplay.c the way platform/3ds/moddsp.c
 * has the 3DS's DSP play it, into a WAV file, so that the player can be
 * checked on a PC (against MikMod's rendering of the same module).
 *
 *   render <in.mod> <out.wav> [seconds] [--loop]
 *
 * Without --loop the song plays once, as a victory tune does, and the
 * length it took is printed. The voices work like the DSP's: a triggered
 * sample plays to its loop's end, then the loop over and over; linear
 * interpolation; the same levels and left-right placing as moddsp.c.
 *
 * Build (any C compiler):
 *   cc -O2 -I platform/3ds tools/modtest/render.c platform/3ds/modplay.c -lm
 */

#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "modplay.h"

#define RATE 44100
/* As moddsp.c. */
#define LEVEL 0.46f
#define NEAR_SIDE 0.75f
#define FAR_SIDE  0.25f

typedef struct
{
	int active;
	const signed char *data;   /* the sample */
	double pos;                /* in the sample */
	unsigned end;              /* of what plays first */
	int loops;
	unsigned loopStart, loopEnd;
	int inLoop;
	double rate;
	float left, right;
} VOICE;

static VOICE voices[MOD_CHANNELS];

static void
startVoice (const MOD_SONG *song, VOICE *v, const MOD_VOICE *mv)
{
	const MOD_SAMPLE *s;
	unsigned start, end;

	v->active = 0;
	if (mv->sample <= 0 || mv->sample >= MOD_SAMPLES)
		return;
	s = &song->samples[mv->sample];
	if (s->length == 0)
		return;
	start = mv->offset;
	end = s->loopLength ? s->loopStart + s->loopLength : s->length;
	if (start >= end)
	{
		if (!s->loopLength)
			return;
		start = s->loopStart;
	}
	v->data = song->sampleData + s->offset;
	v->pos = start;
	v->end = end;
	v->loops = s->loopLength != 0;
	v->loopStart = s->loopStart;
	v->loopEnd = s->loopStart + s->loopLength;
	v->inLoop = 0;
	v->active = 1;
}

static float
voiceSample (VOICE *v)
{
	unsigned i, j;
	double frac;
	float a, b;

	if (!v->active)
		return 0.0f;
	i = (unsigned) v->pos;
	frac = v->pos - i;
	j = i + 1;
	if (j >= v->end)
		j = v->loops ? v->loopStart : i;
	a = v->data[i] / 128.0f;
	b = v->data[j] / 128.0f;
	v->pos += v->rate / RATE;
	if (v->pos >= v->end)
	{
		if (v->loops)
		{
			double over = v->pos - v->end;
			unsigned len = v->loopEnd - v->loopStart;
			v->pos = v->loopStart + (len ? fmod (over, len) : 0);
			v->end = v->loopEnd;
			v->inLoop = 1;
		}
		else
			v->active = 0;
	}
	return a + (float) frac * (b - a);
}

static void
put16 (FILE *f, unsigned v)
{
	fputc (v & 0xFF, f);
	fputc ((v >> 8) & 0xFF, f);
}

static void
put32 (FILE *f, unsigned v)
{
	put16 (f, v & 0xFFFF);
	put16 (f, v >> 16);
}

int
main (int argc, char **argv)
{
	FILE *in, *out;
	unsigned char *data;
	long size;
	MOD_SONG song;
	MOD_PLAYER player;
	double seconds = 60.0, carry = 0.0;
	unsigned long frames = 0, maxFrames;
	int looping = 0, i, n;

	if (argc < 3)
	{
		fprintf (stderr, "render <in.mod> <out.wav> [seconds] [--loop]\n");
		return 2;
	}
	for (i = 3; i < argc; i++)
	{
		if (strcmp (argv[i], "--loop") == 0)
			looping = 1;
		else
			seconds = atof (argv[i]);
	}
	maxFrames = (unsigned long) (seconds * RATE);

	in = fopen (argv[1], "rb");
	if (in == NULL)
	{
		perror (argv[1]);
		return 1;
	}
	fseek (in, 0, SEEK_END);
	size = ftell (in);
	fseek (in, 0, SEEK_SET);
	data = malloc (size);
	if (fread (data, 1, size, in) != (size_t) size)
		return 1;
	fclose (in);
	if (mod_load (&song, data, (unsigned) size) != 0)
	{
		fprintf (stderr, "%s: not a 4-channel ProTracker module\n", argv[1]);
		return 1;
	}
	free (data);

	out = fopen (argv[2], "wb");
	fwrite ("RIFF\0\0\0\0WAVEfmt ", 1, 16, out);
	put32 (out, 16);
	put16 (out, 1);
	put16 (out, 2);
	put32 (out, RATE);
	put32 (out, RATE * 4);
	put16 (out, 4);
	put16 (out, 16);
	fwrite ("data\0\0\0\0", 1, 8, out);

	mod_start (&player, &song, looping);
	memset (voices, 0, sizeof voices);
	while (frames < maxFrames && !player.ended)
	{
		double tickFrames;
		unsigned long count;

		mod_tick (&player);
		for (n = 0; n < MOD_CHANNELS; n++)
		{
			const MOD_VOICE *mv = &player.ch[n].out;
			VOICE *v = &voices[n];
			const float g = mv->volume / 64.0f * LEVEL;
			const int left = (n == 0 || n == 3);

			if (mv->stop)
			{
				v->active = 0;
				continue;
			}
			if (mv->trigger)
				startVoice (&song, v, mv);
			if (mv->period > 0)
			{	/* As moddsp.c: at most 4 times the DSP's rate. */
				v->rate = mod_periodRate (mv->period);
				if (v->rate > 4 * 32728.0)
					v->rate = 4 * 32728.0;
			}
			v->left = g * (left ? NEAR_SIDE : FAR_SIDE);
			v->right = g * (left ? FAR_SIDE : NEAR_SIDE);
		}
		if (player.ended)
			break;

		tickFrames = mod_tickMicros (&player) * (RATE / 1e6) + carry;
		count = (unsigned long) tickFrames;
		carry = tickFrames - count;
		for (; count > 0 && frames < maxFrames; count--, frames++)
		{
			float l = 0.0f, r = 0.0f;
			for (n = 0; n < MOD_CHANNELS; n++)
			{
				const float s = voiceSample (&voices[n]);
				l += s * voices[n].left;
				r += s * voices[n].right;
			}
			l = l > 1.0f ? 1.0f : l < -1.0f ? -1.0f : l;
			r = r > 1.0f ? 1.0f : r < -1.0f ? -1.0f : r;
			put16 (out, (unsigned) (short) (l * 32767.0f) & 0xFFFF);
			put16 (out, (unsigned) (short) (r * 32767.0f) & 0xFFFF);
		}
	}

	fseek (out, 4, SEEK_SET);
	put32 (out, 36 + frames * 4);
	fseek (out, 40, SEEK_SET);
	put32 (out, frames * 4);
	fclose (out);
	printf ("%s: %.2f s%s\n", argv[1], frames / (double) RATE,
			player.ended ? " (to its end)" : "");
	mod_free (&song);
	return 0;
}
