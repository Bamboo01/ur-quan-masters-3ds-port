/* The flagship as a Super Melee ship.
 *
 * The flagship's combat code (uqm/ships/sis_ship) builds the ship from
 * the module, thruster and jet slots of the campaign's flagship, and
 * already has a Super Melee branch; upstream just never offers the ship
 * in Super Melee. This file holds what is missing: a design for each side
 * of the battle that is not tied to a campaign, its icons, and an editor.
 *
 * The rest is in UQM_3DS-guarded changes: master.c (the ship list),
 * supermelee/ (fleet slots), ship.c and sis_ship.c (which design a ship
 * being spawned uses), shipstat.c (its name on the status panel).
 */

#include "meleeflag.h"

#include "options.h"
#include "uqm/clock.h"
#include "uqm/controls.h"
#include "uqm/globdata.h"
#include "uqm/menustat.h"
#include "uqm/nameref.h"
#include "uqm/setup.h"
#include "uqm/settings.h"
#include "uqm/sounds.h"
#include "uqm/starbase.h"
#include "uqm/starmap.h"
#include "uqm/planets/elemdata.h"
#include "uqm/planets/plandata.h"
#include "uqm/ships/sis_ship/resinst.h"
#include "libs/graphics/drawable.h"
#include "libs/log.h"
#include "libs/reslib.h"

#include <string.h>

#define CONFIG_FILE     "flagship.cfg"
#define CONFIG_MAGIC    "UQMFLAG1"
#define CONFIG_MAGIC_LEN 8

FLAGSHIP_DESIGN meleeFlagship[2];
BOOLEAN meleeFlagshipEditing;

static FLAGSHIP_DESIGN ownDesign;
static COUNT loadingSide;
static const FLAGSHIP_DESIGN *previewDesign;


// Guns only fit the nose, spread, side and tail mounts (slots 15, 14, 13
// and 0), as the outfitting screen enforces; the Chmmr bomb is not a
// Super Melee weapon.
static BOOLEAN
designValid (const FLAGSHIP_DESIGN *d)
{
	COUNT i;

	for (i = 0; i < NUM_MODULE_SLOTS; ++i)
	{
		const BYTE m = d->ModuleSlots[i];
		if (m == EMPTY_SLOT + 2)
			continue;
		if (m < CREW_POD || m >= NUM_PURCHASE_MODULES)
			return FALSE;
		if (m >= GUN_WEAPON && m <= CANNON_WEAPON && i > 0 && i < 13)
			return FALSE;
	}
	for (i = 0; i < NUM_DRIVE_SLOTS; ++i)
	{
		if (d->DriveSlots[i] != FUSION_THRUSTER
				&& d->DriveSlots[i] != EMPTY_SLOT + 0)
			return FALSE;
	}
	for (i = 0; i < NUM_JET_SLOTS; ++i)
	{
		if (d->JetSlots[i] != TURNING_JETS
				&& d->JetSlots[i] != EMPTY_SLOT + 1)
			return FALSE;
	}
	return memchr (d->name, '\0', sizeof d->name) != NULL;
}

// A middle-of-the-campaign flagship: full engines, a fusion blaster in
// the nose with ion bolt guns beside it, 100 crew.
static void
defaultDesign (FLAGSHIP_DESIGN *d)
{
	COUNT i;

	memset (d, 0, sizeof *d);
	for (i = 0; i < NUM_MODULE_SLOTS; ++i)
		d->ModuleSlots[i] = EMPTY_SLOT + 2;
	for (i = 0; i < NUM_DRIVE_SLOTS; ++i)
		d->DriveSlots[i] = FUSION_THRUSTER;
	for (i = 0; i < NUM_JET_SLOTS; ++i)
		d->JetSlots[i] = TURNING_JETS;
	d->ModuleSlots[15] = BLASTER_WEAPON;
	d->ModuleSlots[14] = GUN_WEAPON;
	d->ModuleSlots[1] = CREW_POD;
	d->ModuleSlots[2] = CREW_POD;
	d->ModuleSlots[3] = DYNAMO_UNIT;
	d->ModuleSlots[4] = DYNAMO_UNIT;
	d->ModuleSlots[5] = SHIVA_FURNACE;
	strcpy (d->name, "Vindicator");
}

