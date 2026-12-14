/* Nintendo 3DS bottom screen: a notebook to write in by hand.
 *
 * A NOTES tab in the corner of every bottom-screen picture (bottom.c
 * draws it) opens the notebook over the whole bottom screen; its CLOSE
 * button, in the same corner, puts back what was there. It is worked by
 * touch only, so the buttons go on driving the game meanwhile: a
 * conversation can be answered with the notebook open.
 *
 * NOTES_NUM_PAGES lined pages, written on with the stylus (pen or
 * eraser), turned with < and >; CLEAR wipes the page after a second
 * touch. Each page that has been written on is kept on the SD card as a
 * two-colour BMP picture, /3ds/uqm/userdata/notes/pageNN.bmp, which a PC
 * can open: written when the page is turned, when the notebook is
 * closed, two seconds after the stylus is lifted, and when the console
 * goes to the HOME menu or to sleep.
 *
 * Everything here runs on the main thread, from the event loop and the
 * main loop, so the ink follows the stylus whatever the game thread is
 * busy with. The labels come ready drawn from the game thread (the "kit",
 * see notebook.h), as the main thread does not draw with the game's
 * graphics library.
 *
 * The ink is not drawn from the event loop's touch events: those come
 * once a pass of the main loop (30 to 60 a second), and joining them
 * with straight lines gave handwriting all corners. Instead the main
 * loop reads every reading the system took of the touch screen (about
 * 234 a second, the last eight kept in HID shared memory), takes out
 * single stray readings (median of three) and the screen's jitter (a
 * "1 euro" filter: strong smoothing when the stylus is slow, little when
 * it is fast, so that the line does not lag behind), and draws a round
 * pen tip along the result at a fraction of a pixel. The touch events
 * still work the buttons.
 */

#include "notebook.h"
#include "uqm3ds.h"

#include <3ds.h>
#include <errno.h>
#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/stat.h>

#define NOTES_NUM_PAGES  20
#define NOTES_DIR        UQM3DS_ROOT "/userdata/notes"

#define ROW_BYTES        (NOTES_W / 8)
#define PAGE_BYTES       (ROW_BYTES * NOTES_PAGE_H)

#define LINE_SPACING     18
		/* between the ruled lines */
#define MARGIN_X         22
		/* the margin line */
#define PEN_RADIUS       1.05f
		/* pixels whose middles are this near the line are inked: a line
		 * two pixels wide */
#define PEN_STEP         0.5f
		/* the tip is put down every this many pixels along the line */
#define ERASER_RADIUS    7.5f
#define ERASER_STEP      2.0f
#define SAVE_DELAY       2000
		/* ms after the stylus is lifted */
#define CLEAR_TIMEOUT    2500
		/* ms that CLEAR waits for its second touch */
#define TAB_SLACK        6
		/* the tab answers this much outside its edges too */
#define BLIT_INTERVAL    16
		/* ms; at most about 60 pictures a second */

/* The stylus filter (see the top of this file). The rate is the touch
 * screen's: the samples carry no time of their own. */
#define SAMPLE_RATE      234.0f
		/* readings a second */
#define MIN_CUTOFF       6.0f
		/* Hz; the smoothing of a slow stylus (lower: smoother) */
#define CUTOFF_PER_SPEED 0.1f
		/* Hz more for each pixel a second of speed (higher: less lag) */
#define SPEED_CUTOFF     8.0f
		/* Hz; the smoothing of the speed itself */
#define LIFT_READINGS    2
		/* readings without the stylus that make a lift: one alone,
		 * from a light touch, does not break the line */

static const NOTES_KIT *volatile kit;

static int isOpen;
static int loaded;
		/* the pages have been read from the SD card */
static unsigned char pages[NOTES_NUM_PAGES][PAGE_BYTES];
		/* one bit a pixel, 1 for ink; leftmost pixel in the top bit */
