/* Nintendo 3DS platform glue for The Ur-Quan Masters.
 *
 * This file only includes libc and libctru headers (not UQM's), so the
 * two sets of type definitions never meet.
 */

#include <3ds.h>
#include <citro3d.h>
#include <dirent.h>
#include <errno.h>
#include <malloc.h>
#include <math.h>
#include <netinet/in.h>
#include <stdarg.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <strings.h>
#include <sys/stat.h>

#include "uqm3ds.h"
#include "notebook.h"
#include "libs/log.h"

/* libctru reads these (weak) symbols before main().
 *
 * Main-thread stack: the default is 32 KiB, and UQM's main thread runs
 * SDL video, the whole draw queue and the event pump. SDL's own threads
 * get 128 KiB; give the main thread the same.
 *
 * Linear heap: by default libctru splits free memory roughly in half
 * between malloc() and the linear heap, which on an Old 3DS leaves malloc
 * about 28 MB. UQM allocates with malloc; only SDL's framebuffer, citro3d
 * and the DSP use linear memory. Fixing the linear heap at 16 MB gives
 * everything else to malloc. */
u32 __stacksize__ = 128 * 1024;
u32 __ctru_linear_heap_size = 16 * 1024 * 1024;

/* UQM3DS_IoLock(): set up first thing in UQM3DS_PreInit(); before that
 * there is only the one thread. */
static RecursiveLock ioLock;
static int ioLockReady;

/* The main thread's priority, for UQM3DS_PrioritiseThread(). */
static s32 mainPriority = 0x30;

/* UQM3DS_LogLock(), and the thread of UQM3DS_StartCoreThread(). */
static RecursiveLock logLock;
static Thread coreThread;

/* 3DS SDL 1.2 joystick 0 button numbers (devkitPro SDL, 3ds-sdl-1.2
 * branch, src/joystick/n3ds/SDL_sysjoystick.c):
 *   0 Start   1 A   2 B   3 X   4 Y   5 L   6 R   7 Select   8 ZL   9 ZR
 * D-pad is hat 0; Circle Pad is axes 0/1; C-stick (New 3DS) is axes 2/3. */

/* Menu bindings. Loaded after content's menu.key with the "menu." prefix,
 * so equal keys replace the defaults (menu.key maps select to button 0 and
 * cancel to button 1, which would be Start and A here). */
#define OVERRIDE_CFG_V1 \
	"# 3DS menu controls (written by the 3DS port on first run).\n" \
	"select.4 = STRING:joystick 0 button 1\n"     /* A */ \
	"cancel.5 = STRING:joystick 0 button 2\n"     /* B */ \
	"cancel.7 = STRING:joystick 0 button 0\n"     /* Start */ \
	"special.3 = STRING:joystick 0 button 3\n"    /* X */ \
	"backspace.2 = STRING:joystick 0 button 4\n"  /* Y */ \
	"pageup.3 = STRING:joystick 0 button 5\n"     /* L */ \
	"pagedown.3 = STRING:joystick 0 button 6\n"   /* R */ \
	"zoomout.3 = STRING:joystick 0 button 5\n"    /* L */ \
	"zoomin.3 = STRING:joystick 0 button 6\n"     /* R */ \
	"home.3 = STRING:joystick 0 button 8\n"       /* ZL */ \
	"end.3 = STRING:joystick 0 button 9\n"        /* ZR */ \
	"pause.3 = STRING:joystick 0 button 7\n"      /* Select */

/* What earlier builds of the port wrote. A file that still matches is
 * replaced with the current defaults; an edited one is left alone. */
static const char override_cfg_v1[] = OVERRIDE_CFG_V1;

/* X doubles up on actions that are never read in the same screen:
 * "special" (ship spin in the shipyard and the melee ship picker),
 * "delete" (remove a ship from a Super Melee fleet, clear a binding) and
 * "search"/"next" (star map). B also cancels text entry, which upstream
 * only does on Escape. The index after each name continues the numbering
 * in content's menu.key; a gap would end the list early. */
static const char override_cfg[] =
	OVERRIDE_CFG_V1
	"delete.3 = STRING:joystick 0 button 3\n"     /* X */
	"search.3 = STRING:joystick 0 button 3\n"     /* X */
	"next.2 = STRING:joystick 0 button 3\n"       /* X */
	"editcancel.2 = STRING:joystick 0 button 2\n";  /* B */

/* Ship control templates, same format as content's uqm.key. Each control
 * has at most MAX_FLIGHT_ALTERNATES (2) bindings. Template 1
 * is player one's default (CONTROL_TEMPLATE_KB_1), so it becomes the 3DS
 * button layout. Template 5 ("Joystick 1") is upstream's with the 3DS
 * button numbers (upstream's fires on Start); the keyboard templates and
 * the second joystick are upstream's unchanged. */
#define FLIGHT_CFG_HEAD \
	"1.name = STRING:3DS Buttons\n" \
	"1.up.1 = STRING:joystick 0 hat 0 up\n" \
	"1.down.1 = STRING:joystick 0 hat 0 down\n" \
	"1.left.1 = STRING:joystick 0 hat 0 left\n" \
	"1.right.1 = STRING:joystick 0 hat 0 right\n" \
	"1.up.2 = STRING:joystick 0 axis 1 negative\n" \
	"1.down.2 = STRING:joystick 0 axis 1 positive\n" \
	"1.left.2 = STRING:joystick 0 axis 0 negative\n" \
	"1.right.2 = STRING:joystick 0 axis 0 positive\n" \
	"1.weapon.1 = STRING:joystick 0 button 1\n"   /* A */ \
	"1.special.1 = STRING:joystick 0 button 2\n"  /* B */ \
	"1.escape.1 = STRING:joystick 0 button 0\n"   /* Start */ \
	"\n" \
	"2.name = STRING:WASD\n" \
	"2.up.1 = STRING:key w\n" \
	"2.down.1 = STRING:key s\n" \
	"2.left.1 = STRING:key a\n" \
	"2.right.1 = STRING:key d\n" \
	"2.weapon.1 = STRING:key v\n" \
	"2.special.1 = STRING:key b\n" \
	"2.escape.1 = STRING:key Escape\n" \
	"\n" \
	"3.name = STRING:Arrows (2)\n" \
	"3.up.1 = STRING:key Up\n" \
	"3.down.1 = STRING:key Down\n" \
	"3.left.1 = STRING:key Left\n" \
	"3.right.1 = STRING:key Right\n" \
	"3.weapon.1 = STRING:key ]\n" \
	"3.special.1 = STRING:key [\n" \
	"3.escape.1 = STRING:key Escape\n" \
	"\n" \
	"4.name = STRING:ESDF\n" \
	"4.up.1 = STRING:key e\n" \
	"4.down.1 = STRING:key d\n" \
	"4.left.1 = STRING:key s\n" \
	"4.right.1 = STRING:key f\n" \
	"4.weapon.1 = STRING:key q\n" \
	"4.special.1 = STRING:key a\n" \
	"4.escape.1 = STRING:key Escape\n" \
	"\n" \
	"5.name = STRING:Joystick 1\n" \
	"5.up.1 = STRING:joystick 0 axis 1 negative\n" \
	"5.down.1 = STRING:joystick 0 axis 1 positive\n" \
	"5.left.1 = STRING:joystick 0 axis 0 negative\n" \
	"5.right.1 = STRING:joystick 0 axis 0 positive\n" \
	"5.up.2 = STRING:joystick 0 hat 0 up\n" \
	"5.down.2 = STRING:joystick 0 hat 0 down\n" \
	"5.left.2 = STRING:joystick 0 hat 0 left\n" \
	"5.right.2 = STRING:joystick 0 hat 0 right\n"

