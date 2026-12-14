/* UQM's ProTracker modules played by the 3DS's DSP; see moddsp.h.
 *
 * Each module's samples are copied once into linear memory, where the DSP
 * can read them. A thread of its own (on the New 3DS's third core when
 * there is one) wakes at every tick of the song, 50 times a second at the
 * usual tempo, has modplay.c work out what the four channels play, and
 * hands that to DSP channels FIRST_CHANNEL.. (SDL's sound is on channel
 * 0): a triggered note queues the sample up to its loop's end, then the
 * loop itself as a buffer the DSP repeats; the pitch is the channel's
 * sample rate, the volume and the Amiga's left-right placing its mix. */

#include <3ds.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "modplay.h"
#include "moddsp.h"
#ifdef UQM3DS_DEBUG_TOOLS
#	include "libs/log.h"
#endif

#define FIRST_CHANNEL 20
#define MAX_RATE      (4.0f * NDSP_SAMPLE_RATE)
#define MAX_MODULES   48

/* The music's level relative to SDL's (the game's sound effects and
 * other music), matched to MikMod's output for the same modules (see
 * tools/modtest). Per channel, at full volume. */
#define LEVEL 0.46f
/* The Amiga's channels 0 and 3 are on the left, 1 and 2 on the right;
 * UQM has MikMod bring them halfway to the middle (md_pansep 64). */
#define NEAR_SIDE 0.75f
#define FAR_SIDE  0.25f

typedef struct
{
	const void *key;
	MOD_SONG song;
	signed char *data;     /* the samples, in linear memory */
} DSP_MODULE;

static DSP_MODULE *modules[MAX_MODULES];

static int tried, ready;
static LightLock lock;
static Thread thread;
static volatile int quitting;

static MOD_PLAYER player;
static DSP_MODULE *current;
static int playing, paused;
static u64 nextTick, pausedAt;
static float volume = 1.0f;
#ifdef UQM3DS_DEBUG_TOOLS
static unsigned debugTicks;
#endif

/* Two sets of buffers per voice, used in turn: a set just cleared from a
 * voice may still be looked at by the DSP code for a moment. */
static ndspWaveBuf waveBufs[MOD_CHANNELS][2][2];
static int bufSet[MOD_CHANNELS];
static int lastVolume[MOD_CHANNELS];

#define TICKS_PER_USEC (SYSCLOCK_ARM11 / 1000000.0)

static void
setMix (int n, int vol)
{
	float mix[12];
	const float g = vol / 64.0f * volume * LEVEL;
	const int left = (n == 0 || n == 3);

	memset (mix, 0, sizeof mix);
	mix[0] = g * (left ? NEAR_SIDE : FAR_SIDE);
	mix[1] = g * (left ? FAR_SIDE : NEAR_SIDE);
	ndspChnSetMix (FIRST_CHANNEL + n, mix);
	lastVolume[n] = vol;
}

static void
silenceAll (void)
{
	int n;
	for (n = 0; n < MOD_CHANNELS; n++)
		ndspChnWaveBufClear (FIRST_CHANNEL + n);
}

static void
startVoice (int n, const MOD_VOICE *v)
{
	const int c = FIRST_CHANNEL + n;
	const MOD_SAMPLE *s;
	unsigned start, end;
	ndspWaveBuf *a, *b;

	ndspChnWaveBufClear (c);
	if (v->sample <= 0 || v->sample >= MOD_SAMPLES)
		return;
	s = &current->song.samples[v->sample];
	if (s->length == 0)
		return;
	start = v->offset;
	end = s->loopLength ? s->loopStart + s->loopLength : s->length;
	if (start >= end)
	{
		if (!s->loopLength)
			return;  /* past the end of a sample that does not loop */
		start = s->loopStart;
	}

	bufSet[n] ^= 1;
	a = &waveBufs[n][bufSet[n]][0];
	b = &waveBufs[n][bufSet[n]][1];
	memset (a, 0, sizeof *a);
	a->data_pcm8 = current->data + s->offset + start;
	a->nsamples = end - start;
	ndspChnWaveBufAdd (c, a);
	if (s->loopLength)
	{
		memset (b, 0, sizeof *b);
		b->data_pcm8 = current->data + s->offset + s->loopStart;
		b->nsamples = s->loopLength;
		b->looping = true;
		ndspChnWaveBufAdd (c, b);
	}
}

