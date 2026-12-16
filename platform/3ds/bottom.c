/* Nintendo 3DS bottom screen for The Ur-Quan Masters.
 *
 * The game itself only knows one 320x240 screen, which goes on the top
 * LCD. This file puts a companion picture on the bottom LCD, built from
 * the game's own art and drawing code:
 *
 *  - During a campaign: the star map (drawn by the star map screen's own
 *    routine, so it has the fuel range, the spheres of influence you know
 *    about and the auto-pilot course), with the flagship's position on
 *    it, next to a status column: fuel, crew, RU, landers, auto-pilot
 *    distance and fuel needed, escorts, and the cargo hold by element.
 *    Touching a star on the map picks it (its name, distance and fuel
 *    needed show in the column), touching it again sets the auto-pilot to
 *    it while flying; L and R zoom the map out and in while flying.
 *    Touching the column shows the controls card.
 *  - In Super Melee: ship cards (shipcard.c). In the fleet editor and
 *    the ship picker, a full-screen card for the ship the status panel
 *    shows; in battle, a half-screen card for each of the two ships, the
 *    top player's above the bottom player's as on the status panel.
 *  - In a campaign battle, the same two cards, except against the
 *    Sa-Matra, which has a screen of its own; on the outfitting screen (at
 *    the starbase, or as the Super Melee flagship editor) the flagship's
 *    card, which follows the design as modules go in and out.
 *  - While the game asks for text (a name, the star search), a keyboard.
 *  - Otherwise (main menu, intro): a card with the 3DS controls over the
 *    starfield from the credits.
 *  - On all of them, a NOTES tab in the top right-hand corner, which
 *    opens the notebook (notebook.c) over the whole screen.
 *
 * How it gets to the LCD:
 *
 *  Game thread (UQM3DS_BottomUpdate, called from DoInput): draws with the
 *  normal UQM graphics calls into off-screen frames. Drawing into a frame
 *  that is not the screen happens immediately on the calling thread; it
 *  does not go through the draw command queue. The finished picture is
 *  copied to "shownFrame" in one blit, which holds that frame's image
 *  lock, and a generation counter is bumped.
 *
 *  Main thread (UQM3DS_BottomPresent, called from main()'s loop): when the
 *  counter has changed, locks shownFrame's image and hands its pixels to
 *  UQM3DS_BottomBlit() (uqm3ds.c), which writes the LCD framebuffer.
 *
 * Nothing here changes game state, and nothing is drawn on the game's
 * screen.
 */

#include "bottom.h"
#include "meleeflag.h"
#include "notebook.h"
#include "shipcard.h"
#include "uqm3ds.h"

#include "uqm/build.h"
#include "uqm/colors.h"
#include "uqm/controls.h"
#include "uqm/gamestr.h"
#include "uqm/globdata.h"
#include "uqm/igfxres.h"
#include "uqm/init.h"
#include "uqm/master.h"
#include "uqm/nameref.h"
#include "uqm/races.h"
#include "uqm/setup.h"
#include "uqm/sis.h"
#include "uqm/sounds.h"
#include "uqm/starmap.h"
#include "uqm/units.h"
#include "uqm/util.h"
#include "uqm/planets/planets.h"
		// for NUM_SCANDOT_TRANSITIONS
#include "libs/gfxlib.h"
#include "libs/graphics/drawable.h"
#include "libs/graphics/tfb_draw.h"
#include "libs/log.h"
#include "libs/memlib.h"
#include "libs/mathlib.h"
#include "libs/threadlib.h"
#include "libs/timelib.h"
#include "port.h"
#include SDL_INCLUDE(SDL.h)

#include <stdio.h>
#include <string.h>

// In uqm/planets/pstarmap.c
extern void UQM3DS_DrawStarMap (CONTEXT mapContext, POINT center, int zoom,
		POINT *pts, COUNT numPts);
extern POINT UQM3DS_StarMapPixel (POINT center, int zoom, POINT universe);

#define PANEL_WIDTH   320
#define PANEL_HEIGHT  240

// The star map is SIS_SCREEN_WIDTH x SIS_SCREEN_HEIGHT (242 x 227), the
// size the star map screen draws it at. It sits at the left, as the space
// view does on the top screen, with the status column at the right.
#define MAP_X         3
#define MAP_Y         11
#define COLUMN_X      248
#define COLUMN_WIDTH  70
#define COLUMN_LEFT   (COLUMN_X + 3)
#define COLUMN_RIGHT  (COLUMN_X + COLUMN_WIDTH - 4)
#define COLUMN_MID    (COLUMN_X + COLUMN_WIDTH / 2)

#define HEADER_HEIGHT 8
#define LINE_SPACING  8

// How often the state shown is compared with the game's.
#define CHECK_INTERVAL    (ONE_SECOND / 4)
// The star map is the expensive part (some 500 stars); at most this often.
#define MAP_INTERVAL      (ONE_SECOND / 2)

#define FRAME_COLOR \
		BUILD_COLOR (MAKE_RGB15 (0x0A, 0x0A, 0x0A), 0x08)
#define HINT_TEXT_COLOR \
		BUILD_COLOR (MAKE_RGB15 (0x0A, 0x0A, 0x1F), 0x09)
#define WARNING_TEXT_COLOR \
		BUILD_COLOR (MAKE_RGB15 (0x1F, 0x06, 0x00), 0x2A)

enum
{
	VIEW_MAP,
	VIEW_CONTROLS,
	VIEW_SHIP,
			// Super Melee menus: one ship's card.
	VIEW_BATTLE,
			// A battle: both ships' cards.
	VIEW_BOSS,
			// The last battle of the campaign: the Sa-Matra.
	VIEW_KEYBOARD,
			// The game asks for text.
};

// Star map zoom steps, which L and R step through while flying. Zoom 0
// shows the whole map; at the others the flagship is in the middle.
static const BYTE zoomSteps[] = { 0, 2, 3 };
#define NUM_ZOOM_STEPS (sizeof zoomSteps / sizeof zoomSteps[0])

// Everything that decides how the star map layer looks.
typedef struct
{
	POINT center;
	POINT ship;
	POINT autopilot;
	DWORD fuel;
	DWORD spheres;
	BYTE zoom;
	BYTE spaceSide;
} MAP_STATE;

// Everything that decides how the whole picture looks.
typedef struct
{
	MAP_STATE map;
	BYTE view;
	BYTE inCampaign;
	BYTE mainMenu;
	BYTE mapDrawn;
	BYTE numLanders;
	BYTE numEscorts;
	BYTE haveAutopilot;
	BYTE location;
			// 0 in a star system, 1 HyperSpace, 2 QuasiSpace
	const STAR_DESC *star;
	const STAR_DESC *destStar;
	DWORD fuel, fuelCapacity;
	DWORD resUnits;
	DWORD escortIcons;
	COUNT crew, crewCapacity;
	COUNT cargo, cargoCapacity, bio;
	COUNT elements[NUM_ELEMENT_CATEGORIES];
	COUNT distance, fuelNeeded;
	SHIPCARD cards[NUM_PLAYERS];
			// Super Melee: [0] alone in VIEW_SHIP; one per side in
			// VIEW_BATTLE.
	const STAR_DESC *picked;
			// The star picked on the map by touch, if any...
	COUNT pickedDistance, pickedFuel;
			// ...how far it is and the fuel it takes...
	BYTE canSetAutopilot;
			// ...and whether touching it again sets the auto-pilot.
	BYTE generators;
			// VIEW_BOSS: the Sa-Matra's shield generators left...
	BYTE generatorFrames[SAMATRA_GENERATORS];
			// ...and where each is in its spin
	BYTE kbShift, kbFlash;
			// VIEW_KEYBOARD: letters in upper case; the key just touched,
			// plus 1 (0 for none).
} PANEL_STATE;

static CONTEXT panelContext;
static CONTEXT mapContext;
static FRAME workFrame;
		// The picture being put together (game thread only).
static FRAME shownFrame;
		// The finished picture; the main thread reads it.
static FRAME mapFrame;
		// The star map as last drawn.
static FRAME backdropFrame;
		// Starfield behind the controls card.

static BOOLEAN initTried;
static BOOLEAN campaignActive;
static BOOLEAN mapDrawn;
static BYTE wantedView = VIEW_MAP;
static BYTE zoomStep;
static POINT lastShip;
		// Flagship position (universe), kept for when the game cannot
		// tell (e.g. at the starbase, or in an encounter in HyperSpace).
static BYTE lastLocation;
static const STAR_DESC *lastStar;
		// ...and what to call the place (see PANEL_STATE).
static POINT shipOnMap;
		// ...and in star map pixels, from the last map drawn.

static volatile unsigned int generation;
		// Bumped whenever shownFrame has new contents.

// Super Melee, battles and outfitting, as the game reports them
// (UQM3DS_BottomMeleeShip(), UQM3DS_BottomPick(),
// UQM3DS_BottomOutfitting()).
static BOOLEAN meleeUp;
static int meleeShip = UQM3DS_MELEE_NO_SHIP;
static COUNT meleeSide;
static int pickSpecies[NUM_PLAYERS] = { UQM3DS_PICK_DONE, UQM3DS_PICK_DONE };
static COUNT pickCrew[NUM_PLAYERS];
static BOOLEAN outfitting;

static TimeCount mainMenuSeen;
		// When the main menu's loop last called in; the editor button
		// is there for as long as it keeps doing so.
static BOOLEAN editorRequested;
static BOOLEAN editorOpen;
		// The editor has been opened from the main menu, and the menu has
		// not called in since.
static BYTE shownView = VIEW_CONTROLS;
		// What the picture last drawn shows.
static PANEL_STATE shown;
		// ...and all of what decided it.

static const STAR_DESC *pickedStar;
		// The star picked on the map by touch.
static TimeCount flyingSeen;
		// When a flight loop (solar system or HyperSpace) last called in.
static BOOLEAN generatorsSeen;
		// The Sa-Matra has put out its generators (it starts with none).

static BOOLEAN keyboardUp;
// The add-ons, as UQM3DS_BottomNoteAddons() says.
static signed char addonVoice, addon3doMusic, addonRemix;
static void addonLine (char *buf, size_t size);
static BOOLEAN kbShift;
static BYTE kbFlash;
static TimeCount kbFlashUntil;

