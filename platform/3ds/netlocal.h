/* Local wireless play for Super Melee (see netlocal.c).
 *
 * Only plain C types here, so that this can be included from UQM's code
 * and from the libctru side alike. */

#ifndef UQM3DS_NETLOCAL_H_
#define UQM3DS_NETLOCAL_H_

#include <stddef.h>

/* ---- Finding and making local wireless games --------------------------
 *
 * Local wireless takes the Wi-Fi hardware away from the access point, so
 * ordinary sockets stop working until UQM3DS_Local_Shutdown(). */

typedef struct
{
	char name[24];
			/* The host's user name. */
	unsigned char flagshipRules;
	unsigned char full;
			/* Somebody has joined it already. */
} UQM3DS_LocalGame;

/* Starts the local wireless service and a background search for games.
 * Returns 0, or -1 if local wireless is not available (e.g. wireless is
 * switched off). */
int UQM3DS_Local_Start (void);

/* The games the search has found so far (at most max); returns how many.
 * The index of a game in this list is what UQM3DS_Local_Join() takes, and
 * stays valid until the next call. */
int UQM3DS_Local_GetGames (UQM3DS_LocalGame *games, int max);

/* Opens a game of our own for one player to join. 0 or -1. */
int UQM3DS_Local_Host (const char *userName, int flagshipRules);

/* Joins game number index of the last UQM3DS_Local_GetGames(). 0 or -1.
 * Takes a second or so. */
int UQM3DS_Local_Join (int index);

/* Ends the game or the search and gives the Wi-Fi hardware back. */
void UQM3DS_Local_Shutdown (void);

/* ---- The connection ----------------------------------------------------
 *
 * Local wireless delivers single packets and may lose them; UQM's network
 * code wants what TCP gives it, an ordered stream of bytes. This is a
 * minimal reliable stream on top of the packets. There is one stream at
 * most. It is not thread-safe: the game thread only. */

/* Debug builds: a stream over UDP on the Wi-Fi network instead, so that
 * the stream code and its hookup to UQM can be exercised in an emulator,
 * which has no local wireless. host: wait on udpPort; else send to
 * address:udpPort. 0 or -1. */
int UQM3DS_Stream_OpenUdp (int host, const char *address, int udpPort);

#define UQM3DS_STREAM_READABLE  1
		/* Data is waiting, or the other side is gone (a read says). */
#define UQM3DS_STREAM_WRITABLE  2
#define UQM3DS_STREAM_CONNECTED 4
		/* The other side has been heard from. */
#define UQM3DS_STREAM_OPEN      8
#define UQM3DS_STREAM_CLOSED    16
		/* The other side closed the stream, went silent, or (when
		 * joining) never answered. */

/* Sends and receives what is due and returns the state of the stream as
 * a combination of the flags above. Call it often. */
int UQM3DS_Stream_Poll (void);

/* Waits up to ms milliseconds, or less: over local wireless, until a
 * packet comes in (the poll just before must have found none waiting).
 * For waiting on the stream in short steps, so that whatever comes in is
 * seen at once. */
void UQM3DS_Stream_Wait (int ms);

/* Like send() and recv() on a non-blocking socket: the number of bytes
 * taken or delivered, -1 with errno EWOULDBLOCK when nothing can be done
 * now, -1 with ECONNRESET or ENOTCONN on failure; a read returns 0 once
 * the other side has closed and everything has been read. */
int UQM3DS_Stream_Send (const void *buf, int len);
int UQM3DS_Stream_Recv (void *buf, int len);

/* Tells the other side and forgets the stream. The local wireless game,
 * if any, stays up until UQM3DS_Local_Shutdown(). */
void UQM3DS_Stream_Close (void);

#endif  /* UQM3DS_NETLOCAL_H_ */