#define FLIGHT_CFG_TAIL \
	"\n" \
	"6.name = STRING:Joystick 2\n" \
	"6.up.1 = STRING:joystick 1 axis 1 negative\n" \
	"6.down.1 = STRING:joystick 1 axis 1 positive\n" \
	"6.left.1 = STRING:joystick 1 axis 0 negative\n" \
	"6.right.1 = STRING:joystick 1 axis 0 positive\n" \
	"6.up.2 = STRING:joystick 1 hat 0 up\n" \
	"6.down.2 = STRING:joystick 1 hat 0 down\n" \
	"6.left.2 = STRING:joystick 1 hat 0 left\n" \
	"6.right.2 = STRING:joystick 1 hat 0 right\n" \
	"6.weapon.1 = STRING:joystick 1 button 0\n" \
	"6.special.1 = STRING:joystick 1 button 1\n" \
	"6.escape.1 = STRING:key Escape\n"

static const char flight_cfg_v1[] =
	FLIGHT_CFG_HEAD
	"5.weapon.1 = STRING:joystick 0 button 0\n"
	"5.special.1 = STRING:joystick 0 button 1\n"
	"5.escape.1 = STRING:key Escape\n"
	FLIGHT_CFG_TAIL;

static const char flight_cfg[] =
	FLIGHT_CFG_HEAD
	"5.weapon.1 = STRING:joystick 0 button 1\n"   /* A */
	"5.special.1 = STRING:joystick 0 button 2\n"  /* B */
	"5.escape.1 = STRING:joystick 0 button 0\n"   /* Start */
	FLIGHT_CFG_TAIL;

static void
makeDir (const char *path)
{
	if (mkdir (path, 0777) != 0 && errno != EEXIST)
		fprintf (stderr, "[3ds] mkdir %s failed: %s\n", path, strerror (errno));
}

/* Writes a default config file if the user has none, or still has an
 * unmodified copy of an older default (oldContents, may be NULL). */
static void
writeDefault (const char *dir, const char *name, const char *contents,
		const char *oldContents)
{
	char path[512];
	FILE *f;

	snprintf (path, sizeof path, "%s%s%s", dir,
			(dir[0] && dir[strlen (dir) - 1] == '/') ? "" : "/", name);

	f = fopen (path, "rb");
	if (f != NULL)
	{
		static char have[4096];
		size_t n = fread (have, 1, sizeof have - 1, f);
		fclose (f);
		have[n] = '\0';
		if (oldContents == NULL || strcmp (have, oldContents) != 0)
			return;
	}

	f = fopen (path, "wb");
	if (f == NULL)
	{
		fprintf (stderr, "[3ds] could not write %s: %s\n", path,
				strerror (errno));
		return;
	}
	fputs (contents, f);
	fclose (f);
	fprintf (stderr, "[3ds] wrote default %s\n", path);
}

/* The system is suspending the application (HOME menu) or going to sleep
 * (lid closed), or coming back. SDL's event pump blocks the main thread
 * inside aptMainLoop() meanwhile, but the game and audio threads would
 * carry on; GameActive is UQM's own "window minimised" switch, which
 * stops the game clock and the music until it is set again. Runs on the
 * main thread. */
extern volatile int GameActive;  /* libs/graphics/sdl/sdl_common.c */
static aptHookCookie aptCookie;

static void
aptHookFunc (APT_HookType type, void *param)
{
	(void) param;
	switch (type)
	{
		case APTHOOK_ONSUSPEND:
		case APTHOOK_ONSLEEP:
			GameActive = 0;
			UQM3DS_NotebookFlush ();
			break;
		case APTHOOK_ONEXIT:
			UQM3DS_NotebookFlush ();
			break;
		case APTHOOK_ONRESTORE:
		case APTHOOK_ONWAKEUP:
			GameActive = 1;
			break;
		default:
			break;
	}
}

void
UQM3DS_PreInit (void)
{
	RecursiveLock_Init (&ioLock);
	RecursiveLock_Init (&logLock);
	ioLockReady = 1;
	svcGetThreadPriority (&mainPriority, CUR_THREAD_HANDLE);

	/* Use the New 3DS's 804 MHz mode and L2 cache; no-op on Old 3DS. */
	osSetSpeedupEnable (true);

	makeDir ("/3ds");
	makeDir (UQM3DS_ROOT);

	/* The installed title carries the game data in its RomFS. The .3dsx
	 * has none; this then fails, and the game data is on the SD card
	 * (prepareContentDir() in options.c logs which it uses). */
	romfsInit ();

	aptHook (&aptCookie, aptHookFunc, NULL);
}

int
UQM3DS_IsDeviceName (const char *dir, const char *name)
{
	const size_t len = strlen (name);

	return dir[0] == '/' && dir[1] == '\0' && len > 1
			&& name[len - 1] == ':' && strchr (name, '/') == NULL;
}

void
UQM3DS_InstallDefaultConfig (const char *configDirPath)
{
	writeDefault (configDirPath, "override.cfg", override_cfg,
			override_cfg_v1);
	writeDefault (configDirPath, "flight.cfg", flight_cfg, flight_cfg_v1);
	/* Written behind uio's back. */
	UQM3DS_NegCacheClear ();
}