// The "flagship editor" button on the main menu's card.
#define EDITOR_BUTTON_X       40
#define EDITOR_BUTTON_Y       221
#define EDITOR_BUTTON_WIDTH   240
#define EDITOR_BUTTON_HEIGHT  16

static BOOLEAN
mainMenuUp (void)
{
	return mainMenuSeen != 0
			&& GetTimeCounter () - mainMenuSeen < ONE_SECOND / 2;
}

// The flagship is flying (no menu open over the flight).
static BOOLEAN
flying (void)
{
	return flyingSeen != 0
			&& GetTimeCounter () - flyingSeen < ONE_SECOND / 4;
}

// Whether the auto-pilot can be set from the map: when flying, as on the
// star map screen; and not in QuasiSpace, where that screen has no search
// either.
static BOOLEAN
autopilotSettable (void)
{
	return flying () && GET_GAME_STATE (ARILOU_SPACE_SIDE) <= 1;
}

// The keyboard, ten keys wide: digits, letters and a little punctuation,
// then keys that do what buttons do in text entry.
enum
{
	KB_CHAR,
	KB_SHIFT,
	KB_BACKSPACE,
	KB_LEFT,
	KB_RIGHT,
	KB_DONE,
	KB_CANCEL,
};

typedef struct
{
	BYTE row, col, width;
	BYTE action;
	char ch;
	const char *label;
} KB_KEY;

#define KB_ROWS       5
#define KB_COLUMNS    10
#define KB_TOP        24
#define KB_KEY_W      32
#define KB_KEY_H      43

static const KB_KEY kbKeys[] =
{
	{ 0, 0, 1, KB_CHAR, '1', 0 }, { 0, 1, 1, KB_CHAR, '2', 0 },
	{ 0, 2, 1, KB_CHAR, '3', 0 }, { 0, 3, 1, KB_CHAR, '4', 0 },
	{ 0, 4, 1, KB_CHAR, '5', 0 }, { 0, 5, 1, KB_CHAR, '6', 0 },
	{ 0, 6, 1, KB_CHAR, '7', 0 }, { 0, 7, 1, KB_CHAR, '8', 0 },
	{ 0, 8, 1, KB_CHAR, '9', 0 }, { 0, 9, 1, KB_CHAR, '0', 0 },
	{ 1, 0, 1, KB_CHAR, 'Q', 0 }, { 1, 1, 1, KB_CHAR, 'W', 0 },
	{ 1, 2, 1, KB_CHAR, 'E', 0 }, { 1, 3, 1, KB_CHAR, 'R', 0 },
	{ 1, 4, 1, KB_CHAR, 'T', 0 }, { 1, 5, 1, KB_CHAR, 'Y', 0 },
	{ 1, 6, 1, KB_CHAR, 'U', 0 }, { 1, 7, 1, KB_CHAR, 'I', 0 },
	{ 1, 8, 1, KB_CHAR, 'O', 0 }, { 1, 9, 1, KB_CHAR, 'P', 0 },
	{ 2, 0, 1, KB_CHAR, 'A', 0 }, { 2, 1, 1, KB_CHAR, 'S', 0 },
	{ 2, 2, 1, KB_CHAR, 'D', 0 }, { 2, 3, 1, KB_CHAR, 'F', 0 },
	{ 2, 4, 1, KB_CHAR, 'G', 0 }, { 2, 5, 1, KB_CHAR, 'H', 0 },
	{ 2, 6, 1, KB_CHAR, 'J', 0 }, { 2, 7, 1, KB_CHAR, 'K', 0 },
	{ 2, 8, 1, KB_CHAR, 'L', 0 }, { 2, 9, 1, KB_CHAR, '-', 0 },
	{ 3, 0, 1, KB_SHIFT, 0, "SHIFT" },
	{ 3, 1, 1, KB_CHAR, 'Z', 0 }, { 3, 2, 1, KB_CHAR, 'X', 0 },
	{ 3, 3, 1, KB_CHAR, 'C', 0 }, { 3, 4, 1, KB_CHAR, 'V', 0 },
	{ 3, 5, 1, KB_CHAR, 'B', 0 }, { 3, 6, 1, KB_CHAR, 'N', 0 },
	{ 3, 7, 1, KB_CHAR, 'M', 0 }, { 3, 8, 1, KB_CHAR, '.', 0 },
	{ 3, 9, 1, KB_BACKSPACE, 0, "DEL" },
	{ 4, 0, 2, KB_CANCEL, 0, "CANCEL" },
	{ 4, 2, 1, KB_LEFT, 0, "<" },
	{ 4, 3, 1, KB_RIGHT, 0, ">" },
	{ 4, 4, 3, KB_CHAR, ' ', "SPACE" },
	{ 4, 7, 1, KB_CHAR, '\'', 0 },
	{ 4, 8, 2, KB_DONE, 0, "DONE" },
};
#define KB_NUM_KEYS (sizeof kbKeys / sizeof kbKeys[0])

static void
keyRect (const KB_KEY *key, RECT *r)
{
	r->corner.x = key->col * KB_KEY_W + 1;
	r->corner.y = KB_TOP + key->row * KB_KEY_H;
	r->extent.width = key->width * KB_KEY_W - 2;
	r->extent.height = KB_KEY_H - 2;
}

// The key at a point of the screen, or -1.
static int
keyAt (int x, int y)
{
	COUNT i;

	for (i = 0; i < KB_NUM_KEYS; ++i)
	{
		RECT r;

		keyRect (&kbKeys[i], &r);
		// Count the gaps between keys as part of them.
		if (x >= r.corner.x - 1 && x <= r.corner.x + r.extent.width
				&& y >= r.corner.y - 1 && y <= r.corner.y + r.extent.height)
			return (int) i;
	}
	return -1;
}

// What a letter key types right now.
static char
keyChar (const KB_KEY *key)
{
	if (key->ch >= 'A' && key->ch <= 'Z' && !kbShift)
		return (char) (key->ch - 'A' + 'a');
	return key->ch;
}

// Takes one touched key, if there is one, and does what it is for. One
// key a pass, so that keys act in the order they were touched. Returns
// TRUE if a key was touched.
static BOOLEAN
handleKeyboard (TimeCount now)
{
	int x, y, i;
	const KB_KEY *key;

	if (!UQM3DS_TakeTap (&x, &y))
		return FALSE;
	i = keyAt (x, y);
	if (i < 0)
		return FALSE;
	key = &kbKeys[i];
	kbFlash = (BYTE) (i + 1);
	kbFlashUntil = now + ONE_SECOND / 8;

	// Buttons' work is done by making their press seen by the text
	// entry, which runs next in this pass of the input loop.
	switch (key->action)
	{
		case KB_CHAR:
		{
			const char ch = keyChar (key);
			UQM3DS_PushCharacter ((unsigned char) ch);
			// Capitals are one at a time, as on a phone.
			if (ch >= 'A' && ch <= 'Z')
				kbShift = FALSE;
			break;
		}
		case KB_SHIFT:
			kbShift = !kbShift;
			break;
		case KB_BACKSPACE:
			PulsedInputState.menu[KEY_MENU_BACKSPACE] = 1;
			break;
		case KB_LEFT:
			PulsedInputState.menu[KEY_MENU_LEFT] = 1;
			break;
		case KB_RIGHT:
			PulsedInputState.menu[KEY_MENU_RIGHT] = 1;
			break;
		case KB_DONE:
			PulsedInputState.menu[KEY_MENU_SELECT] = 1;
			break;
		case KB_CANCEL:
			PulsedInputState.menu[KEY_MENU_EDIT_CANCEL] = 1;
			break;
	}
	return TRUE;
}

// While flying, L and R zoom the map out and in.
static void
handleZoomKeys (void)
{
	if (!flying ())
		return;
	if (PulsedInputState.menu[KEY_MENU_PAGE_UP] && zoomStep > 0)
		--zoomStep;
	else if (PulsedInputState.menu[KEY_MENU_PAGE_DOWN]
			&& zoomStep + 1 < NUM_ZOOM_STEPS)
		++zoomStep;
}


static BOOLEAN
initPanel (void)
{
	CONTEXT oldContext;

	workFrame = CaptureDrawable (CreateDrawable (WANT_PIXMAP,
			PANEL_WIDTH, PANEL_HEIGHT, 1));
	shownFrame = CaptureDrawable (CreateDrawable (WANT_PIXMAP,
			PANEL_WIDTH, PANEL_HEIGHT, 1));
	mapFrame = CaptureDrawable (CreateDrawable (WANT_PIXMAP,
			SIS_SCREEN_WIDTH, SIS_SCREEN_HEIGHT, 1));
	panelContext = CreateContext ("3DS bottom screen");
	mapContext = CreateContext ("3DS bottom screen star map");
	if (!workFrame || !shownFrame || !mapFrame
			|| !panelContext || !mapContext)
	{
		log_add (log_Warning, "[3ds] bottom screen: out of memory; "
				"it stays blank");
		return FALSE;
	}

	// Not fatal if missing: the card gets a plain black background.
	backdropFrame = CaptureDrawable (LoadGraphic (CREDITS_BACK_ANIM));

	oldContext = SetContext (mapContext);
	SetContextFGFrame (mapFrame);
	SetContextClipRect (NULL);
	SetContextBackGroundColor (BLACK_COLOR);
	ClearDrawable ();

	SetContext (panelContext);
	SetContextFGFrame (workFrame);
	SetContextClipRect (NULL);
	SetContext (oldContext);

	return TRUE;
}

// The flagship's state can be shown: a campaign is running and loaded.
static BOOLEAN
campaignShowable (void)
{
	if (!campaignActive || MiscDataFrame == 0)
		return FALSE;
	if (GLOBAL_SIS (CrewEnlisted) == (COUNT)~0)
		return FALSE;  // The flagship has been destroyed.

	switch (LOBYTE (GLOBAL (CurrentActivity)))
	{
		case IN_HYPERSPACE:
		case IN_INTERPLANETARY:
		case IN_ENCOUNTER:
		case IN_LAST_BATTLE:
			return TRUE;
		default:
			return FALSE;
	}
}

