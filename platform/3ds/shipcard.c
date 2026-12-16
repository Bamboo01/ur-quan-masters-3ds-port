/* Ship cards for the Nintendo 3DS bottom screen.
 *
 * A card tells the player what a Super Melee ship is: a picture of it
 * with its two weapons called out, what they do, and how the ship rates
 * in eight respects. The layout follows the ship specification screen of
 * the first Star Control (a diagram with labelled weapons, a block of
 * bar gauges: crew, fuel, refuel, thrust, turn, speed, range, damage, and
 * the ship's name), with the one-line summary the PC version of Star
 * Control II showed in its ship picker.
 *
 * Where the numbers come from:
 *  - Crew, battery, recharge, thrust, turn and speed are worked out from
 *    the ship's own data (SHIP_INFO and CHARACTERISTIC_STUFF, as kept in
 *    the master ship list), so they are what the game plays by, and for
 *    the flagship they follow its design.
 *  - Range and damage cannot be read off the data in one way for every
 *    ship (beams, homing shots, charged shots...), so they are ratings
 *    set by hand below from the weapon constants in uqm/ships/.
 *  - The texts are written for this port.
 *
 * Flagship cards show a design: a Super Melee side's, the one in the
 * flagship editor, or the campaign's flagship. Its figures are those of
 * the flagship's own code (uqm/ships/sis_ship), which is asked to build
 * the design without a battle (MeleeFlagship_setPreview()).
 *
 * The picture is the one the status panel shows next to the crew and
 * battery gauges, enlarged. That art has its drop shadow painted in, in
 * a fixed grey; here the shadow is repainted in a darker shade of the
 * backdrop so that it stays a shadow.
 */

#include "shipcard.h"
#include "notebook.h"
#include "meleeflag.h"

#include "uqm/build.h"
#include "uqm/colors.h"
#include "uqm/element.h"
#include "uqm/globdata.h"
#include "uqm/init.h"
#include "uqm/master.h"
#include "uqm/races.h"
#include "uqm/setup.h"
#include "uqm/sis.h"
#include "uqm/util.h"
#include "libs/gfxlib.h"
#include "libs/graphics/drawable.h"
#include "libs/graphics/tfb_draw.h"
#include "libs/log.h"
#include "libs/mathlib.h"
#include "libs/strlib.h"
#include "libs/threadlib.h"
#include "port.h"
#include SDL_INCLUDE(SDL.h)

#include <ctype.h>
#include <stdio.h>
#include <string.h>

#define NUM_BARS      8
#define BAR_SEGMENTS  8

// The gauges, in the order of the first game's specification screen.
enum
{
	BAR_CREW,
	BAR_BATTERY,
	BAR_CHARGE,
	BAR_THRUST,
	BAR_TURN,
	BAR_SPEED,
	BAR_RANGE,
	BAR_DAMAGE,
};

static const char *const barNames[NUM_BARS] =
{
	"CREW", "BATT", "CHARGE", "THRUST", "TURN", "SPEED", "RANGE", "DAMAGE",
};

// What is written by hand about a ship.
typedef struct
{
	const char *tagline;
	const char *weapon;
	const char *weaponText;
	const char *special;
	const char *specialText;
	const char *note;
			// Something the two buttons do not cover, or NULL.
	BYTE range, damage;
			// Ratings, 1 to BAR_SEGMENTS.
	BYTE weaponAt[2], specialAt[2];
			// Where on the picture the callout lines end, in percent of
			// its width and height.
	const char *specialCost;
			// What the special takes, where that is not simply its
			// battery cost; NULL to show the battery cost.
} SHIP_TEXT;