unsigned int
UQM3DS_CurrentThreadID (void)
{
	/* Matches what 3DS SDL 1.2 stores as SDL_Thread::threadid (the
	 * threadCreate() result); NULL (0) on the main thread. */
	return (unsigned int) (uintptr_t) threadGetCurrent ();
}

/* Paths known not to exist: open addressing, linear probing. When it
 * fills up it is simply emptied; the content tree only produces a handful
 * of distinct misses (e.g. content/base, which lives in the package). */
#define NEGCACHE_SLOTS 512
#define NEGCACHE_MAX   384
static char *negCache[NEGCACHE_SLOTS];
static unsigned int negCacheCount;
static LightLock negCacheLock;
static bool negCacheLockReady;

static unsigned int
hashPath (const char *path)
{
	unsigned int h = 2166136261u;  /* FNV-1a */
	while (*path)
		h = (h ^ (unsigned char) *path++) * 16777619u;
	return h;
}

static void
negCacheLock_ (void)
{
	/* The first call comes from the main thread during uio setup, before
	 * any other thread exists, so lazy init is safe. */
	if (!negCacheLockReady)
	{
		LightLock_Init (&negCacheLock);
		negCacheLockReady = true;
	}
	LightLock_Lock (&negCacheLock);
}

static void
negCacheClearLocked (void)
{
	unsigned int i;
	for (i = 0; i < NEGCACHE_SLOTS; i++)
	{
		free (negCache[i]);
		negCache[i] = NULL;
	}
	negCacheCount = 0;
}

int
UQM3DS_NegCacheHas (const char *path)
{
	unsigned int i;
	int found = 0;

	negCacheLock_ ();
	for (i = hashPath (path) % NEGCACHE_SLOTS; negCache[i] != NULL;
			i = (i + 1) % NEGCACHE_SLOTS)
	{
		if (strcmp (negCache[i], path) == 0)
		{
			found = 1;
			break;
		}
	}
	LightLock_Unlock (&negCacheLock);
	return found;
}

void
UQM3DS_NegCacheAdd (const char *path)
{
	unsigned int i;
	char *copy = strdup (path);

	if (copy == NULL)
		return;
	negCacheLock_ ();
	if (negCacheCount >= NEGCACHE_MAX)
		negCacheClearLocked ();
	for (i = hashPath (path) % NEGCACHE_SLOTS; negCache[i] != NULL;
			i = (i + 1) % NEGCACHE_SLOTS)
	{
		if (strcmp (negCache[i], path) == 0)
		{
			/* Another thread added it meanwhile. */
			LightLock_Unlock (&negCacheLock);
			free (copy);
			return;
		}
	}
	negCache[i] = copy;
	negCacheCount++;
	LightLock_Unlock (&negCacheLock);
}

void
UQM3DS_NegCacheClear (void)
{
	negCacheLock_ ();
	negCacheClearLocked ();
	LightLock_Unlock (&negCacheLock);
}

volatile unsigned int UQM3DS_ioCalls;
volatile unsigned int UQM3DS_ioBytes;
volatile unsigned int UQM3DS_ioUs;

unsigned int
UQM3DS_Micros (void)
{
	return (unsigned int) (svcGetSystemTick () / CPU_TICKS_PER_USEC);
}

void
UQM3DS_PrioritiseThread (const char *name)
{
	s32 was = -1;
	s32 now = mainPriority > 0x19 ? mainPriority - 1 : 0x19;

	svcGetThreadPriority (&was, CUR_THREAD_HANDLE);
	if (was > now)
		svcSetThreadPriority (CUR_THREAD_HANDLE, now);
	else
		now = was;
	log_add (log_Info, "[3ds] %s thread: priority 0x%lx (was 0x%lx; main "
			"thread 0x%lx)", name, (long) now, (long) was,
			(long) mainPriority);
}

int
UQM3DS_StartCoreThread (void (*func) (void *), void *arg)
{
	bool isNew = false;

	if (coreThread != NULL)
		return 0;
	if (R_FAILED (APT_CheckNew3DS (&isNew)) || !isNew)
		return 0;
	/* Core 2: the New 3DS's third core, given to the game by the title's
	 * settings (CanAccessCore2 in uqm.rsf) or the homebrew launcher's. */
	coreThread = threadCreate (func, arg, 128 * 1024, mainPriority - 1, 2,
			false);
	return coreThread != NULL;
}

void
UQM3DS_JoinCoreThread (void)
{
	if (coreThread == NULL)
		return;
	threadJoin (coreThread, U64_MAX);
	threadFree (coreThread);
	coreThread = NULL;
}

void
UQM3DS_LogLock (void)
{
	if (ioLockReady)
		RecursiveLock_Lock (&logLock);
}

void
UQM3DS_LogUnlock (void)
{
	if (ioLockReady)
		RecursiveLock_Unlock (&logLock);
}

void
UQM3DS_IoLock (void)
{
	if (ioLockReady)
		RecursiveLock_Lock (&ioLock);
}

void
UQM3DS_IoUnlock (void)
{
	if (ioLockReady)
		RecursiveLock_Unlock (&ioLock);
}

unsigned int
UQM3DS_Millis (void)
{
	return (unsigned int) osGetTime ();
}

int
UQM3DS_IsNew3DS (void)
{
	bool isNew = false;
	return R_SUCCEEDED (APT_CheckNew3DS (&isNew)) && isNew;
}

/* ---- Network --------------------------------------------------------- */

/* The socket service works out of a page-aligned buffer the application
 * hands it; 1 MB is the customary size. */
#define SOC_BUFFER_SIZE 0x100000
static u32 *socBuffer;

void
UQM3DS_NetInit (void)
{
	Result rc;

	if (socBuffer != NULL)
		return;
	socBuffer = memalign (0x1000, SOC_BUFFER_SIZE);
	if (socBuffer == NULL)
	{
		fprintf (stderr, "[3ds] network: no memory for the socket buffer\n");
		return;
	}
	rc = socInit (socBuffer, SOC_BUFFER_SIZE);
	if (R_FAILED (rc))
	{
		fprintf (stderr, "[3ds] network: socInit failed (0x%08lx); "
				"network play is unavailable\n", (unsigned long) rc);
		free (socBuffer);
		socBuffer = NULL;
	}
}

void
UQM3DS_NetExit (void)
{
	if (socBuffer == NULL)
		return;
	socExit ();
	/* The buffer stays allocated: libctru documents that it cannot be
	 * freed safely after socExit(). */
}