// The star map routine needs to know where the flagship is: in
// HyperSpace/QuasiSpace from the ship's coordinates, otherwise from the
// current star, which is not set e.g. at the starbase or in an encounter
// in HyperSpace. The last map drawn stays up meanwhile.
static BOOLEAN
mapDrawable (void)
{
	return inHQSpace () || CurStarDescPtr != 0;
}

// A battle of the campaign is being fought (HyperSpace flight runs on
// the battle code too, with the IN_BATTLE flag, but is no battle).
static BOOLEAN
campaignBattle (void)
{
	const BYTE activity = LOBYTE (GLOBAL (CurrentActivity));

	return (GLOBAL (CurrentActivity) & IN_BATTLE)
			&& (activity == IN_ENCOUNTER || activity == IN_LAST_BATTLE);
}

// The card for one side of a battle: the ship it has out, or else the
// one it is thinking of sending. In the campaign a ship goes into battle
// with the crew it has, which may be short of its full complement.
static void
getBattleCard (COUNT side, SHIPCARD *card, BYTE where)
{
	HSTARSHIP hShip, hNextShip;

	card->side = (BYTE) side;
	card->where = where;
	for (hShip = GetHeadLink (&race_q[side]); hShip; hShip = hNextShip)
	{
		STARSHIP *StarShipPtr = LockStarShip (&race_q[side], hShip);
		hNextShip = _GetSuccLink (StarShipPtr);
		// Only the ship in play has its data loaded; in Super Melee, one
		// that has just been destroyed keeps it, without a species, until
		// its explosion is over.
		if (StarShipPtr->RaceDescPtr != 0
				&& StarShipPtr->SpeciesID != NO_ID)
		{
			card->kind = SHIPCARD_SHIP;
			card->species = (BYTE) StarShipPtr->SpeciesID;
			card->captain = StarShipPtr->captains_name_index;
			// The crew before the battle: it is only written back after.
			if (where == SHIPCARD_CAMPAIGN)
				card->crew = (StarShipPtr->SpeciesID == SIS_SHIP_ID) ?
						GLOBAL_SIS (CrewEnlisted) + 1  // and the captain
						: StarShipPtr->crew_level;
		}
		UnlockStarShip (&race_q[side], hShip);
		if (card->kind == SHIPCARD_SHIP)
			break;
	}

	if (card->kind != SHIPCARD_SHIP && pickSpecies[side] != UQM3DS_PICK_DONE)
	{
		if (pickSpecies[side] == NO_ID)
		{
			card->kind = SHIPCARD_CHOOSING;
		}
		else
		{
			card->kind = SHIPCARD_SHIP;
			card->species = (BYTE) pickSpecies[side];
			card->preview = TRUE;
			card->crew = pickCrew[side];
		}
	}

	if (card->kind == SHIPCARD_SHIP && card->species == SIS_SHIP_ID)
		ShipCard_setDesign (card);
}

// The outfitting screen: the flagship as it is being fitted out.
static void
getOutfitCard (PANEL_STATE *ps)
{
	SHIPCARD *card = &ps->cards[0];

	card->kind = SHIPCARD_SHIP;
	card->species = SIS_SHIP_ID;
	if (meleeFlagshipEditing)
	{
		card->where = SHIPCARD_EDITOR;
	}
	else
	{
		card->where = SHIPCARD_CAMPAIGN;
		card->crew = GLOBAL_SIS (CrewEnlisted) + 1;  // and the captain
	}
	ShipCard_setDesign (card);
	ps->view = VIEW_SHIP;
}

// What to show in Super Melee, if anything.
static void
getMeleeState (PANEL_STATE *ps)
{
	if (!meleeUp || LOBYTE (GLOBAL (CurrentActivity)) != SUPER_MELEE)
		return;

	if (GLOBAL (CurrentActivity) & IN_BATTLE)
	{
		COUNT side;

		for (side = 0; side < NUM_PLAYERS; ++side)
			getBattleCard (side, &ps->cards[side], SHIPCARD_MELEE);
		ps->view = VIEW_BATTLE;
	}
	else if (meleeShip >= 0)
	{
		HMASTERSHIP hMaster = GetStarShipFromIndex (&master_q,
				(COUNT) meleeShip);
		SHIPCARD *card = &ps->cards[0];

		if (hMaster == 0)
			return;
		card->kind = SHIPCARD_SHIP;
		card->side = (BYTE) meleeSide;
		{
			MASTER_SHIP_INFO *MasterPtr = LockMasterShip (&master_q,
					hMaster);
			card->species = (BYTE) MasterPtr->SpeciesID;
			UnlockMasterShip (&master_q, hMaster);
		}
		if (card->species == SIS_SHIP_ID)
			ShipCard_setDesign (card);
		ps->view = VIEW_SHIP;
	}
}

static void
getPanelState (PANEL_STATE *ps)
{
	HSHIPFRAG hShip, hNextShip;
	HFLEETINFO hFleet, hNextFleet;
	COUNT i;

	// The states are compared with memcmp(), padding included.
	memset (ps, 0, sizeof *ps);

	ps->view = VIEW_CONTROLS;
	ps->mainMenu = mainMenuUp ();
	if (keyboardUp)
	{
		if (kbFlash && GetTimeCounter () >= kbFlashUntil)
			kbFlash = 0;
		ps->view = VIEW_KEYBOARD;
		ps->kbShift = kbShift;
		ps->kbFlash = kbFlash;
		return;
	}
	if (outfitting)
	{
		getOutfitCard (ps);
		return;
	}
	if (!campaignShowable ())
	{
		getMeleeState (ps);
		return;
	}
	ps->inCampaign = TRUE;
	ps->view = wantedView;

	if (mapDrawable ())
	{
		if (inHQSpace ())
		{
			lastShip.x = LOGX_TO_UNIVERSE (GLOBAL_SIS (log_x));
			lastShip.y = LOGY_TO_UNIVERSE (GLOBAL_SIS (log_y));
			lastLocation = inQuasiSpace () ? 2 : 1;
			lastStar = 0;
		}
		else
		{
			lastShip = CurStarDescPtr->star_pt;
			lastLocation = 0;
			lastStar = CurStarDescPtr;
		}
	}
	ps->location = lastLocation;
	ps->star = lastStar;

	if (LOBYTE (GLOBAL (CurrentActivity)) != IN_LAST_BATTLE)
		generatorsSeen = FALSE;
	if (campaignBattle ())
	{
		COUNT side;

		if (LOBYTE (GLOBAL (CurrentActivity)) == IN_LAST_BATTLE)
		{	// The Sa-Matra. Until it puts its generators out, it has
			// all of them still to come.
			int left = ShipCard_samatraGenerators ();

			if (left > 0)
				generatorsSeen = TRUE;
			else if (!generatorsSeen)
				left = SAMATRA_GENERATORS;
			ps->view = VIEW_BOSS;
			ps->generators = (BYTE) (left < 0 ? 0 : left);
			ShipCard_samatraGeneratorFrames (ps->generatorFrames,
					SAMATRA_GENERATORS);
			return;
		}
		for (side = 0; side < NUM_PLAYERS; ++side)
			getBattleCard (side, &ps->cards[side], SHIPCARD_CAMPAIGN);
		ps->view = VIEW_BATTLE;
		return;
	}

	ps->fuel = GLOBAL_SIS (FuelOnBoard);
	ps->fuelCapacity = GetFuelTankCapacity ();
	ps->crew = GLOBAL_SIS (CrewEnlisted);
	ps->crewCapacity = GetCrewPodCapacity ();
	ps->resUnits = GLOBAL_SIS (ResUnits);
	ps->numLanders = GLOBAL_SIS (NumLanders);
	ps->cargo = GLOBAL_SIS (TotalElementMass);
	ps->cargoCapacity = GetStorageBayCapacity ();
	ps->bio = GLOBAL_SIS (TotalBioMass);
	for (i = 0; i < NUM_ELEMENT_CATEGORIES; ++i)
		ps->elements[i] = GLOBAL_SIS (ElementAmounts[i]);

	for (hShip = GetHeadLink (&GLOBAL (built_ship_q)); hShip;
			hShip = hNextShip)
	{
		SHIP_FRAGMENT *frag = LockShipFrag (&GLOBAL (built_ship_q), hShip);
		hNextShip = _GetSuccLink (frag);
		ps->numEscorts++;
		ps->escortIcons = ps->escortIcons * 31
				+ (DWORD)(size_t) frag->icons;
		UnlockShipFrag (&GLOBAL (built_ship_q), hShip);
	}

	if (GLOBAL (autopilot.x) != ~0 && GLOBAL (autopilot.y) != ~0)
	{
		// As the star map screen works out the fuel for a trip to its
		// cursor (UpdateFuelRequirement in pstarmap.c).
		const long dx = (long) lastShip.x - GLOBAL (autopilot.x);
		const long dy = (long) lastShip.y - GLOBAL (autopilot.y);
		const DWORD f = (DWORD) (dx * dx + dy * dy);

		ps->haveAutopilot = TRUE;
		ps->distance = square_root (f);
		if (f != 0 && ps->location != 2)
			ps->fuelNeeded = ps->distance + (FUEL_TANK_SCALE / 20);
		if (ps->location != 2)
			ps->destStar = FindStar (NULL, &GLOBAL (autopilot), 1, 1);
	}

	// The star picked by touch; none in QuasiSpace.
	if (ps->location == 2)
		pickedStar = NULL;
	if (pickedStar != NULL)
	{
		const long dx = (long) lastShip.x - pickedStar->star_pt.x;
		const long dy = (long) lastShip.y - pickedStar->star_pt.y;
		const DWORD f = (DWORD) (dx * dx + dy * dy);

		ps->picked = pickedStar;
		ps->pickedDistance = square_root (f);
		if (f != 0)
			ps->pickedFuel = ps->pickedDistance + (FUEL_TANK_SCALE / 20);
		ps->canSetAutopilot = autopilotSettable ();
	}

	// The star map.
	if (ps->view == VIEW_MAP && mapDrawable ())
	{
		MAP_STATE *ms = &ps->map;
		// One map pixel is this many universe units; movement or fuel
		// burn smaller than that changes nothing on the map.
		const COUNT unitsPerPixel =
				((MAX_X_UNIVERSE + 1) / SIS_SCREEN_WIDTH + 1)
				>> zoomSteps[zoomStep];
		const COUNT q = unitsPerPixel ? unitsPerPixel : 1;

		ms->zoom = zoomSteps[zoomStep];
		ms->spaceSide = GET_GAME_STATE (ARILOU_SPACE_SIDE);
		ms->ship.x = lastShip.x / q * q;
		ms->ship.y = lastShip.y / q * q;
		if (ms->zoom == 0)
		{
			ms->center.x = (MAX_X_UNIVERSE + 1) >> 1;
			ms->center.y = (MAX_Y_UNIVERSE + 1) >> 1;
		}
		else
		{
			ms->center = ms->ship;
		}
		ms->autopilot = GLOBAL (autopilot);
		ms->fuel = ps->fuel / q * q;

		for (hFleet = GetHeadLink (&GLOBAL (avail_race_q)); hFleet;
				hFleet = hNextFleet)
		{
			FLEET_INFO *fleet = LockFleetInfo (&GLOBAL (avail_race_q),
					hFleet);
			hNextFleet = _GetSuccLink (fleet);
			ms->spheres = ms->spheres * 31 + fleet->known_strength;
			ms->spheres = ms->spheres * 31 + (DWORD) fleet->known_loc.x;
			ms->spheres = ms->spheres * 31 + (DWORD) fleet->known_loc.y;
			UnlockFleetInfo (&GLOBAL (avail_race_q), hFleet);
		}
	}
}