/* What the player worked out for this tick, to the DSP. */
static void
apply (void)
{
	int n;

	for (n = 0; n < MOD_CHANNELS; n++)
	{
		const MOD_VOICE *v = &player.ch[n].out;
		const int c = FIRST_CHANNEL + n;

		if (v->stop)
		{
			ndspChnWaveBufClear (c);
			continue;
		}
		if (v->trigger)
			startVoice (n, v);
		if (v->period > 0)
		{	/* At most 4 times the DSP's own rate: a few modules have
			 * notes far above anything the DSP is known to take. */
			float rate = (float) mod_periodRate (v->period);
			if (rate > MAX_RATE)
				rate = MAX_RATE;
			ndspChnSetRate (c, rate);
		}
		if (v->volume != lastVolume[n] || v->trigger)
			setMix (n, v->volume);
	}
}

static void
tickThread (void *arg)
{
	(void) arg;
	while (!quitting)
	{
		s64 wait = 10000000;  /* ns; nothing playing: look again soon */

		LightLock_Lock (&lock);
		if (current != NULL && playing && !paused)
		{
			const u64 now = svcGetSystemTick ();
			int ticks = 0;

			while (now >= nextTick && playing)
			{
				mod_tick (&player);
				apply ();
#ifdef UQM3DS_DEBUG_TOOLS
				/* Once a second: where the song is, what the voices do. */
				if (++debugTicks % 50 == 0)
				{
					int n;
					char v[MOD_CHANNELS * 12 + 1], *q = v;
					for (n = 0; n < MOD_CHANNELS; n++)
						q += sprintf (q, " %c%lu",
								ndspChnIsPlaying (FIRST_CHANNEL + n)
								? '+' : '-', (unsigned long)
								ndspChnGetSamplePos (FIRST_CHANNEL + n));
					log_add (log_Info, "[3ds] dspmusic: order %d row %d "
							"tempo %d speed %d, voices%s", player.order,
							player.row, player.tempo, player.speed, v);
				}
#endif
				nextTick += (u64) (mod_tickMicros (&player)
						* TICKS_PER_USEC);
				if (player.ended)
					playing = 0;
				if (++ticks == 8)
				{	/* Far behind (the system was busy): go on from now. */
					nextTick = now;
					break;
				}
			}
			if (playing && nextTick > now)
				wait = (s64) ((nextTick - now) / TICKS_PER_USEC * 1000.0);
		}
		LightLock_Unlock (&lock);
		if (wait > 25000000)
			wait = 25000000;
		if (wait < 200000)
			wait = 200000;
		svcSleepThread (wait);
	}
}

int
UQM3DS_ModReady (void)
{
	bool isNew = false;
	s32 prio = 0x30;
	int n;

	if (tried)
		return ready;
	tried = 1;
	if (R_FAILED (ndspInit ()))
		return 0;  /* no DSP firmware: no sound at all */

	LightLock_Init (&lock);
	for (n = 0; n < MOD_CHANNELS; n++)
	{
		const int c = FIRST_CHANNEL + n;
		ndspChnReset (c);
		ndspChnSetInterp (c, NDSP_INTERP_POLYPHASE);
		ndspChnSetFormat (c, NDSP_FORMAT_MONO_PCM8);
		lastVolume[n] = -1;
	}

	/* Above the game's threads: it only wakes for a moment at a time,
	 * and a late tick is heard. */
	svcGetThreadPriority (&prio, CUR_THREAD_HANDLE);
	APT_CheckNew3DS (&isNew);
	quitting = 0;
	thread = NULL;
	if (isNew)
		thread = threadCreate (tickThread, NULL, 16 * 1024, prio - 8, 2,
				false);
	if (thread == NULL)
		thread = threadCreate (tickThread, NULL, 16 * 1024, prio - 8, -2,
				false);
	if (thread == NULL)
	{
		ndspExit ();
		return 0;
	}
	ready = 1;
	return 1;
}

static DSP_MODULE **
findSlot (const void *key)
{
	int i;
	for (i = 0; i < MAX_MODULES; i++)
		if (modules[i] != NULL && modules[i]->key == key)
			return &modules[i];
	return NULL;
}