unsigned int
UQM3DS_GetBroadcastAddress (void)
{
	struct in_addr ip, netmask, broadcast;

	if (socBuffer == NULL
			|| SOCU_GetIPInfo (&ip, &netmask, &broadcast) != 0)
		return 0;
	return broadcast.s_addr;
}

void
UQM3DS_GetUserName (char *buf, int size)
{
	/* Config block 0x000A0000: the user name, UTF-16, up to 10
	 * characters and a terminator, in 0x1C bytes. */
	u16 name16[0x1C / 2 + 1];
	ssize_t len = -1;

	memset (name16, 0, sizeof name16);
	if (R_SUCCEEDED (cfguInit ()))
	{
		if (R_SUCCEEDED (CFGU_GetConfigInfoBlk2 (0x1C, 0x000A0000, name16)))
			len = utf16_to_utf8 ((u8 *) buf, name16, size - 1);
		cfguExit ();
	}
	if (len <= 0)
	{
		snprintf (buf, size, "3DS");
		return;
	}
	buf[len < size ? len : size - 1] = '\0';
}

/* ---- Bottom screen ---------------------------------------------------- */

#define BOTTOM_W 320
#define BOTTOM_H 240

#ifdef UQM3DS_DEBUG_TOOLS
/* Copy of the last image shown, top row first, B G R per pixel, for
 * "shot" in the scripted input (saved as <name>_bot.bmp). */
static u8 bottomCopy[BOTTOM_W * BOTTOM_H * 3];
#endif

void
UQM3DS_BottomBlit (const void *pixels, int pitch,
		int rshift, int gshift, int bshift)
{
	u16 fbw = 0, fbh = 0;
	u8 *fb;
	bool rgb565;
	int x, y;

	/* No drawing while suspended; SDL's presenter checks the same. */
	if (!gspHasGpuRight ())
		return;

	/* The LCD is mounted sideways: the framebuffer is 240 pixels wide and
	 * 320 tall, and screen pixel (x, y) is at index x * 240 + (239 - y).
	 * SDL set the pixel format when it set the video mode: BGR8 for
	 * UQM's 32-bit mode, RGB565 for 16-bit modes. */
	fb = gfxGetFramebuffer (GFX_BOTTOM, GFX_LEFT, &fbw, &fbh);
	if (fb == NULL || fbw != BOTTOM_H || fbh != BOTTOM_W)
		return;
	switch (gfxGetScreenFormat (GFX_BOTTOM))
	{
		case GSP_BGR8_OES:
			rgb565 = false;
			break;
		case GSP_RGB565_OES:
			rgb565 = true;
			break;
		default:
			return;
	}

	for (x = 0; x < BOTTOM_W; x++)
	{
		const u8 *src = (const u8 *) pixels + (BOTTOM_H - 1) * pitch
				+ x * 4;
		if (rgb565)
		{
			u16 *dst = (u16 *) fb + x * BOTTOM_H;
			for (y = 0; y < BOTTOM_H; y++, src -= pitch)
			{
				u32 p = *(const u32 *) src;
				*dst++ = (u16) ((((p >> rshift) & 0xf8) << 8)
						| (((p >> gshift) & 0xfc) << 3)
						| (((p >> bshift) & 0xff) >> 3));
			}
		}
		else
		{
			u8 *dst = fb + x * BOTTOM_H * 3;
			for (y = 0; y < BOTTOM_H; y++, src -= pitch)
			{
				u32 p = *(const u32 *) src;
				*dst++ = (u8) (p >> bshift);
				*dst++ = (u8) (p >> gshift);
				*dst++ = (u8) (p >> rshift);
			}
		}
	}

#ifdef UQM3DS_DEBUG_TOOLS
	for (y = 0; y < BOTTOM_H; y++)
	{
		const u32 *src = (const u32 *) ((const u8 *) pixels + y * pitch);
		u8 *dst = bottomCopy + y * BOTTOM_W * 3;
		for (x = 0; x < BOTTOM_W; x++)
		{
			u32 p = *src++;
			*dst++ = (u8) (p >> bshift);
			*dst++ = (u8) (p >> gshift);
			*dst++ = (u8) (p >> rshift);
		}
	}
#endif

	/* Both screens are double-buffered; a full frame was written to the
	 * back buffer, so show it. SDL (through citro3d) only ever swaps the
	 * top screen. */
	GSPGPU_FlushDataCache (fb, BOTTOM_W * BOTTOM_H * (rgb565 ? 2 : 3));
	gfxScreenSwapBuffers (GFX_BOTTOM, false);
}

/* Taps, oldest first: the main thread adds at tapHead, the game thread
 * takes at tapTail. One writer for each index, so no lock; the barriers
 * make sure a tap's position is in memory before its index says so. A
 * tap that finds the queue full is dropped. */
#define TAP_QUEUE_SIZE 16
static volatile int tapX[TAP_QUEUE_SIZE], tapY[TAP_QUEUE_SIZE];
static volatile unsigned int tapHead;
static volatile unsigned int tapTail;

void
UQM3DS_TouchEvent (int x, int y, int down)
{
	const unsigned int head = tapHead;

	/* The notebook first: its tab, and everything while it is open. */
	if (UQM3DS_NotebookTouch (x, y, down))
		return;
	if (down != 1 || head - tapTail >= TAP_QUEUE_SIZE)
		return;
	tapX[head % TAP_QUEUE_SIZE] = x;
	tapY[head % TAP_QUEUE_SIZE] = y;
	__sync_synchronize ();
	tapHead = head + 1;
}

int
UQM3DS_TakeTap (int *x, int *y)
{
	const unsigned int tail = tapTail;

	if (tail == tapHead)
		return 0;
	__sync_synchronize ();
	*x = tapX[tail % TAP_QUEUE_SIZE];
	*y = tapY[tail % TAP_QUEUE_SIZE];
	tapTail = tail + 1;
	return 1;
}

/* ---- Screen refresh --------------------------------------------------- */

void
UQM3DS_WaitForVBlank (void)
{
	/* Only this thread waits on this event. SDL's video thread waits for
	 * refreshes through citro3d, which counts them in its own VBlank
	 * callback, so the two do not take events from each other. */
	gspWaitForVBlank ();
}

/* ---- Startup problems -------------------------------------------------- */

#define CONTENT_DIR UQM3DS_ROOT "/content"