void
MeleeFlagship_load (void)
{
	uio_Stream *fp;
	char magic[CONFIG_MAGIC_LEN];
	FLAGSHIP_DESIGN d;
	BOOLEAN ok = FALSE;

	fp = res_OpenResFile (configDir, CONFIG_FILE, "rb");
	if (fp)
	{
		ok = ReadResFile (magic, sizeof magic, 1, fp) == 1
				&& memcmp (magic, CONFIG_MAGIC, CONFIG_MAGIC_LEN) == 0
				&& ReadResFile (&d, sizeof d, 1, fp) == 1
				&& designValid (&d);
		res_CloseResFile (fp);
		if (!ok)
			log_add (log_Warning, "[3ds] %s is not a valid flagship "
					"design; using the default", CONFIG_FILE);
	}
	if (!ok)
		defaultDesign (&d);

	ownDesign = d;
	MeleeFlagship_resetToOwn ();
}

static void
saveOwn (void)
{
	uio_Stream *fp = res_OpenResFile (configDir, CONFIG_FILE, "wb");
	if (!fp)
	{
		log_add (log_Warning, "[3ds] could not write %s", CONFIG_FILE);
		return;
	}
	WriteResFile (CONFIG_MAGIC, CONFIG_MAGIC_LEN, 1, fp);
	WriteResFile (&ownDesign, sizeof ownDesign, 1, fp);
	res_CloseResFile (fp);
}

const FLAGSHIP_DESIGN *
MeleeFlagship_getOwn (void)
{
	return &ownDesign;
}

// What the parts of a design cost, in RU: the campaign's prices at the
// Starbase (uqm/globdata.c) and the Melnorme's (MeleeFlagship_edit()).
// Modules that do nothing in battle are worth nothing here.
static COUNT
partPrice (BYTE part)
{
	switch (part)
	{
		case FUSION_THRUSTER:
		case TURNING_JETS:
			return 500;
		case CREW_POD:
		case DYNAMO_UNIT:
		case GUN_WEAPON:
			return 2000;
		case SHIVA_FURNACE:
		case BLASTER_WEAPON:
		case ANTIMISSILE_DEFENSE:
			return 4000;
		case TRACKING_SYSTEM:
			return 5000;
		case CANNON_WEAPON:
			return 6000;
		default:
			return 0;
	}
}

COUNT
MeleeFlagship_value (const FLAGSHIP_DESIGN *d)
{
	DWORD price = 0;
	COUNT i;

	for (i = 0; i < NUM_MODULE_SLOTS; ++i)
		price += partPrice (d->ModuleSlots[i]);
	for (i = 0; i < NUM_DRIVE_SLOTS; ++i)
		price += partPrice (d->DriveSlots[i]);
	for (i = 0; i < NUM_JET_SLOTS; ++i)
		price += partPrice (d->JetSlots[i]);
	return (COUNT) (2 + (price + 500) / 1000);
}

COUNT
MeleeFlagship_sideValue (COUNT side)
{
	return MeleeFlagship_value (&meleeFlagship[side & 1]);
}

// A design changed: the values that go by it.
static void
designChanged (void)
{
	Master3DS_setFlagshipCost (MeleeFlagship_value (&ownDesign));
	Melee3DS_refreshFleetValues ();
}

BOOLEAN
MeleeFlagship_set (COUNT side, const FLAGSHIP_DESIGN *design)
{
	if (side >= 2 || !designValid (design))
		return FALSE;
	meleeFlagship[side] = *design;
	designChanged ();
	return TRUE;
}

void
MeleeFlagship_resetToOwn (void)
{
	meleeFlagship[0] = ownDesign;
	meleeFlagship[1] = ownDesign;
	designChanged ();
}

void
MeleeFlagship_setLoadingSide (COUNT side)
{
	loadingSide = side < 2 ? side : 0;
}

const FLAGSHIP_DESIGN *
MeleeFlagship_getLoading (void)
{
	if (previewDesign)
		return previewDesign;
	if (LOBYTE (GLOBAL (CurrentActivity)) == SUPER_MELEE)
		return &meleeFlagship[loadingSide];
	return NULL;
}

void
MeleeFlagship_setPreview (const FLAGSHIP_DESIGN *design)
{
	previewDesign = design;
}

BOOLEAN
MeleeFlagship_previewing (void)
{
	return previewDesign != NULL;
}