static void
drawText (COORD x, COORD y, TEXT_ALIGN align, Color color, const char *str)
{
	TEXT t;

	t.baseline.x = x;
	t.baseline.y = y;
	t.align = align;
	t.pStr = str;
	t.CharCount = (COUNT)~0;
	SetContextForeGroundColor (color);
	font_DrawText (&t);
}

// A title bar like the ones along the top of the game's space view.
static void
drawHeader (COORD x, COORD y, COORD width, const char *title)
{
	RECT r;

	r.corner.x = x;
	r.corner.y = y;
	r.extent.width = width;
	r.extent.height = HEADER_HEIGHT;
	SetContextForeGroundColor (SIS_TITLE_BACKGROUND_COLOR);
	DrawFilledRectangle (&r);
	if (title)
		drawText (x + width / 2, y + HEADER_HEIGHT - 2, ALIGN_CENTER,
				SIS_TITLE_TEXT_COLOR, title);
}

// "label ......... value", as in the game's cargo list.
static void
drawRow (COORD y, const char *label, const char *value, Color valueColor)
{
	drawText (COLUMN_LEFT, y, ALIGN_LEFT, CARGO_WORTH_COLOR, label);
	drawText (COLUMN_RIGHT, y, ALIGN_RIGHT, valueColor, value);
}

// Stamps a frame so that it is centered on (x, y) whatever its hot spot.
static void
drawCentered (FRAME frame, COORD x, COORD y)
{
	STAMP s;
	RECT r;

	if (frame == 0)
		return;
	GetFrameRect (frame, &r);
	s.origin.x = x - r.corner.x - (r.extent.width >> 1);
	s.origin.y = y - r.corner.y - (r.extent.height >> 1);
	s.frame = frame;
	DrawStamp (&s);
}

static void
drawStatusColumn (const PANEL_STATE *ps)
{
	char buf[40];
	RECT r;
	COORD y;
	COUNT i;
	HSHIPFRAG hShip, hNextShip;
	FRAME icon;

	// The blue panel with the beveled edge, as the game's cargo list.
	r.corner.x = COLUMN_X;
	r.corner.y = 1;
	r.extent.width = COLUMN_WIDTH;
	r.extent.height = PANEL_HEIGHT - 2;
	DrawStarConBox (&r, 1, SHADOWBOX_MEDIUM_COLOR, SHADOWBOX_DARK_COLOR,
			TRUE, CARGO_BACK_COLOR);

	SetContextFont (TinyFont);

	y = 2;
	// On the left: the NOTES tab has the column's right-hand corner.
	drawText (COLUMN_LEFT, y + HEADER_HEIGHT - 2, ALIGN_LEFT,
			CARGO_SELECTED_AMOUNT_COLOR, "FLAGSHIP");
	y += HEADER_HEIGHT + LINE_SPACING - 1;

	snprintf (buf, sizeof buf, "%u.%02u/%u",
			(unsigned) (ps->fuel / FUEL_TANK_SCALE),
			(unsigned) (ps->fuel % FUEL_TANK_SCALE),
			(unsigned) (ps->fuelCapacity / FUEL_TANK_SCALE));
	drawRow (y, "FUEL", buf, CARGO_AMOUNT_COLOR);
	y += LINE_SPACING;
	snprintf (buf, sizeof buf, "%u/%u", ps->crew, ps->crewCapacity);
	drawRow (y, "CREW", buf, CARGO_AMOUNT_COLOR);
	y += LINE_SPACING;
	snprintf (buf, sizeof buf, "%u", (unsigned) ps->resUnits);
	drawRow (y, "R.U.", buf, CARGO_AMOUNT_COLOR);
	y += LINE_SPACING;
	snprintf (buf, sizeof buf, "%u", ps->numLanders);
	drawRow (y, "LANDERS", buf, CARGO_AMOUNT_COLOR);
	y += 4;

	// Auto-pilot: how far, and the fuel it takes. Or the same for the star
	// picked on the map.
	if (ps->picked != NULL)
	{
		char name[80];

		drawHeader (COLUMN_X + 1, y, COLUMN_WIDTH - 2, "PICKED STAR");
		y += HEADER_HEIGHT + LINE_SPACING - 1;
		GetClusterName (ps->picked, name);
		drawText (COLUMN_MID, y, ALIGN_CENTER, CARGO_SELECTED_AMOUNT_COLOR,
				name);
		y += LINE_SPACING;
		snprintf (buf, sizeof buf, "%u.%u",
				ps->pickedDistance / 10, ps->pickedDistance % 10);
		drawRow (y, "DISTANCE", buf, CARGO_AMOUNT_COLOR);
		y += LINE_SPACING;
		snprintf (buf, sizeof buf, "%u.%u",
				ps->pickedFuel / FUEL_TANK_SCALE,
				(ps->pickedFuel % FUEL_TANK_SCALE) / 10);
		drawRow (y, "FUEL", buf, ps->pickedFuel > ps->fuel ?
				WARNING_TEXT_COLOR : CARGO_AMOUNT_COLOR);
		y += 4;
	}
	else
	{
	drawHeader (COLUMN_X + 1, y, COLUMN_WIDTH - 2, "AUTO-PILOT");
	y += HEADER_HEIGHT + LINE_SPACING - 1;
	if (ps->haveAutopilot)
	{
		snprintf (buf, sizeof buf, "%u.%u",
				ps->distance / 10, ps->distance % 10);
		drawRow (y, "DISTANCE", buf, CARGO_AMOUNT_COLOR);
		y += LINE_SPACING;
		snprintf (buf, sizeof buf, "%u.%u",
				ps->fuelNeeded / FUEL_TANK_SCALE,
				(ps->fuelNeeded % FUEL_TANK_SCALE) / 10);
		drawRow (y, "FUEL", buf, ps->fuelNeeded > ps->fuel ?
				WARNING_TEXT_COLOR : CARGO_AMOUNT_COLOR);
		y += 4;
	}
	else
	{
		drawText (COLUMN_MID, y + LINE_SPACING / 2, ALIGN_CENTER,
				CARGO_WORTH_COLOR, "- NOT SET -");
		y += LINE_SPACING + 4;
	}
	}

	// Escorts, with the icons the status panel uses for them.
	snprintf (buf, sizeof buf, "ESCORTS  %u", ps->numEscorts);
	drawHeader (COLUMN_X + 1, y, COLUMN_WIDTH - 2, buf);
	y += HEADER_HEIGHT + 2;
	for (i = 0, hShip = GetHeadLink (&GLOBAL (built_ship_q)); hShip;
			++i, hShip = hNextShip)
	{
#define ESCORT_COLUMNS    4
#define ESCORT_CELL_W     17
#define ESCORT_CELL_H     13
		SHIP_FRAGMENT *frag = LockShipFrag (&GLOBAL (built_ship_q), hShip);
		hNextShip = _GetSuccLink (frag);
		icon = frag->icons;
		UnlockShipFrag (&GLOBAL (built_ship_q), hShip);

		drawCentered (icon,
				COLUMN_X + 1 + (i % ESCORT_COLUMNS) * ESCORT_CELL_W
				+ ESCORT_CELL_W / 2,
				y + (i / ESCORT_COLUMNS) * ESCORT_CELL_H
				+ ESCORT_CELL_H / 2);
	}
	y += ((MAX_BUILT_SHIPS + ESCORT_COLUMNS - 1) / ESCORT_COLUMNS)
			* ESCORT_CELL_H + 2;

	// The cargo hold, with the element icons from the cargo list.
	snprintf (buf, sizeof buf, "CARGO  %u/%u", ps->cargo,
			ps->cargoCapacity);
	drawHeader (COLUMN_X + 1, y, COLUMN_WIDTH - 2, buf);
	y += HEADER_HEIGHT + 2;
	icon = SetAbsFrameIndex (MiscDataFrame,
			(NUM_SCANDOT_TRANSITIONS * 2) + 3);
	for (i = 0; i <= NUM_ELEMENT_CATEGORIES; ++i)
	{
		// Two columns: elements down the left then the right, the last
		// cell is the biological data.
#define CARGO_ROWS        5
#define CARGO_CELL_W      ((COLUMN_WIDTH - 2) / 2)
		const COORD cx = COLUMN_X + 1 + (i / CARGO_ROWS) * CARGO_CELL_W;
		const COORD cy = y + (i % CARGO_ROWS) * (LINE_SPACING + 1);
		const BOOLEAN isBio = (i == NUM_ELEMENT_CATEGORIES);
		const COUNT amount = isBio ? ps->bio : ps->elements[i];

		drawCentered (isBio ? SetAbsFrameIndex (MiscDataFrame, 68) : icon,
				cx + 6, cy + 4);
		if (!isBio)
			icon = SetRelFrameIndex (icon, 5);
		snprintf (buf, sizeof buf, "%u", amount);
		drawText (cx + CARGO_CELL_W - 3, cy + 7, ALIGN_RIGHT,
				amount ? CARGO_AMOUNT_COLOR : CARGO_WORTH_COLOR, buf);
	}

	drawHeader (COLUMN_X + 1, PANEL_HEIGHT - 2 - HEADER_HEIGHT,
			COLUMN_WIDTH - 2, NULL);
	drawText (COLUMN_MID, PANEL_HEIGHT - 4, ALIGN_CENTER, HINT_TEXT_COLOR,
			"TOUCH: HELP");
}

