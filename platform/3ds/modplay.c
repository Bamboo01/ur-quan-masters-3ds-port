/* A ProTracker module player that leaves the sound to someone else; see
 * modplay.h. Follows ProTracker 2.3's replay routine (4 channels, 31
 * samples, effects 0-F and E0-EF; E0 filter, E3 glissando, E8 and EF do
 * nothing here), except where UQM's modules need what MikMod, which plays
 * them upstream, does instead: notes in seven octaves, not three (a third
 * of the modules use notes outside ProTracker's), read from the patterns
 * as MikMod reads them, and slides not held to ProTracker's range. */

#include <stdlib.h>
#include <string.h>
#include <math.h>

#include "modplay.h"

#define NOTES 84
#define PERIOD_MIN 14
#define PERIOD_MAX 3424

/* MikMod's periods for finetune 0 (npertab in its MOD loader), C-0 to
 * B-6; C-1 to B-3 are ProTracker's. */
static const short basePeriods[NOTES] =
{
	1712, 1616, 1524, 1440, 1356, 1280, 1208, 1140, 1076, 1016, 960, 906,
	856, 808, 762, 720, 678, 640, 604, 570, 538, 508, 480, 453,
	428, 404, 381, 360, 339, 320, 302, 285, 269, 254, 240, 226,
	214, 202, 190, 180, 170, 160, 151, 143, 135, 127, 120, 113,
	107, 101, 95, 90, 85, 80, 75, 71, 67, 63, 60, 56,
	53, 50, 47, 45, 42, 40, 37, 35, 33, 31, 30, 28,
	27, 25, 23, 22, 21, 20, 18, 17, 16, 15, 15, 14,
};

/* The same for each finetune (-8..7, index ft + 8). */
static short periods[16][NOTES];
static int periodsMade;

static const unsigned char sine[32] =
{
	0, 24, 49, 74, 97, 120, 141, 161, 180, 197, 212, 224, 235, 244, 250,
	253, 255, 253, 250, 244, 235, 224, 212, 197, 180, 161, 141, 120, 97,
	74, 49, 24,
};

static void
makePeriods (void)
{
	int ft, n;

	if (periodsMade)
		return;
	for (ft = -8; ft < 8; ft++)
		for (n = 0; n < NOTES; n++)
			periods[ft + 8][n] = (short) floor (basePeriods[n]
					* pow (2.0, -ft / 96.0) + 0.5);
	periodsMade = 1;
}

/* The note of a period as written in a pattern: as MikMod reads it, the
 * first (lowest) note whose period is not above it. */
static int
noteOf (int period)
{
	int n;

	for (n = 0; n < NOTES; n++)
		if (period >= basePeriods[n])
			return n;
	return NOTES - 1;
}

/* The period of a pattern's period with a finetune. */
static int
tunedPeriod (int period, int finetune)
{
	return periods[finetune + 8][noteOf (period)];
}

/* The note a period with a finetune is nearest to. */
static int
tunedNote (int period, int finetune)
{
	int n, best = 0, bestDiff = 1 << 30;

	for (n = 0; n < NOTES; n++)
	{
		int d = abs (periods[finetune + 8][n] - period);
		if (d < bestDiff)
		{
			bestDiff = d;
			best = n;
		}
	}
	return best;
}

static unsigned
be16 (const unsigned char *p)
{
	return ((unsigned) p[0] << 8) | p[1];
}