static unsigned char dirty[NOTES_NUM_PAGES];
		/* changed since it was last written */
static int page;
static int eraser;
		/* the tool: the pen (0) or the eraser (1) */
static unsigned int clearArmedAt;
		/* when CLEAR was touched once (0: not waiting) */

static int swallowing;
		/* the touch event that opened or closed the notebook: the rest
		 * of it is not a tap for the game */

/* The stylus, from the touch screen's readings. */
static int ringSynced;
		/* ringLast is where the readings have been taken up to */
static unsigned int ringLast;
static unsigned int ringReadAt;
		/* when the readings were last taken */
static int touching;
		/* the stylus is on the screen */
static int inking;
		/* ... and went down on the page: it writes */
static int upCount;
		/* readings in a row without the stylus */
static int rawCount;
static float rawX[3], rawY[3];
		/* the last three readings of this touch, for the median */
static int filterStarted;
static float fltX, fltY, speedX, speedY;
		/* the filter's output and the speed it saw */
static float penX, penY;
		/* where the tip is (page coordinates, in pixels) */

static unsigned int liftedAt;
		/* when the stylus was last lifted from the page (0: saved) */

static unsigned int *image;
		/* the picture, NOTES_W x NOTES_H, in the kit's pixel format */
static int composeAll;
		/* image must be put together again from the start */
static int imageChanged;
		/* image is not on the LCD yet */
static unsigned int lastBlit;
static unsigned int paperColor, lineColor, marginColor, inkColor;

static unsigned int
pixel (int r, int g, int b)
{
	return ((unsigned int) r << kit->rshift)
			| ((unsigned int) g << kit->gshift)
			| ((unsigned int) b << kit->bshift);
}

/* ---- The SD card ------------------------------------------------------ */

static void
pagePath (int n, char *buf, size_t size)
{
	snprintf (buf, size, NOTES_DIR "/page%02d.bmp", n + 1);
}

static void
put16 (unsigned char *p, unsigned int v)
{
	p[0] = (unsigned char) v;
	p[1] = (unsigned char) (v >> 8);
}

static void
put32 (unsigned char *p, unsigned int v)
{
	put16 (p, v & 0xffff);
	put16 (p + 2, v >> 16);
}

static unsigned int
get32 (const unsigned char *p)
{
	return p[0] | (p[1] << 8) | (p[2] << 16) | ((unsigned int) p[3] << 24);
}

#define BMP_HEADER  (14 + 40 + 8)
		/* file header, info header, two palette entries */

/* Writes a page as a 1-bit BMP (rows bottom first, as BMPs have them),
 * to a new file first so that a page is never half written. A page with
 * no ink left has its file removed. */
static void
savePage (int n)
{
	char path[64], temp[64];
	unsigned char head[BMP_HEADER];
	const unsigned char *bits = pages[n];
	FILE *f;
	int y, blank = 1;

	dirty[n] = 0;
	pagePath (n, path, sizeof path);
	for (y = 0; y < PAGE_BYTES; y++)
		if (bits[y])
		{
			blank = 0;
			break;
		}
	if (blank)
	{
		remove (path);
		return;
	}

	mkdir (UQM3DS_ROOT "/userdata", 0777);
	mkdir (NOTES_DIR, 0777);
	snprintf (temp, sizeof temp, "%s.new", path);
	f = fopen (temp, "wb");
	if (f == NULL)
	{
		fprintf (stderr, "[3ds] notebook: cannot write %s: %s\n", temp,
				strerror (errno));
		return;
	}
	memset (head, 0, sizeof head);
	head[0] = 'B';
	head[1] = 'M';
	put32 (head + 2, BMP_HEADER + PAGE_BYTES);
	put32 (head + 10, BMP_HEADER);
	put32 (head + 14, 40);
	put32 (head + 18, NOTES_W);
	put32 (head + 22, NOTES_PAGE_H);
	put16 (head + 26, 1);
	put16 (head + 28, 1);
	put32 (head + 34, PAGE_BYTES);
	put32 (head + 38, 2835);  /* 72 dpi */
	put32 (head + 42, 2835);
	put32 (head + 46, 2);
	/* Palette (blue, green, red, 0): white paper, dark blue ink. */
	head[54] = 0xff; head[55] = 0xff; head[56] = 0xff;
	head[58] = 0x60; head[59] = 0x10; head[60] = 0x10;
	fwrite (head, 1, sizeof head, f);
	for (y = NOTES_PAGE_H - 1; y >= 0; y--)
		fwrite (bits + y * ROW_BYTES, 1, ROW_BYTES, f);
	if (fclose (f) != 0)
	{
		remove (temp);
		return;
	}
	remove (path);
	if (rename (temp, path) != 0)
		fprintf (stderr, "[3ds] notebook: cannot write %s: %s\n", path,
				strerror (errno));
}

