/* Ship cards for the Nintendo 3DS bottom screen (see shipcard.c). */

#ifndef UQM3DS_SHIPCARD_H_
#define UQM3DS_SHIPCARD_H_

#include "libs/compiler.h"
#include "libs/gfxlib.h"

enum
{
	SHIPCARD_NONE,
			// Nothing to show for this side.
	SHIPCARD_SHIP,
			// A ship.
	SHIPCARD_CHOOSING,
			// The side is picking its next ship and has none highlighted.
};

/* Where a card is shown. That decides which design a flagship card
 * shows and what is said about it. */
enum
{
	SHIPCARD_MELEE,
			// Super Melee: the design of the card's side.
	SHIPCARD_EDITOR,
			// The Super Melee flagship editor: the design being edited.
	SHIPCARD_CAMPAIGN,
			// The campaign: the player's own flagship.
};

/* What a card shows. Two of these that compare equal with memcmp() draw
 * the same picture, so fill every field (and clear the struct first). */
typedef struct
{
	BYTE kind;
			// One of the SHIPCARD_ kinds.
	BYTE species;
			// SPECIES_ID of the ship.
	BYTE side;
			// The side of the battle (in Super Melee, whose flagship
			// design a flagship card shows).
	BYTE captain;
			// Index of the captain's name in the race strings; 0 if the
			// ship has no captain yet (it is not in a battle).
	BYTE preview;
			// The ship is only highlighted in a ship picker.
	BYTE where;
			// One of the SHIPCARD_ places.
	BYTE pad[2];
	COUNT crew;
			// The crew to show; 0 for the ship's standard crew.
	COUNT pad2;
	DWORD design;
			// Flagship only: changes whenever its design does.
} SHIPCARD;

/* Fills in the "design" field for a flagship card ("where" and "side"
 * must be set). */
void ShipCard_setDesign (SHIPCARD *card);

/* Draws a card into the rectangle given, in the current context, which
 * must be drawing to "target". Two layouts: a full-screen one (320x240)
 * with every detail, and a half-screen one (320x120) for when both sides
 * of a battle are shown. Game thread only. */
void ShipCard_draw (const SHIPCARD *card, const RECT *area, BOOLEAN full,
		FRAME target);

/* The Sa-Matra, in the last battle of the campaign: the shield generators
 * it puts out (MAX_GENERATORS in uqm/ships/lastbat/lastbat.c), and how
 * many of them are left; -1 if it is not in play. It puts them out on
 * its first frame, and has none before that. */
#define SAMATRA_GENERATORS 8
int ShipCard_samatraGenerators (void);

/* The last battle's screen, drawn over whatever is in the rectangle (a
 * full screen): the Sa-Matra and the texts, all but the generators, which
 * ShipCard_drawBossGenerators() draws. Game thread only. */
void ShipCard_drawBoss (const RECT *area, COUNT generatorsLeft,
		FRAME target);

/* The rows of the rectangle given to ShipCard_drawBoss() that the
 * generators are drawn in: from *top up to (not including) *bottom. */
void ShipCard_bossGeneratorRows (const RECT *area, COORD *top,
		COORD *bottom);

/* The Sa-Matra's generators in a row, over the screen ShipCard_drawBoss()
 * drew: the ones left spinning ("frames", from
 * ShipCard_samatraGeneratorFrames(); may be NULL) and the lost ones dark.
 * Only they change while the battle goes on, so only they are drawn again
 * (bottom.c). Game thread only. */
void ShipCard_drawBossGenerators (const RECT *area, COUNT generatorsLeft,
		const BYTE *frames, FRAME target);

/* Where in its spin each of the Sa-Matra's generators is: the frame (0-9)
 * the battle shows now (a damaged generator turns slower), for up to
 * "max" of them. Returns how many. Game thread only. */
int ShipCard_samatraGeneratorFrames (BYTE *frames, int max);

#endif  /* UQM3DS_SHIPCARD_H_ */