int
mod_load (MOD_SONG *song, const unsigned char *data, unsigned size)
{
	unsigned i, pos;
	int maxPattern = 0;

	makePeriods ();
	memset (song, 0, sizeof *song);
	if (size < 1084 || memcmp (data + 1080, "M.K.", 4) != 0)
		return -1;

	song->songLength = data[950];
	song->restart = data[951];
	if (song->songLength < 1 || song->songLength > 128)
		return -1;
	if (song->restart >= song->songLength)
		song->restart = 0;
	memcpy (song->orders, data + 952, 128);
	for (i = 0; i < 128; i++)
		if (song->orders[i] > maxPattern)
			maxPattern = song->orders[i];
	song->numPatterns = maxPattern + 1;

	pos = 1084 + (unsigned) song->numPatterns * 1024;
	if (pos > size)
		return -1;
	song->patterns = malloc ((size_t) song->numPatterns * 1024);
	if (song->patterns == NULL)
		return -1;
	memcpy (song->patterns, data + 1084, (size_t) song->numPatterns * 1024);

	for (i = 1; i < MOD_SAMPLES; i++)
	{
		const unsigned char *h = data + 20 + 30 * (i - 1);
		MOD_SAMPLE *s = &song->samples[i];
		unsigned length = be16 (h + 22) * 2;
		unsigned loopStart = be16 (h + 26) * 2;
		unsigned loopLength = be16 (h + 28) * 2;
		int ft = h[24] & 0x0F;

		s->finetune = ft > 7 ? ft - 16 : ft;
		s->volume = h[25] > 64 ? 64 : h[25];
		s->offset = song->sampleDataSize;
		if (pos + length > size)
			length = pos < size ? size - pos : 0;
		s->length = length;
		pos += length;
		song->sampleDataSize += length;

		if (loopLength > 2 && loopStart + loopLength > length
				&& loopStart / 2 + loopLength <= length)
			loopStart /= 2;  /* old modules give the loop start in words */
		if (loopLength > 2 && loopStart < length)
		{
			if (loopStart + loopLength > length)
				loopLength = length - loopStart;
			s->loopStart = loopStart;
			s->loopLength = loopLength;
		}
	}

	song->sampleData = malloc (song->sampleDataSize ? song->sampleDataSize
			: 1);
	if (song->sampleData == NULL)
	{
		free (song->patterns);
		song->patterns = NULL;
		return -1;
	}
	memcpy (song->sampleData, data + 1084 + song->numPatterns * 1024,
			song->sampleDataSize);
	return 0;
}

void
mod_free (MOD_SONG *song)
{
	free (song->patterns);
	free (song->sampleData);
	memset (song, 0, sizeof *song);
}

void
mod_start (MOD_PLAYER *p, const MOD_SONG *song, int looping)
{
	makePeriods ();
	memset (p, 0, sizeof *p);
	p->song = song;
	p->speed = 6;
	p->tempo = 125;
	p->looping = looping;
}

unsigned
mod_tickMicros (const MOD_PLAYER *p)
{
	return 2500000u / (unsigned) (p->tempo > 0 ? p->tempo : 125);
}

/* As MikMod has it, whose pitch UQM's players know: 8363 Hz at period 428
 * (C-2), the PC trackers' rule, about 0.9% above an Amiga's PAL clock. */
double
mod_periodRate (int period)
{
	return period > 0 ? 8363.0 * 428.0 / period : 0.0;
}

static int
clampPeriod (int period)
{
	if (period < PERIOD_MIN)
		return PERIOD_MIN;
	if (period > PERIOD_MAX)
		return PERIOD_MAX;
	return period;
}

static void
volumeSlide (MOD_CHANNEL *c)
{
	int up = c->param >> 4, down = c->param & 0x0F;

	if (up)
		c->volume += up;
	else
		c->volume -= down;
	if (c->volume > 64)
		c->volume = 64;
	if (c->volume < 0)
		c->volume = 0;
}

static void
tonePorta (MOD_CHANNEL *c)
{
	if (c->portaTarget == 0 || c->period == 0)
		return;
	if (c->period < c->portaTarget)
	{
		c->period += c->portaSpeed;
		if (c->period > c->portaTarget)
			c->period = c->portaTarget;
	}
	else if (c->period > c->portaTarget)
	{
		c->period -= c->portaSpeed;
		if (c->period < c->portaTarget)
			c->period = c->portaTarget;
	}
	if (c->period == c->portaTarget)
		c->portaTarget = 0;
}

/* A waveform's value (0..255) at a position (0..255; the second half is
 * the negative one) for vibrato and tremolo. */
static int
waveValue (int wave, int pos)
{
	int i = (pos >> 2) & 0x1F;

	switch (wave & 3)
	{
		case 0:
			return sine[i];
		case 1:
			return (pos & 0x80) ? 255 - i * 8 : i * 8;
		default:
			return 255;
	}
}

static void
trigger (MOD_CHANNEL *c, unsigned offset)
{
	c->out.trigger = 1;
	c->out.offset = offset;
}