/* Reads a page written by savePage(). Anything else (a picture edited
 * on a PC into another format) is left alone, with a line in the log. */
static void
loadPage (int n)
{
	char path[64];
	unsigned char head[BMP_HEADER];
	FILE *f;
	int y;

	pagePath (n, path, sizeof path);
	f = fopen (path, "rb");
	if (f == NULL)
		return;
	if (fread (head, 1, sizeof head, f) != sizeof head
			|| head[0] != 'B' || head[1] != 'M'
			|| get32 (head + 18) != NOTES_W
			|| get32 (head + 22) != NOTES_PAGE_H
			|| head[28] != 1 || get32 (head + 30) != 0)
	{
		fprintf (stderr, "[3ds] notebook: %s is not a page this game "
				"wrote; not read\n", path);
		fclose (f);
		return;
	}
	fseek (f, (long) get32 (head + 10), SEEK_SET);
	for (y = NOTES_PAGE_H - 1; y >= 0; y--)
		if (fread (pages[n] + y * ROW_BYTES, 1, ROW_BYTES, f) != ROW_BYTES)
			break;
	fclose (f);
}

void
UQM3DS_NotebookFlush (void)
{
	int n;

	for (n = 0; n < NOTES_NUM_PAGES; n++)
		if (dirty[n])
			savePage (n);
	liftedAt = 0;
}

/* ---- The picture ------------------------------------------------------ */

/* The page's own colour at a point of it (no ink). */
static unsigned int
paperAt (int x, int y)
{
	if (y % LINE_SPACING == LINE_SPACING - 1)
		return lineColor;
	if (x == MARGIN_X)
		return marginColor;
	return paperColor;
}

static int
inkAt (int x, int y)
{
	return (pages[page][y * ROW_BYTES + (x >> 3)] >> (7 - (x & 7))) & 1;
}

static void
copyFromKit (int kitY, int toY, int height)
{
	memcpy (image + toY * NOTES_W, kit->pixels + kitY * NOTES_W,
			(size_t) height * NOTES_W * sizeof *image);
}

static void
copyGlyph (int g, int x)
{
	int y;

	for (y = 0; y < NOTES_HEADER_H; y++)
		memcpy (image + y * NOTES_W + x,
				kit->pixels + (NOTES_KIT_GLYPH_Y + y) * NOTES_W
				+ kit->glyphX[g], (size_t) kit->glyphW[g] * sizeof *image);
}

static void
composeHeader (void)
{
	int glyphs[8], n = 0, width = 0, x, i;

	copyFromKit (0, 0, NOTES_HEADER_H);
	/* "PAGE 3/20", in the middle */
	glyphs[n++] = 0;
	if (page + 1 >= 10)
		glyphs[n++] = 1 + (page + 1) / 10;
	glyphs[n++] = 1 + (page + 1) % 10;
	glyphs[n++] = 11;
	glyphs[n++] = 1 + NOTES_NUM_PAGES / 10;
	glyphs[n++] = 1 + NOTES_NUM_PAGES % 10;
	for (i = 0; i < n; i++)
		width += kit->glyphW[glyphs[i]];
	x = (NOTES_W - width) / 2;
	for (i = 0; i < n; i++)
	{
		copyGlyph (glyphs[i], x);
		x += kit->glyphW[glyphs[i]];
	}
}

