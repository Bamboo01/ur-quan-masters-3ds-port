/* The network game dialog of Super Melee on the 3DS.
 *
 * Upstream's dialog asks for a host name and a port, which is no fun to
 * type with a D-pad. This one finds games instead:
 *
 *  - On the Wi-Fi network: a console that hosts a game announces it with
 *    a small UDP broadcast once a second for as long as it waits for its
 *    opponent; the dialog lists what it hears. The game itself is then
 *    upstream's TCP network play, so by the original rules a PC can still
 *    join by address (it just does not see the announcements).
 *
 *  - Over local wireless: see netlocal.c. The system offers one or the
 *    other at a time: local wireless takes the Wi-Fi hardware away from
 *    the access point, so the dialog has a switch for which to use.
 *
 * It also chooses the rules (see netoptions.h) and the input delay, and
 * leaves upstream's dialog reachable for typing an address.
 *
 * Game thread only.
 */

#include "lobby.h"
#include "netlocal.h"
#include "uqm3ds.h"

#include "uqm/cnctdlg.h"
#include "uqm/colors.h"
#include "uqm/controls.h"
#include "uqm/globdata.h"
#include "uqm/setup.h"
#include "uqm/units.h"
#include "uqm/supermelee/netplay/netmelee.h"
#include "uqm/supermelee/netplay/netoptions.h"
#include "libs/gfxlib.h"
#include "libs/graphics/widgets.h"
#include "libs/log.h"
#include "libs/timelib.h"

#include <arpa/inet.h>
#include <errno.h>
#include <fcntl.h>
#include <netinet/in.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/socket.h>
#include <unistd.h>

#define GAME_PORT        "21837"
		// Upstream's default port for the game itself.
#define ANNOUNCE_PORT    21838
#define ANNOUNCE_VERSION 1
#define ANNOUNCE_SIZE    32
		// "UQM3", version, rules, port (2, big-endian), name (24)
#define ANNOUNCE_EVERY   ONE_SECOND
#define GAME_EXPIRES     (ONE_SECOND * 7 / 2)
#define TEST_STREAM_PORT 21840

enum
{
	LINK_WIFI,
	LINK_LOCAL,
#ifdef UQM3DS_DEBUG_TOOLS
	LINK_TEST,
			// The local wireless stream code, run over UDP on this
			// machine, for emulators (which have no local wireless).
#endif
	NUM_LINKS
};

#define MAX_GAMES 6

typedef struct
{
	char name[24];
	char address[24];
	char port[8];
	BOOLEAN flagshipRules;
	BOOLEAN full;
	int localIndex;
	TimeCount seen;
} LOBBY_GAME;

enum
{
	ITEM_LINK,
	ITEM_RULES,
	ITEM_DELAY,
	ITEM_HOST,
	ITEM_GAME,
			// One per game found.
	ITEM_ADDRESS,
	ITEM_CANCEL,
};

typedef struct lobby_state
{
	BOOLEAN (*InputFunc) (struct lobby_state *pInputState);

	int side;
	BOOLEAN initialized;
	BOOLEAN done;
	BOOLEAN confirmed;
	BOOLEAN typeAddress;
	int link;
	int cursor;
	const char *status;
			// One line at the bottom of the box.
	TimeCount nextTime;
	TimeCount nextRefresh;

	LOBBY_GAME games[MAX_GAMES];
	int numGames;
} LOBBY_STATE;

// The Wi-Fi announcements.
static int listenFd = -1;
static int announceFd = -1;
static BOOLEAN announcing;
static BOOLEAN announceSawConnection;
static int announceSide;
static TimeCount nextAnnounce;

// The address of the game being joined; netplayOptions points here.
static char joinAddress[24];
static char joinPort[8];


static int
openUdp (int bindPort)
{
	int fd = socket (AF_INET, SOCK_DGRAM, 0);
	int on = 1;

	if (fd < 0)
		return -1;
	fcntl (fd, F_SETFL, fcntl (fd, F_GETFL, 0) | O_NONBLOCK);
	setsockopt (fd, SOL_SOCKET, SO_REUSEADDR, &on, sizeof on);
	if (bindPort)
	{
		struct sockaddr_in addr;
		memset (&addr, 0, sizeof addr);
		addr.sin_family = AF_INET;
		addr.sin_port = htons (bindPort);
		addr.sin_addr.s_addr = htonl (INADDR_ANY);
		if (bind (fd, (struct sockaddr *) &addr, sizeof addr) != 0)
		{
			close (fd);
			return -1;
		}
	}
	return fd;
}