// A box's corners around a point of the map.
static void
drawPickMarker (COORD x, COORD y)
{
#define PICK_COLOR  BUILD_COLOR (MAKE_RGB15 (0x1F, 0x1F, 0x00), 0x0E)
	static const SBYTE corners[4][2] = { {-1, -1}, {1, -1}, {-1, 1}, {1, 1} };
	RECT r;
	COUNT i;

	SetContextForeGroundColor (PICK_COLOR);
	for (i = 0; i < 4; ++i)
	{
		const COORD cx = x + corners[i][0] * 5;
		const COORD cy = y + corners[i][1] * 5;

		r.corner.x = corners[i][0] < 0 ? cx : cx - 2;
		r.corner.y = cy;
		r.extent.width = 3;
		r.extent.height = 1;
		DrawFilledRectangle (&r);
		r.corner.x = cx;
		r.corner.y = corners[i][1] < 0 ? cy : cy - 2;
		r.extent.width = 1;
		r.extent.height = 3;
		DrawFilledRectangle (&r);
	}
}

static void
drawMapView (const PANEL_STATE *ps, BOOLEAN redrawMap)
{
	char buf[160];
	char name[80];
	RECT r;
	STAMP s;

	SetContextBackGroundColor (FRAME_COLOR);
	ClearDrawable ();

	// The star map, inset like the space view on the top screen.
	r.corner.x = MAP_X - 1;
	r.corner.y = MAP_Y - 1;
	r.extent.width = SIS_SCREEN_WIDTH + 2;
	r.extent.height = SIS_SCREEN_HEIGHT + 2;
	DrawStarConBox (&r, 1, SIS_BOTTOM_RIGHT_BORDER_COLOR,
			SIS_LEFT_BORDER_COLOR, FALSE, BLACK_COLOR);

	if (redrawMap)
	{
		POINT pt = lastShip;

		UQM3DS_DrawStarMap (mapContext, ps->map.center, ps->map.zoom,
				&pt, 1);
		shipOnMap = pt;
		mapDrawn = TRUE;
	}
	s.origin.x = MAP_X;
	s.origin.y = MAP_Y;
	s.frame = mapFrame;
	DrawStamp (&s);

	// "You are here": the star map screen's cursor.
	if (mapDrawn && shipOnMap.x >= 4 && shipOnMap.y >= 4
			&& shipOnMap.x < SIS_SCREEN_WIDTH - 4
			&& shipOnMap.y < SIS_SCREEN_HEIGHT - 4)
	{
		s.origin.x = MAP_X + shipOnMap.x;
		s.origin.y = MAP_Y + shipOnMap.y;
		s.frame = SetAbsFrameIndex (MiscDataFrame, 48);
		DrawStamp (&s);
	}

	// The star picked by touch: corners of a box around it.
	if (mapDrawn && ps->picked != NULL)
	{
		const POINT p = UQM3DS_StarMapPixel (ps->map.center, ps->map.zoom,
				ps->picked->star_pt);

		if (p.x >= 0 && p.y >= 0 && p.x < SIS_SCREEN_WIDTH
				&& p.y < SIS_SCREEN_HEIGHT)
			drawPickMarker (MAP_X + p.x, MAP_Y + p.y);
	}

	// Title bar: where we are and where the auto-pilot is taking us.
	SetContextFont (TinyFont);
	drawHeader (MAP_X - 1, 1, SIS_SCREEN_WIDTH + 2, NULL);
	if (ps->location == 1)
		snprintf (name, sizeof name, "%s",
				GAME_STRING (NAVIGATION_STRING_BASE));  // "HyperSpace"
	else if (ps->location == 2)
		snprintf (name, sizeof name, "%s",
				GAME_STRING (NAVIGATION_STRING_BASE + 1));  // "QuasiSpace"
	else if (ps->star)
		GetClusterName (ps->star, name);
	else
		name[0] = '\0';
	if (ps->destStar && ps->destStar != ps->star)
	{
		char dest[80];
		GetClusterName (ps->destStar, dest);
		snprintf (buf, sizeof buf, "%s%s> %s", name, name[0] ? "  " : "",
				dest);
	}
	else
	{
		snprintf (buf, sizeof buf, "%s", name);
	}
	drawText (MAP_X + 2, 1 + HEADER_HEIGHT - 2, ALIGN_LEFT,
			SIS_TITLE_TEXT_COLOR, buf);
	drawText (MAP_X + SIS_SCREEN_WIDTH - 2, 1 + HEADER_HEIGHT - 2,
			ALIGN_RIGHT, HINT_TEXT_COLOR,
			ps->picked == NULL ? "TOUCH A STAR" :
			ps->canSetAutopilot ? "TOUCH IT AGAIN: AUTO-PILOT" :
			"AUTO-PILOT: WHEN FLYING");

	drawStatusColumn (ps);
}

static void
drawControlsView (const PANEL_STATE *ps)
{
	static const char *const menuKeys[][2] =
	{
		{ "D-PAD / CIRCLE PAD", "MOVE" },
		{ "A", "SELECT" },
		{ "B", "CANCEL, GO BACK" },
		{ "X", "DELETE, SEARCH MAP" },
		{ "Y", "BACKSPACE, ADD FLAGSHIP" },
		{ "L / R", "PAGE, ZOOM MAP" },
		{ "START", "CANCEL, MENU" },
		{ "SELECT", "PAUSE" },
	};
	static const char *const flightKeys[][2] =
	{
		{ "LEFT / RIGHT", "TURN" },
		{ "UP", "THRUST" },
		{ "A", "FIRE WEAPON" },
		{ "B", "SPECIAL" },
		{ "START", "MENU, ESCAPE, QUIT" },
		{ "L / R", "ZOOM STAR MAP" },
	};
	static const char *const textKeys[][2] =
	{
		{ "UP / DOWN", "PICK LETTER" },
		{ "L / R", "CHANGE CASE" },
		{ "Y", "DELETE LETTER" },
		{ "A / B", "ACCEPT / CANCEL" },
		{ "OR THIS SCREEN", "A KEYBOARD" },
	};
	static const char *const touchKeys[][2] =
	{
		{ "A STAR ON THE MAP", "PICK IT" },
		{ "IT AGAIN, FLYING", "AUTO-PILOT" },
		{ "SIDE PANEL", "THIS CARD" },
		{ "NOTES TAB", "NOTEBOOK" },
	};
#define BOX_Y        30
#define BOX_HEIGHT   188
#define LEFT_BOX_X   6
#define RIGHT_BOX_X  164
#define BOX_WIDTH    150
	RECT r;
	STAMP s;
	COORD y;
	COUNT i;

	SetContextBackGroundColor (BLACK_COLOR);
	ClearDrawable ();
	if (backdropFrame)
	{
		s.origin.x = 0;
		s.origin.y = 0;
		s.frame = backdropFrame;
		DrawStamp (&s);
	}

	SetContextFont (StarConFont);
	drawText (PANEL_WIDTH / 2, 16, ALIGN_CENTER,
			THREEDO_FLAGSHIP_NAME_TEXT_COLOR, "THE UR-QUAN MASTERS");
	{	// What add-ons the game found.
		char line[128];

		addonLine (line, sizeof line);
		SetContextFont (TinyFont);
		drawText (PANEL_WIDTH / 2, 26, ALIGN_CENTER, HINT_TEXT_COLOR, line);
	}

	// Two boxes in the colours of the game's own menus.
	r.corner.y = BOX_Y;
	r.extent.width = BOX_WIDTH;
	r.extent.height = BOX_HEIGHT;
	r.corner.x = LEFT_BOX_X;
	DrawStarConBox (&r, 1, SHADOWBOX_MEDIUM_COLOR, SHADOWBOX_DARK_COLOR,
			TRUE, PCMENU_BACKGROUND_COLOR);
	r.corner.x = RIGHT_BOX_X;
	DrawStarConBox (&r, 1, SHADOWBOX_MEDIUM_COLOR, SHADOWBOX_DARK_COLOR,
			TRUE, PCMENU_BACKGROUND_COLOR);

	y = BOX_Y + 13;
	drawText (LEFT_BOX_X + BOX_WIDTH / 2, y, ALIGN_CENTER,
			CARGO_SELECTED_AMOUNT_COLOR, "MENUS");
	drawText (RIGHT_BOX_X + BOX_WIDTH / 2, y, ALIGN_CENTER,
			CARGO_SELECTED_AMOUNT_COLOR, "FLIGHT AND COMBAT");

	SetContextFont (TinyFont);
#define KEY_ROW_SPACING 11
	y += 16;
	for (i = 0; i < sizeof menuKeys / sizeof menuKeys[0]; ++i)
	{
		drawText (LEFT_BOX_X + 6, y + i * KEY_ROW_SPACING, ALIGN_LEFT,
				PCMENU_TEXT_COLOR, menuKeys[i][0]);
		drawText (LEFT_BOX_X + BOX_WIDTH - 6, y + i * KEY_ROW_SPACING,
				ALIGN_RIGHT, CARGO_SELECTED_AMOUNT_COLOR, menuKeys[i][1]);
	}
	for (i = 0; i < sizeof flightKeys / sizeof flightKeys[0]; ++i)
	{
		drawText (RIGHT_BOX_X + 6, y + i * KEY_ROW_SPACING, ALIGN_LEFT,
				PCMENU_TEXT_COLOR, flightKeys[i][0]);
		drawText (RIGHT_BOX_X + BOX_WIDTH - 6, y + i * KEY_ROW_SPACING,
				ALIGN_RIGHT, CARGO_SELECTED_AMOUNT_COLOR,
				flightKeys[i][1]);
	}

	y += 9 * KEY_ROW_SPACING;
	SetContextFont (StarConFont);
	drawText (LEFT_BOX_X + BOX_WIDTH / 2, y, ALIGN_CENTER,
			CARGO_SELECTED_AMOUNT_COLOR, "TOUCH SCREEN");
	SetContextFont (TinyFont);
	for (i = 0; i < sizeof touchKeys / sizeof touchKeys[0]; ++i)
	{
		drawText (LEFT_BOX_X + 6, y + 14 + i * KEY_ROW_SPACING, ALIGN_LEFT,
				PCMENU_TEXT_COLOR, touchKeys[i][0]);
		drawText (LEFT_BOX_X + BOX_WIDTH - 6, y + 14 + i * KEY_ROW_SPACING,
				ALIGN_RIGHT, CARGO_SELECTED_AMOUNT_COLOR, touchKeys[i][1]);
	}

	y -= 3 * KEY_ROW_SPACING;
	SetContextFont (StarConFont);
	drawText (RIGHT_BOX_X + BOX_WIDTH / 2, y, ALIGN_CENTER,
			CARGO_SELECTED_AMOUNT_COLOR, "TYPING A NAME");
	SetContextFont (TinyFont);
	y += 14;
	for (i = 0; i < sizeof textKeys / sizeof textKeys[0]; ++i)
	{
		drawText (RIGHT_BOX_X + 6, y + i * KEY_ROW_SPACING, ALIGN_LEFT,
				PCMENU_TEXT_COLOR, textKeys[i][0]);
		drawText (RIGHT_BOX_X + BOX_WIDTH - 6, y + i * KEY_ROW_SPACING,
				ALIGN_RIGHT, CARGO_SELECTED_AMOUNT_COLOR, textKeys[i][1]);
	}

	if (ps->mainMenu)
	{	// A button, in the colours of the game's own menu box.
		r.corner.x = EDITOR_BUTTON_X;
		r.corner.y = EDITOR_BUTTON_Y;
		r.extent.width = EDITOR_BUTTON_WIDTH;
		r.extent.height = EDITOR_BUTTON_HEIGHT;
		DrawStarConBox (&r, 1, SHADOWBOX_MEDIUM_COLOR, SHADOWBOX_DARK_COLOR,
				TRUE, PCMENU_BACKGROUND_COLOR);
		SetContextFont (StarConFont);
		drawText (PANEL_WIDTH / 2, EDITOR_BUTTON_Y + 12, ALIGN_CENTER,
				CARGO_SELECTED_AMOUNT_COLOR,
				"SUPER MELEE FLAGSHIP EDITOR");
	}
	else
	{
		drawText (PANEL_WIDTH / 2, PANEL_HEIGHT - 9, ALIGN_CENTER,
				HINT_TEXT_COLOR, ps->inCampaign ?
				"TOUCH THE SCREEN TO RETURN TO THE STAR MAP" :
				"THE STAR MAP AND SHIP STATUS APPEAR HERE DURING A GAME");
	}
}

