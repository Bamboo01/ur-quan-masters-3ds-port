/* Nintendo 3DS platform glue for The Ur-Quan Masters. */

#ifndef UQM3DS_H_
#define UQM3DS_H_

/* Root of all UQM files on the SD card. Content goes in <root>/content,
 * config and saves in <root>/userdata (see config_unix.h). */
#define UQM3DS_ROOT    "/3ds/uqm"
#define UQM3DS_LOGFILE UQM3DS_ROOT "/uqm.log"

/* The game's content inside the installed title (.cia), in its RomFS:
 * "version", packages/ and addons/, as on the SD card (a title packed
 * without add-ons takes them from <root>/content/addons). The .3dsx has
 * no RomFS. */
#define UQM3DS_ROMFS_CONTENT "romfs:/content"

/* Called first thing in main(): CPU speedup on New 3DS, SD folders, the
 * title's RomFS. */
void UQM3DS_PreInit (void);

/* --- Reading files ----------------------------------------------------- */

/* One lock for the game's file reads: uio's stdio device reads through a
 * cache of blocks, and uio's file blocks seek and then read, on handles
 * of the open packs that the threads share. Recursive. */
void UQM3DS_IoLock (void);
void UQM3DS_IoUnlock (void);

/* Microseconds from the system tick counter (wraps every ~71 minutes). */
unsigned int UQM3DS_Micros (void);

/* Puts the calling thread one step above the main thread's priority. The
 * 3DS does not share time between threads of the same priority: one runs
 * until it waits. UQM's threads are SDL threads, made at the priority of
 * the thread that made them, so the music and speech thread got the CPU
 * only when the main thread waited, and a long load on the main thread
 * left it unable to keep the sound going. Only for threads that wait
 * between short pieces of work (the decoder thread sleeps 1 ms a pass). */
void UQM3DS_PrioritiseThread (const char *name);

/* Starts func(arg) on a thread on a CPU core of its own: the New 3DS's
 * third core, which the game's main thread does not share. Returns
 * non-zero if it did; zero if there is no such core (an Old 3DS), and
 * then nothing was started. One such thread at a time;
 * UQM3DS_JoinCoreThread() waits for it to return. */
int UQM3DS_StartCoreThread (void (*func) (void *), void *arg);
void UQM3DS_JoinCoreThread (void);

/* Around each write to the log: threads on different cores log too. */
void UQM3DS_LogLock (void);
void UQM3DS_LogUnlock (void);

/* File-system statistics, kept by uio's stdio device: requests made, bytes
 * asked for, microseconds spent in them. */
extern volatile unsigned int UQM3DS_ioCalls;
extern volatile unsigned int UQM3DS_ioBytes;
extern volatile unsigned int UQM3DS_ioUs;

/* Non-zero if the installed title carries add-on packs (in
 * UQM3DS_ROMFS_CONTENT/addons); the SD card's are then not used. */
int UQM3DS_TitleHasAddons (void);

/* Non-zero if "name", in the folder "dir" of uio's stdio file system, is
 * a device such as "romfs:": a name ending in ':' right under the root.
 * Its path is then "romfs:/", not "/romfs:". */
int UQM3DS_IsDeviceName (const char *dir, const char *name);

/* Called after the config dir exists. Writes 3DS button bindings
 * (override.cfg for menus, flight.cfg for ship controls) if the user
 * does not already have them. configDirPath is the expanded host path. */
void UQM3DS_InstallDefaultConfig (const char *configDirPath);

/* ID of the calling thread in the form 3DS SDL 1.2's SDL_GetThreadID()
 * returns (the libctru Thread pointer); 0 on the main thread. */
unsigned int UQM3DS_CurrentThreadID (void);

/* Negative lookup cache for uio's stdio backend. A failed stat() on the
 * SD card costs ~10 ms, and uio looks every content file up in the plain
 * content dir before the .uqm package below it, so without this each file
 * open pays for a failed SD lookup. Thread-safe; any create/rename/delete
 * through uio clears the whole cache. */
int UQM3DS_NegCacheHas (const char *path);
void UQM3DS_NegCacheAdd (const char *path);
void UQM3DS_NegCacheClear (void);

/* Milliseconds since boot (libctru osGetTime). */
unsigned int UQM3DS_Millis (void);

/* Non-zero on a New 3DS/2DS (804 MHz, four cores). */
int UQM3DS_IsNew3DS (void);

/* Starts and stops the system's socket service, for Super Melee network
 * play. If it cannot be started (e.g. wireless is switched off) the game
 * carries on and network play simply fails to connect. */
void UQM3DS_NetInit (void);
void UQM3DS_NetExit (void);

/* The broadcast address of the Wi-Fi network the console is on, in
 * network byte order, or 0 if it is not on one. */
unsigned int UQM3DS_GetBroadcastAddress (void);

/* The console's user name (as set in System Settings), as UTF-8; "3DS" if
 * it cannot be read. Always terminated. */
void UQM3DS_GetUserName (char *buf, int size);