static void
closeFd (int *fd)
{
	if (*fd >= 0)
		close (*fd);
	*fd = -1;
}

static void
stopAnnouncing (void)
{
	announcing = FALSE;
	closeFd (&announceFd);
}

static void
sendAnnouncement (void)
{
	unsigned char packet[ANNOUNCE_SIZE];
	struct sockaddr_in to;
	unsigned int subnet;
	const int port = atoi (netplayOptions.peer[announceSide].port);

	if (announceFd < 0)
		announceFd = openUdp (0);
	if (announceFd < 0)
		return;

	memset (packet, 0, sizeof packet);
	memcpy (packet, "UQM3", 4);
	packet[4] = ANNOUNCE_VERSION;
	packet[5] = netplayOptions.flagshipRules ? 1 : 0;
	packet[6] = (unsigned char) (port >> 8);
	packet[7] = (unsigned char) port;
	UQM3DS_GetUserName ((char *) packet + 8, 24);

	memset (&to, 0, sizeof to);
	to.sin_family = AF_INET;
	to.sin_port = htons (ANNOUNCE_PORT);
	to.sin_addr.s_addr = htonl (INADDR_BROADCAST);
	sendto (announceFd, packet, sizeof packet, 0,
			(struct sockaddr *) &to, sizeof to);
	// Some access points only pass the subnet's own broadcast address.
	subnet = UQM3DS_GetBroadcastAddress ();
	if (subnet != 0 && subnet != to.sin_addr.s_addr)
	{
		to.sin_addr.s_addr = subnet;
		sendto (announceFd, packet, sizeof packet, 0,
				(struct sockaddr *) &to, sizeof to);
	}
#ifdef UQM3DS_DEBUG_TOOLS
	// Two emulators on one PC.
	to.sin_addr.s_addr = htonl (INADDR_LOOPBACK);
	sendto (announceFd, packet, sizeof packet, 0,
			(struct sockaddr *) &to, sizeof to);
#endif
}

// Called from the network code's polling (NetManager_process), which
// runs on every frame of the Super Melee screens: keeps a hosted Wi-Fi
// game announced until someone has connected or the host gave up.
void
Lobby3DS_pump (void)
{
	NetConnection *conn;
	TimeCount now;

	if (!announcing)
		return;

	conn = netConnections[announceSide];
	if (conn != NULL)
		announceSawConnection = TRUE;
	if ((conn == NULL && announceSawConnection)
			|| (conn != NULL && NetConnection_isConnected (conn)))
	{
		stopAnnouncing ();
		return;
	}

	now = GetTimeCounter ();
	if (now >= nextAnnounce)
	{
		nextAnnounce = now + ANNOUNCE_EVERY;
		sendAnnouncement ();
	}
}

static void
startLink (LOBBY_STATE *ls)
{
	ls->numGames = 0;
	ls->status = NULL;
	switch (ls->link)
	{
		case LINK_WIFI:
			listenFd = openUdp (ANNOUNCE_PORT);
			if (listenFd < 0)
				ls->status = "NO WI-FI NETWORK";
			break;
		case LINK_LOCAL:
			if (UQM3DS_Local_Start () != 0)
				ls->status = "LOCAL WIRELESS IS NOT AVAILABLE";
			break;
		default:
			break;
	}
}

static void
stopLink (LOBBY_STATE *ls)
{
	closeFd (&listenFd);
	if (ls->link == LINK_LOCAL)
		UQM3DS_Local_Shutdown ();
}