int
UQM3DS_ModAttach (const void *key, const void *data, unsigned size)
{
	DSP_MODULE *m;
	int i;

	if (!UQM3DS_ModReady ())
		return 0;
	UQM3DS_ModDetach (key);
	for (i = 0; i < MAX_MODULES && modules[i] != NULL; i++)
		;
	if (i == MAX_MODULES)
		return 0;

	m = calloc (1, sizeof *m);
	if (m == NULL)
		return 0;
	if (mod_load (&m->song, data, size) != 0)
	{
		free (m);
		return 0;
	}
	m->data = linearAlloc (m->song.sampleDataSize ? m->song.sampleDataSize
			: 1);
	if (m->data == NULL)
	{
		mod_free (&m->song);
		free (m);
		return 0;
	}
	memcpy (m->data, m->song.sampleData, m->song.sampleDataSize);
	DSP_FlushDataCache (m->data, m->song.sampleDataSize);
	free (m->song.sampleData);  /* only the DSP's copy is needed */
	m->song.sampleData = NULL;
	m->key = key;
	modules[i] = m;
	return 1;
}

void
UQM3DS_ModDetach (const void *key)
{
	DSP_MODULE **slot = findSlot (key);
	DSP_MODULE *m;

	if (slot == NULL)
		return;
	m = *slot;
	LightLock_Lock (&lock);
	if (current == m)
	{
		silenceAll ();
		current = NULL;
		playing = 0;
	}
	LightLock_Unlock (&lock);
	*slot = NULL;
	linearFree (m->data);
	mod_free (&m->song);
	free (m);
}

int
UQM3DS_ModHas (const void *key)
{
	return findSlot (key) != NULL;
}

int
UQM3DS_ModPlay (const void *key, int looping)
{
	DSP_MODULE **slot = findSlot (key);
	int n;

	if (slot == NULL || !ready)
		return 0;
	LightLock_Lock (&lock);
	silenceAll ();
	current = *slot;
	mod_start (&player, &current->song, looping);
	for (n = 0; n < MOD_CHANNELS; n++)
	{
		ndspChnSetPaused (FIRST_CHANNEL + n, false);
		lastVolume[n] = -1;
	}
	playing = 1;
	paused = 0;
	nextTick = svcGetSystemTick ();
	LightLock_Unlock (&lock);
	return 1;
}

void
UQM3DS_ModStop (void)
{
	if (!ready)
		return;
	LightLock_Lock (&lock);
	silenceAll ();
	current = NULL;
	playing = 0;
	LightLock_Unlock (&lock);
}

/* Paused music is not playing, as with UQM's streams (PlayingStream()):
 * WaitForSoundEnd() must not wait for it. */
int
UQM3DS_ModPlaying (void)
{
	return ready && current != NULL && playing && !paused;
}

void
UQM3DS_ModPause (void)
{
	int n;

	if (!ready)
		return;
	LightLock_Lock (&lock);
	if (current != NULL && !paused)
	{
		paused = 1;
		pausedAt = svcGetSystemTick ();
		for (n = 0; n < MOD_CHANNELS; n++)
			ndspChnSetPaused (FIRST_CHANNEL + n, true);
	}
	LightLock_Unlock (&lock);
}

void
UQM3DS_ModResume (void)
{
	int n;

	if (!ready)
		return;
	LightLock_Lock (&lock);
	if (paused)
	{
		paused = 0;
		nextTick += svcGetSystemTick () - pausedAt;
		for (n = 0; n < MOD_CHANNELS; n++)
			ndspChnSetPaused (FIRST_CHANNEL + n, false);
	}
	LightLock_Unlock (&lock);
}

void
UQM3DS_ModSetVolume (float v)
{
	int n;

	if (v < 0.0f)
		v = 0.0f;
	if (!ready)
	{
		volume = v;
		return;
	}
	LightLock_Lock (&lock);
	volume = v;
	if (current != NULL)
		for (n = 0; n < MOD_CHANNELS; n++)
			if (lastVolume[n] >= 0)
				setMix (n, lastVolume[n]);
	LightLock_Unlock (&lock);
}

void
UQM3DS_ModShutdown (void)
{
	int i;

	if (!ready)
		return;
	quitting = 1;
	threadJoin (thread, U64_MAX);
	threadFree (thread);
	thread = NULL;
	silenceAll ();
	for (i = 0; i < MAX_MODULES; i++)
		if (modules[i] != NULL)
			UQM3DS_ModDetach (modules[i]->key);
	ndspExit ();
	ready = 0;
}