static void
composeFooter (void)
{
	const int row = eraser + (clearArmedAt ? 2 : 0);

	copyFromKit (NOTES_KIT_FOOTER_Y (row), NOTES_FOOTER_Y, NOTES_FOOTER_H);
}

static void
composePage (void)
{
	int x, y;

	for (y = 0; y < NOTES_PAGE_H; y++)
	{
		unsigned int *row = image + (NOTES_PAGE_Y + y) * NOTES_W;
		for (x = 0; x < NOTES_W; x++)
			row[x] = inkAt (x, y) ? inkColor : paperAt (x, y);
	}
}

static void
compose (void)
{
	paperColor = pixel (0x0C, 0x10, 0x30);
	lineColor = pixel (0x22, 0x30, 0x70);
	marginColor = pixel (0x60, 0x1C, 0x28);
	inkColor = pixel (0xF8, 0xF0, 0xB0);
	composeHeader ();
	composePage ();
	composeFooter ();
	composeAll = 0;
	imageChanged = 1;
}

/* ---- Writing ---------------------------------------------------------- */

/* Puts ink on (or takes it off) one pixel of the page, and the picture. */
static void
plot (int x, int y, int ink)
{
	unsigned char *b;
	const unsigned char bit = (unsigned char) (0x80 >> (x & 7));

	if (x < 0 || y < 0 || x >= NOTES_W || y >= NOTES_PAGE_H)
		return;
	b = &pages[page][y * ROW_BYTES + (x >> 3)];
	if (((*b & bit) != 0) == (ink != 0))
		return;
	if (ink)
		*b |= bit;
	else
		*b &= (unsigned char) ~bit;
	image[(NOTES_PAGE_Y + y) * NOTES_W + x] = ink ? inkColor
			: paperAt (x, y);
	dirty[page] = 1;
	imageChanged = 1;
}

/* The tool put down at (cx, cy) (page coordinates, in pixels: pixel
 * (x, y) covers x to x + 1): the pixels whose middles are within its
 * radius. */
static void
stamp (float cx, float cy)
{
	const float r = eraser ? ERASER_RADIUS : PEN_RADIUS;
	const int x0 = (int) floorf (cx - r), x1 = (int) floorf (cx + r);
	const int y0 = (int) floorf (cy - r), y1 = (int) floorf (cy + r);
	int x, y;

	for (y = y0; y <= y1; y++)
		for (x = x0; x <= x1; x++)
		{
			const float dx = x + 0.5f - cx, dy = y + 0.5f - cy;
			if (dx * dx + dy * dy <= r * r)
				plot (x, y, !eraser);
		}
}

/* The tool along a line from where it is to (x, y). */
static void
inkTo (float x, float y)
{
	const float dx = x - penX, dy = y - penY;
	const float step = eraser ? ERASER_STEP : PEN_STEP;
	const int n = (int) (sqrtf (dx * dx + dy * dy) / step) + 1;
	int i;

	for (i = 1; i <= n; i++)
		stamp (penX + dx * i / n, penY + dy * i / n);
	penX = x;
	penY = y;
}

/* ---- The stylus ------------------------------------------------------- */

static float
median3 (const float *v)
{
	const float a = v[0], b = v[1], c = v[2];

	if (a < b)
		return b < c ? b : (a < c ? c : a);
	return a < c ? a : (b < c ? c : b);
}

/* How much of a new value a low-pass filter with this cutoff takes. */
static float
filterAlpha (float cutoff)
{
	const float tau = 1.0f / (6.2831853f * cutoff);

	return 1.0f / (1.0f + tau * SAMPLE_RATE);
}