/* The number of content packages (.uqm or .zip) in "dir"; -1 if there is
 * no such folder. */
static int
countPackages (const char *dir)
{
	DIR *d = opendir (dir);
	struct dirent *e;
	int n = 0;

	if (d == NULL)
		return -1;
	while ((e = readdir (d)) != NULL)
	{
		const size_t len = strlen (e->d_name);
		if (len > 4 && (strcasecmp (e->d_name + len - 4, ".uqm") == 0
				|| strcasecmp (e->d_name + len - 4, ".zip") == 0))
			n++;
	}
	closedir (d);
	return n;
}

/* Adds to the end of "text", as far as "size" allows. */
static void
append (char *text, int size, const char *fmt, ...)
{
	const int used = strlen (text);
	va_list args;

	if (used >= size - 1)
		return;
	va_start (args, fmt);
	vsnprintf (text + used, size - used, fmt, args);
	va_end (args);
}

/* Adds a line listing what is in "dir" (folders with a '/'), or that it
 * is not there. */
static void
listFolder (char *text, int size, const char *dir)
{
	const int max = 6;
	DIR *d = opendir (dir);
	struct dirent *e;
	int n = 0;

	if (d == NULL)
	{
		append (text, size, "No sdmc:%s folder.\n", dir);
		return;
	}
	append (text, size, "sdmc:%s has:", dir);
	while ((e = readdir (d)) != NULL)
	{
		if (e->d_name[0] == '.')
			continue;
		if (++n <= max)
			append (text, size, " %s%s", e->d_name,
					e->d_type == DT_DIR ? "/" : "");
	}
	closedir (d);
	if (n == 0)
		append (text, size, " nothing\n");
	else if (n > max)
		append (text, size, " (and %d more)\n", n - max);
	else
		append (text, size, "\n");
}

int
UQM3DS_TitleHasAddons (void)
{
	return countPackages (UQM3DS_ROMFS_CONTENT "/addons") > 0;
}

int
UQM3DS_CheckContent (char *text, int size)
{
	const int inPackages = countPackages (CONTENT_DIR "/packages");
	const int inContent = countPackages (CONTENT_DIR);

	text[0] = '\0';
	if (inPackages > 0 || inContent > 0)
	{
		snprintf (text, size, "No sdmc:" CONTENT_DIR "/version, but there "
				"is a content package; using that folder.");
		return 1;
	}

	/* Lines of at most 50 characters: the width of the top screen's text
	 * console. */
	snprintf (text, size,
			"The game data is not on the SD card. Put the\n"
			"content package, uqm-0.8.0-content.uqm, in\n"
			"  sdmc:" CONTENT_DIR "/packages/\n"
			"and any add-ons in content/addons/.\n"
			"tools/get-content.sh --install <SD>/3ds/uqm\n"
			"does that; see the README.\n");
	listFolder (text, size, UQM3DS_ROOT);
	if (inContent >= 0)
		listFolder (text, size, CONTENT_DIR);
	if (inPackages >= 0)
		listFolder (text, size, CONTENT_DIR "/packages");
	return 0;
}

#ifdef UQM3DS_DEBUG_TOOLS
/* Saves the top screen as /3ds/uqm/message.bmp, as the text console has
 * drawn it (RGB565, the LCD's sideways layout). */
static void
saveConsoleShot (void)
{
	static const u8 header[54] = {
		'B', 'M',
		0x36, 0x65, 0x04, 0,  /* file size, 54 + 400 * 240 * 3 */
		0, 0, 0, 0,
		54, 0, 0, 0,          /* where the pixels start */
		40, 0, 0, 0,          /* BITMAPINFOHEADER */
		0x90, 0x01, 0, 0,     /* 400 wide */
		0xF0, 0, 0, 0,        /* 240 high */
		1, 0, 24, 0,          /* one plane, 24 bits a pixel */
		0, 0, 0, 0,
		0x00, 0x65, 0x04, 0,  /* pixel bytes */
		0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0
	};
	u16 fbw = 0, fbh = 0;
	const u16 *fb = (const u16 *) gfxGetFramebuffer (GFX_TOP, GFX_LEFT,
			&fbw, &fbh);
	FILE *f = fopen (UQM3DS_ROOT "/message.bmp", "wb");
	int x, y;

	if (f == NULL || fb == NULL || fbw != 240 || fbh != 400)
	{
		if (f != NULL)
			fclose (f);
		return;
	}
	fwrite (header, 1, sizeof header, f);
	for (y = 239; y >= 0; y--)
	{	/* BMP rows go bottom up. */
		for (x = 0; x < 400; x++)
		{
			const u16 p = fb[x * 240 + (239 - y)];
			const u8 bgr[3] = { (u8) ((p & 0x1f) << 3),
					(u8) (((p >> 5) & 0x3f) << 2), (u8) ((p >> 11) << 3) };
			fwrite (bgr, 1, 3, f);
		}
	}
	fclose (f);
}
#endif

void
UQM3DS_ShowMessage (const char *title, const char *text)
{
	/* SDL has shut the screens down by now, or never set them up. */
	gfxInitDefault ();
	consoleInit (GFX_TOP, NULL);
	printf ("\x1b[33m%s\x1b[0m\n\n%s\n\x1b[33mPress any button to exit."
			"\x1b[0m", title, text);
#ifdef UQM3DS_DEBUG_TOOLS
	gfxFlushBuffers ();
	saveConsoleShot ();
#endif

	while (aptMainLoop ())
	{
		hidScanInput ();
		if (hidKeysDown () != 0)
			break;
		gfxFlushBuffers ();
		gfxSwapBuffers ();
		gspWaitForVBlank ();
	}
	gfxExit ();
}

void
UQM3DS_VideoQuitEarly (void)
{
	/* What N3DS_VideoQuit() would have done after the point it crashes,
	 * less the shader and render targets, which only setting a video mode
	 * creates. */
	C3D_Fini ();
	gfxExit ();
}

#ifdef UQM3DS_DEBUG_TOOLS
/* Debug builds only (make DEBUG_TOOLS=1). */
#include <SDL.h>


volatile unsigned int UQM3DS_framesShown;
volatile unsigned int UQM3DS_stepsDrawn;
volatile unsigned int UQM3DS_tweensDrawn;
volatile unsigned int UQM3DS_tweensSkipped;
volatile unsigned int UQM3DS_presents;
volatile unsigned int UQM3DS_stepUs, UQM3DS_steps;
volatile unsigned int UQM3DS_bottomUs, UQM3DS_bottomDraws;

