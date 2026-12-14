/* Nintendo 3DS bottom screen: a notebook to write in by hand (see
 * notebook.c). */

#ifndef UQM3DS_NOTEBOOK_H_
#define UQM3DS_NOTEBOOK_H_

/* The NOTES tab, which bottom.c draws in the top right-hand corner of
 * every picture it makes; touching it opens the notebook. */
#define NOTES_TAB_X      288
#define NOTES_TAB_Y      0
#define NOTES_TAB_W      32
#define NOTES_TAB_H      12

/* The notebook's layout: a title bar, the page, and a row of buttons. */
#define NOTES_W          320
#define NOTES_H          240
#define NOTES_HEADER_H   15
#define NOTES_FOOTER_Y   217
#define NOTES_FOOTER_H   (NOTES_H - NOTES_FOOTER_Y)
#define NOTES_PAGE_Y     NOTES_HEADER_H
#define NOTES_PAGE_H     (NOTES_FOOTER_Y - NOTES_PAGE_Y)

/* The CLOSE button, in the title bar where the tab is on other screens. */
#define NOTES_CLOSE_X    270
#define NOTES_CLOSE_W    48

/* The buttons along the bottom. */
enum
{
	NOTES_BUTTON_PREV,
	NOTES_BUTTON_PEN,
	NOTES_BUTTON_ERASER,
	NOTES_BUTTON_CLEAR,
	NOTES_BUTTON_NEXT,
	NOTES_NUM_BUTTONS
};
/* Left edges and widths, in that order. */
#define NOTES_BUTTON_XS  { 2, 50, 122, 200, 272 }
#define NOTES_BUTTON_WS  { 46, 70, 76, 70, 46 }

/* The labels are drawn by bottom.c with the game's fonts (game thread)
 * into one picture, the "kit", which the notebook (main thread) copies
 * from. The kit, NOTES_W wide, holds from the top:
 *  - the title bar, NOTES_HEADER_H high, with "NOTEBOOK" and CLOSE;
 *  - four button rows, NOTES_FOOTER_H high each: the pen chosen, the
 *    eraser chosen, then both again with CLEAR waiting for a second
 *    touch;
 *  - a row of glyphs on the title bar's colour, NOTES_HEADER_H high, for
 *    the page number: "PAGE", the digits 0 to 9, and "/". */
#define NOTES_KIT_FOOTER_Y(i)  (NOTES_HEADER_H + (i) * NOTES_FOOTER_H)
#define NOTES_KIT_GLYPH_Y      NOTES_KIT_FOOTER_Y (4)
#define NOTES_KIT_H            (NOTES_KIT_GLYPH_Y + NOTES_HEADER_H)
#define NOTES_NUM_GLYPHS       12
		/* "PAGE", '0'..'9', '/' */

typedef struct
{
	const unsigned int *pixels;
			/* NOTES_W x NOTES_KIT_H, 32 bits a pixel, row after row */
	int rshift, gshift, bshift;
			/* where red, green and blue are in a pixel */
	short glyphX[NOTES_NUM_GLYPHS];
	short glyphW[NOTES_NUM_GLYPHS];
			/* each glyph's place in the glyph row, and its advance */
} NOTES_KIT;

/* Game thread, once: hands over the kit (which must stay valid). Until
 * then the tab does nothing. */
void UQM3DS_NotebookSetKit (const NOTES_KIT *kit);

/* Main thread, from the event loop: a touch went down (1), moved (2) or
 * was lifted (0) at (x, y). Returns 1 if the notebook took it, in which
 * case it is not a tap for the bottom screen's other uses. */
int UQM3DS_NotebookTouch (int x, int y, int state);

/* Main thread, once per pass of the main loop: while the notebook is
 * open, keeps it on the bottom LCD and returns 1; else returns 0. */
int UQM3DS_NotebookPresent (void);

/* Writes any unsaved page to the SD card (main thread). */
void UQM3DS_NotebookFlush (void);

#ifdef UQM3DS_DEBUG_TOOLS
/* Scripted input (any thread): one made-up reading of the touch screen,
 * taken by the notebook as if the system had made it. */
void UQM3DS_NotebookFakeStylus (int x, int y, int down);
#endif

#endif  /* UQM3DS_NOTEBOOK_H_ */