/* One reading, freed of stray readings by the median, through the
 * "1 euro" filter, and the pen moved to the result. */
static void
penTo (float x, float y)
{
	float a, speed;

	if (!filterStarted)
	{
		filterStarted = 1;
		fltX = penX = x;
		fltY = penY = y;
		speedX = speedY = 0.0f;
		stamp (x, y);
		return;
	}
	a = filterAlpha (SPEED_CUTOFF);
	speedX += a * ((x - fltX) * SAMPLE_RATE - speedX);
	speedY += a * ((y - fltY) * SAMPLE_RATE - speedY);
	speed = sqrtf (speedX * speedX + speedY * speedY);
	a = filterAlpha (MIN_CUTOFF + CUTOFF_PER_SPEED * speed);
	fltX += a * (x - fltX);
	fltY += a * (y - fltY);
	inkTo (fltX, fltY);
}

/* One reading of the touch screen (screen coordinates): the stylus at
 * (x, y), or lifted (down 0). */
static void
penSample (int x, int y, int down)
{
	/* The middle of the pixel, on the page. */
	const float fx = x + 0.5f, fy = y - NOTES_PAGE_Y + 0.5f;

	if (!down)
	{
		if (touching && ++upCount < LIFT_READINGS)
			return;
		if (touching && inking)
		{
			if (!filterStarted && rawCount > 0)
			{	/* A touch too short for the median: a dot. */
				penX = rawX[0];
				penY = rawY[0];
				stamp (penX, penY);
			}
			else if (filterStarted && rawCount >= 3)
				inkTo (median3 (rawX), median3 (rawY));
						/* catch up with the stylus, which the
						 * filter lags behind */
			liftedAt = UQM3DS_Millis ();
			if (liftedAt == 0)
				liftedAt = 1;
		}
		touching = 0;
		inking = 0;
		return;
	}

	upCount = 0;
	if (!touching)
	{	/* The stylus has come down: on the page, it writes. */
		touching = 1;
		inking = y >= NOTES_PAGE_Y && y < NOTES_FOOTER_Y;
		rawCount = 0;
		filterStarted = 0;
	}
	if (!inking)
		return;

	if (rawCount < 3)
	{
		rawX[rawCount] = fx;
		rawY[rawCount] = fy;
		rawCount++;
		if (rawCount < 3)
			return;
	}
	else
	{
		rawX[0] = rawX[1];
		rawX[1] = rawX[2];
		rawX[2] = fx;
		rawY[0] = rawY[1];
		rawY[1] = rawY[2];
		rawY[2] = fy;
	}
	penTo (median3 (rawX), median3 (rawY));
}

/* Starts reading the touch screen afresh (when the notebook opens): a
 * touch already going on, the one that opened it, does not write. */
static void
resetStylus (void)
{
	ringSynced = 0;
	touching = 0;
	inking = 0;
	upCount = 0;
}

/* HID shared memory: the touch screen's part starts at word 42; word 4
 * of it is the entry written last, and the eight entries start at word
 * 8, two words each: x | y << 16, and 1 while the stylus is down. */
#define HID_TOUCH         42
#define HID_TOUCH_INDEX   (HID_TOUCH + 4)
#define HID_TOUCH_ENTRY   (HID_TOUCH + 8)
#define HID_TOUCH_ENTRIES 8
#define HID_RING_MS       34
		/* how long the eight entries last */

#ifdef UQM3DS_DEBUG_TOOLS
static int fakeTouching;
		/* a made-up touch is going on: the real screen's readings (no
		 * touch) are passed over meanwhile */
#endif