void
MeleeFlagship_fromSIS (FLAGSHIP_DESIGN *d)
{
	memset (d, 0, sizeof *d);
	memcpy (d->ModuleSlots, GLOBAL_SIS (ModuleSlots), NUM_MODULE_SLOTS);
	memcpy (d->DriveSlots, GLOBAL_SIS (DriveSlots), NUM_DRIVE_SLOTS);
	memcpy (d->JetSlots, GLOBAL_SIS (JetSlots), NUM_JET_SLOTS);
	memcpy (d->name, GLOBAL_SIS (ShipName), sizeof d->name);
	d->name[sizeof d->name - 1] = '\0';
}

// Makes a two-frame drawable out of the first frames of two graphics, by
// taking the images over from them (a frame owns its image; the donors
// are destroyed with the frame they gave up emptied).
static FRAME
firstFramesOf (RESOURCE res0, RESOURCE res1)
{
	DRAWABLE src[2];
	DRAWABLE dst;
	COUNT i;

	src[0] = LoadGraphic (res0);
	src[1] = LoadGraphic (res1);
	dst = AllocDrawable (2);
	if (!src[0] || !src[1] || !dst)
	{
		DestroyDrawable (src[0]);
		DestroyDrawable (src[1]);
		DestroyDrawable (dst);
		return 0;
	}

	dst->Flags = src[0]->Flags;
	dst->MaxIndex = 1;
	for (i = 0; i < 2; ++i)
	{
		FRAME from = &src[i]->Frame[0];
		FRAME to = &dst->Frame[i];

		to->Type = from->Type;
		to->Index = i;
		to->HotSpot = from->HotSpot;
		to->Bounds = from->Bounds;
		to->image = from->image;
		to->parent = dst;
		from->image = NULL;
	}
	DestroyDrawable (src[0]);
	DestroyDrawable (src[1]);

	return CaptureDrawable (dst);
}

// Places a frame's hot spot so that the picture is centered in a box of
// the given size whose top left corner is where the frame is stamped
// (boxed) or centered on that point (!boxed).
static void
centerFrame (FRAME f, SIZE boxWidth, SIZE boxHeight, BOOLEAN boxed)
{
	const SIZE w = GetFrameWidth (f);
	const SIZE h = GetFrameHeight (f);

	if (boxed)
		SetFrameHot (f, MAKE_HOT_SPOT (-((boxWidth - w) / 2),
				-((boxHeight - h) / 2)));
	else
		SetFrameHot (f, MAKE_HOT_SPOT (w / 2, h / 2));
}

FRAME
MeleeFlagship_makeIcons (void)
{
	// Frame 0: the 16x16 icon of ship lists; the small battle sprite.
	// Frame 1: the picture on the status panel; the flagship's own.
	FRAME f = firstFramesOf (SIS_SML_MASK_PMAP_ANIM,
			SIS_ICON_MASK_PMAP_ANIM);
	if (f)
		centerFrame (SetAbsFrameIndex (f, 0), 16, 16, TRUE);
	return f;
}

FRAME
MeleeFlagship_makeMeleeIcons (void)
{
	// Frame 0: the picture in a fleet box; the medium battle sprite.
	// Frame 1: a small picture; the small battle sprite.
	FRAME f = firstFramesOf (SIS_MED_MASK_PMAP_ANIM,
			SIS_SML_MASK_PMAP_ANIM);
	if (f)
	{
		centerFrame (SetAbsFrameIndex (f, 0), 0, 0, FALSE);
		centerFrame (SetAbsFrameIndex (f, 1), 0, 0, FALSE);
	}
	return f;
}

