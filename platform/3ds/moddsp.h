/* UQM's ProTracker modules played by the 3DS's DSP (moddsp.c).
 *
 * The modules' channels go to four voices of the DSP, which resample and
 * mix them in hardware; the CPU only works out every 1/50 second what each
 * voice plays (modplay.c). Upstream decodes them with MikMod, mixing every
 * channel sample by sample in software. libs/sound/music.c uses this for
 * every module the music system loads, when the DSP is there and the
 * setting allows (optDspMusic); other music still streams. */

#ifndef MODDSP_H_
#define MODDSP_H_

/* Non-zero if modules can be played by the DSP. Sets things up the first
 * time. */
int UQM3DS_ModReady (void);

/* Reads a module ("data", "size" bytes; copied) and keeps it under "key"
 * (the music's sample). Returns non-zero if it is one the DSP can play. */
int UQM3DS_ModAttach (const void *key, const void *data, unsigned size);
/* Forgets the module under "key" (stopping it if it is playing). */
void UQM3DS_ModDetach (const void *key);
/* Non-zero if there is a module under "key". */
int UQM3DS_ModHas (const void *key);

/* Plays the module under "key" from its start; "looping": over and over,
 * else once. Returns non-zero if it does. */
int UQM3DS_ModPlay (const void *key, int looping);
void UQM3DS_ModStop (void);
/* Non-zero while a module plays (to its end, if not looping) and is not
 * paused. */
int UQM3DS_ModPlaying (void);
void UQM3DS_ModPause (void);
void UQM3DS_ModResume (void);
/* The music volume, 0 to 1. */
void UQM3DS_ModSetVolume (float volume);

/* At shutdown. */
void UQM3DS_ModShutdown (void);

#endif /* MODDSP_H_ */