/* Takes the touch screen's readings since the last time, oldest first. */
static void
readStylus (void)
{
	const vu32 *mem = hidSharedMem;
	unsigned int index, now, count, i;

	if (mem == NULL)
		return;
	index = mem[HID_TOUCH_INDEX];
	if (index >= HID_TOUCH_ENTRIES)
		return;
	now = UQM3DS_Millis ();
	if (!ringSynced)
	{
		ringSynced = 1;
		ringLast = index;
		ringReadAt = now;
		touching = mem[HID_TOUCH_ENTRY + index * 2 + 1] & 1;
		inking = 0;
		upCount = 0;
		return;
	}
	/* After a long wait (the main loop was held up) the readings may have
	 * gone all the way round, or more: take all eight. */
	count = (index - ringLast) & (HID_TOUCH_ENTRIES - 1);
	if (now - ringReadAt > HID_RING_MS
			|| (count == 0 && now - ringReadAt > HID_RING_MS * 3 / 4))
		count = HID_TOUCH_ENTRIES;
	ringReadAt = now;
#ifdef UQM3DS_DEBUG_TOOLS
	if (fakeTouching)
		count = 0;
#endif
	for (i = count; i > 0; i--)
	{
		const unsigned int e = (index + 1 - i) & (HID_TOUCH_ENTRIES - 1);
		const u32 xy = mem[HID_TOUCH_ENTRY + e * 2];
		const u32 down = mem[HID_TOUCH_ENTRY + e * 2 + 1] & 1;
		penSample ((int) (xy & 0xffff), (int) (xy >> 16), (int) down);
	}
	ringLast = index;
}

#ifdef UQM3DS_DEBUG_TOOLS
/* Readings made up by the scripted input ("pen", uqm3ds.c), as if from
 * the touch screen: the script thread adds at fakeHead, the main thread
 * takes at fakeTail (one writer each, as with the taps in uqm3ds.c). */
#define FAKE_QUEUE_SIZE 256
static volatile short fakeX[FAKE_QUEUE_SIZE], fakeY[FAKE_QUEUE_SIZE];
static volatile unsigned char fakeDown[FAKE_QUEUE_SIZE];
static volatile unsigned int fakeHead, fakeTail;

void
UQM3DS_NotebookFakeStylus (int x, int y, int down)
{
	const unsigned int head = fakeHead;

	if (head - fakeTail >= FAKE_QUEUE_SIZE)
		return;
	fakeX[head % FAKE_QUEUE_SIZE] = (short) x;
	fakeY[head % FAKE_QUEUE_SIZE] = (short) y;
	fakeDown[head % FAKE_QUEUE_SIZE] = (unsigned char) down;
	__sync_synchronize ();
	fakeHead = head + 1;
}

static void
readFakeStylus (void)
{
	while (fakeTail != fakeHead)
	{
		const unsigned int tail = fakeTail;
		__sync_synchronize ();
		fakeTouching = fakeDown[tail % FAKE_QUEUE_SIZE];
		penSample (fakeX[tail % FAKE_QUEUE_SIZE],
				fakeY[tail % FAKE_QUEUE_SIZE], fakeTouching);
		fakeTail = tail + 1;
	}
}
#endif

/* ---- Opening, closing, buttons ---------------------------------------- */

static void
openNotebook (void)
{
	int n;

	if (!loaded)
	{
		for (n = 0; n < NOTES_NUM_PAGES; n++)
			loadPage (n);
		loaded = 1;
	}
	if (image == NULL)
	{
		image = malloc (NOTES_W * NOTES_H * sizeof *image);
		if (image == NULL)
		{
			fprintf (stderr, "[3ds] notebook: out of memory\n");
			return;
		}
	}
	isOpen = 1;
	clearArmedAt = 0;
	composeAll = 1;
	resetStylus ();
}

static void
closeNotebook (void)
{
	isOpen = 0;
	resetStylus ();
	UQM3DS_NotebookFlush ();
}

static void
turnTo (int n)
{
	if (n < 0 || n >= NOTES_NUM_PAGES || n == page)
		return;
	if (dirty[page])
		savePage (page);
	page = n;
	clearArmedAt = 0;
	composeAll = 1;
}