void
MeleeFlagship_edit (void)
{
	// What the Melnorme charge for the modules they sell; in a campaign
	// a module is only on offer once its cost is known.
	static const struct { BYTE module; COUNT cost; } techCosts[] =
	{
		{ SHIVA_FURNACE, 4000 },
		{ BLASTER_WEAPON, 4000 },
		{ CANNON_WEAPON, 6000 },
		{ TRACKING_SYSTEM, 5000 },
		{ ANTIMISSILE_DEFENSE, 4000 },
	};
	// Not on offer: what makes no difference in a battle (see
	// InitModuleSlots() in uqm/ships/sis_ship/sis_ship.c). The outfitting
	// screen skips a module with no price.
	static const BYTE useless[] =
	{
		PLANET_LANDER, STORAGE_BAY, FUEL_TANK, HIGHEFF_FUELSYS,
	};
	const ACTIVITY oldActivity = GLOBAL (CurrentActivity);
	CONTEXT oldContext;
	MENU_STATE ms;
	StatMsgMode prevMsgMode;
	COUNT i;

	// The outfitting screen draws where it likes and leaves the context
	// set to its status panel; the main menu, which called, draws into
	// whatever is current.
	oldContext = SetContext (ScreenContext);

	// A campaign that exists only for the outfitting screen to work on:
	// the screen edits the campaign's flagship, draws the campaign's
	// status panel, and takes its prices from the campaign. Setting one up
	// goes through the list of stars, which StartGame() (uqm/restart.c)
	// only points at the star map when a game is started or loaded: from
	// the main menu before that it was NULL, and a console stopped on it.
	{
		extern STAR_DESC starmap_array[];
		extern const BYTE element_array[];
		extern const PlanetFrame planet_array[];

		star_array = starmap_array;
		Elements = element_array;
		PlanData = planet_array;
	}
	InitGameStructures ();
	InitGameClock ();
	GLOBAL (CurrentActivity) = MAKE_WORD (IN_INTERPLANETARY, 0);

	memcpy (GLOBAL_SIS (ModuleSlots), ownDesign.ModuleSlots,
			NUM_MODULE_SLOTS);
	memcpy (GLOBAL_SIS (DriveSlots), ownDesign.DriveSlots, NUM_DRIVE_SLOTS);
	memcpy (GLOBAL_SIS (JetSlots), ownDesign.JetSlots, NUM_JET_SLOTS);
	memcpy (GLOBAL_SIS (ShipName), ownDesign.name, SIS_NAME_SIZE);
	GLOBAL_SIS (ResUnits) = 1000000;
	GLOBAL_SIS (NumLanders) = 0;
	GLOBAL_SIS (FuelOnBoard) = 0;
	GLOBAL_SIS (CrewEnlisted) = 0;
	for (i = 0; i < sizeof techCosts / sizeof techCosts[0]; ++i)
		GLOBAL (ModuleCost[techCosts[i].module]) =
				techCosts[i].cost / MODULE_COST_SCALE;
	for (i = 0; i < sizeof useless / sizeof useless[0]; ++i)
		GLOBAL (ModuleCost[useless[i]]) = 0;

	memset (&ms, 0, sizeof ms);
	ms.InputFunc = DoOutfit;
	meleeFlagshipEditing = TRUE;
	// As the starbase does around its menus: the status panel shows the
	// money while outfitting (and buying a module insists on it).
	prevMsgMode = SetStatusMessageMode (SMM_RES_UNITS);
	SetMenuSounds (MENU_SOUND_ARROWS, MENU_SOUND_SELECT);
	DoInput (&ms, TRUE);
	SetStatusMessageMode (prevMsgMode);
	meleeFlagshipEditing = FALSE;

	if (!(GLOBAL (CurrentActivity) & CHECK_ABORT))
	{
		FLAGSHIP_DESIGN d = ownDesign;

		memcpy (d.ModuleSlots, GLOBAL_SIS (ModuleSlots), NUM_MODULE_SLOTS);
		memcpy (d.DriveSlots, GLOBAL_SIS (DriveSlots), NUM_DRIVE_SLOTS);
		memcpy (d.JetSlots, GLOBAL_SIS (JetSlots), NUM_JET_SLOTS);
		if (designValid (&d))
		{
			ownDesign = d;
			MeleeFlagship_resetToOwn ();
			saveOwn ();
		}
		else
		{
			log_add (log_Warning, "[3ds] flagship editor left an invalid "
					"design; keeping the old one");
		}
	}

	// The screen leaves its music playing and its flash rectangle up for
	// the starbase menu it normally returns to.
	SetFlashRect (NULL);
	StopMusic ();
	if (ms.hMusic)
		DestroyMusic (ms.hMusic);

	UninitGameClock ();
	UninitGameStructures ();
	GLOBAL (CurrentActivity) = (GLOBAL (CurrentActivity) & CHECK_ABORT)
			| oldActivity;
	SetContext (oldContext);
}
