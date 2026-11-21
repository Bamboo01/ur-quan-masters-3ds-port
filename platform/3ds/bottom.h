/* Nintendo 3DS bottom screen for The Ur-Quan Masters (see bottom.c). */

#ifndef UQM3DS_BOTTOM_H_
#define UQM3DS_BOTTOM_H_

/* Redraws the bottom-screen picture if what it shows has changed, and
 * handles taps on it. Called from the game's input loop (DoInput), so on
 * the game thread, many times a second; cheap when nothing changed. */
void UQM3DS_BottomUpdate (void);

/* Copies the picture to the LCD if it changed. Main thread, once per pass
 * of the main loop; returns at once when there is nothing new. */
void UQM3DS_BottomPresent (void);

/* Tells the bottom screen whether a campaign game is running, i.e.
 * whether the flagship's state (fuel, crew, position...) means anything.
 * Game thread. */
void UQM3DS_BottomSetCampaign (int active);

/* Called on every pass of the main menu's input loop. Shows a "flagship
 * editor" button on the bottom screen while the main menu is up, and
 * returns 1 once when it has been touched. Game thread. */
int UQM3DS_BottomMainMenu (void);

/* Super Melee menus: which ship the status panel on the top screen is
 * showing (a MeleeShip, i.e. an index in the master ship list), and which
 * side's fleet it is in. The bottom screen shows that ship's card.
 * UQM3DS_MELEE_NO_SHIP when the panel shows no ship (an empty slot, the
 * team name); UQM3DS_MELEE_LEFT when Super Melee is left. Game thread. */
#define UQM3DS_MELEE_NO_SHIP  (-1)
#define UQM3DS_MELEE_LEFT     (-2)
void UQM3DS_BottomMeleeShip (int meleeShip, int side);

/* In a battle (Super Melee or campaign), while a side picks its next
 * ship: the species (SPECIES_ID) of the ship under its cursor, 0 if there
 * is none there, or UQM3DS_PICK_DONE once the picking is over; and that
 * ship's crew, 0 for its standard crew. Game thread. */
#define UQM3DS_PICK_DONE  (-1)
void UQM3DS_BottomPick (int side, int species, int crew);

/* The outfitting screen (at the starbase, or as the Super Melee flagship
 * editor) is up (1) or has closed (0). While it is up the bottom screen
 * shows the flagship's card, which follows the design as it changes.
 * Game thread. */
void UQM3DS_BottomOutfitting (int active);

/* Called on every frame of flight, in a solar system or in HyperSpace /
 * QuasiSpace. While it keeps being called, L and R zoom the bottom
 * screen's star map, and a star picked on it by touch can be made the
 * auto-pilot's destination. Game thread. */
void UQM3DS_BottomFlying (void);

/* The game asks for text (1) or no longer does (0): the bottom screen
 * shows a keyboard meanwhile. Game thread. */
void UQM3DS_BottomKeyboard (int up);

/* Which add-ons the game loaded at startup, for the controls card: each 1
 * if loaded, -1 if switched on in Setup but not found, 0 if switched off.
 * Called from LoadKernel() (uqm/setup.c). */
void UQM3DS_BottomNoteAddons (int voice, int music3do, int remix);

#endif  /* UQM3DS_BOTTOM_H_ */