/* Main thread, after every TFB_FlushGraphics(). Once a second, logs how
 * many pictures went to the screen and what the game thread did, and how
 * long the main thread took on average to draw a picture and hand it on. */
void
UQM3DS_FrameStats (unsigned int flushUs)
{
	static unsigned int windowStart, lastShown, busyUs, busyFrames;
	const unsigned int now = UQM3DS_Millis ();
	const unsigned int shown = UQM3DS_framesShown;

	if (shown != lastShown)
	{	/* This flush drew something. */
		busyUs += flushUs;
		busyFrames += shown - lastShown;
		lastShown = shown;
	}
	if (windowStart == 0)
		windowStart = now;
	if (now - windowStart < 1000)
		return;
	if (busyFrames != 0)
		fprintf (stderr, "[3ds] t=%u fps %u: steps %u, in-between %u "
				"(skipped %u); drawing %u us a picture; %u to the LCD; "
				"game steps %u, %u us each; bottom screen %u, %u us each\n",
				now, busyFrames * 1000 / (now - windowStart),
				UQM3DS_stepsDrawn, UQM3DS_tweensDrawn, UQM3DS_tweensSkipped,
				busyUs / busyFrames, UQM3DS_presents, UQM3DS_steps,
				UQM3DS_steps ? UQM3DS_stepUs / UQM3DS_steps : 0,
				UQM3DS_bottomDraws,
				UQM3DS_bottomDraws ? UQM3DS_bottomUs / UQM3DS_bottomDraws : 0);
	UQM3DS_steps = 0;
	UQM3DS_stepUs = 0;
	UQM3DS_bottomDraws = 0;
	UQM3DS_bottomUs = 0;
	UQM3DS_presents = 0;
	UQM3DS_stepsDrawn = 0;
	UQM3DS_tweensDrawn = 0;
	UQM3DS_tweensSkipped = 0;
	busyUs = 0;
	busyFrames = 0;
	windowStart = now;
}

/* Once a second, save the SDL video surface to /3ds/uqm/shot0.bmp ...
 * shot9.bmp (rolling) so the screen can be inspected from the SD card
 * without a capture setup. Unsynchronised with the renderer, so a frame
 * may occasionally be torn. */
static int
screenshotThread (void *unused)
{
	unsigned n = 0;
	(void) unused;
	for (;;)
	{
		SDL_Surface *video;
		char path[64];
		SDL_Delay (1000);
		video = SDL_GetVideoSurface ();
		if (video == NULL)
			continue;
		snprintf (path, sizeof path, UQM3DS_ROOT "/shot%u.bmp", n);
		SDL_SaveBMP (video, path);
		n = (n + 1) % 10;
	}
	return 0;
}

/* Scripted input, so tests can run without anyone at the controls.
 * /3ds/uqm/autoinput.txt holds one step per line:
 *     <delay-ms> <action>
 * The delay counts from the previous step. Actions:
 *     up down left right            D-pad (hat 0), held 100 ms
 *     a b x y l r start select zl zr  buttons, held 100 ms
 *     hold <button> <ms>            any of the above, held <ms> ms
 *     press <button>                any of the above, held until
 *     release <button>              released (other steps go on meanwhile)
 *     tap <x> <y>                   touch the bottom screen at (x, y)
 *     drag <x> <y> <x> <y> ...      touch at the first point, move the
 *                                   stylus through the others (about
 *                                   1/4 s from point to point), lift it
 *     pen <x> <y> <x> <y> ...       the same as readings of the touch
 *                                   screen for the notebook, which draws
 *                                   from those: one every 4 ms, at 150
 *                                   pixels a second, a pixel off at
 *                                   random as the real screen is
 *     shot <name>                   save the screens as /3ds/uqm/<name>.bmp
 *                                   (top) and <name>_bot.bmp (bottom)
 *     burst <name> <n>              save the next n pictures of the top
 *                                   screen (up to 16) as <name>_00.bmp...,
 *                                   logging when each went out
 *     mark <text>                   write a timestamped line to the log
 *     end                           stop reading the script
 * At the end of the file the script keeps waiting for more lines (like
 * "tail -f"), so a running game can be driven step by step by appending
 * to the file; "end" stops that.
 * Blank lines and lines starting with '#' are ignored. The events go
 * through SDL's queue, so the game sees them exactly like real presses. */
static void
pushButton (int button, int down)
{
	SDL_Event ev;
	memset (&ev, 0, sizeof ev);
	ev.type = down ? SDL_JOYBUTTONDOWN : SDL_JOYBUTTONUP;
	ev.jbutton.which = 0;
	ev.jbutton.button = button;
	ev.jbutton.state = down ? SDL_PRESSED : SDL_RELEASED;
	SDL_PushEvent (&ev);
}

static void
pushHat (Uint8 value)
{
	SDL_Event ev;
	memset (&ev, 0, sizeof ev);
	ev.type = SDL_JOYHATMOTION;
	ev.jhat.which = 0;
	ev.jhat.hat = 0;
	ev.jhat.value = value;
	SDL_PushEvent (&ev);
}

/* The touch screen reaches SDL as mouse button 1. */
static void
pushTouch (int x, int y, int down)
{
	SDL_Event ev;
	memset (&ev, 0, sizeof ev);
	ev.type = down ? SDL_MOUSEBUTTONDOWN : SDL_MOUSEBUTTONUP;
	ev.button.button = SDL_BUTTON_LEFT;
	ev.button.state = down ? SDL_PRESSED : SDL_RELEASED;
	ev.button.x = (Uint16) x;
	ev.button.y = (Uint16) y;
	SDL_PushEvent (&ev);
}

/* A stylus moving while down. */
static void
pushMotion (int x, int y)
{
	SDL_Event ev;
	memset (&ev, 0, sizeof ev);
	ev.type = SDL_MOUSEMOTION;
	ev.motion.state = SDL_BUTTON (SDL_BUTTON_LEFT);
	ev.motion.x = (Uint16) x;
	ev.motion.y = (Uint16) y;
	SDL_PushEvent (&ev);
}

/* "burst": the next few pictures handed to SDL, copied as they go out
 * (main thread) and saved afterwards (script thread), each with the time
 * it went out, to see how things move from picture to picture. */
#define BURST_MAX 16
#define BURST_W   320
#define BURST_H   240
static u8 *burstPixels[BURST_MAX];
static unsigned int burstMs[BURST_MAX];
static unsigned int burstMasks[3];
static volatile int burstWant;
static volatile int burstCount;