static void
refreshGames (LOBBY_STATE *ls)
{
	const TimeCount now = GetTimeCounter ();
	int i, n;

	if (ls->link == LINK_LOCAL)
	{
		UQM3DS_LocalGame local[MAX_GAMES];
		n = UQM3DS_Local_GetGames (local, MAX_GAMES);
		for (i = 0; i < n; i++)
		{
			LOBBY_GAME *g = &ls->games[i];
			memset (g, 0, sizeof *g);
			// Both are 24 bytes; g->name keeps its terminator.
			memcpy (g->name, local[i].name, sizeof g->name - 1);
			g->flagshipRules = local[i].flagshipRules;
			g->full = local[i].full;
			g->localIndex = i;
		}
		ls->numGames = n;
		return;
	}

#ifdef UQM3DS_DEBUG_TOOLS
	if (ls->link == LINK_TEST)
	{
		LOBBY_GAME *g = &ls->games[0];
		memset (g, 0, sizeof *g);
		strcpy (g->name, "UDP TEST");
		strcpy (g->address, "127.0.0.1");
		g->flagshipRules = netplayOptions.flagshipRules;
		ls->numGames = 1;
		return;
	}
#endif

	// Wi-Fi: take in the announcements, forget games gone quiet.
	if (listenFd < 0)
	{	// Not connected a moment ago (e.g. just back from local
		// wireless); maybe now.
		listenFd = openUdp (ANNOUNCE_PORT);
		ls->status = listenFd < 0 ? "NO WI-FI NETWORK" : NULL;
	}
	while (listenFd >= 0)
	{
		unsigned char packet[ANNOUNCE_SIZE + 8];
		struct sockaddr_in from;
		socklen_t fromLen = sizeof from;
		LOBBY_GAME *g = NULL;
		char address[24];
		int size = recvfrom (listenFd, packet, sizeof packet, 0,
				(struct sockaddr *) &from, &fromLen);

		if (size <= 0)
			break;
		if (size != ANNOUNCE_SIZE || memcmp (packet, "UQM3", 4) != 0
				|| packet[4] != ANNOUNCE_VERSION)
			continue;

		snprintf (address, sizeof address, "%s", inet_ntoa (from.sin_addr));
		for (i = 0; i < ls->numGames; i++)
		{
			if (strcmp (ls->games[i].address, address) == 0)
				g = &ls->games[i];
		}
		if (g == NULL)
		{
			if (ls->numGames == MAX_GAMES)
				continue;
			g = &ls->games[ls->numGames++];
		}
		memset (g, 0, sizeof *g);
		strcpy (g->address, address);
		snprintf (g->port, sizeof g->port, "%u",
				(unsigned) ((packet[6] << 8) | packet[7]));
		memcpy (g->name, packet + 8, sizeof g->name - 1);
		g->flagshipRules = packet[5] != 0;
		g->seen = now;
	}
	for (i = 0, n = 0; i < ls->numGames; i++)
	{
		if (now - ls->games[i].seen < GAME_EXPIRES)
			ls->games[n++] = ls->games[i];
	}
	ls->numGames = n;
}

// The items of the dialog, top to bottom. Returns how many; item i is
// kinds[i], and for ITEM_GAME games[i] is the number of the game.
static int
listItems (const LOBBY_STATE *ls, int kinds[], int games[])
{
	int n = 0;
	int i;

	kinds[n++] = ITEM_LINK;
	kinds[n++] = ITEM_RULES;
	kinds[n++] = ITEM_DELAY;
	kinds[n++] = ITEM_HOST;
	for (i = 0; i < ls->numGames; i++)
	{
		kinds[n] = ITEM_GAME;
		games[n++] = i;
	}
	if (ls->link == LINK_WIFI)
		kinds[n++] = ITEM_ADDRESS;
	kinds[n++] = ITEM_CANCEL;
	return n;
}
#define MAX_ITEMS (6 + MAX_GAMES)