/* Tick 0 of a row: the row's note, sample and effect. */
static void
startRow (MOD_PLAYER *p, int n, const unsigned char *cell, int repeat)
{
	MOD_CHANNEL *c = &p->ch[n];
	const MOD_SONG *song = p->song;
	int sample = (cell[0] & 0xF0) | (cell[2] >> 4);
	int period = ((cell[0] & 0x0F) << 8) | cell[1];
	int x, y;

	if (repeat)
		return;  /* a pattern delay repeats the effects, not the notes */

	c->effect = cell[2] & 0x0F;
	c->param = cell[3];
	x = c->param >> 4;
	y = c->param & 0x0F;

	if (sample > 0 && sample < MOD_SAMPLES)
	{
		c->sample = sample;
		c->volume = song->samples[sample].volume;
		c->finetune = song->samples[sample].finetune;
	}

	if (c->effect == 0xE && x == 5)
		c->finetune = y > 7 ? y - 16 : y;

	if (period)
	{
		if (c->effect == 3 || c->effect == 5)
		{	/* Slide to the note, not play it. */
			c->portaTarget = tunedPeriod (period, c->finetune);
			if (c->portaTarget == c->period)
				c->portaTarget = 0;
		}
		else if (c->effect == 0xE && x == 0xD && y > 0)
		{	/* Played later in the row. */
			c->notePeriod = tunedPeriod (period, c->finetune);
			c->noteSample = c->sample;
		}
		else
		{
			unsigned offset = 0;

			c->period = tunedPeriod (period, c->finetune);
			if (c->effect == 9)
			{
				if (c->param)
					c->offsetMem = (unsigned) c->param << 8;
				offset = c->offsetMem;
			}
			if (!(c->vibWave & 4))
				c->vibPos = 0;
			if (!(c->tremWave & 4))
				c->tremPos = 0;
			if (c->sample)
				trigger (c, offset);
		}
	}

	switch (c->effect)
	{
		case 3:
			if (c->param)
				c->portaSpeed = c->param;
			break;
		case 4:
			if (x)
				c->vibSpeed = x;
			if (y)
				c->vibDepth = y;
			break;
		case 7:
			if (x)
				c->tremSpeed = x;
			if (y)
				c->tremDepth = y;
			break;
		case 0xB:
			if (!p->looping && c->param <= p->order)
			{	/* Back: the song is over after this row. */
				p->breakPending = 2;
				break;
			}
			if (p->breakPending != 2)
			{
				if (!p->breakPending)
					p->nextRow = 0;
				p->nextOrder = c->param;
				p->breakPending = 1;
			}
			break;
		case 0xC:
			c->volume = c->param > 64 ? 64 : c->param;
			break;
		case 0xD:
			if (p->breakPending != 2)
			{
				if (!p->breakPending)
					p->nextOrder = p->order + 1;
				p->nextRow = x * 10 + y;
				if (p->nextRow > 63)
					p->nextRow = 0;
				p->breakPending = 1;
			}
			break;
		case 0xE:
			switch (x)
			{
				case 1:
					if (c->period)
						c->period = clampPeriod (c->period - y);
					break;
				case 2:
					if (c->period)
						c->period = clampPeriod (c->period + y);
					break;
				case 4:
					c->vibWave = y;
					break;
				case 6:
					if (y == 0)
						c->loopRow = p->row;
					else if (p->breakPending != 2)
					{
						if (c->loopCount == 0)
							c->loopCount = y;
						else
							c->loopCount--;
						if (c->loopCount)
						{
							p->nextOrder = p->order;
							p->nextRow = c->loopRow;
							p->breakPending = 1;
						}
					}
					break;
				case 7:
					c->tremWave = y;
					break;
				case 0xA:
					c->volume = c->volume + y > 64 ? 64 : c->volume + y;
					break;
				case 0xB:
					c->volume = c->volume - y < 0 ? 0 : c->volume - y;
					break;
				case 0xC:
					if (y == 0)
						c->volume = 0;
					break;
				case 0xE:
					if (p->patternDelay == 0)
						p->patternDelay = y;
					break;
			}
			break;
		case 0xF:
			if (c->param == 0)
				break;
			if (c->param < 32)
				p->speed = c->param;
			else
				p->tempo = c->param;
			break;
	}
}