void
UQM3DS_BurstFrame (void *surface)
{
	SDL_Surface *s = surface;
	int i, y;

	if (burstWant <= 0 || s == NULL || s->format->BytesPerPixel != 4
			|| s->w < BURST_W || s->h < BURST_H)
		return;
	i = burstCount;
	if (burstPixels[i] == NULL)
		burstPixels[i] = malloc (BURST_W * BURST_H * 4);
	if (burstPixels[i] == NULL)
		return;
	for (y = 0; y < BURST_H; y++)
		memcpy (burstPixels[i] + y * BURST_W * 4,
				(const u8 *) s->pixels + y * s->pitch, BURST_W * 4);
	burstMs[i] = UQM3DS_Micros ();
	burstMasks[0] = s->format->Rmask;
	burstMasks[1] = s->format->Gmask;
	burstMasks[2] = s->format->Bmask;
	__sync_synchronize ();
	burstCount = i + 1;
	--burstWant;
}

#define TRACE_MAX 256
static struct
{
	unsigned int us, ticks;
	int kind, alpha;
} trace[TRACE_MAX];
static volatile unsigned int traceHead;

void
UQM3DS_TweenTrace (int kind, unsigned int ticks, int alpha)
{
	const unsigned int i = traceHead % TRACE_MAX;

	trace[i].us = UQM3DS_Micros ();
	trace[i].ticks = ticks;
	trace[i].kind = kind;
	trace[i].alpha = alpha;
	traceHead = traceHead + 1;
}

/* Logs the trace entries from "fromUs" on. */
static void
logTrace (unsigned int fromUs)
{
	const unsigned int head = traceHead;
	unsigned int i, lastUs = 0;

	for (i = head > TRACE_MAX ? head - TRACE_MAX : 0; i < head; i++)
	{
		const unsigned int k = i % TRACE_MAX;
		if ((int) (trace[k].us - fromUs) < 0)
			continue;
		fprintf (stderr, "[3ds] trace %c us=%u (+%u) ticks=%u alpha=%d\n",
				trace[k].kind, trace[k].us,
				lastUs ? trace[k].us - lastUs : 0, trace[k].ticks,
				trace[k].alpha);
		lastUs = trace[k].us;
	}
}

static void
saveBurst (const char *name, int count)
{
	int i, waited;
	const unsigned int startUs = UQM3DS_Micros ();

	if (count < 1)
		count = 1;
	if (count > BURST_MAX)
		count = BURST_MAX;
	burstCount = 0;
	__sync_synchronize ();
	burstWant = count;
	for (waited = 0; burstWant > 0 && waited < 5000; waited += 20)
		SDL_Delay (20);
	burstWant = 0;
	__sync_synchronize ();
	for (i = 0; i < burstCount; i++)
	{
		char path[160];
		SDL_Surface *surf = SDL_CreateRGBSurfaceFrom (burstPixels[i],
				BURST_W, BURST_H, 32, BURST_W * 4, burstMasks[0],
				burstMasks[1], burstMasks[2], 0);
		snprintf (path, sizeof path, UQM3DS_ROOT "/%s_%02d.bmp", name, i);
		if (surf != NULL)
		{
			SDL_SaveBMP (surf, path);
			SDL_FreeSurface (surf);
		}
		fprintf (stderr, "[3ds] burst %s %d: us=%u (+%u)\n", name, i,
				burstMs[i], i ? burstMs[i] - burstMs[i - 1] : 0);
	}
	logTrace (startUs);
}

/* The top LCD's framebuffer as it was last drawn by present.c (BGR8 or
 * RGBA8, sideways), as a 400x240 picture: what the screen shows, after the
 * GPU has drawn the game's picture there. */
static void
saveTopLcd (const char *path)
{
	u16 fbw = 0, fbh = 0;
	const u8 *fb = gfxGetFramebuffer (GFX_TOP, GFX_LEFT, &fbw, &fbh);
	const GSPGPU_FramebufferFormat fmt = gfxGetScreenFormat (GFX_TOP);
	const int bpp = fmt == GSP_BGR8_OES ? 3 : fmt == GSP_RGBA8_OES ? 4 : 0;
	static u8 rgb[400 * 240 * 3];
	SDL_Surface *surf;
	int x, y;

	fprintf (stderr, "[3ds] top framebuffer %p, %ux%u, format %d\n",
			(const void *) fb, fbw, fbh, (int) fmt);
	if (fb == NULL || bpp == 0 || fbw != 240 || fbh != 400)
		return;
	GSPGPU_InvalidateDataCache ((void *) fb, 240 * 400 * bpp);
	{
		unsigned int lit = 0;
		for (x = 0; x < 240 * 400 * bpp; x++)
			lit += fb[x] != 0;
		fprintf (stderr, "[3ds] top framebuffer: %u of %d bytes not 0\n",
				lit, 240 * 400 * bpp);
	}
	for (y = 0; y < 240; y++)
	{
		for (x = 0; x < 400; x++)
		{
			const u8 *p = fb + (x * 240 + (239 - y)) * bpp;
			u8 *q = rgb + (y * 400 + x) * 3;
			/* Bytes in memory: BGR8 is B, G, R; RGBA8 is A, B, G, R. */
			const u8 *c = bpp == 4 ? p + 1 : p;
			q[0] = c[2];
			q[1] = c[1];
			q[2] = c[0];
		}
	}
	surf = SDL_CreateRGBSurfaceFrom (rgb, 400, 240, 24, 400 * 3,
			0x0000ff, 0x00ff00, 0xff0000, 0);
	if (surf == NULL)
		return;
	SDL_SaveBMP (surf, path);
	SDL_FreeSurface (surf);
}

static void
saveBottomCopy (const char *path)
{
	SDL_Surface *surf = SDL_CreateRGBSurfaceFrom (bottomCopy, BOTTOM_W,
			BOTTOM_H, 24, BOTTOM_W * 3, 0xff0000, 0x00ff00, 0x0000ff, 0);
	if (surf == NULL)
		return;
	SDL_SaveBMP (surf, path);
	SDL_FreeSurface (surf);
}