// Both ships of a Super Melee battle, in the order of the status panel
// on the top screen: the top player's ship above the bottom player's.
static void
drawBattleView (const PANEL_STATE *ps)
{
#define HALF_CARD_HEIGHT ((PANEL_HEIGHT - 2) / 2)
	RECT r;

	r.corner.x = 0;
	r.corner.y = HALF_CARD_HEIGHT;
	r.extent.width = PANEL_WIDTH;
	r.extent.height = PANEL_HEIGHT - 2 * HALF_CARD_HEIGHT;
	SetContextForeGroundColor (FRAME_COLOR);
	DrawFilledRectangle (&r);

	r.corner.y = 0;
	r.extent.height = HALF_CARD_HEIGHT;
	ShipCard_draw (&ps->cards[1], &r, FALSE, workFrame);
	r.corner.y = PANEL_HEIGHT - HALF_CARD_HEIGHT;
	ShipCard_draw (&ps->cards[0], &r, FALSE, workFrame);
}

// The Sa-Matra's screen without its generators, in the rows they are
// drawn in (bossTop up to bossBottom), kept to be put back under them:
// the generators spin, and drawing the whole screen again each time took
// the battle's own time (an Old 3DS lost about a frame in three to it).
static Uint32 *bossRows;
static COORD bossTop, bossBottom;

// Copies rows top up to bottom between two frames of the bottom screen's
// size, under their image locks.
static void
copyRows (FRAME from, FRAME to, COORD top, COORD bottom)
{
	TFB_Image *src = from->image;
	TFB_Image *dst = to->image;
	SDL_Surface *ss, *ds;
	COORD y;

	LockMutex (src->mutex);
	LockMutex (dst->mutex);
	ss = src->NormalImg;
	ds = dst->NormalImg;
	if (ss->format->BytesPerPixel == 4 && ds->format->BytesPerPixel == 4
			&& ss->w == ds->w && bottom <= ss->h && bottom <= ds->h)
	{
		for (y = top; y < bottom; ++y)
			memcpy ((Uint8 *) ds->pixels + y * ds->pitch,
					(const Uint8 *) ss->pixels + y * ss->pitch, ss->w * 4);
		dst->dirty = TRUE;
	}
	UnlockMutex (dst->mutex);
	UnlockMutex (src->mutex);
}

// Saves (save) or puts back the rows bossTop up to bossBottom of
// workFrame. FALSE if there is nothing to put back.
static BOOLEAN
bossRowsTo (BOOLEAN save)
{
	TFB_Image *img = workFrame->image;
	SDL_Surface *surf;
	BOOLEAN done = FALSE;
	COORD y;

	if (bossRows == NULL)
		return FALSE;
	LockMutex (img->mutex);
	surf = img->NormalImg;
	if (surf->format->BytesPerPixel == 4 && surf->w == PANEL_WIDTH
			&& bossBottom <= surf->h)
	{
		for (y = bossTop; y < bossBottom; ++y)
		{
			Uint32 *row = bossRows + (y - bossTop) * PANEL_WIDTH;
			Uint8 *pixels = (Uint8 *) surf->pixels + y * surf->pitch;
			if (save)
				memcpy (row, pixels, PANEL_WIDTH * 4);
			else
				memcpy (pixels, row, PANEL_WIDTH * 4);
		}
		if (!save)
			img->dirty = TRUE;
		done = TRUE;
	}
	UnlockMutex (img->mutex);
	return done;
}

// The last battle: the Sa-Matra over the starfield. With "full", all of
// it; otherwise only its generators, over what the last full picture had
// in their rows. FALSE if it had to be all of it after all.
static BOOLEAN
drawBossView (const PANEL_STATE *ps, BOOLEAN full)
{
	RECT r;
	STAMP s;

	r.corner.x = 0;
	r.corner.y = 0;
	r.extent.width = PANEL_WIDTH;
	r.extent.height = PANEL_HEIGHT;
	if (!full && !bossRowsTo (FALSE))
		full = TRUE;
	if (full)
	{
		SetContextBackGroundColor (BLACK_COLOR);
		ClearDrawable ();
		if (backdropFrame)
		{
			s.origin.x = 0;
			s.origin.y = 0;
			s.frame = backdropFrame;
			DrawStamp (&s);
		}
		ShipCard_drawBoss (&r, ps->generators, workFrame);
		ShipCard_bossGeneratorRows (&r, &bossTop, &bossBottom);
		HFree (bossRows);
		bossRows = HMalloc ((bossBottom - bossTop) * PANEL_WIDTH
				* sizeof *bossRows);
		bossRowsTo (TRUE);
	}
	ShipCard_drawBossGenerators (&r, ps->generators, ps->generatorFrames,
			workFrame);
	return full;
}

static void
drawKeyboardView (const PANEL_STATE *ps)
{
#define KEY_FACE_COLOR     BUILD_COLOR (MAKE_RGB15 (0x00, 0x00, 0x14), 0x01)
#define KEY_SPECIAL_COLOR  BUILD_COLOR (MAKE_RGB15 (0x00, 0x00, 0x0A), 0x01)
#define KEY_LIT_COLOR      BUILD_COLOR (MAKE_RGB15 (0x0A, 0x0A, 0x1F), 0x09)
#define KEY_ON_COLOR       BUILD_COLOR (MAKE_RGB15 (0x00, 0x10, 0x00), 0x02)
	COUNT i;

	SetContextBackGroundColor (BUILD_COLOR (MAKE_RGB15 (0x00, 0x00, 0x04),
			0x00));
	ClearDrawable ();

	SetContextFont (TinyFont);
	drawHeader (0, 1, PANEL_WIDTH, NULL);
	drawText (4, 1 + HEADER_HEIGHT - 2, ALIGN_LEFT, SIS_TITLE_TEXT_COLOR,
			"KEYBOARD");
	drawText (NOTES_TAB_X - 4, 1 + HEADER_HEIGHT - 2, ALIGN_RIGHT,
			HINT_TEXT_COLOR, "A: DONE   B: CANCEL   Y: DELETE");
	drawText (PANEL_WIDTH / 2, 19, ALIGN_CENTER, CARGO_WORTH_COLOR,
			"THE TEXT IS ON THE TOP SCREEN");

	for (i = 0; i < KB_NUM_KEYS; ++i)
	{
		const KB_KEY *key = &kbKeys[i];
		Color face;
		RECT r;
		char label[2];

		keyRect (key, &r);
		if (ps->kbFlash == i + 1)
			face = KEY_LIT_COLOR;
		else if (key->action == KB_SHIFT && ps->kbShift)
			face = KEY_ON_COLOR;
		else if (key->action != KB_CHAR || key->label != NULL)
			face = KEY_SPECIAL_COLOR;
		else
			face = KEY_FACE_COLOR;
		DrawStarConBox (&r, 1, SHADOWBOX_MEDIUM_COLOR, SHADOWBOX_DARK_COLOR,
				TRUE, face);

		if (key->label != NULL)
		{
			SetContextFont (TinyFont);
			drawText (r.corner.x + r.extent.width / 2,
					r.corner.y + r.extent.height / 2 + 3, ALIGN_CENTER,
					CARGO_SELECTED_AMOUNT_COLOR, key->label);
		}
		else
		{
			label[0] = (key->ch >= 'A' && key->ch <= 'Z' && !ps->kbShift) ?
					(char) (key->ch - 'A' + 'a') : key->ch;
			label[1] = '\0';
			SetContextFont (StarConFont);
			drawText (r.corner.x + r.extent.width / 2,
					r.corner.y + r.extent.height / 2 + 4, ALIGN_CENTER,
					PCMENU_TEXT_COLOR, label);
		}
	}
}