static void
pressButton (int x, int y)
{
	static const short xs[] = NOTES_BUTTON_XS;
	static const short ws[] = NOTES_BUTTON_WS;
	int i;

	if (y < NOTES_HEADER_H)
	{
		if (x >= NOTES_CLOSE_X - 4)
			closeNotebook ();
		return;
	}
	for (i = 0; i < NOTES_NUM_BUTTONS; i++)
		if (x >= xs[i] - 1 && x <= xs[i] + ws[i])
			break;
	if (i != NOTES_BUTTON_CLEAR && clearArmedAt)
	{
		clearArmedAt = 0;
		composeFooter ();
		imageChanged = 1;
	}
	switch (i)
	{
		case NOTES_BUTTON_PREV:
			turnTo (page - 1);
			break;
		case NOTES_BUTTON_NEXT:
			turnTo (page + 1);
			break;
		case NOTES_BUTTON_PEN:
		case NOTES_BUTTON_ERASER:
			eraser = (i == NOTES_BUTTON_ERASER);
			composeFooter ();
			imageChanged = 1;
			break;
		case NOTES_BUTTON_CLEAR:
			if (clearArmedAt)
			{
				memset (pages[page], 0, PAGE_BYTES);
				dirty[page] = 1;
				savePage (page);
				clearArmedAt = 0;
				composeAll = 1;
			}
			else
			{
				clearArmedAt = UQM3DS_Millis ();
				if (clearArmedAt == 0)
					clearArmedAt = 1;
				composeFooter ();
				imageChanged = 1;
			}
			break;
	}
}

void
UQM3DS_NotebookSetKit (const NOTES_KIT *k)
{
	__sync_synchronize ();
	kit = k;
}

int
UQM3DS_NotebookTouch (int x, int y, int state)
{
	if (!isOpen)
	{
		if (state == 1 && kit != NULL
				&& x >= NOTES_TAB_X - TAB_SLACK
				&& y < NOTES_TAB_Y + NOTES_TAB_H + TAB_SLACK)
		{
			openNotebook ();
			swallowing = isOpen;
			return isOpen;
		}
		/* The rest of the touch that opened it, or closed it. */
		if (swallowing)
		{
			if (state == 0)
				swallowing = 0;
			return 1;
		}
		return 0;
	}

	/* On the page, the ink comes from readStylus(); here only the
	 * buttons. */
	if (state == 1)
	{
		swallowing = 0;
		if (y < NOTES_PAGE_Y || y >= NOTES_FOOTER_Y)
			pressButton (x, y);
	}
	else if (state == 0)
		swallowing = 0;
	return 1;
}

int
UQM3DS_NotebookPresent (void)
{
	unsigned int now;

	if (!isOpen)
		return 0;
	now = UQM3DS_Millis ();

	readStylus ();
#ifdef UQM3DS_DEBUG_TOOLS
	readFakeStylus ();
#endif

	if (clearArmedAt && now - clearArmedAt > CLEAR_TIMEOUT)
	{
		clearArmedAt = 0;
		composeFooter ();
		imageChanged = 1;
	}
	if (liftedAt && !touching && now - liftedAt > SAVE_DELAY)
		UQM3DS_NotebookFlush ();

	if (!isOpen)
		return 0;  /* closed while saving? (not now; kept for safety) */
	if (composeAll)
		compose ();
	/* Also refresh once a second: the LCD loses its picture over a trip
	 * to the HOME menu. */
	if ((imageChanged || now - lastBlit >= 1000)
			&& now - lastBlit >= BLIT_INTERVAL)
	{
		UQM3DS_BottomBlit (image, NOTES_W * (int) sizeof *image,
				kit->rshift, kit->gshift, kit->bshift);
		imageChanged = 0;
		lastBlit = now;
	}
	return 1;
}