static int
autoInputThread (void *arg)
{
	static const char *const buttons[] = {
		"start", "a", "b", "x", "y", "l", "r", "select", "zl", "zr"
	};
	FILE *f = arg;
	static char line[1024];

	for (;;)
	{
		char action[32] = "";
		static char param[1000];
				/* long, for "pen" (static: the thread's stack is small) */
		unsigned delay;
		unsigned holdMs = 100;
		unsigned i;

		param[0] = '\0';
		if (!fgets (line, sizeof line, f))
		{
			/* Wait for more lines to be appended. */
			clearerr (f);
			SDL_Delay (250);
			continue;
		}

		if (line[0] == '#' || sscanf (line, "%u %31s %999[^\r\n]",
				&delay, action, param) < 2)
			continue;
		SDL_Delay (delay);
		fprintf (stderr, "[3ds] t=%u autoinput: %s %s\n",
				UQM3DS_Millis (), action, param);

		if (strcmp (action, "shot") == 0)
		{
			char path[160];
			SDL_Surface *video = SDL_GetVideoSurface ();
			snprintf (path, sizeof path, UQM3DS_ROOT "/%s.bmp", param);
			if (video)
				SDL_SaveBMP (video, path);
			snprintf (path, sizeof path, UQM3DS_ROOT "/%s_bot.bmp", param);
			saveBottomCopy (path);
			snprintf (path, sizeof path, UQM3DS_ROOT "/%s_lcd.bmp", param);
			saveTopLcd (path);
			continue;
		}
		if (strcmp (action, "mark") == 0)
			continue;
		if (strcmp (action, "burst") == 0)
		{
			char name[96] = "burst";
			int count = 8;
			sscanf (param, "%95s %d", name, &count);
			saveBurst (name, count);
			continue;
		}
		if (strcmp (action, "tap") == 0)
		{
			int tx = 0, ty = 0;
			if (sscanf (param, "%d %d", &tx, &ty) == 2)
			{
				pushTouch (tx, ty, 1);
				SDL_Delay (holdMs);
				pushTouch (tx, ty, 0);
			}
			continue;
		}
		if (strcmp (action, "drag") == 0)
		{
			int px = 0, py = 0, nx, ny, used, i, started = 0;
			const char *p = param;
			while (sscanf (p, "%d %d%n", &nx, &ny, &used) == 2)
			{
				p += used;
				if (!started)
				{
					pushTouch (nx, ny, 1);
					started = 1;
				}
				else
				{
					for (i = 1; i <= 12; i++)
					{
						SDL_Delay (20);
						pushMotion (px + (nx - px) * i / 12,
								py + (ny - py) * i / 12);
					}
				}
				px = nx;
				py = ny;
			}
			if (started)
			{
				SDL_Delay (20);
				pushTouch (px, py, 0);
			}
			continue;
		}
		if (strcmp (action, "pen") == 0)
		{
			int px = 0, py = 0, nx, ny, used, i, n, started = 0;
			const char *p = param;
			while (sscanf (p, "%d %d%n", &nx, &ny, &used) == 2)
			{
				p += used;
				if (started)
				{
					const int dx = nx - px, dy = ny - py;
					/* 0.6 pixels a reading */
					n = (int) (sqrtf ((float) (dx * dx + dy * dy)) / 0.6f)
							+ 1;
					for (i = 1; i <= n; i++)
					{
						SDL_Delay (4);
						UQM3DS_NotebookFakeStylus (
								px + (dx * i + n / 2) / n + rand () % 3 - 1,
								py + (dy * i + n / 2) / n + rand () % 3 - 1,
								1);
					}
				}
				else
					UQM3DS_NotebookFakeStylus (nx, ny, 1);
				started = 1;
				px = nx;
				py = ny;
			}
			if (started)
			{
				SDL_Delay (4);
				UQM3DS_NotebookFakeStylus (px, py, 0);
				UQM3DS_NotebookFakeStylus (px, py, 0);
			}
			continue;
		}
		if (strcmp (action, "end") == 0)
			break;
		if (strcmp (action, "press") == 0 || strcmp (action, "release") == 0)
		{	/* A button or D-pad direction stays down until released. */
			const int down = action[0] == 'p';
			char what[32] = "";
			sscanf (param, "%31s", what);
			if (strcmp (what, "up") == 0 || strcmp (what, "down") == 0 ||
					strcmp (what, "left") == 0 || strcmp (what, "right") == 0)
				pushHat (!down ? SDL_HAT_CENTERED :
						what[0] == 'u' ? SDL_HAT_UP :
						what[0] == 'd' ? SDL_HAT_DOWN :
						what[0] == 'l' ? SDL_HAT_LEFT : SDL_HAT_RIGHT);
			for (i = 0; i < sizeof buttons / sizeof buttons[0]; i++)
				if (strcmp (what, buttons[i]) == 0)
					pushButton (i, down);
			continue;
		}
		if (strcmp (action, "hold") == 0 &&
				sscanf (param, "%31s %u", action, &holdMs) != 2)
		{
			fprintf (stderr, "[3ds] autoinput: bad hold '%s'\n", param);
			continue;
		}

		if (strcmp (action, "up") == 0 || strcmp (action, "down") == 0 ||
				strcmp (action, "left") == 0 || strcmp (action, "right") == 0)
		{
			Uint8 v = action[0] == 'u' ? SDL_HAT_UP :
					action[0] == 'd' ? SDL_HAT_DOWN :
					action[0] == 'l' ? SDL_HAT_LEFT : SDL_HAT_RIGHT;
			pushHat (v);
			SDL_Delay (holdMs);
			pushHat (SDL_HAT_CENTERED);
			continue;
		}
		for (i = 0; i < sizeof buttons / sizeof buttons[0]; i++)
		{
			if (strcmp (action, buttons[i]) == 0)
			{
				pushButton (i, 1);
				SDL_Delay (holdMs);
				pushButton (i, 0);
				break;
			}
		}
		if (i == sizeof buttons / sizeof buttons[0])
			fprintf (stderr, "[3ds] autoinput: unknown action '%s'\n",
					action);
	}
	fclose (f);
	fprintf (stderr, "[3ds] t=%u autoinput: done\n", UQM3DS_Millis ());
	return 0;
}

void
UQM3DS_StartDebugTools (void)
{
	FILE *f;

	SDL_CreateThread (screenshotThread, NULL);

	f = fopen (UQM3DS_ROOT "/autoinput.txt", "r");
	if (f != NULL)
	{
		fprintf (stderr, "[3ds] t=%u autoinput: running "
				UQM3DS_ROOT "/autoinput.txt\n", UQM3DS_Millis ());
		SDL_CreateThread (autoInputThread, f);
	}
}
#endif