// The descriptions are sentences from the Star Control II manual (for the
// Chenjesu and the Mmrnmhrm, from Star Control's), as kept at
// https://www.star-control.com/hosted/scwc/species/ , cut to fit the
// cards, with "A" and "B" for the fire and special buttons. Where they do
// not say how a special is worked, the note says it instead. The site has
// nothing on the Androsynth Guardian's ship; its texts are plain facts.
// The weapon and special names are short labels written for the cards;
// the site does not name every weapon.
static const SHIP_TEXT shipText[NUM_SPECIES_ID] =
{
	[ARILOU_ID] =
	{
		"AN ARILOU SKIFF, WHEN FLOWN SKILLFULLY, CAN BE A MOST EFFECTIVE "
		"SPACECRAFT.",
		"AUTO-AIMING LASER",
		"AN AUTO-TARGETING, SWIVEL-MOUNTED, SHORT-RANGE LASER THAT PUMPS "
		"OUT DAMAGE QUICKLY.",
		"TELEPORTER",
		"ITS SPECIAL ABILITY TO TELEPORT CAN HELP IT ESCAPE FROM FATAL "
		"SITUATIONS.",
		"ITS SPEED AND INERTIA-LESS DRIVE MAKE IT THE MOST MANEUVERABLE "
		"OF ALL SHIPS.",
		2, 2, { 30, 17 }, { 62, 62 },
	},
	[CHMMR_ID] =
	{
		"THE CHMMR AVATAR MAY BE THE MOST POWERFUL SHIP IN SPACE.",
		"TERAWATT LASER",
		"THE LASER STRIKES AN ENEMY VESSEL'S HULL WITH TWICE THE "
		"DESTRUCTIVE FORCE OF THE FEARED VUX LASER.",
		"TRACTOR BEAM",
		"A FOCUSED BEAM OF ARTIFICIAL GRAVITY, PULLING IN AN ENEMY VESSEL "
		"LIKE A FISH ON A LINE.",
		"ORBITING AROUND THE AVATAR ARE THREE ZAPSATS THAT AUTOMATICALLY "
		"FIRE THEIR OWN LASER WEAPONS AT INCOMING SHIPS AND MISSILES.",
		3, 8, { 55, 6 }, { 55, 66 },
	},
	[EARTHLING_ID] =
	{
		"THE EARTHLING CRUISER IS A VESSEL DESIGNED PRIMARILY FOR "
		"HIT-AND-RUN LONG-RANGE ATTACKS.",
		"NUCLEAR MISSILE",
		"STAY AWAY FROM THE ENEMY SHIP, AND FIRE YOUR SEEKING NUKES "
		"CONSTANTLY!",
		"POINT-DEFENSE LASER",
		"THE ONLY REASON EVER TO GET CLOSE TO AN ENEMY VESSEL IS TO MAKE "
		"AN HONOURABLE, POINT-DEFENCE \"COUP DE GRACE\".",
		"USE A GRAVITY WHIP OFF OF THE PLANET, IF NECESSARY TO KEEP YOUR "
		"DISTANCE, BUT BE CAREFUL NOT TO COLLIDE WITH THE PLANET.",
		8, 4, { 45, 3 }, { 45, 53 },
	},
	[ORZ_ID] =
	{
		"THIS MENACING MANTA CRAFT WAS BUILT FOR COMBAT!",
		"HOWITZER",
		"ATOP THE SWIFT NEMESIS IS A ROTATING HOWITZER, WHICH CAN PUMP "
		"OUT SHELLS AT A HIGH RATE OF FIRE OVER MEDIUM RANGE.",
		"SPACE MARINES",
		"THESE RELENTLESS SOLDIERS USE THEIR JET PACKS TO CHASE DOWN "
		"ENEMY SHIPS, AND THEN BURN ENTRY HOLES THROUGH THEIR HULLS.",
		"B LAUNCHES A MARINE; EACH DEPARTING MARINE DECREASES THE "
		"NEMESIS' CREW BY ONE. B + LEFT/RIGHT TURNS THE HOWITZER.",
		5, 4, { 55, 55 }, { 50, 86 },
		"-1 CREW",
	},
	[PKUNK_ID] =
	{
		"THOUGH SMALL AND HOLDING FEW CREW, THE DEFT PKUNK FURY SPORTS "
		"MIRACULOUS FEATURES.",
		"TRIPLE MINI-GUNS",
		"A RAPID-FIRE, VERY SHORT-RANGE MINI-GUN THAT LAUNCHES STREAMS OF "
		"DENSE, SUPERHEATED METALS FORWARD AND TO THE SIDES.",
		"INSULTS",
		"THE VESSEL'S ENERGY IS GENERATED DIRECTLY FROM THE PKUNK "
		"CAPTAIN'S FIERCE MENTAL EMANATIONS.",
		"WHEN A PKUNK SHIP IS DESTROYED IN COMBAT IT WILL FREQUENTLY "
		"REAPPEAR - INSTANTLY, AND WITH NO VISIBLE SIGNS OF DAMAGE.",
		2, 3, { 57, 6 }, { 57, 58 },
		"+2 BATT",
	},
	[SHOFIXTI_ID] =
	{
		"SHOFIXTI SCOUT SHIPS ARE SMALL AND VERY QUICK. THEY HAVE A "
		"LIMITED NUMBER OF CREW.",
		"DART GUN",
		"A RELATIVELY WEAK FORWARD FIRING GUN WITH A MODERATE RANGE.",
		"GLORY DEVICE",
		"IT CAN DETONATE ITSELF LIKE A BIG BOMB, AND CAUSE GREAT DAMAGE "
		"TO AN OPPONENT'S SHIP.",
		"PRESS B THREE TIMES. OF COURSE, THIS REQUIRES THAT THE SHOFIXTI "
		"SHIP GET ITSELF CLOSE ENOUGH BEFORE DETONATING.",
		3, 1, { 55, 8 }, { 50, 62 },
		"THE SHIP",
	},
	[SPATHI_ID] =
	{
		"THE SPATHI SHIP IS VERY FAST AND MANOEUVRABLE.",
		"FORWARD GUN",
		"A MODERATELY RANGED AND RELATIVELY WEAK FORWARD FIRING GUN.",
		"B.U.T.T. MISSILE",
		"THIS SHIP IS MOST DANGEROUS WHEN RUNNING FROM THE ENEMY AND "
		"LAUNCHING BUTT MISSILES DIRECTLY INTO ITS PURSUER'S PATH.",
		"THE SPATHI COMMANDER'S MAIN JOB IS TO ENTICE HIS OPPONENT INTO "
		"CHASING HIM. TAUNTS AND JEERS WORK WELL.",
		4, 2, { 30, 18 }, { 62, 92 },
	},
	[SUPOX_ID] =
	{
		"THE SUPOX BLADE IS AN EFFECTIVE SHIP.",
		"GLOB LAUNCHER",
		"RAPID STREAM OF MEDIUM-RANGE GLOBS.",
		"LATERAL THRUST",
		"ANOTHER CAPABILITY OF THE SUPOX IS TO MOVE LATERALLY.",
		"HOLD B AND STEER: LEFT/RIGHT SLIDE SIDEWAYS, UP FLIES BACKWARDS. "
		"ANY SHIP THAT CAN GET ANOTHER SHIP TO CHASE IT IS IN AN "
		"ADVANTAGEOUS POSITION.",
		4, 2, { 50, 4 }, { 16, 47 },
	},
	[THRADDASH_ID] =
	{
		"THE TORCH IS A DIFFICULT SHIP TO MASTER, BUT CAN BE QUITE POTENT "
		"WHEN IT IS FLOWN WELL.",
		"ION BLASTER",
		"A SIMPLE LONG RANGE WEAPON THAT DOES A SMALL AMOUNT OF DAMAGE.",
		"AFTERBURNER",
		"ULTRA HIGH PRESSURE BURSTS OF PLASMA OUT THE REAR OF THE CRAFT "
		"PROPEL THE SHIP FORWARD AT GREAT SPEED.",
		"COMMANDERS MUST LEARN TO USE THIS AS THEIR PRIMARY MEANS OF "
		"PROPULSION RATHER THAN THEIR ENGINES.",
		5, 1, { 55, 22 }, { 50, 80 },
	},
	[UTWIG_ID] =
	{
		"THIS SLOW, TUBBY CRAFT IS ONLY A MODERATELY POWERFUL SHIP.",
		"ENERGY BOLTS",
		"FORWARD FACING, WIDE AREA GUNS.",
		"ABSORPTION SHIELD",
		"THIS SHIELDING USES UP ENERGY WHICH CANNOT BE REGENERATED, SO "
		"THE TRICK FOR UTWIG COMMANDERS IS TO ACQUIRE MORE THAN THEY USE.",
		"IT IS PARTICULARLY WELL SUITED TO FACING THE KOHR-AH AND THE "
		"MYCON.",
		4, 4, { 62, 6 }, { 55, 55 },
	},
	[VUX_ID] =
	{
		"RATHER THAN BUILDING A FASTER SHIP, THE VUX HAVE TAKEN THE "
		"APPROACH OF SLOWING THE OTHER SHIPS DOWN.",
		"GIGAWATT LASER",
		"A VERY POWERFUL MEDIUM-RANGE LASER, AND A LARGE STORE OF ENERGY "
		"TO POWER IT.",
		"LIMPET COCOONS",
		"HOMING LIMPETS WHICH CLING TO THE HULL OF AN ENEMY SHIP, MAKING "
		"IT LESS AND LESS MANOEUVRABLE.",
		"THE INTRUDER HAS THE ADVANTAGE OF ALWAYS APPEARING NEAR AN ENEMY "
		"VESSEL WHEN COMBAT BEGINS.",
		3, 5, { 67, 6 }, { 55, 78 },
	},
	[YEHAT_ID] =
	{
		"THE POWERFUL AND DIRECT YEHAT TERMINATOR IS THE EARLIEST OF ALL "
		"STAR CONTROL SHIPS.",
		"TWIN PULSE CANNON",
		"EXTREMELY POWERFUL MEDIUM-RANGE DUAL CANNONS.",
		"FORCE SHIELD",
		"A SHIELD THAT, WHEN ACTIVATED, PROTECTS IT FROM ANY WEAPON.",
		"ENERGY GENERATION ON THE YEHAT SHIP IS NOT SUFFICIENT TO "
		"MAINTAIN CONSTANT SHIELDING.",
		3, 3, { 12, 14 }, { 55, 60 },
	},
	[MELNORME_ID] =
	{
		"THE MELNORME ARE INTERSTELLAR TRADERS WHO DEAL PRIMARILY IN "
		"INFORMATION.",
		"BLASTER PULSE",
		"A LONG RANGE, VARIABLE POWER BLASTER. THE PROJECTILE BECOMES "
		"LARGER AND MORE DESTRUCTIVE WHILE A IS HELD.",
		"CONFUSION PULSE",
		"A LONG-RANGE CONFUSION RAY WHICH SCRAMBLES THE ENEMY VESSEL "
		"CONTROL SYSTEMS.",
		"A GREEN WEAPON IS WEAKEST, NEXT COMES BLUE, PURPLE, AND FINALLY "
		"RED; EACH COLOR CHANGE IS A DOUBLING IN STRENGTH.",
		6, 6, { 50, 4 }, { 60, 50 },
	},
	[DRUUGE_ID] =
	{
		"THE DRUUGE MAULER HAS PITIFULLY SLOW ENERGY REGENERATION AND "
		"WHEN UNABLE TO SHOOT THE SHIP IS A SITTING DUCK.",
		"MASS DRIVER",
		"A HIGH-VELOCITY, VERY LONG-RANGE CANNON. THE RECOIL OF THE "
		"MASSIVE DISCHARGE WILL SEND THE MAULER SAILING BACKWARDS.",
		"FURNACE",
		"A MATTER-TO-ENERGY CONVERTER THAT TRANSFORMS CREW MEMBERS INTO "
		"INSTANT BURSTS OF POWER.",
		"THE EXPERIENCED DRUUGE COMMANDER CAN USE THIS RECOIL EFFECT AS A "
		"SUPER-THRUSTER.",
		7, 6, { 38, 4 }, { 40, 93 },
		"-1 CREW, +16 BATT",
	},
	[ILWRATH_ID] =
	{
		"THE ILWRATH SHIPS ARE ONLY MODERATELY POWERFUL BECAUSE THEY ARE "
		"NOT VERY FAST.",
		"HELLFIRE SPOUT",
		"THEIR WEAPON IS ONLY EFFECTIVE AT SHORT RANGE.",
		"CLOAKING DEVICE",
		"TO COMPENSATE FOR THEIR WEAPON'S SHORTCOMINGS, THE ILWRATH SHIP "
		"HAS A SPECIAL CLOAKING CAPABILITY.",
		"WHEN YOU UNCLOAK BY FIRING YOUR HELLBLAST, YOUR SHIP IS "
		"AUTOMATICALLY ORIENTED TO POINT AT YOUR OPPONENT'S SHIP.",
		1, 5, { 90, 7 }, { 48, 58 },
	},
	[MYCON_ID] =
	{
		"AGAINST MOST SHIPS, THE MYCON PODSHIP IS A DEAD DUCK IF IT SITS "
		"STILL.",
		"PLASMOID",
		"A STRANGE HOMING WEAPON MADE OF SEMI-SENTIENT ENERGY PLASMA THAT "
		"DOES A HUGE AMOUNT OF DAMAGE IF IT HITS THE OPPONENT.",
		"REGENERATION",
		"THE MYCON SHIP CAN ALSO USE ITS ENERGY TO REGENERATE CREW THAT "
		"HAVE BEEN LOST.",
		"IF THE MYCON IS MOVING AT OR BEYOND ITS NORMAL MAXIMUM VELOCITY, "
		"IT CAN OVERRUN ITS OWN WEAPON IMMEDIATELY AFTER LAUNCH.",
		7, 7, { 55, 14 }, { 45, 60 },
	},
	[SLYLANDRO_ID] =
	{
		"THE SLYLANDRO PROBE TUMBLES THROUGH SPACE DEVOURING ASTEROIDS "
		"AND ZAPPING ANYTHING IT CAN CATCH.",
		"LIGHTNING",
		"THE PROBE SHOULD UNLEASH ITS AUTO-FIRE LIGHTNING UNTIL ITS "
		"BATTERIES ARE EXHAUSTED.",
		"HARVESTER",
		"MOVE CLOSE TO AN ASTEROID AND USE ITS SPECIAL POWER TO PULVERISE "
		"THE ROCK AND ABSORB IT AS ENERGY.",
		"WHILE THE PLAYER CANNOT CAUSE THE PROBE TO STOP, THE THRUST "
		"CONTROL WILL MAKE THE PROBE REVERSE DIRECTION INSTANTLY.",
		2, 3, { 70, 22 }, { 33, 80 },
		"",
	},
	[UMGAH_ID] =
	{
		"THE UMGAH DRONE CAN DEFEAT ANY OTHER SHIP, GIVEN JUST A FEW "
		"SECONDS AT CLOSE RANGE.",
		"ANTIMATTER CONE",
		"THE ANTI-MATTER CONE ALSO MAKES AN EFFECTIVE SHIELD AGAINST MOST "
		"INCOMING MISSILES.",
		"RETRO-PROPULSION",
		"A FAVOURITE UMGAH TACTIC IS TO ZIP BACKWARDS RIGHT UP NEXT TO "
		"ITS ENEMY.",
		"THE UMGAH RECEIVES ALL ITS POWER IN ONE BIG WHACK AFTER A "
		"CONSIDERABLE DELAY.",
		1, 5, { 55, 6 }, { 60, 90 },
	},
	[UR_QUAN_ID] =
	{
		"EITHER THE UR-QUAN DREADNOUGHT OR THE KOHR-AH MARAUDER IS THE "
		"MOST POWERFUL SHIP IN THE GAME.",
		"FUSION BLAST",
		"AN IMMENSELY POWERFUL MEDIUM-LONG RANGE WEAPON THAT FIRES RAPID "
		"FUSION PLASMA BLASTS.",
		"FIGHTERS",
		"PAIRS OF AUTONOMOUS, LASER-EQUIPPED FIGHTERS. EACH FIGHTER "
		"REPRESENTS A DEPARTING CREW MEMBER.",
		"FIGHTERS EXPIRE IF YOU DON'T LET THEM RETURN TO YOUR SHIP. AVOID "
		"HIGH SPEED CHASES OR YOUR FIGHTERS WILL BE LEFT FAR BEHIND.",
		5, 6, { 50, 4 }, { 92, 42 },
		"-2 CREW, -8 BATT",
	},
	[ZOQFOTPIK_ID] =
	{
		"THE ZOQ-FOT-PIK STINGER IS A FLIMSY SHIP.",
		"ANTIMATTER SPRAY",
		"A SPRAY OF MINUTE ANTI-MATTER PARTICLES WHICH ANNIHILATE A TINY "
		"PORTION OF THE ENEMY SHIP'S HULL.",
		"STINGER TONGUE",
		"IT CAN QUICKLY EXTEND A RIGID, ALLOY TUBE FROM THE FRONT OF THE "
		"SHIP, SIMILAR TO AN INSECT'S PROBOSCIS.",
		"IF THE TUBE STRIKES THE ENEMY SHIP'S EXTERIOR, IT INJECTS A "
		"HIGH-PRESSURE STREAM OF HOT PLASMA INTO THE INTERIOR OF THE "
		"VESSEL.",
		2, 3, { 40, 9 }, { 55, 46 },
	},
	[SYREEN_ID] =
	{
		"THIS SPACE VESSEL HAS THE UNIQUE POTENTIAL TO LEAVE A BATTLE "
		"MUCH STRONGER THAN IT ENTERS IT.",
		"PARTICLE STILETTO",
		"MEDIUM-RANGE PARTICLE BEAM DART.",
		"SYREEN SONG",
		"THE SYREEN CALL CAUSES THE ENEMY CREW FROM THE OPPONENT'S CRAFT "
		"TO JUMP SHIP AND DRIFT THROUGH SPACE TOWARDS THE SYREEN SHIP.",
		"THE SYREEN CAN THEN PICK THEM UP AND USE THEM AS HER OWN CREW.",
		4, 2, { 58, 4 }, { 55, 46 },
	},
	[KOHR_AH_ID] =
	{
		"THE KOHR-AH SHIP IS ONE OF THE FEW SHIPS THAT IS A GOOD MATCH "
		"FOR AN UR-QUAN DREADNOUGHT.",
		"SPINNING BLADES",
		"MISSILES WHICH CONTINUE TO MOVE AWAY FROM THE SHIP UNTIL A IS "
		"RELEASED.",
		"F.R.I.E.D.",
		"AN EXPANDING RING OF SUPER-HEATED GASES THAT CAN BE USED BOTH "
		"FOR DEFENSE AND CLOSE RANGE OFFENSE.",
		"ONCE A IS RELEASED, THESE SPINNING, METAL BLADE-DISKS REMAIN "
		"WHERE THEY ARE PLACED.",
		7, 5, { 50, 4 }, { 55, 55 },
	},
	[ANDROSYNTH_ID] =
	{
		"SLOW SHIP THAT CAN TURN INTO A FAST COMET.",
		"ACID BUBBLES",
		"SLOW ACID BUBBLES THAT DRIFT TOWARDS THE ENEMY.",
		"BLAZER",
		"THE SHIP BECOMES A COMET THAT DAMAGES WHAT IT RAMS, WHILE THE "
		"BATTERY LASTS.",
		NULL,
		5, 3, { 82, 9 }, { 55, 50 },
	},
	[CHENJESU_ID] =
	{
		"THOUGH ITS MANEUVERABILITY IS LIMITED, THE VESSEL IS RELATIVELY "
		"POWERFUL.",
		"PHOTON CRYSTAL",
		"A LARGE CRYSTAL WHICH FRAGMENTS UPON CHENJESU COMMAND.",
		"D.O.G.I.",
		"THE D.O.G.I., WHICH HOME IN ON A TARGET AND ENDEAVOR TO STEAL "
		"ITS ENERGY BY SUCKING IT OUT THROUGH THE HULL.",
		"THE CHENJESU BROODHOME CARRIES A SIZABLE CREW AND A PLENTIFUL "
		"SUPPLY OF FUEL.",
		8, 6, { 33, 9 }, { 55, 80 },
	},
	[MMRNMHRM_ID] =
	{
		"THE \"X-FORM\" APPEARS IN ONE OF TWO GUISES.",
		"LASERS / MISSILES",
		"A BLOCKY, SLOW VESSEL WHICH FIRES A LASER, AND A QUICK, "
		"FIGHTER-PROFILE FORM WHICH TRIES TO COUNTER HIERARCHY WEAPONS "
		"WITH A MISSILE.",
		"TRANSFORM",
		"MMRNMHRM CAPTAINS SWITCH FORMS TO SAVE THEIR CRAFT, OR, "
		"OCCASIONALLY, TO MOUNT A SURPRISE CHARGE.",
		"THE GAUGES SHOW THE X-WING.",
		6, 2, { 55, 10 }, { 60, 60 },
	},
};

