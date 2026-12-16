/* A ProTracker module player that leaves the sound to someone else.
 *
 * UQM's PC music is 63 four-channel ProTracker modules ("M.K."). This
 * reads one and works out, tick by tick (50 a second at the usual tempo),
 * what each of its four channels plays: which sample from where, at what
 * pitch (an Amiga period) and volume. It makes no sound itself: on the 3DS
 * moddsp.c hands that to four voices of the DSP, which resample and mix
 * in hardware, as the Amiga's Paula did; tools/modtest renders it to a
 * WAV file on a PC, for checking.
 *
 * Plain C, no 3DS or UQM headers. Not thread-safe: one caller at a time. */

#ifndef MODPLAY_H_
#define MODPLAY_H_

#define MOD_CHANNELS 4
#define MOD_SAMPLES  32  /* 1..31 used */

typedef struct
{
	unsigned offset;      /* of its data in the module's sample data */
	unsigned length;      /* bytes */
	unsigned loopStart;   /* bytes */
	unsigned loopLength;  /* bytes; 0: no loop */
	int finetune;         /* -8..7, eighths of a semitone */
	int volume;           /* 0..64 */
} MOD_SAMPLE;

typedef struct
{
	MOD_SAMPLE samples[MOD_SAMPLES];
	unsigned char orders[128];
	int songLength;
	int restart;
	int numPatterns;
	unsigned char *patterns;     /* numPatterns * 1024 bytes */
	signed char *sampleData;     /* all samples, 8-bit signed */
	unsigned sampleDataSize;
} MOD_SONG;

/* What one channel plays after a tick. */
typedef struct
{
	int trigger;          /* start the sample afresh, from "offset" */
	int sample;           /* 1..31; 0: nothing to play */
	unsigned offset;      /* bytes into the sample, if triggered */
	int period;           /* Amiga period; 0: silent */
	int volume;           /* 0..64 */
	int stop;             /* stop the channel (the song ended) */
} MOD_VOICE;

typedef struct
{
	int sample, volume, finetune;
	int period, portaTarget, portaSpeed;
	int vibSpeed, vibDepth, vibPos, vibWave;
	int tremSpeed, tremDepth, tremPos, tremWave;
	int effect, param;
	int notePeriod, noteSample;  /* the row's note, for a note delay */
	unsigned offsetMem;          /* 9xx */
	int loopRow, loopCount;      /* E6x */
	MOD_VOICE out;
} MOD_CHANNEL;

typedef struct
{
	const MOD_SONG *song;
	MOD_CHANNEL ch[MOD_CHANNELS];
	int order, row, tick;
	int speed, tempo;
	int breakPending, nextOrder, nextRow;
	int patternDelay;            /* rows still to repeat (EEx) */
	int repeatRow;               /* playing a row again for a delay */
	int looping;                 /* the song starts over at its end */
	int ended;
} MOD_PLAYER;

/* Reads a module from memory (copied; "data" can be freed). Returns 0 on
 * success, -1 if it is not a 4-channel ProTracker module. */
int mod_load (MOD_SONG *song, const unsigned char *data, unsigned size);
void mod_free (MOD_SONG *song);

/* The song from the start. "looping": start over at its end; otherwise it
 * ends there. Jumps back are followed either way, as in UQM's MikMod. */
void mod_start (MOD_PLAYER *p, const MOD_SONG *song, int looping);

/* Plays one tick: afterwards p->ch[i].out says what channel i plays, and
 * p->ended whether the song is over (the channels then stop). */
void mod_tick (MOD_PLAYER *p);

/* How long the next tick lasts, in microseconds (20000 at tempo 125). */
unsigned mod_tickMicros (const MOD_PLAYER *p);

/* An Amiga period as a sample rate, in Hz (as MikMod reckons it). */
double mod_periodRate (int period);

#endif /* MODPLAY_H_ */
