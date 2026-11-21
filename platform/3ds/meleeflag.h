/* The flagship as a Super Melee ship (see meleeflag.c). */

#ifndef UQM3DS_MELEEFLAG_H_
#define UQM3DS_MELEEFLAG_H_

#include "libs/compiler.h"
#include "libs/gfxlib.h"
#include "uqm/sis.h"

/* What a Super Melee flagship is made of: the same slot arrays the
 * campaign keeps for the real one. */
typedef struct
{
	BYTE ModuleSlots[NUM_MODULE_SLOTS];
	BYTE DriveSlots[NUM_DRIVE_SLOTS];
	BYTE JetSlots[NUM_JET_SLOTS];
	char name[SIS_NAME_SIZE];
} FLAGSHIP_DESIGN;

/* What a design is worth in Super Melee: its hull, 2 points, and its
 * parts at what they cost at the Starbase or from the Melnorme, a point
 * for every 1,000 RU (a thruster or a turning jet half a point; modules
 * that do nothing in battle nothing). The default design comes to 30, a
 * flagship loaded with Hellbore cannons and tracking to around 70. Each
 * side's flagship has its own value: in a network game the designs are
 * exchanged on connecting, so both sides count the same totals. */
COUNT MeleeFlagship_value (const FLAGSHIP_DESIGN *design);

/* The value of a side's flagship (meleeFlagship[side]). */
COUNT MeleeFlagship_sideValue (COUNT side);

/* In uqm/master.c: puts "cost" on the flagship's entry in the list of
 * ships, which what has no side (team files, the ship list) goes by: the
 * player's own design's value. */
void Master3DS_setFlagshipCost (COUNT cost);

/* In supermelee/melee.c: counts both fleets' values again with each
 * side's flagship value, and shows them if the Super Melee screen is up.
 * Does nothing outside Super Melee. */
void Melee3DS_refreshFleetValues (void);

/* The flagship of each side of the battle. Without a network game both
 * are the local player's own design; in one, the opponent's side holds
 * the design received from them. */
extern FLAGSHIP_DESIGN meleeFlagship[2];

/* True while the outfitting screen is being used as the flagship editor
 * (it must not offer to save or load a campaign then). */
extern BOOLEAN meleeFlagshipEditing;

/* Whether fleets may contain the flagship right now. Not in a network
 * game played by the original rules, which stock UQM on a PC can join. */
BOOLEAN Melee3DS_flagshipAllowed (void);

/* Empties every fleet slot that holds the flagship (on connecting for a
 * game by the original rules). Both are in supermelee/melee.c. */
struct melee_state;
void Melee3DS_removeFlagships (struct melee_state *pMS);

/* Loads the player's design from flagship.cfg in the config dir into both
 * sides, or a default one if there is none (or it is invalid). */
void MeleeFlagship_load (void);

/* The local player's own design, as saved. */
const FLAGSHIP_DESIGN *MeleeFlagship_getOwn (void);

/* Replaces the design for one side; FALSE (and no change) if it is not a
 * valid one. Used for what the other side of a network game sends. */
BOOLEAN MeleeFlagship_set (COUNT side, const FLAGSHIP_DESIGN *design);

/* Puts the local player's own design back on both sides. */
void MeleeFlagship_resetToOwn (void);

/* init_sis() asks for the design of the ship being loaded; the code that
 * spawns a ship says whose it is just before. MeleeFlagship_getLoading()
 * returns NULL when the campaign's own flagship (GLOBAL_SIS) is to be
 * built, i.e. outside Super Melee with no preview set (below). */
void MeleeFlagship_setLoadingSide (COUNT side);
const FLAGSHIP_DESIGN *MeleeFlagship_getLoading (void);

/* A design to build instead, to learn how it would fight without a
 * battle (the ship cards on the bottom screen): while one is set,
 * init_sis() builds it whatever the game is doing, by Super Melee's crew
 * rules (every pod full, no captain), and nothing is reported back to
 * the campaign when it is freed. NULL to stop. Game thread only. */
void MeleeFlagship_setPreview (const FLAGSHIP_DESIGN *design);
BOOLEAN MeleeFlagship_previewing (void);

/* The campaign's flagship (GLOBAL_SIS) as a design. In the editor, that
 * is the design being edited. */
void MeleeFlagship_fromSIS (FLAGSHIP_DESIGN *design);

/* Icons for the Super Melee screens, put together from the flagship's
 * battle sprites: the two-frame "icons" (small icon, status picture) and
 * "melee icons" (fleet box picture, small picture) every other ship has
 * as ready-made art. NULL if the graphics cannot be loaded. */
FRAME MeleeFlagship_makeIcons (void);
FRAME MeleeFlagship_makeMeleeIcons (void);

/* The flagship editor: the starbase's outfitting screen with every module
 * for sale and money to burn. To be called where no game is running (the
 * main menu). Saves the result. */
void MeleeFlagship_edit (void);

#endif  /* UQM3DS_MELEEFLAG_H_ */