// Everything a card shows about a ship.
typedef struct
{
	SHIP_TEXT text;
	char name[80];
	char captain[40];
	FRAME picture;
	COUNT crew;
			// What the ship sets out with; the Syreen have room for more.
	COUNT maxEnergy;
	COUNT cost;
	COUNT weaponCost, specialCost;
	BYTE bars[NUM_BARS];
	BOOLEAN showValue;
			// The Super Melee value means something for this ship.
	BOOLEAN showNumbers;
			// Crew and battery have figures worth giving.
} SHIP_FACTS;


#define CARD_BACK_COLOR        BUILD_COLOR_RGBA (0x00, 0x00, 0x00, 0xFF)
#define TITLE_BACK_COLOR       BUILD_COLOR_RGBA (0x00, 0x00, 0x60, 0xFF)
#define TITLE_EDGE_COLOR       BUILD_COLOR_RGBA (0x30, 0x40, 0xC0, 0xFF)
#define TITLE_TEXT_COLOR       BUILD_COLOR_RGBA (0xFC, 0xFC, 0xFC, 0xFF)
#define TITLE_SIDE_COLOR       BUILD_COLOR_RGBA (0x70, 0x9C, 0xFC, 0xFF)
#define TAGLINE_COLOR          BUILD_COLOR_RGBA (0x8C, 0xA4, 0xFC, 0xFF)
#define PRINT_BACK_COLOR       BUILD_COLOR_RGBA (0x00, 0x06, 0x24, 0xFF)
#define PRINT_GRID_COLOR       BUILD_COLOR_RGBA (0x00, 0x14, 0x48, 0xFF)
#define PRINT_EDGE_COLOR       BUILD_COLOR_RGBA (0x20, 0x38, 0x9C, 0xFF)
#define CALLOUT_COLOR          BUILD_COLOR_RGBA (0x54, 0xFC, 0x54, 0xFF)
#define CALLOUT_LINE_COLOR     BUILD_COLOR_RGBA (0x00, 0xB0, 0x00, 0xFF)
#define BODY_TEXT_COLOR        BUILD_COLOR_RGBA (0xB8, 0xB8, 0xB8, 0xFF)
#define NOTE_TEXT_COLOR        BUILD_COLOR_RGBA (0xFC, 0xC8, 0x54, 0xFF)
#define LABEL_COLOR            BUILD_COLOR_RGBA (0xFC, 0xFC, 0xFC, 0xFF)
#define BAR_ON_COLOR           BUILD_COLOR_RGBA (0x00, 0xD0, 0x00, 0xFF)
#define BAR_OFF_COLOR          BUILD_COLOR_RGBA (0x00, 0x30, 0x00, 0xFF)
#define VALUE_COLOR            BUILD_COLOR_RGBA (0x54, 0xFC, 0x54, 0xFF)
#define A_BUTTON_COLOR         BUILD_COLOR_RGBA (0xE0, 0x30, 0x30, 0xFF)
#define B_BUTTON_COLOR         BUILD_COLOR_RGBA (0xE8, 0xC0, 0x20, 0xFF)
#define DIM_TEXT_COLOR         BUILD_COLOR_RGBA (0x60, 0x60, 0x70, 0xFF)