/* --- Bottom screen (see bottom.c for what is drawn on it) ---
 *
 * SDL only owns the top screen; the bottom LCD is written directly.
 * Copies a 320x240, 32 bits per pixel image to the bottom screen and
 * shows it. The shifts say where red, green and blue sit in each pixel.
 * Main thread only. */
void UQM3DS_BottomBlit (const void *pixels, int pitch,
		int rshift, int gshift, int bshift);

/* Touch screen. SDL reports the stylus as a mouse; the event loop hands
 * those events here instead of to UQM's input code (main thread).
 * (x, y) is in bottom-screen pixels; down is 1 when the stylus touches,
 * 0 when it is lifted, 2 when it moves while down. */
void UQM3DS_TouchEvent (int x, int y, int down);

/* Taps are queued (up to 16). Returns 1 and the position of the oldest
 * one not yet taken, else 0 (game thread). */
int UQM3DS_TakeTap (int *x, int *y);

/* Puts a character in the input library's character buffer, as a key
 * typed on a keyboard would; text entry takes it from there. For the
 * bottom screen's keyboard. Game thread (the 3DS has no keyboard, so
 * nothing else writes that buffer). In libs/input/sdl/input.c. */
void UQM3DS_PushCharacter (unsigned int ch);

/* Waits for the start of the top screen's next refresh, about 60 times a
 * second. For pacing the in-between frames (Tween_Wait() in
 * uqm/process.c); game thread. */
void UQM3DS_WaitForVBlank (void);

/* Shows SDL's video surface on the top screen, at the next refresh: its
 * pixels (RGBA8 as SDL makes them, "pitch" bytes a row) with the picture,
 * width x height, in their top left; centered, or stretched over the
 * whole screen. Main thread. Used instead of SDL_UpdateRect(), whose 3DS
 * version uses the GPU from two threads at once (see present.c). */
void UQM3DS_PresentTop (const void *pixels, int pitch, int width,
		int height, int stretch);

/* To be called after SDL_SetVideoMode(), which shows the cleared screen
 * through SDL's video thread one last time; waits for that to be done. */
void UQM3DS_PresentAfterModeSet (void);

/* --- Startup problems ------------------------------------------------- */

/* The content folder is recognised by its "version" file, which is easily
 * left out when copying the game data by hand. Returns 1 if
 * UQM3DS_ROOT/content holds a content package all the same (in
 * content/packages/, or straight in content/), with a note about it in
 * "text". Otherwise returns 0, with "text" saying where the game data
 * goes and what is on the card instead, one line at a time. */
int UQM3DS_CheckContent (char *text, int size);

/* Shows "text" on the top screen until a button is pressed. For UQM's
 * fatal-error box (libs/log/msgbox_stub.c), which comes up when the game
 * stops at startup; sets the screens up and shuts them down itself. */
void UQM3DS_ShowMessage (const char *title, const char *text);

/* Shuts the screens down when no video mode was ever set. devkitPro's 3DS
 * SDL crashes in SDL_Quit() then (N3DS_VideoQuit() writes through the
 * screen surface it does not have yet). */
void UQM3DS_VideoQuitEarly (void);

#ifdef UQM3DS_DEBUG_TOOLS
/* Debug builds only (make DEBUG_TOOLS=1). Called after video init:
 *  - saves the screen to /3ds/uqm/shot0-9.bmp once a second;
 *  - if /3ds/uqm/autoinput.txt exists, plays the button presses in it
 *    (see uqm3ds.c for the format). */
void UQM3DS_StartDebugTools (void);

/* Frame-rate statistics, written to the log once a second: pictures
 * handed to SDL (counted by TFB_SwapBuffers), game steps drawn and
 * in-between frames drawn or skipped (uqm/process.c). The main loop calls
 * UQM3DS_FrameStats() after each TFB_FlushGraphics(), with the time that
 * took. */
extern volatile unsigned int UQM3DS_framesShown;
extern volatile unsigned int UQM3DS_stepsDrawn;
extern volatile unsigned int UQM3DS_tweensDrawn;
extern volatile unsigned int UQM3DS_tweensSkipped;
extern volatile unsigned int UQM3DS_presents;
/* Game thread time: the battle steps (RedrawQueue) and the bottom screen's
 * pictures (bottom.c), with how many of each. */
extern volatile unsigned int UQM3DS_stepUs, UQM3DS_steps;
extern volatile unsigned int UQM3DS_bottomUs, UQM3DS_bottomDraws;
void UQM3DS_FrameStats (unsigned int flushUs);

/* Called by TFB_SwapBuffers with the SDL video surface (an SDL_Surface *)
 * each time it hands a picture on; copies it if the script asked for a
 * burst of pictures. Main thread. */
void UQM3DS_BurstFrame (void *surface);

/* What the in-between frame code did and when ("kind": 's' a step's own
 * picture, 'b' a picture in between, 'x' one skipped), with the game time
 * it was drawn for and how far into the step that was (1/256). Kept in
 * memory and logged with the next burst. Game thread. */
void UQM3DS_TweenTrace (int kind, unsigned int ticks, int alpha);
#endif

#endif  /* UQM3DS_H_ */