static void
drawLobby (const LOBBY_STATE *ls)
{
#define BOX_WIDTH    300
#define LINE_HEIGHT  12
	static const char *const linkNames[] =
	{
		"WI-FI NETWORK",
		"LOCAL WIRELESS",
		"TEST: LOCAL STREAM OVER UDP",
	};
	int kinds[MAX_ITEMS], games[MAX_ITEMS];
	const int numItems = listItems (ls, kinds, games);
	char buf[96];
	RECT r;
	TEXT t;
	FONT oldFont;
	Color oldColor;
	int i;

	r.extent.width = BOX_WIDTH;
	r.extent.height = 30 + (4 + MAX_GAMES + 2) * LINE_HEIGHT + 14;
	r.corner.x = (SCREEN_WIDTH - r.extent.width) >> 1;
	r.corner.y = (SCREEN_HEIGHT - r.extent.height) >> 1;

	BatchGraphics ();
	oldFont = SetContextFont (StarConFont);
	oldColor = SetContextForeGroundColor (BLACK_COLOR);
	DrawShadowedBox (&r, SHADOWBOX_BACKGROUND_COLOR,
			SHADOWBOX_DARK_COLOR, SHADOWBOX_MEDIUM_COLOR);

	t.align = ALIGN_CENTER;
	t.baseline.x = SCREEN_WIDTH >> 1;
	t.baseline.y = r.corner.y + 14;
	t.pStr = "NETWORK GAME";
	t.CharCount = (COUNT)~0;
	SetContextForeGroundColor (MENU_TEXT_COLOR);
	font_DrawText (&t);

	t.baseline.y += 6;
	for (i = 0; i < numItems; i++)
	{
		switch (kinds[i])
		{
			case ITEM_LINK:
				snprintf (buf, sizeof buf, "PLAY OVER:  < %s >",
						linkNames[ls->link]);
				break;
			case ITEM_RULES:
				snprintf (buf, sizeof buf, "RULES:  < %s >",
						netplayOptions.flagshipRules ?
						"WITH FLAGSHIPS (3DS ONLY)" :
						"ORIGINAL (PC CAN JOIN)");
				break;
			case ITEM_DELAY:
				snprintf (buf, sizeof buf, "NET DELAY:  < %u >",
						(unsigned) netplayOptions.inputDelay);
				break;
			case ITEM_HOST:
				snprintf (buf, sizeof buf, "HOST A GAME");
				break;
			case ITEM_GAME:
			{
				const LOBBY_GAME *g = &ls->games[games[i]];
				snprintf (buf, sizeof buf, "JOIN %s (%s)%s", g->name,
						g->flagshipRules ? "FLAGSHIPS" : "ORIGINAL",
						g->full ? " - FULL" : "");
				break;
			}
			case ITEM_ADDRESS:
				snprintf (buf, sizeof buf, "ENTER AN ADDRESS...");
				break;
			default:
				snprintf (buf, sizeof buf, "CANCEL");
				break;
		}
		t.baseline.y += LINE_HEIGHT;
		t.pStr = buf;
		SetContextForeGroundColor (i == ls->cursor ?
				MENU_HIGHLIGHT_COLOR : MENU_TEXT_COLOR);
		font_DrawText (&t);
	}

	SetContextFont (TinyFont);
	t.baseline.y = r.corner.y + r.extent.height - 6;
	t.pStr = ls->status ? ls->status :
			(ls->numGames ? "" : "LOOKING FOR GAMES...");
	SetContextForeGroundColor (MENU_TEXT_COLOR);
	font_DrawText (&t);

	SetContextFont (oldFont);
	SetContextForeGroundColor (oldColor);
	UnbatchGraphics ();
}

static void
hostGame (LOBBY_STATE *ls)
{
	NetplayPeerOptions *peer = &netplayOptions.peer[ls->side];

	peer->isServer = TRUE;
	peer->port = GAME_PORT;
	netplayOptions.localWireless = FALSE;

	switch (ls->link)
	{
		case LINK_WIFI:
			announcing = TRUE;
			announceSawConnection = FALSE;
			announceSide = ls->side;
			nextAnnounce = 0;
			break;
		case LINK_LOCAL:
		{
			char name[24];
			UQM3DS_GetUserName (name, sizeof name);
			if (UQM3DS_Local_Host (name, netplayOptions.flagshipRules) != 0)
			{
				ls->status = "COULD NOT START A LOCAL WIRELESS GAME";
				return;
			}
			netplayOptions.localWireless = TRUE;
			break;
		}
		default:
			if (UQM3DS_Stream_OpenUdp (TRUE, NULL, TEST_STREAM_PORT) != 0)
			{
				ls->status = "COULD NOT OPEN THE TEST STREAM";
				return;
			}
			netplayOptions.localWireless = TRUE;
			break;
	}
	ls->confirmed = TRUE;
	ls->done = TRUE;
}

static void
joinGame (LOBBY_STATE *ls, const LOBBY_GAME *g)
{
	NetplayPeerOptions *peer = &netplayOptions.peer[ls->side];

	if (g->full)
	{
		ls->status = "THAT GAME ALREADY HAS TWO PLAYERS";
		return;
	}

	peer->isServer = FALSE;
	netplayOptions.localWireless = FALSE;
	switch (ls->link)
	{
		case LINK_WIFI:
			strcpy (joinAddress, g->address);
			strcpy (joinPort, g->port);
			peer->host = joinAddress;
			peer->port = joinPort;
			break;
		case LINK_LOCAL:
			ls->status = "JOINING...";
			drawLobby (ls);
			if (UQM3DS_Local_Join (g->localIndex) != 0)
			{
				ls->status = "COULD NOT JOIN THAT GAME";
				return;
			}
			netplayOptions.localWireless = TRUE;
			break;
		default:
			if (UQM3DS_Stream_OpenUdp (FALSE, g->address,
					TEST_STREAM_PORT) != 0)
			{
				ls->status = "COULD NOT OPEN THE TEST STREAM";
				return;
			}
			netplayOptions.localWireless = TRUE;
			break;
	}
	// The host decides the rules.
	netplayOptions.flagshipRules = g->flagshipRules;
	ls->confirmed = TRUE;
	ls->done = TRUE;
}