// The picture's painted-in shadow, and what it becomes on the backdrop.
#define ART_SHADOW_R  60
#define ART_SHADOW_G  60
#define ART_SHADOW_B  60
#define PRINT_SHADOW_R  0x00
#define PRINT_SHADOW_G  0x00
#define PRINT_SHADOW_B  0x0C

// The status panel pictures are at most 38 x 43 (the flagship's is 55
// wide); the Sa-Matra's medium battle picture is 148 x 74.
#define SCRATCH_W  160
#define SCRATCH_H  80

static CONTEXT scratchContext;
static FRAME scratchFrame;
static BOOLEAN scratchTried;


static BOOLEAN
initScratch (void)
{
	CONTEXT oldContext;

	if (scratchTried)
		return scratchFrame != 0 && scratchContext != 0;
	scratchTried = TRUE;

	scratchFrame = CaptureDrawable (CreateDrawable (WANT_PIXMAP,
			SCRATCH_W, SCRATCH_H, 1));
	scratchContext = CreateContext ("3DS ship card scratch");
	if (!scratchFrame || !scratchContext)
	{
		log_add (log_Warning, "[3ds] ship cards: out of memory; "
				"no ship pictures");
		return FALSE;
	}

	oldContext = SetContext (scratchContext);
	SetContextFGFrame (scratchFrame);
	SetContextClipRect (NULL);
	SetContext (oldContext);
	return TRUE;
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

static void
fillRect (COORD x, COORD y, SIZE width, SIZE height, Color color)
{
	RECT r;

	r.corner.x = x;
	r.corner.y = y;
	r.extent.width = width;
	r.extent.height = height;
	SetContextForeGroundColor (color);
	DrawFilledRectangle (&r);
}

// Width in pixels of the first "count" bytes of a string, in the
// context's font.
static SIZE
textWidth (const char *str, COUNT count)
{
	TEXT t;
	RECT r;

	if (count == 0)
		return 0;
	t.baseline.x = 0;
	t.baseline.y = 0;
	t.align = ALIGN_LEFT;
	t.pStr = str;
	t.CharCount = count;
	if (!TextRect (&t, &r, NULL))
		return 0;
	return r.extent.width;
}

// Draws a text broken into lines no wider than "width", at most
// "maxLines" of them (what does not fit is left out). Returns the
// baseline the next line would have had.
static COORD
drawWrapped (COORD x, COORD y, SIZE width, COUNT maxLines, SIZE leading,
		TEXT_ALIGN align, Color color, const char *str)
{
	const char *p = str;

	if (str == NULL)
		return y;

	SetContextForeGroundColor (color);
	while (*p != '\0' && maxLines > 0)
	{
		const char *end = p;
		COUNT fit = 0;
		TEXT t;

		// Take words for as long as the line stays narrow enough.
		for (;;)
		{
			const char *wordEnd = end;

			while (*wordEnd == ' ')
				++wordEnd;
			while (*wordEnd != '\0' && *wordEnd != ' ')
				++wordEnd;
			if (wordEnd == end)
				break;  // End of the text.
			if (fit != 0
					&& textWidth (p, (COUNT) (wordEnd - p)) > width)
				break;
			end = wordEnd;
			fit = (COUNT) (end - p);
		}
		if (fit == 0)
			break;

		t.baseline.x = x;
		t.baseline.y = y;
		t.align = align;
		t.pStr = p;
		t.CharCount = fit;
		font_DrawText (&t);
		y += leading;
		--maxLines;

		p = end;
		while (*p == ' ')
			++p;
	}
	return y;
}

// Copies "src", upper-cased, into "dst"; ASCII only, other bytes pass
// unchanged.
static void
copyUpper (char *dst, size_t size, const char *src)
{
	size_t i;

	if (size == 0)
		return;
	for (i = 0; i + 1 < size && src[i] != '\0'; ++i)
	{
		const unsigned char c = (unsigned char) src[i];
		dst[i] = c < 0x80 ? (char) toupper (c) : (char) c;
	}
	dst[i] = '\0';
}

static BYTE
toBar (int value)
{
	if (value < 0)
		return 0;
	if (value > BAR_SEGMENTS)
		return BAR_SEGMENTS;
	return (BYTE) value;
}

// The index of the first limit "value" is below, plus one: a gauge that
// rises by a segment at each limit.
static BYTE
barFromLimits (unsigned value, const unsigned short *limits, COUNT num)
{
	COUNT i;

	for (i = 0; i < num; ++i)
	{
		if (value < limits[i])
			break;
	}
	return toBar ((int) i + 1);
}

// The six gauges the game's own numbers decide.
static void
barsFromData (BYTE *bars, COUNT crew, COUNT maxEnergy,
		const CHARACTERISTIC_STUFF *ch)
{
	// Tenths of a thrust unit gained per frame, at which the thrust
	// gauge gains a segment.
	static const unsigned short thrustLimits[] =
			{ 7, 10, 14, 22, 35, 55, 110 };
	// Top speeds at which the speed gauge gains a segment.
	static const unsigned short speedLimits[] =
			{ 20, 24, 28, 33, 38, 46, 56 };
	// Frames between turns for each segment the turn gauge loses.
	static const unsigned short turnLimits[] =
			{ 1, 2, 3, 4, 5, 7, 10 };
	unsigned charge;

	bars[BAR_CREW] = toBar ((crew * BAR_SEGMENTS + MAX_CREW_SIZE - 1)
			/ MAX_CREW_SIZE);
	bars[BAR_BATTERY] = toBar ((maxEnergy * BAR_SEGMENTS
			+ MAX_ENERGY_SIZE - 1) / MAX_ENERGY_SIZE);

	// Battery units per thousand frames; a gauge full at one unit every
	// other frame, on a square-root scale as the rates span 1 to 40.
	charge = (unsigned) ch->energy_regeneration * 1000
			/ ((unsigned) ch->energy_wait + 1);
	bars[BAR_CHARGE] = toBar ((int) (square_root (charge * 128 / 1000 * 4)
			+ 1) / 2);
	if (charge != 0 && bars[BAR_CHARGE] == 0)
		bars[BAR_CHARGE] = 1;

	if (ch->thrust_increment >= ch->max_thrust)
	{	// No inertia: full speed at once.
		bars[BAR_THRUST] = BAR_SEGMENTS;
	}
	else
	{
		bars[BAR_THRUST] = barFromLimits (
				(unsigned) ch->thrust_increment * 10
				/ ((unsigned) ch->thrust_wait + 1), thrustLimits,
				sizeof thrustLimits / sizeof thrustLimits[0]);
	}

	bars[BAR_TURN] = (BYTE) (BAR_SEGMENTS + 1 - barFromLimits (
			ch->turn_wait, turnLimits,
			sizeof turnLimits / sizeof turnLimits[0]));
	bars[BAR_SPEED] = barFromLimits (ch->max_thrust, speedLimits,
			sizeof speedLimits / sizeof speedLimits[0]);
}

// The design a flagship card shows.
static void
cardDesign (const SHIPCARD *card, FLAGSHIP_DESIGN *d)
{
	if (card->where == SHIPCARD_MELEE)
		*d = meleeFlagship[card->side & 1];
	else
		MeleeFlagship_fromSIS (d);
}

// How a flagship of a design handles. Only the flagship's own code can
// say, so the ship is built from the design, as for a battle but without
// its graphics, and asked. The crew is by Super Melee's rules: every pod
// full. Kept until the design changes; one design per side.
static BOOLEAN
flagshipData (COUNT side, const FLAGSHIP_DESIGN *design, COUNT *crew,
		COUNT *maxEnergy, CHARACTERISTIC_STUFF *ch)
{
	static struct
	{
		BOOLEAN valid;
		FLAGSHIP_DESIGN design;
		COUNT crew, maxEnergy;
		CHARACTERISTIC_STUFF ch;
	} cache[2];

	side &= 1;
	if (!cache[side].valid || memcmp (&cache[side].design, design,
			sizeof (FLAGSHIP_DESIGN)) != 0)
	{
		RACE_DESC *RDPtr;

		MeleeFlagship_setPreview (design);
		RDPtr = load_ship (SIS_SHIP_ID, FALSE);
		if (RDPtr != NULL)
		{
			cache[side].design = *design;
			cache[side].crew = RDPtr->ship_info.crew_level;
			cache[side].maxEnergy = RDPtr->ship_info.max_energy;
			cache[side].ch = RDPtr->characteristics;
			cache[side].valid = TRUE;
			free_ship (RDPtr, TRUE, FALSE);
		}
		MeleeFlagship_setPreview (NULL);
		if (RDPtr == NULL)
			return FALSE;
	}

	*crew = cache[side].crew;
	*maxEnergy = cache[side].maxEnergy;
	*ch = cache[side].ch;
	return TRUE;
}

// The flagship's weapons are whatever its design mounts.
static void
flagshipText (const SHIPCARD *card, const FLAGSHIP_DESIGN *d,
		SHIP_FACTS *facts)
{
	// Module slots of the four gun mounts (see InitWeaponSlots() in
	// uqm/ships/sis_ship/sis_ship.c), and how many barrels each has.
	static const struct { BYTE slot; BYTE barrels; const char *name; }
			mounts[] =
	{
		{ 15, 1, "NOSE" },
		{ 14, 2, "SPREAD" },
		{ 13, 2, "SIDES" },
		{ 0, 1, "TAIL" },
	};
	static const char *const gunNames[] =
	{
		"ION-BOLT GUNS", "FUSION BLASTERS", "HELLBORE CANNONS",
	};
	static char weaponText[2][120];
	static char specialText[2][100];
	SHIP_TEXT *text = &facts->text;
	char *wt = weaponText[card->side & 1];
	char *st = specialText[card->side & 1];
	COUNT i;
	COUNT barrels = 0, numMounts = 0, trackers = 0, defenses = 0;
	int best = 0, worst = 4;
	char where[40];

	where[0] = '\0';
	for (i = 0; i < sizeof mounts / sizeof mounts[0]; ++i)
	{
		const BYTE m = d->ModuleSlots[mounts[i].slot];
		int gun;

		if (m < GUN_WEAPON || m > CANNON_WEAPON)
			continue;
		gun = m - GUN_WEAPON + 1;
		if (gun > best)
			best = gun;
		if (gun < worst)
			worst = gun;
		barrels += mounts[i].barrels;
		if (numMounts++ != 0)
			strcat (where, ", ");
		strcat (where, mounts[i].name);
	}
	for (i = 0; i < NUM_MODULE_SLOTS; ++i)
	{
		if (d->ModuleSlots[i] == TRACKING_SYSTEM)
			++trackers;
		else if (d->ModuleSlots[i] == ANTIMISSILE_DEFENSE)
			++defenses;
	}

	switch (card->where)
	{
		case SHIPCARD_EDITOR:
			text->tagline = "THE PRECURSOR FLAGSHIP AS YOU FIT IT OUT. "
					"THE FIGURES FOLLOW YOUR CHANGES.";
			text->note = "UP/DOWN: THRUSTERS, JETS OR MODULES. LEFT/RIGHT: "
					"SLOT, OR WHICH MODULE. A: FIT OR EMPTY THE SLOT. "
					"B: SAVE AND LEAVE.";
			break;
		case SHIPCARD_CAMPAIGN:
			text->tagline = "THE PRECURSOR FLAGSHIP AS IT IS FITTED NOW.";
			text->note = "FUEL TANKS, STORAGE BAYS AND LANDERS MAKE NO "
					"DIFFERENCE IN A FIGHT.";
			break;
		default:
			text->tagline = "THE PRECURSOR FLAGSHIP, FITTED OUT IN THE "
					"FLAGSHIP EDITOR.";
			text->note = "TO CHANGE ITS DESIGN, TOUCH SUPER MELEE FLAGSHIP "
					"EDITOR ON THIS SCREEN AT THE MAIN MENU.";
			break;
	}
	text->weaponAt[0] = 50;
	text->weaponAt[1] = 6;
	text->specialAt[0] = 50;
	text->specialAt[1] = 55;

	if (best == 0)
	{
		text->weapon = "NO WEAPONS";
		text->weaponText = "NO GUN IS FITTED TO THE NOSE, SPREAD, SIDE OR "
				"TAIL MOUNT.";
		text->range = 0;
		text->damage = 0;
	}
	else
	{
		text->weapon = best == worst ? gunNames[best - 1] : "MIXED GUNS";
		snprintf (wt, sizeof weaponText[0], "%u BARREL%s: %s.%s",
				(unsigned) barrels, barrels == 1 ? "" : "S", where,
				trackers == 0 ? "" : " THE SHOTS HOME IN ON THE ENEMY.");
		text->weaponText = wt;
		// A bolt flies 12, 15 or 18 frames at 24 pixels a frame and does
		// 2, 4 or 6 damage, by the kind of gun.
		text->range = (BYTE) (3 + best);
		text->damage = toBar (best * 2 + (barrels > 2 ? 2 : 1));
	}

	if (defenses == 0)
	{
		text->special = "NO SPECIAL";
		text->specialText = "A POINT-DEFENSE LASER NEEDS AN ANTI-MISSILE "
				"MODULE.";
		text->specialCost = "";
	}
	else
	{
		text->special = "POINT-DEFENSE LASER";
		snprintf (st, sizeof specialText[0], "ZAPS MISSILES, FIGHTERS AND "
				"SHIPS THAT COME CLOSE. %u MODULE%s.", (unsigned) defenses,
				defenses == 1 ? "" : "S");
		text->specialText = st;
	}
}

// The ship of a species that is in play, if there is one.
static RACE_DESC *
raceDescInPlay (SPECIES_ID species)
{
	COUNT side;

	for (side = 0; side < NUM_PLAYERS; ++side)
	{
		HSTARSHIP hShip, hNextShip;

		for (hShip = GetHeadLink (&race_q[side]); hShip; hShip = hNextShip)
		{
			STARSHIP *StarShipPtr = LockStarShip (&race_q[side], hShip);
			RACE_DESC *RDPtr = StarShipPtr->RaceDescPtr;
			const BOOLEAN found = (StarShipPtr->SpeciesID == species
					&& RDPtr != NULL);

			hNextShip = _GetSuccLink (StarShipPtr);
			UnlockStarShip (&race_q[side], hShip);
			if (found)
				return RDPtr;
		}
	}
	return NULL;
}

// Collects what a card says about a ship. FALSE if the ship is unknown.
static BOOLEAN
getFacts (const SHIPCARD *card, SHIP_FACTS *facts)
{
	HMASTERSHIP hMaster;
	MASTER_SHIP_INFO *MasterPtr;
	CHARACTERISTIC_STUFF ch;
	STRING raceStrings;
	const SPECIES_ID species = (SPECIES_ID) card->species;

	memset (facts, 0, sizeof *facts);
	facts->showValue = TRUE;
	facts->showNumbers = TRUE;
	if (species == NO_ID || species >= NUM_SPECIES_ID)
		return FALSE;
	hMaster = FindMasterShip (species);
	if (hMaster == 0)
		return FALSE;

	MasterPtr = LockMasterShip (&master_q, hMaster);
	facts->picture = MasterPtr->ShipInfo.icons ?
			SetAbsFrameIndex (MasterPtr->ShipInfo.icons, 1) : 0;
	facts->crew = MasterPtr->ShipInfo.crew_level;
	facts->maxEnergy = MasterPtr->ShipInfo.max_energy;
	facts->cost = MasterPtr->ShipInfo.ship_cost;
	raceStrings = MasterPtr->ShipInfo.race_strings;
	ch = MasterPtr->Characteristics;
	UnlockMasterShip (&master_q, hMaster);

	if (species == SIS_SHIP_ID)
	{
		FLAGSHIP_DESIGN d;
		char name[SIS_NAME_SIZE + 1];

		cardDesign (card, &d);
		flagshipData (card->side, &d, &facts->crew, &facts->maxEnergy, &ch);
		flagshipText (card, &d, facts);
		facts->cost = MeleeFlagship_value (&d);  // what its parts add up to
		copyUpper (name, sizeof name, d.name);
		snprintf (facts->name, sizeof facts->name, "FLAGSHIP %s", name);
		if (card->where == SHIPCARD_CAMPAIGN)
		{	// The Super Melee value means nothing here.
			copyUpper (facts->captain, sizeof facts->captain,
					(const char *) GLOBAL_SIS (CommanderName));
			facts->showValue = FALSE;
		}
	}
	else
	{
		char race[40];
		char ship[40];

		facts->text = shipText[species];
		if (facts->text.weapon == NULL)
			return FALSE;  // Not a Super Melee ship.

		race[0] = ship[0] = '\0';
		if (raceStrings)
		{
			// Entry 3 is the kind of ship. Entry 0 is the race in full,
			// which is the one wanted unless it is the long form of a
			// name ("Ariloulaleelay", "Chmmr Hybrid"); entry 1 is the
			// race as the status panel has it, cut short for some
			// ("Androsyn", "ZoqFot").
			copyUpper (race, sizeof race, (const char *) GetStringAddress (
					SetAbsStringTableIndex (raceStrings, 0)));
			if (strlen (race) > 10 || strchr (race, ' ') != NULL)
				copyUpper (race, sizeof race,
						(const char *) GetStringAddress (
						SetAbsStringTableIndex (raceStrings, 1)));
			copyUpper (ship, sizeof ship, (const char *) GetStringAddress (
					SetAbsStringTableIndex (raceStrings, 3)));
			if (card->captain != 0)
				copyUpper (facts->captain, sizeof facts->captain,
						(const char *) GetStringAddress (
						SetAbsStringTableIndex (raceStrings,
						card->captain)));
		}
		snprintf (facts->name, sizeof facts->name, "%s %s", race, ship);
	}

	if (card->crew != 0)
		facts->crew = card->crew;
	barsFromData (facts->bars, facts->crew, facts->maxEnergy, &ch);
	facts->bars[BAR_RANGE] = toBar (facts->text.range);
	facts->bars[BAR_DAMAGE] = toBar (facts->text.damage);
	facts->weaponCost = ch.weapon_energy_cost;
	facts->specialCost = ch.special_energy_cost;
	return TRUE;
}

void
ShipCard_setDesign (SHIPCARD *card)
{
	FLAGSHIP_DESIGN d;
	const BYTE *p = (const BYTE *) &d;
	DWORD h = 2166136261u;
	size_t i;

	cardDesign (card, &d);
	for (i = 0; i < sizeof d; ++i)
		h = (h ^ p[i]) * 16777619u;
	card->design = h;
}

// Stamps "picture" enlarged "scale" times with its top left corner at
// (x, y) of "target", inside "clip". The picture is first drawn at its
// own size on a scratch frame cleared to a colour no ship uses; whatever
// is still that colour afterwards is not part of the picture. A status
// panel picture's painted-in shadow is repainted if "shadow"; with
// "fill", the picture is a silhouette in that colour.
static void
stampEnlarged (FRAME target, FRAME picture, COORD x, COORD y, int scale,
		const RECT *clip, BOOLEAN shadow, const Color *fill)
{
	CONTEXT oldContext;
	RECT fr;
	STAMP s;
	TFB_Image *srcImg, *dstImg;
	SDL_Surface *src, *dst;
	Uint32 key, mask, artShadow, printShadow;
	int w, h, sx, sy;
	int clipLeft, clipTop, clipRight, clipBottom;

	if (!initScratch () || !GetFrameRect (picture, &fr))
		return;
	w = fr.extent.width < SCRATCH_W ? fr.extent.width : SCRATCH_W;
	h = fr.extent.height < SCRATCH_H ? fr.extent.height : SCRATCH_H;

	srcImg = scratchFrame->image;
	dstImg = target->image;
	if (srcImg == NULL || dstImg == NULL)
		return;

	oldContext = SetContext (scratchContext);
	SetContextBackGroundColor (BUILD_COLOR_RGBA (0xFF, 0x00, 0xFF, 0xFF));
	ClearDrawable ();

	// Read the key back rather than work out how the colour was packed.
	LockMutex (srcImg->mutex);
	src = srcImg->NormalImg;
	if (src->format->BytesPerPixel != 4)
	{
		UnlockMutex (srcImg->mutex);
		SetContext (oldContext);
		return;
	}
	mask = src->format->Rmask | src->format->Gmask | src->format->Bmask;
	key = *(const Uint32 *) src->pixels & mask;
	UnlockMutex (srcImg->mutex);

	s.origin.x = -fr.corner.x;
	s.origin.y = -fr.corner.y;
	s.frame = picture;
	if (fill != NULL)
	{
		SetContextForeGroundColor (*fill);
		DrawFilledStamp (&s);
	}
	else
	{
		DrawStamp (&s);
	}
	SetContext (oldContext);

	LockMutex (srcImg->mutex);
	LockMutex (dstImg->mutex);
	src = srcImg->NormalImg;
	dst = dstImg->NormalImg;
	if (dst->format->BytesPerPixel == 4)
	{
		clipLeft = clip->corner.x > 0 ? clip->corner.x : 0;
		clipTop = clip->corner.y > 0 ? clip->corner.y : 0;
		clipRight = clip->corner.x + clip->extent.width;
		clipBottom = clip->corner.y + clip->extent.height;
		if (clipRight > dst->w)
			clipRight = dst->w;
		if (clipBottom > dst->h)
			clipBottom = dst->h;

		artShadow = SDL_MapRGB (src->format, ART_SHADOW_R, ART_SHADOW_G,
				ART_SHADOW_B) & mask;
		printShadow = SDL_MapRGB (dst->format, PRINT_SHADOW_R,
				PRINT_SHADOW_G, PRINT_SHADOW_B);

		for (sy = 0; sy < h; ++sy)
		{
			const Uint32 *sp = (const Uint32 *) ((const Uint8 *) src->pixels
					+ sy * src->pitch);

			for (sx = 0; sx < w; ++sx)
			{
				Uint32 pixel = sp[sx];
				int dx, dy;

				if ((pixel & mask) == key)
					continue;
				if (shadow && (pixel & mask) == artShadow)
					pixel = printShadow;

				for (dy = y + sy * scale; dy < y + (sy + 1) * scale; ++dy)
				{
					Uint32 *dp;

					if (dy < clipTop || dy >= clipBottom)
						continue;
					dp = (Uint32 *) ((Uint8 *) dst->pixels + dy * dst->pitch);
					for (dx = x + sx * scale; dx < x + (sx + 1) * scale;
							++dx)
					{
						if (dx >= clipLeft && dx < clipRight)
							dp[dx] = pixel;
					}
				}
			}
		}
		dstImg->dirty = TRUE;
	}
	UnlockMutex (dstImg->mutex);
	UnlockMutex (srcImg->mutex);
}

// The ship's picture on a sheet of squared paper. Sets the two points
// the callout lines go to.
static void
drawBlueprint (const RECT *box, const SHIP_FACTS *facts, int maxScale,
		FRAME target, POINT *weaponAt, POINT *specialAt)
{
#define GRID_PITCH 8
	RECT fr, inner;
	COORD c;
	int scale, sw, sh;
	COORD ox, oy;

	fillRect (box->corner.x, box->corner.y, box->extent.width,
			box->extent.height, PRINT_EDGE_COLOR);
	inner.corner.x = box->corner.x + 1;
	inner.corner.y = box->corner.y + 1;
	inner.extent.width = box->extent.width - 2;
	inner.extent.height = box->extent.height - 2;
	fillRect (inner.corner.x, inner.corner.y, inner.extent.width,
			inner.extent.height, PRINT_BACK_COLOR);
	for (c = GRID_PITCH - 1; c < inner.extent.width; c += GRID_PITCH)
		fillRect (inner.corner.x + c, inner.corner.y, 1,
				inner.extent.height, PRINT_GRID_COLOR);
	for (c = GRID_PITCH - 1; c < inner.extent.height; c += GRID_PITCH)
		fillRect (inner.corner.x, inner.corner.y + c, inner.extent.width,
				1, PRINT_GRID_COLOR);

	// Without a picture the lines go to the middle of the sheet.
	weaponAt->x = specialAt->x = box->corner.x + box->extent.width / 2;
	weaponAt->y = specialAt->y = box->corner.y + box->extent.height / 2;
	if (facts->picture == 0 || !GetFrameRect (facts->picture, &fr)
			|| fr.extent.width <= 0 || fr.extent.height <= 0)
		return;

	// As large as fits with a margin, in whole steps so that the pixels
	// stay square.
	scale = maxScale;
	while (scale > 1 && (fr.extent.width * scale > inner.extent.width - 6
			|| fr.extent.height * scale > inner.extent.height - 6))
		--scale;
	sw = fr.extent.width * scale;
	sh = fr.extent.height * scale;
	ox = inner.corner.x + (inner.extent.width - sw) / 2;
	oy = inner.corner.y + (inner.extent.height - sh) / 2;
	stampEnlarged (target, facts->picture, ox, oy, scale, &inner, TRUE,
			NULL);

	weaponAt->x = ox + sw * facts->text.weaponAt[0] / 100;
	weaponAt->y = oy + sh * facts->text.weaponAt[1] / 100;
	specialAt->x = ox + sw * facts->text.specialAt[0] / 100;
	specialAt->y = oy + sh * facts->text.specialAt[1] / 100;
}

// A callout line from a label at "from" (to the right of the picture) to
// a point on the picture: level at first, then at 45 degrees, as on the
// first game's diagrams.
static void
drawCallout (POINT from, POINT to)
{
	LINE l;
	const SIZE dx = from.x - to.x;
	const SIZE dy = to.y > from.y ? to.y - from.y : from.y - to.y;

	SetContextForeGroundColor (CALLOUT_LINE_COLOR);
	l.first = from;
	if (dx > dy)
	{
		l.second.x = to.x + dy;
		l.second.y = from.y;
		DrawLine (&l);
		l.first = l.second;
	}
	l.second = to;
	DrawLine (&l);

	fillRect (to.x - 1, to.y - 1, 3, 3, CALLOUT_COLOR);
}

// A gauge of BAR_SEGMENTS blocks, "value" of them lit.
static void
drawBar (COORD x, COORD y, BYTE value, SIZE segWidth, SIZE segHeight)
{
	COUNT i;

	for (i = 0; i < BAR_SEGMENTS; ++i)
		fillRect (x + i * (segWidth + 1), y, segWidth, segHeight,
				i < value ? BAR_ON_COLOR : BAR_OFF_COLOR);
}

// One row of the gauge block: name, gauge and, for crew and battery, the
// actual number.
static void
drawBarRow (COORD x, COORD y, COUNT which, const SHIP_FACTS *facts,
		SIZE labelWidth, SIZE segWidth, SIZE segHeight)
{
	char buf[12];
	const COORD barX = x + labelWidth;

	drawText (x, y + segHeight, ALIGN_LEFT, LABEL_COLOR, barNames[which]);
	drawBar (barX, y, facts->bars[which], segWidth, segHeight);
	if (facts->showNumbers && (which == BAR_CREW || which == BAR_BATTERY))
	{
		snprintf (buf, sizeof buf, "%u", (unsigned) (which == BAR_CREW ?
				facts->crew : facts->maxEnergy));
		drawText (barX + BAR_SEGMENTS * (segWidth + 1) + 2, y + segHeight,
				ALIGN_LEFT, VALUE_COLOR, buf);
	}
}

// The button a weapon is on, as a small key cap.
static void
drawButton (COORD x, COORD y, const char *letter, Color color)
{
	fillRect (x + 1, y, 5, 7, color);
	fillRect (x, y + 1, 7, 5, color);
	drawText (x + 2, y + 6, ALIGN_LEFT, BLACK_COLOR, letter);
}

// One weapon: its button, name and what it does, with the callout line.
// Returns the y the next block can start at.
static COORD
drawWeapon (COORD x, COORD y, SIZE width, const char *button, Color color,
		const char *name, const char *text, COUNT maxLines, SIZE leading,
		POINT at, int cost, const char *costText)
{
	POINT from;
	char buf[16];

	from.x = x - 3;
	from.y = y + 3;
	drawCallout (from, at);

	drawButton (x, y, button, color);
	drawText (x + 10, y + 6, ALIGN_LEFT, CALLOUT_COLOR, name);
	if (cost >= 0)
	{	// What a shot takes out of the battery.
		if (costText == NULL)
		{
			if (cost == 0)
				snprintf (buf, sizeof buf, "FREE");
			else
				snprintf (buf, sizeof buf, "-%d BATT", cost);
			costText = buf;
		}
		drawText (x + width, y + 6, ALIGN_RIGHT, DIM_TEXT_COLOR, costText);
	}
	return drawWrapped (x, y + 8 + leading - 1, width, maxLines, leading,
			ALIGN_LEFT, BODY_TEXT_COLOR, text) - (leading - 1) + 4;
}

static void
drawTitleBar (const RECT *area, SIZE height)
{
	fillRect (area->corner.x, area->corner.y, area->extent.width, height,
			TITLE_BACK_COLOR);
	fillRect (area->corner.x, area->corner.y + height - 1,
			area->extent.width, 1, TITLE_EDGE_COLOR);
}

// The whole bottom screen for one ship.
static void
drawFullCard (const SHIP_FACTS *facts, const RECT *area, FRAME target)
{
#define FULL_TITLE_HEIGHT   15
#define FULL_PRINT_X        4
#define FULL_PRINT_Y        40
#define FULL_PRINT_WIDTH    122
#define FULL_PRINT_HEIGHT   138
#define FULL_TEXT_X         136
#define FULL_TEXT_WIDTH     180
#define FULL_BARS_Y         186
	const COORD ax = area->corner.x;
	const COORD ay = area->corner.y;
	RECT box;
	POINT weaponAt, specialAt;
	char buf[56];
	COORD y;
	COUNT i;

	drawTitleBar (area, FULL_TITLE_HEIGHT);
	SetContextFont (StarConFont);
	drawText (ax + area->extent.width / 2, ay + 11, ALIGN_CENTER,
			TITLE_TEXT_COLOR, facts->name);
	SetContextFont (TinyFont);
	if (facts->showValue)
		snprintf (buf, sizeof buf, "VALUE %u", (unsigned) facts->cost);
	else if (facts->captain[0] != '\0')
		snprintf (buf, sizeof buf, "CAPT. %s", facts->captain);
	else
		buf[0] = '\0';
	// On the left: the NOTES tab (notebook.h) has the right-hand corner.
	drawText (ax + 4, ay + 10, ALIGN_LEFT, TITLE_SIDE_COLOR, buf);

	drawWrapped (ax + area->extent.width / 2, ay + 25,
			area->extent.width - 16, 2, 8, ALIGN_CENTER, TAGLINE_COLOR,
			facts->text.tagline);

	box.corner.x = ax + FULL_PRINT_X;
	box.corner.y = ay + FULL_PRINT_Y;
	box.extent.width = FULL_PRINT_WIDTH;
	box.extent.height = FULL_PRINT_HEIGHT;
	drawBlueprint (&box, facts, 3, target, &weaponAt, &specialAt);

	y = ay + FULL_PRINT_Y + 2;
	y = drawWeapon (ax + FULL_TEXT_X, y, FULL_TEXT_WIDTH, "A",
			A_BUTTON_COLOR, facts->text.weapon, facts->text.weaponText,
			4, 8, weaponAt, facts->weaponCost, NULL);
	y = drawWeapon (ax + FULL_TEXT_X, y + 6, FULL_TEXT_WIDTH, "B",
			B_BUTTON_COLOR, facts->text.special, facts->text.specialText,
			4, 8, specialAt, facts->specialCost, facts->text.specialCost);
	if (facts->text.note)
		drawWrapped (ax + FULL_TEXT_X, y + 6 + 7, FULL_TEXT_WIDTH, 4, 8,
				ALIGN_LEFT, NOTE_TEXT_COLOR, facts->text.note);

	// The gauges: two columns of four, read down the left then the right.
	for (i = 0; i < NUM_BARS; ++i)
		drawBarRow (ax + (i < NUM_BARS / 2 ? 4 : 164),
				ay + FULL_BARS_Y + (i % (NUM_BARS / 2)) * 13, i, facts,
				36, 11, 7);
}

// Half of the bottom screen, for one of the two ships in a battle.
static void
drawHalfCard (const SHIPCARD *card, const SHIP_FACTS *facts,
		const RECT *area, FRAME target)
{
#define HALF_TITLE_HEIGHT   12
#define HALF_PRINT_X        2
#define HALF_PRINT_Y        14
#define HALF_PRINT_WIDTH    92
#define HALF_TEXT_X         102
#define HALF_TEXT_WIDTH     120
#define HALF_BARS_X         228
	const COORD ax = area->corner.x;
	const COORD ay = area->corner.y;
	RECT box;
	POINT weaponAt, specialAt;
	char buf[48];
	COORD y;
	int specialLines;
	COUNT i;

	drawTitleBar (area, HALF_TITLE_HEIGHT);
	SetContextFont (StarConFont);
	drawText (ax + 4, ay + 9, ALIGN_LEFT, TITLE_TEXT_COLOR, facts->name);
	SetContextFont (TinyFont);
	if (card->preview)
		snprintf (buf, sizeof buf, "NEXT SHIP?");
	else if (facts->captain[0] != '\0')
		snprintf (buf, sizeof buf, "CAPT. %s", facts->captain);
	else
		buf[0] = '\0';
	// Clear of the NOTES tab (notebook.h) in the screen's corner.
	drawText ((ay <= NOTES_TAB_Y + NOTES_TAB_H
				&& ax + area->extent.width > NOTES_TAB_X ?
				NOTES_TAB_X : ax + area->extent.width) - 4,
			ay + 8, ALIGN_RIGHT, TITLE_SIDE_COLOR, buf);

	box.corner.x = ax + HALF_PRINT_X;
	box.corner.y = ay + HALF_PRINT_Y;
	box.extent.width = HALF_PRINT_WIDTH;
	box.extent.height = area->extent.height - HALF_PRINT_Y - 2;
	drawBlueprint (&box, facts, 2, target, &weaponAt, &specialAt);

	y = ay + HALF_PRINT_Y + 1;
	y = drawWeapon (ax + HALF_TEXT_X, y, HALF_TEXT_WIDTH, "A",
			A_BUTTON_COLOR, facts->text.weapon, facts->text.weaponText,
			6, 7, weaponAt, -1, NULL);
	// The special's text gets the lines left above the card's bottom edge
	// (its first line's baseline is 14 below the top of its heading; see
	// drawWeapon()). The texts in shipText[] are chosen to fit.
	specialLines = (ay + area->extent.height - 3 - (y + 3 + 14)) / 7 + 1;
	drawWeapon (ax + HALF_TEXT_X, y + 3, HALF_TEXT_WIDTH, "B",
			B_BUTTON_COLOR, facts->text.special, facts->text.specialText,
			specialLines > 6 ? 6 : specialLines < 1 ? 1 : specialLines, 7,
			specialAt, -1, NULL);

	for (i = 0; i < NUM_BARS; ++i)
		drawBarRow (ax + HALF_BARS_X, ay + HALF_PRINT_Y + 2 + i * 11, i,
				facts, 35, 4, 6);
	if (facts->showValue)
	{
		snprintf (buf, sizeof buf, "VALUE %u", (unsigned) facts->cost);
		drawText (ax + area->extent.width - 3,
				ay + area->extent.height - 4, ALIGN_RIGHT,
				TITLE_SIDE_COLOR, buf);
	}
}

// A card with no ship on it: a line or two of text.
static void
drawEmptyCard (const RECT *area, const char *title, const char *hint)
{
	const COORD mid = area->corner.x + area->extent.width / 2;
	const COORD y = area->corner.y + area->extent.height / 2;
	RECT box;

	box.corner.x = area->corner.x + 2;
	box.corner.y = area->corner.y + 2;
	box.extent.width = area->extent.width - 4;
	box.extent.height = area->extent.height - 4;
	fillRect (box.corner.x, box.corner.y, box.extent.width,
			box.extent.height, PRINT_EDGE_COLOR);
	fillRect (box.corner.x + 1, box.corner.y + 1, box.extent.width - 2,
			box.extent.height - 2, PRINT_BACK_COLOR);

	SetContextFont (StarConFont);
	drawText (mid, y, ALIGN_CENTER, TITLE_TEXT_COLOR, title);
	SetContextFont (TinyFont);
	if (hint)
		drawText (mid, y + 14, ALIGN_CENTER, TAGLINE_COLOR, hint);
}

void
ShipCard_draw (const SHIPCARD *card, const RECT *area, BOOLEAN full,
		FRAME target)
{
	static SHIP_FACTS facts;
			// Too large for the game thread's stack to be comfortable.
	RECT r = *area;

	SetContextForeGroundColor (CARD_BACK_COLOR);
	DrawFilledRectangle (&r);

	if (card->kind == SHIPCARD_CHOOSING)
	{
		drawEmptyCard (area, "CHOOSING THE NEXT SHIP",
				"HIGHLIGHT A SHIP TO SEE IT HERE");
		return;
	}
	if (card->kind != SHIPCARD_SHIP)
	{
		drawEmptyCard (area, "NO SHIP IN PLAY", NULL);
		return;
	}
	if (!getFacts (card, &facts))
	{
		drawEmptyCard (area, "UNKNOWN SHIP", NULL);
		return;
	}

	if (full)
		drawFullCard (&facts, area, target);
	else
		drawHalfCard (card, &facts, area, target);
}

int
ShipCard_samatraGenerators (void)
{
	RACE_DESC *RDPtr = raceDescInPlay (SA_MATRA_ID);

	if (RDPtr == NULL)
		return -1;
	// lastbat.c keeps its count of generators left in this field.
	return RDPtr->characteristics.max_thrust;
}

int
ShipCard_samatraGeneratorFrames (BYTE *frames, int max)
{
	RACE_DESC *RDPtr = raceDescInPlay (SA_MATRA_ID);
	DRAWABLE pictures[NUM_VIEWS];
	HELEMENT hElement, hNext;
	int i, n = 0;

	if (RDPtr == NULL)
		return 0;
	// A generator is an element showing one of the Sa-Matra's "special"
	// pictures (lastbat.c), at whatever zoom; frames 0-9 are its spin,
	// the rest its explosion.
	for (i = 0; i < NUM_VIEWS; ++i)
		pictures[i] = RDPtr->ship_data.special[i] ?
				GetFrameParentDrawable (RDPtr->ship_data.special[i]) : 0;
	for (hElement = GetHeadElement (); hElement != 0 && n < max;
			hElement = hNext)
	{
		ELEMENT *ElementPtr;
		DRAWABLE d;

		LockElement (hElement, &ElementPtr);
		hNext = GetSuccElement (ElementPtr);
		d = ElementPtr->current.image.frame ?
				GetFrameParentDrawable (ElementPtr->current.image.frame) : 0;
		if (d != 0)
		{
			for (i = 0; i < NUM_VIEWS; ++i)
				if (d == pictures[i])
					break;
			if (i < NUM_VIEWS)
			{
				const COUNT f = GetFrameIndex (
						ElementPtr->current.image.frame);
				if (f < 10)
					frames[n++] = (BYTE) f;
			}
		}
		UnlockElement (hElement);
	}
	return n;
}

// The generators in a row of cells, under the Sa-Matra; the lost ones
// in this colour.
#define GEN_CELL_W  38
#define GEN_ROW_Y   195
#define BOSS_DEAD_COLOR  BUILD_COLOR_RGBA (0x38, 0x1C, 0x1C, 0xFF)

void
ShipCard_drawBoss (const RECT *area, COUNT left, FRAME target)
{
#define BOSS_TITLE_BACK  BUILD_COLOR_RGBA (0x58, 0x00, 0x00, 0xFF)
#define BOSS_TITLE_EDGE  BUILD_COLOR_RGBA (0xD0, 0x20, 0x10, 0xFF)
#define BOSS_TITLE_TEXT  BUILD_COLOR_RGBA (0xFC, 0xE0, 0x40, 0xFF)
#define BOSS_SIDE_TEXT   BUILD_COLOR_RGBA (0xFC, 0x80, 0x60, 0xFF)
#define BOSS_BODY_TEXT   BUILD_COLOR_RGBA (0xC8, 0xC8, 0xC8, 0xFF)
	RACE_DESC *RDPtr = raceDescInPlay (SA_MATRA_ID);
	const COORD ax = area->corner.x;
	const COORD ay = area->corner.y;
	const SIZE w = area->extent.width;
	char buf[64];

	if (left > SAMATRA_GENERATORS)
		left = SAMATRA_GENERATORS;

	fillRect (ax, ay, w, 15, BOSS_TITLE_BACK);
	fillRect (ax, ay + 14, w, 1, BOSS_TITLE_EDGE);
	SetContextFont (StarConFont);
	drawText (ax + w / 2, ay + 11, ALIGN_CENTER, BOSS_TITLE_TEXT, "SA-MATRA");
	SetContextFont (TinyFont);
	// Both on the left: the NOTES tab (notebook.h) has the right-hand
	// corner.
	drawText (ax + 4, ay + 6, ALIGN_LEFT, BOSS_SIDE_TEXT, "THE LAST BATTLE");
	drawText (ax + 4, ay + 13, ALIGN_LEFT, BOSS_SIDE_TEXT,
			"UR-QUAN BATTLE PLATFORM");

	// The Sa-Matra, its medium battle picture doubled: the large one is
	// only a silhouette, for hit-testing.
	if (RDPtr != NULL && RDPtr->ship_data.ship[1] != 0)
	{
		const FRAME body = SetAbsFrameIndex (RDPtr->ship_data.ship[1], 0);
		RECT fr;

		if (GetFrameRect (body, &fr))
			stampEnlarged (target, body,
					ax + (w - fr.extent.width * 2) / 2,
					ay + 17 + (148 - fr.extent.height * 2) / 2, 2, area,
					FALSE, NULL);
	}

	snprintf (buf, sizeof buf, "SHIELD GENERATORS LEFT: %u OF %u",
			(unsigned) left, (unsigned) SAMATRA_GENERATORS);
	drawText (ax + w / 2, ay + 175, ALIGN_CENTER, BOSS_TITLE_TEXT, buf);

	drawWrapped (ax + w / 2, ay + 223, w - 16, 2, 8, ALIGN_CENTER,
			left ? BOSS_BODY_TEXT : BOSS_TITLE_TEXT, left ?
			"WHILE ANY GENERATOR IS LEFT, THE FORCE FIELD DAMAGES WHAT "
			"TOUCHES IT, AND COMETS AND SENTINELS KEEP COMING." :
			"ALL THE GENERATORS ARE DESTROYED: THE FORCE FIELD IS DOWN.");
}

void
ShipCard_bossGeneratorRows (const RECT *area, COORD *top, COORD *bottom)
{
	RACE_DESC *RDPtr = raceDescInPlay (SA_MATRA_ID);
	SIZE tallest = 0;
	COUNT i;

	// A generator picture h tall is drawn doubled from GEN_ROW_Y - h.
	if (RDPtr != NULL && RDPtr->ship_data.special[1] != 0)
	{
		for (i = 0; i < 10; ++i)
		{
			RECT fr;
			if (GetFrameRect (SetAbsFrameIndex (
					RDPtr->ship_data.special[1], i), &fr)
					&& fr.extent.height > tallest)
				tallest = fr.extent.height;
		}
	}
	*top = area->corner.y + GEN_ROW_Y - tallest;
	*bottom = area->corner.y + GEN_ROW_Y + tallest;
	if (*top < area->corner.y)
		*top = area->corner.y;
	if (*bottom > area->corner.y + area->extent.height)
		*bottom = area->corner.y + area->extent.height;
	if (*bottom < *top)
		*bottom = *top;
}

void
ShipCard_drawBossGenerators (const RECT *area, COUNT left,
		const BYTE *frames, FRAME target)
{
	RACE_DESC *RDPtr = raceDescInPlay (SA_MATRA_ID);
	const COORD ay = area->corner.y;
	const COORD rowX = area->corner.x
			+ (area->extent.width - SAMATRA_GENERATORS * GEN_CELL_W) / 2;
	const Color dead = BOSS_DEAD_COLOR;
	COUNT i;

	if (left > SAMATRA_GENERATORS)
		left = SAMATRA_GENERATORS;
	if (RDPtr == NULL || RDPtr->ship_data.special[1] == 0)
		return;
	// The medium generator picture, doubled like the Sa-Matra: the live
	// ones each at the point of their spin the battle shows, the lost
	// ones still and dark.
	for (i = 0; i < SAMATRA_GENERATORS; ++i)
	{
		const FRAME generator = SetAbsFrameIndex (
				RDPtr->ship_data.special[1],
				(i < left && frames != NULL) ? frames[i] % 10 : 0);
		RECT fr;

		if (GetFrameRect (generator, &fr))
			stampEnlarged (target, generator,
					rowX + i * GEN_CELL_W
					+ (GEN_CELL_W - fr.extent.width * 2) / 2,
					ay + GEN_ROW_Y - fr.extent.height, 2, area,
					FALSE, i < left ? NULL : &dead);
	}
}