static void
drawShipView (const PANEL_STATE *ps)
{
	RECT r;

	r.corner.x = 0;
	r.corner.y = 0;
	r.extent.width = PANEL_WIDTH;
	r.extent.height = PANEL_HEIGHT;
	ShipCard_draw (&ps->cards[0], &r, TRUE, workFrame);
}

// The star nearest a point of the map shown, if one is near enough.
static const STAR_DESC *
starAt (int x, int y)
{
#define PICK_RADIUS 9
	const STAR_DESC *best = NULL;
	long bestDist = PICK_RADIUS * PICK_RADIUS + 1;
	COUNT i;

	if (x < 0 || y < 0 || x >= SIS_SCREEN_WIDTH || y >= SIS_SCREEN_HEIGHT)
		return NULL;
	for (i = 0; i < NUM_SOLAR_SYSTEMS; ++i)
	{
		const POINT p = UQM3DS_StarMapPixel (shown.map.center,
				shown.map.zoom, star_array[i].star_pt);
		const long dx = p.x - x;
		const long dy = p.y - y;
		const long dist = dx * dx + dy * dy;

		if (dist < bestDist)
		{
			bestDist = dist;
			best = &star_array[i];
		}
	}
	return best;
}

// A touch on the map, at (x, y) in map pixels. A star is picked; the
// star already picked sets the auto-pilot, as choosing it on the star map
// screen does; empty space drops the pick.
static void
touchMap (int x, int y)
{
	const STAR_DESC *star;

	// HyperSpace's stars only (no search in QuasiSpace either).
	if (shown.view != VIEW_MAP || !shown.mapDrawn
			|| GET_GAME_STATE (ARILOU_SPACE_SIDE) > 1)
		return;
	star = starAt (x, y);
	if (star == NULL)
	{
		pickedStar = NULL;
		return;
	}
	if (star != pickedStar)
	{
		pickedStar = star;
		PlayMenuSound (MENU_SOUND_MOVE);
		return;
	}

	// The star map screen clears an auto-pilot set to where the flagship
	// already is.
	if (!autopilotSettable ()
			|| (star->star_pt.x == lastShip.x
			&& star->star_pt.y == lastShip.y))
	{
		PlayMenuSound (MENU_SOUND_FAILURE);
		return;
	}
	GLOBAL (autopilot) = star->star_pt;
	pickedStar = NULL;
	PlayMenuSound (MENU_SOUND_SUCCESS);
}

static void
handleTap (void)
{
	int x, y;

	if (!UQM3DS_TakeTap (&x, &y))
		return;

	// There is nothing to touch on a ship card.
	if (shownView == VIEW_SHIP || shownView == VIEW_BATTLE
			|| shownView == VIEW_BOSS || shownView == VIEW_KEYBOARD)
		return;

	if (!campaignShowable ())
	{
		if (mainMenuUp ()
				&& x >= EDITOR_BUTTON_X - 8
				&& x < EDITOR_BUTTON_X + EDITOR_BUTTON_WIDTH + 8
				&& y >= EDITOR_BUTTON_Y - 8)
			editorRequested = TRUE;
		return;
	}

	if (wantedView == VIEW_CONTROLS)
		wantedView = VIEW_MAP;
	else if (x >= COLUMN_X)
		wantedView = VIEW_CONTROLS;
	else
		touchMap (x - MAP_X, y - MAP_Y);
}

// The NOTES tab, in the top right-hand corner of every picture.
#define NOTES_PAPER_COLOR \
		BUILD_COLOR (MAKE_RGB15 (0x01, 0x02, 0x06), 0x01)
#define NOTES_INK_COLOR \
		BUILD_COLOR (MAKE_RGB15 (0x1F, 0x1E, 0x16), 0x0E)
static void
drawNotesTab (void)
{
	RECT r;

	r.corner.x = NOTES_TAB_X;
	r.corner.y = NOTES_TAB_Y;
	r.extent.width = NOTES_TAB_W;
	r.extent.height = NOTES_TAB_H;
	DrawStarConBox (&r, 1, SHADOWBOX_MEDIUM_COLOR, SHADOWBOX_DARK_COLOR,
			TRUE, NOTES_PAPER_COLOR);
	SetContextFont (TinyFont);
	drawText (NOTES_TAB_X + NOTES_TAB_W / 2, NOTES_TAB_Y + 8, ALIGN_CENTER,
			NOTES_INK_COLOR, "NOTES");
}

// A notebook button: a box, its label in the middle.
static void
drawNotesButton (COORD x, COORD y, COORD w, COORD h, Color face,
		FONT font, COORD baseline, const char *label)
{
	RECT r;

	r.corner.x = x;
	r.corner.y = y;
	r.extent.width = w;
	r.extent.height = h;
	DrawStarConBox (&r, 1, SHADOWBOX_MEDIUM_COLOR, SHADOWBOX_DARK_COLOR,
			TRUE, face);
	SetContextFont (font);
	drawText (x + w / 2, y + baseline, ALIGN_CENTER,
			CARGO_SELECTED_AMOUNT_COLOR, label);
}

// Draws the notebook's labels (see notebook.h) and hands them over. The
// notebook is drawn by the main thread, which does not use the game's
// graphics library; it copies from this picture.
static void
makeNotesKit (void)
{
#define NOTES_BAR_COLOR     BUILD_COLOR (MAKE_RGB15 (0x00, 0x00, 0x04), 0x00)
#define NOTES_FACE_COLOR    PCMENU_BACKGROUND_COLOR
#define NOTES_ON_COLOR      BUILD_COLOR (MAKE_RGB15 (0x00, 0x10, 0x00), 0x02)
#define NOTES_ARMED_COLOR   BUILD_COLOR (MAKE_RGB15 (0x14, 0x02, 0x00), 0x04)
	static const short xs[] = NOTES_BUTTON_XS;
	static const short ws[] = NOTES_BUTTON_WS;
	static NOTES_KIT kit;
	static const char *const glyphs[NOTES_NUM_GLYPHS] =
	{
		"PAGE", "0", "1", "2", "3", "4", "5", "6", "7", "8", "9", "/"
	};
	FRAME kitFrame;
	CONTEXT oldContext;
	TFB_Image *img;
	SDL_Surface *surf;
	unsigned int *pixels;
	RECT r;
	COORD x;
	int row, i;

	kitFrame = CaptureDrawable (CreateDrawable (WANT_PIXMAP, NOTES_W,
			NOTES_KIT_H, 1));
	if (!kitFrame)
		return;
	oldContext = SetContext (panelContext);
	SetContextFGFrame (kitFrame);
	SetContextBackGroundColor (NOTES_BAR_COLOR);
	ClearDrawable ();

	// The title bar.
	r.corner.x = 0;
	r.corner.y = 0;
	r.extent.width = NOTES_W;
	r.extent.height = NOTES_HEADER_H;
	SetContextForeGroundColor (SIS_TITLE_BACKGROUND_COLOR);
	DrawFilledRectangle (&r);
	SetContextFont (StarConFont);
	drawText (4, 11, ALIGN_LEFT, SIS_TITLE_TEXT_COLOR, "NOTEBOOK");
	drawNotesButton (NOTES_CLOSE_X, 1, NOTES_CLOSE_W, NOTES_HEADER_H - 2,
			NOTES_FACE_COLOR, TinyFont, 9, "CLOSE");

	// The four rows of buttons.
	for (row = 0; row < 4; ++row)
	{
		const COORD y = NOTES_KIT_FOOTER_Y (row);
		const BOOLEAN eraser = (row & 1) != 0;
		const BOOLEAN armed = row >= 2;

		for (i = 0; i < NOTES_NUM_BUTTONS; ++i)
		{
			static const char *const labels[NOTES_NUM_BUTTONS] =
					{ "<", "PEN", "ERASER", "CLEAR", ">" };
			Color face = NOTES_FACE_COLOR;

			if ((i == NOTES_BUTTON_PEN && !eraser)
					|| (i == NOTES_BUTTON_ERASER && eraser))
				face = NOTES_ON_COLOR;
			if (i == NOTES_BUTTON_CLEAR && armed)
				drawNotesButton (xs[i], y + 2, ws[i], NOTES_FOOTER_H - 4,
						NOTES_ARMED_COLOR, TinyFont, 12, "TOUCH AGAIN");
			else
				drawNotesButton (xs[i], y + 2, ws[i], NOTES_FOOTER_H - 4,
						face, StarConFont, 13, labels[i]);
		}
	}

	// The glyphs of the page number, on the title bar's colour.
	r.corner.y = NOTES_KIT_GLYPH_Y;
	SetContextForeGroundColor (SIS_TITLE_BACKGROUND_COLOR);
	DrawFilledRectangle (&r);
	SetContextFont (TinyFont);
	x = 2;
	for (i = 0; i < NOTES_NUM_GLYPHS; ++i)
	{
		TEXT t;
		RECT tr;

		t.baseline.x = x;
		t.baseline.y = NOTES_KIT_GLYPH_Y + 9;
		t.align = ALIGN_LEFT;
		t.pStr = glyphs[i];
		t.CharCount = (COUNT)~0;
		TextRect (&t, &tr, NULL);
		drawText (x, NOTES_KIT_GLYPH_Y + 9, ALIGN_LEFT,
				SIS_TITLE_TEXT_COLOR, glyphs[i]);
		kit.glyphX[i] = (short) x;
		// One pixel between glyphs; a space after "PAGE" and around "/".
		kit.glyphW[i] = (short) (tr.extent.width + 1
				+ (i == 0 ? 4 : i == NOTES_NUM_GLYPHS - 1 ? 1 : 0));
		x += kit.glyphW[i] + 3;
	}
	SetContextFGFrame (workFrame);
	SetContext (oldContext);

	// Copy it out, for the main thread.
	pixels = HMalloc (NOTES_W * NOTES_KIT_H * sizeof *pixels);
	img = kitFrame->image;
	LockMutex (img->mutex);
	surf = img->NormalImg;
	if (surf->format->BytesPerPixel == 4 && surf->w == NOTES_W
			&& surf->h == NOTES_KIT_H)
	{
		for (row = 0; row < NOTES_KIT_H; ++row)
			memcpy (pixels + row * NOTES_W,
					(const BYTE *) surf->pixels + row * surf->pitch,
					NOTES_W * sizeof *pixels);
		kit.rshift = surf->format->Rshift;
		kit.gshift = surf->format->Gshift;
		kit.bshift = surf->format->Bshift;
		kit.pixels = pixels;
	}
	UnlockMutex (img->mutex);
	DestroyDrawable (ReleaseDrawable (kitFrame));

	if (kit.pixels == NULL)
	{
		HFree (pixels);
		log_add (log_Warning, "[3ds] notebook: its labels could not be "
				"made; no notebook");
		return;
	}
	UQM3DS_NotebookSetKit (&kit);
}

