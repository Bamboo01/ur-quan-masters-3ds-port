/* The network game dialog of Super Melee on the 3DS (see lobby.c). */

#ifndef UQM3DS_LOBBY_H_
#define UQM3DS_LOBBY_H_

#include "libs/compiler.h"

/* Lets the player host a game or pick one to join, over Wi-Fi or local
 * wireless, and fills in netplayOptions for player number side to match.
 * Returns FALSE if the player backed out. Takes the place of upstream's
 * MeleeConnectDialog(), which it can still open for typing an address. */
BOOLEAN Lobby3DS_connectDialog (int side);

/* Keeps a hosted Wi-Fi game announced; called from the network polling. */
void Lobby3DS_pump (void);

#endif  /* UQM3DS_LOBBY_H_ */