static BOOLEAN
doLobby (LOBBY_STATE *ls)
{
	int kinds[MAX_ITEMS], games[MAX_ITEMS];
	int numItems;
	BOOLEAN changed = FALSE;
	const int dir = PulsedInputState.menu[KEY_MENU_RIGHT] ? 1 :
			(PulsedInputState.menu[KEY_MENU_LEFT] ? -1 : 0);

	// Cancel any presses of the Pause key.
	GamePaused = FALSE;

	if (GLOBAL (CurrentActivity) & CHECK_ABORT)
		return FALSE;

	if (!ls->initialized)
	{
		ls->initialized = TRUE;
		ls->nextTime = GetTimeCounter ();
		startLink (ls);
		changed = TRUE;
	}

	if (GetTimeCounter () >= ls->nextRefresh)
	{
		const int before = ls->numGames;
		ls->nextRefresh = GetTimeCounter () + ONE_SECOND / 4;
		refreshGames (ls);
		// Redrawn on every refresh: a name or "full" may have changed.
		changed = changed || before != ls->numGames || ls->numGames > 0;
	}

	numItems = listItems (ls, kinds, games);
	if (ls->cursor >= numItems)
	{
		ls->cursor = numItems - 1;
		changed = TRUE;
	}

	if (PulsedInputState.menu[KEY_MENU_UP])
	{
		ls->cursor = (ls->cursor + numItems - 1) % numItems;
		changed = TRUE;
	}
	else if (PulsedInputState.menu[KEY_MENU_DOWN])
	{
		ls->cursor = (ls->cursor + 1) % numItems;
		changed = TRUE;
	}
	else if (PulsedInputState.menu[KEY_MENU_CANCEL])
	{
		ls->done = TRUE;
	}
	else if (dir != 0
			|| (PulsedInputState.menu[KEY_MENU_SELECT]
			&& kinds[ls->cursor] <= ITEM_DELAY))
	{	// The three settings: left and right change them, A steps on.
		const int step = dir ? dir : 1;
		switch (kinds[ls->cursor])
		{
			case ITEM_LINK:
				stopLink (ls);
				ls->link = (ls->link + NUM_LINKS + step) % NUM_LINKS;
				startLink (ls);
				break;
			case ITEM_RULES:
				netplayOptions.flagshipRules =
						!netplayOptions.flagshipRules;
				break;
			case ITEM_DELAY:
				netplayOptions.inputDelay =
						(netplayOptions.inputDelay + 10 + step) % 10;
				break;
			default:
				break;
		}
		changed = TRUE;
	}
	else if (PulsedInputState.menu[KEY_MENU_SELECT])
	{
		ls->status = NULL;
		switch (kinds[ls->cursor])
		{
			case ITEM_HOST:
				hostGame (ls);
				break;
			case ITEM_GAME:
				joinGame (ls, &ls->games[games[ls->cursor]]);
				break;
			case ITEM_ADDRESS:
				ls->typeAddress = TRUE;
				ls->done = TRUE;
				break;
			default:
				ls->done = TRUE;
				break;
		}
		changed = TRUE;
	}

	if (ls->done)
		return FALSE;
	if (changed)
		drawLobby (ls);

	SleepThreadUntil (ls->nextTime + ONE_SECOND / 20);
	ls->nextTime = GetTimeCounter ();
	return TRUE;
}

BOOLEAN
Lobby3DS_connectDialog (int side)
{
	LOBBY_STATE ls;

	memset (&ls, 0, sizeof ls);
	ls.InputFunc = doLobby;
	ls.side = side;
	// Start from the kind of game played last.
	ls.link = netplayOptions.localWireless ? LINK_LOCAL : LINK_WIFI;
	netplayOptions.localWireless = FALSE;
	stopAnnouncing ();

	SetDefaultMenuRepeatDelay ();
	DoInput (&ls, TRUE);

	closeFd (&listenFd);
	if (ls.link == LINK_LOCAL && !ls.confirmed)
		UQM3DS_Local_Shutdown ();

	if (ls.typeAddress)
	{
		netplayOptions.localWireless = FALSE;
		return MeleeConnectDialogManual (side);
	}
	return ls.confirmed;
}