int
UQM3DS_BottomMainMenu (void)
{
	if (editorOpen)
	{	// Back from the editor. A tap made while it was open, or still
		// loading, must not open it again.
		int x, y;

		editorOpen = FALSE;
		editorRequested = FALSE;
		while (UQM3DS_TakeTap (&x, &y))
			continue;
	}

	mainMenuSeen = GetTimeCounter ();
	if (mainMenuSeen == 0)
		mainMenuSeen = 1;
	if (!editorRequested)
		return 0;
	editorRequested = FALSE;

	// The button is gone until the menu calls in again.
	editorOpen = TRUE;
	mainMenuSeen = 0;
	return 1;
}

void
UQM3DS_BottomMeleeShip (int ship, int side)
{
	meleeUp = (ship != UQM3DS_MELEE_LEFT);
	meleeShip = meleeUp ? ship : UQM3DS_MELEE_NO_SHIP;
	meleeSide = side == 1 ? 1 : 0;
}

void
UQM3DS_BottomPick (int side, int species, int crew)
{
	if (side < 0 || side >= NUM_PLAYERS)
		return;
	pickSpecies[side] = species;
	pickCrew[side] = (crew > 0) ? (COUNT) crew : 0;
}

void
UQM3DS_BottomOutfitting (int active)
{
	outfitting = active ? TRUE : FALSE;
}

void
UQM3DS_BottomFlying (void)
{
	flyingSeen = GetTimeCounter ();
	if (flyingSeen == 0)
		flyingSeen = 1;
}

void
UQM3DS_BottomKeyboard (int up)
{
	int x, y;

	keyboardUp = up ? TRUE : FALSE;
	// A new text starts with a capital; touches made before the keyboard
	// was there, or meant for it after it has gone, are dropped.
	kbShift = TRUE;
	kbFlash = 0;
	while (UQM3DS_TakeTap (&x, &y))
		continue;
}

void
UQM3DS_BottomNoteAddons (int voice, int music3do, int remix)
{
	addonVoice = (signed char) voice;
	addon3doMusic = (signed char) music3do;
	addonRemix = (signed char) remix;
}

// The add-ons line of the controls card: what was loaded, and what is
// switched on but missing from the SD card.
static void
addonLine (char *buf, size_t size)
{
	static const char *const names[] = { "VOICES", "3DO MUSIC", "REMIXES" };
	const signed char state[] = { addonVoice, addon3doMusic, addonRemix };
	char loaded[64] = "", missing[64] = "";
	size_t i;

	for (i = 0; i < sizeof names / sizeof names[0]; ++i)
	{
		char *list = state[i] > 0 ? loaded : state[i] < 0 ? missing : NULL;
		if (list == NULL)
			continue;
		if (list[0] != '\0')
			strcat (list, ", ");
		strcat (list, names[i]);
	}
	if (missing[0] != '\0')
		snprintf (buf, size, "ADD-ONS: %s%sNOT ON THE SD CARD: %s",
				loaded, loaded[0] != '\0' ? "  " : "", missing);
	else if (loaded[0] != '\0')
		snprintf (buf, size, "ADD-ONS: %s", loaded);
	else
		snprintf (buf, size, "NO ADD-ONS SWITCHED ON");
}

void
UQM3DS_BottomSetCampaign (int active)
{
	campaignActive = active ? TRUE : FALSE;
	if (!active)
	{	// Next game: start from the whole map again.
		mapDrawn = FALSE;
		lastLocation = 0;
		lastStar = 0;
		pickedStar = NULL;
		wantedView = VIEW_MAP;
		zoomStep = 0;
	}
}

void
UQM3DS_BottomUpdate (void)
{
	static TimeCount nextCheck;
	static TimeCount nextMap;
	static BOOLEAN anythingShown;
	static BOOLEAN ready;
	PANEL_STATE ps;
	TimeCount now;
	BOOLEAN redrawMap;
	BOOLEAN bossOnly;
	CONTEXT oldContext;
	STAMP s;

	now = GetTimeCounter ();
	// Keys are looked at on every pass, not just at checks.
	if (ready)
	{
		if (keyboardUp)
		{
			if (handleKeyboard (now))
				nextCheck = now;  // show the key touched at once
		}
		else
		{
			handleZoomKeys ();
		}
	}
	if (now < nextCheck)
		return;
	// The keyboard, and the Sa-Matra's spinning generators, more often.
	nextCheck = now + (keyboardUp ? ONE_SECOND / 16
			: shownView == VIEW_BOSS ? ONE_SECOND / 12 : CHECK_INTERVAL);

	if (!ready)
	{	// The fonts are loaded by the time the main menu comes up.
		if (initTried || StarConFont == 0 || TinyFont == 0)
			return;
		initTried = TRUE;
		ready = initPanel ();
		if (!ready)
			return;
		makeNotesKit ();
	}

	if (!keyboardUp)
		handleTap ();
	getPanelState (&ps);

	redrawMap = FALSE;
	if (ps.view == VIEW_MAP && mapDrawable ())
	{
		if (!mapDrawn
				|| memcmp (&ps.map, &shown.map, sizeof ps.map) != 0)
		{
			// A change of view is drawn at once; the flagship creeping
			// across the map is not that urgent.
			if (mapDrawn && ps.map.zoom == shown.map.zoom
					&& shown.view == VIEW_MAP && now < nextMap)
				ps.map = shown.map;
			else
				redrawMap = TRUE;
		}
	}
	else
	{	// Not looking at the map, or it cannot be drawn right now:
		// whatever was drawn last stays.
		ps.map = shown.map;
	}
	ps.mapDrawn = mapDrawn || redrawMap;

	if (anythingShown && !redrawMap
			&& memcmp (&ps, &shown, sizeof ps) == 0)
		return;

	// The Sa-Matra's screen, where only the generators' spin changed:
	// only they are drawn again, and only their rows handed on.
	bossOnly = FALSE;
	if (anythingShown && !redrawMap && ps.view == VIEW_BOSS
			&& shown.view == VIEW_BOSS)
	{
		PANEL_STATE was = shown;
		memcpy (was.generatorFrames, ps.generatorFrames,
				sizeof was.generatorFrames);
		bossOnly = memcmp (&ps, &was, sizeof ps) == 0;
	}

#ifdef UQM3DS_DEBUG_TOOLS
	const unsigned int drawStart = UQM3DS_Micros ();
#endif
	oldContext = SetContext (panelContext);
	SetContextFGFrame (workFrame);
	if (ps.view == VIEW_MAP)
		drawMapView (&ps, redrawMap);
	else if (ps.view == VIEW_SHIP)
		drawShipView (&ps);
	else if (ps.view == VIEW_BATTLE)
		drawBattleView (&ps);
	else if (ps.view == VIEW_BOSS)
		bossOnly = !drawBossView (&ps, !bossOnly);
	else if (ps.view == VIEW_KEYBOARD)
		drawKeyboardView (&ps);
	else
		drawControlsView (&ps);

	if (bossOnly)
	{	// The rest is as it was, NOTES tab included.
		copyRows (workFrame, shownFrame, bossTop, bossBottom);
	}
	else
	{
		drawNotesTab ();

		// Publish: one blit, done under shownFrame's image lock, so the
		// main thread sees either the old picture or the new one.
		SetContextFGFrame (shownFrame);
		s.origin.x = 0;
		s.origin.y = 0;
		s.frame = workFrame;
		DrawStamp (&s);
		SetContextFGFrame (workFrame);
	}
	SetContext (oldContext);

	if (redrawMap)
		nextMap = now + MAP_INTERVAL;
	shown = ps;
	shownView = ps.view;
	anythingShown = TRUE;
	generation++;
#ifdef UQM3DS_DEBUG_TOOLS
	UQM3DS_bottomUs += UQM3DS_Micros () - drawStart;
	++UQM3DS_bottomDraws;
#endif
}

void
UQM3DS_BottomPresent (void)
{
	static unsigned int shownGeneration;
	static TimeCount lastBlit;
	const unsigned int gen = generation;
	TimeCount now;
	TFB_Image *img;
	SDL_Surface *surf;

	if (gen == 0)
		return;  // Nothing drawn yet.

	// The notebook, while it is open, has the screen; when it closes,
	// the picture goes back at once.
	if (UQM3DS_NotebookPresent ())
	{
		shownGeneration = gen - 1;
		lastBlit = 0;
		return;
	}

	// Also refresh once a second: the LCD's contents are lost when the
	// video mode is set again and over a trip to the HOME menu.
	now = GetTimeCounter ();
	if (gen == shownGeneration && now - lastBlit < ONE_SECOND)
		return;
	if (now - lastBlit < ONE_SECOND / 30)
		return;

	img = shownFrame->image;
	LockMutex (img->mutex);
	surf = img->NormalImg;
	if (surf->format->BytesPerPixel == 4
			&& surf->w == PANEL_WIDTH && surf->h == PANEL_HEIGHT)
	{
		UQM3DS_BottomBlit (surf->pixels, surf->pitch,
				surf->format->Rshift, surf->format->Gshift,
				surf->format->Bshift);
	}
	UnlockMutex (img->mutex);

	shownGeneration = gen;
	lastBlit = now;
}