/* A tick after the first of a row: the slides and wobbles. */
static void
continueRow (MOD_PLAYER *p, int n)
{
	MOD_CHANNEL *c = &p->ch[n];
	int x = c->param >> 4, y = c->param & 0x0F;

	switch (c->effect)
	{
		case 1:
			if (c->period)
				c->period = clampPeriod (c->period - c->param);
			break;
		case 2:
			if (c->period)
				c->period = clampPeriod (c->period + c->param);
			break;
		case 3:
			tonePorta (c);
			break;
		case 5:
			tonePorta (c);
			volumeSlide (c);
			break;
		case 6:
			volumeSlide (c);
			break;
		case 0xA:
			volumeSlide (c);
			break;
		case 0xE:
			if (x == 9 && y && p->tick % y == 0 && c->sample)
				trigger (c, 0);
			else if (x == 0xC && p->tick == y)
				c->volume = 0;
			else if (x == 0xD && p->tick == y && c->notePeriod)
			{
				c->period = c->notePeriod;
				c->notePeriod = 0;
				if (c->noteSample)
					trigger (c, 0);
			}
			break;
	}
}

/* What the channel plays now, with arpeggio, vibrato and tremolo. */
static void
output (MOD_PLAYER *p, int n)
{
	MOD_CHANNEL *c = &p->ch[n];
	int period = c->period;
	int volume = c->volume;
	int x = c->param >> 4, y = c->param & 0x0F;

	if (p->tick > 0)
	{
		if (c->effect == 0 && c->param && period)
		{	/* Arpeggio */
			int step = p->tick % 3 == 1 ? x : p->tick % 3 == 2 ? y : 0;
			if (step)
			{
				int note = tunedNote (period, c->finetune) + step;
				period = periods[c->finetune + 8][note >= NOTES ? NOTES - 1
						: note];
			}
		}
		if ((c->effect == 4 || c->effect == 6) && period)
		{
			int delta = waveValue (c->vibWave, c->vibPos) * c->vibDepth >> 7;
			period += (c->vibPos & 0x80) ? -delta : delta;
			c->vibPos = (c->vibPos + (c->vibSpeed << 2)) & 0xFF;
		}
		if (c->effect == 7)
		{
			int delta = waveValue (c->tremWave, c->tremPos) * c->tremDepth >> 6;
			volume += (c->tremPos & 0x80) ? -delta : delta;
			if (volume < 0)
				volume = 0;
			if (volume > 64)
				volume = 64;
			c->tremPos = (c->tremPos + (c->tremSpeed << 2)) & 0xFF;
		}
	}

	c->out.sample = c->sample;
	c->out.period = period;
	c->out.volume = volume;
}

static void
endSong (MOD_PLAYER *p)
{
	int n;

	p->ended = 1;
	for (n = 0; n < MOD_CHANNELS; n++)
	{
		memset (&p->ch[n].out, 0, sizeof p->ch[n].out);
		p->ch[n].out.stop = 1;
	}
}

void
mod_tick (MOD_PLAYER *p)
{
	const MOD_SONG *song = p->song;
	int n;

	if (p->ended)
	{
		endSong (p);
		return;
	}

	for (n = 0; n < MOD_CHANNELS; n++)
		p->ch[n].out.trigger = 0;

	if (p->tick == 0)
	{
		const int pattern = song->orders[p->order];
		const unsigned char *row;

		if (pattern >= song->numPatterns)
		{
			endSong (p);
			return;
		}
		row = song->patterns + pattern * 1024 + p->row * 16;
		for (n = 0; n < MOD_CHANNELS; n++)
			startRow (p, n, row + n * 4, p->repeatRow);
	}
	else
	{
		for (n = 0; n < MOD_CHANNELS; n++)
			continueRow (p, n);
	}

	for (n = 0; n < MOD_CHANNELS; n++)
		output (p, n);

	/* On to the next tick, and maybe row. */
	if (++p->tick < p->speed)
		return;
	p->tick = 0;

	if (p->patternDelay > 0)
	{	/* The row again (its effects, not its notes). */
		p->patternDelay--;
		p->repeatRow = 1;
		return;
	}
	p->repeatRow = 0;

	if (p->breakPending == 2)
	{
		endSong (p);
		return;
	}
	if (p->breakPending)
	{
		p->order = p->nextOrder;
		p->row = p->nextRow;
		p->breakPending = 0;
	}
	else if (++p->row >= 64)
	{
		p->row = 0;
		p->order++;
	}
	if (p->order >= song->songLength)
	{
		if (!p->looping)
		{
			endSong (p);
			return;
		}
		p->order = song->restart;
		for (n = 0; n < MOD_CHANNELS; n++)
			p->ch[n].loopCount = 0;
	}
}
