/* Local wireless play for Super Melee.
 *
 * Two parts:
 *
 *  - The local wireless service ("UDS") itself: opening a game other
 *    consoles can find, searching for such games, joining one. A game is
 *    a UDS network with room for two; its application data says it is
 *    UQM and which rules it is played by.
 *
 *  - A reliable byte stream on top of single packets, because that is
 *    what UQM's network code is written for and UDS does not provide it.
 *    libs/network/socket/socket_bsd.c presents the stream to UQM as one
 *    more socket.
 *
 * This file only includes libc and libctru headers (not UQM's).
 */

#include <3ds.h>
#include <arpa/inet.h>
#include <errno.h>
#include <fcntl.h>
#include <malloc.h>
#include <netinet/in.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/socket.h>
#include <unistd.h>

#include "netlocal.h"

/* ======================================================================
 * Packet transports
 * ====================================================================== */

typedef struct
{
	/* Sends one packet; best effort. */
	void (*send) (const void *buf, int len);
	/* Receives one packet into buf; returns its length, 0 if none. */
	int (*recv) (void *buf, int max);
	void (*close) (void);
} Transport;

/* ---- UDS ------------------------------------------------------------- */

/* Identifies UQM's games among everything else on the air. */
#define UDS_COMM_ID       0x55514D33  /* "UQM3" */
#define UDS_DATA_CHANNEL  1
#define UDS_SHAREDMEM     0x3000
#define UDS_SCANBUF_SIZE  0x4000
/* Not a secret: it only has to be the same on both consoles. */
static const char udsPassphrase[] = "The Ur-Quan Masters Super Melee";

/* The application data of a game. */
typedef struct
{
	u8 magic[4];  /* "UQM3" */
	u8 version;
	u8 flagshipRules;
	u8 padding[2];
} UdsAppData;
#define UDS_APPDATA_VERSION 1

static bool udsUp;
		/* udsInit() succeeded. */
static bool udsInNetwork;
static bool udsIsHost;
static udsBindContext udsBind_;

/* The search runs on its own thread, as one scan blocks for a while. */
#define MAX_FOUND 8
typedef struct
{
	udsNetworkStruct network;
	UQM3DS_LocalGame game;
} FoundGame;
static LightLock foundLock;
static FoundGame found[MAX_FOUND];
static int numFound;
static FoundGame listed[MAX_FOUND];
		/* What UQM3DS_Local_GetGames() last handed out. */
static int numListed;
static Thread scanThread;
static volatile bool scanStop;

static void
scanThreadFunc (void *arg)
{
	void *buf = malloc (UDS_SCANBUF_SIZE);
	(void) arg;

	while (buf != NULL && !scanStop)
	{
		udsNetworkScanInfo *networks = NULL;
		size_t total = 0;
		FoundGame fresh[MAX_FOUND];
		int numFresh = 0;
		size_t i;

		memset (buf, 0, UDS_SCANBUF_SIZE);
		if (R_SUCCEEDED (udsScanBeacons (buf, UDS_SCANBUF_SIZE, &networks,
				&total, UDS_COMM_ID, 0, NULL, false)))
		{
			for (i = 0; i < total && numFresh < MAX_FOUND; i++)
			{
				UdsAppData app;
				size_t appSize = 0;
				FoundGame *f = &fresh[numFresh];

				if (R_FAILED (udsGetNetworkStructApplicationData (
						&networks[i].network, &app, sizeof app, &appSize))
						|| appSize != sizeof app
						|| memcmp (app.magic, "UQM3", 4) != 0
						|| app.version != UDS_APPDATA_VERSION)
					continue;

				memset (f, 0, sizeof *f);
				f->network = networks[i].network;
				f->game.flagshipRules = app.flagshipRules != 0;
				f->game.full = networks[i].network.total_nodes >= 2;
				if (R_FAILED (udsGetNodeInfoUsername (&networks[i].nodes[0],
						f->game.name)))
					strcpy (f->game.name, "?");
				f->game.name[sizeof f->game.name - 1] = '\0';
				numFresh++;
			}
			free (networks);

			LightLock_Lock (&foundLock);
			memcpy (found, fresh, sizeof found);
			numFound = numFresh;
			LightLock_Unlock (&foundLock);
		}
		else
		{
			svcSleepThread (500 * 1000000LL);
		}
	}
	free (buf);
}

static void
stopScan (void)
{
	if (scanThread == NULL)
		return;
	scanStop = true;
	threadJoin (scanThread, U64_MAX);
	threadFree (scanThread);
	scanThread = NULL;
}

int
UQM3DS_Local_Start (void)
{
	s32 prio = 0x30;

	if (!udsUp)
	{
		Result rc = udsInit (UDS_SHAREDMEM, NULL);
		if (R_FAILED (rc))
		{
			fprintf (stderr, "[3ds] local wireless: udsInit failed "
					"(0x%08lx)\n", (unsigned long) rc);
			return -1;
		}
		udsUp = true;
		LightLock_Init (&foundLock);
	}

	if (scanThread == NULL && !udsInNetwork)
	{
		numFound = 0;
		scanStop = false;
		svcGetThreadPriority (&prio, CUR_THREAD_HANDLE);
		/* A little below the game's own priority. */
		scanThread = threadCreate (scanThreadFunc, NULL, 0x4000, prio + 1,
				-2, false);
	}
	return 0;
}

int
UQM3DS_Local_GetGames (UQM3DS_LocalGame *games, int max)
{
	int i;

	if (!udsUp)
		return 0;
	LightLock_Lock (&foundLock);
	memcpy (listed, found, sizeof listed);
	numListed = numFound;
	LightLock_Unlock (&foundLock);

	for (i = 0; i < numListed && i < max; i++)
		games[i] = listed[i].game;
	return i;
}

static void udsTransportSend (const void *buf, int len);
static int udsTransportRecv (void *buf, int max);
static void udsTransportClose (void);
static const Transport udsTransport =
		{ udsTransportSend, udsTransportRecv, udsTransportClose };
static void streamOpen (const Transport *transport, bool waitForever);

int
UQM3DS_Local_Host (const char *userName, int flagshipRules)
{
	udsNetworkStruct network;
	UdsAppData app;
	Result rc;

	(void) userName;  /* UDS announces the console's own user name. */
	if (UQM3DS_Local_Start () != 0)
		return -1;
	stopScan ();
	if (udsInNetwork)
		return -1;

	/* Two nodes: the host and one player. */
	udsGenerateDefaultNetworkStruct (&network, UDS_COMM_ID, 0, 2);
	rc = udsCreateNetwork (&network, udsPassphrase, sizeof udsPassphrase,
			&udsBind_, UDS_DATA_CHANNEL, UDS_DEFAULT_RECVBUFSIZE);
	if (R_FAILED (rc))
	{
		fprintf (stderr, "[3ds] local wireless: udsCreateNetwork failed "
				"(0x%08lx)\n", (unsigned long) rc);
		return -1;
	}

	memset (&app, 0, sizeof app);
	memcpy (app.magic, "UQM3", 4);
	app.version = UDS_APPDATA_VERSION;
	app.flagshipRules = flagshipRules != 0;
	rc = udsSetApplicationData (&app, sizeof app);
	if (R_FAILED (rc))
	{
		udsDestroyNetwork ();
		udsUnbind (&udsBind_);
		return -1;
	}

	udsInNetwork = true;
	udsIsHost = true;
	streamOpen (&udsTransport, true);
	return 0;
}

int
UQM3DS_Local_Join (int index)
{
	Result rc = -1;
	int attempt;

	if (!udsUp || udsInNetwork || index < 0 || index >= numListed)
		return -1;
	stopScan ();

	for (attempt = 0; attempt < 5 && R_FAILED (rc); attempt++)
	{
		rc = udsConnectNetwork (&listed[index].network, udsPassphrase,
				sizeof udsPassphrase, &udsBind_,
				UDS_BROADCAST_NETWORKNODEID, UDSCONTYPE_Client,
				UDS_DATA_CHANNEL, UDS_DEFAULT_RECVBUFSIZE);
	}
	if (R_FAILED (rc))
	{
		fprintf (stderr, "[3ds] local wireless: udsConnectNetwork failed "
				"(0x%08lx)\n", (unsigned long) rc);
		return -1;
	}

	udsInNetwork = true;
	udsIsHost = false;
	streamOpen (&udsTransport, false);
	return 0;
}

void
UQM3DS_Local_Shutdown (void)
{
	UQM3DS_Stream_Close ();
	if (!udsUp)
		return;
	stopScan ();
	udsTransportClose ();
	udsExit ();
	udsUp = false;
}

static void
udsTransportSend (const void *buf, int len)
{
	if (udsInNetwork)
		udsSendTo (UDS_BROADCAST_NETWORKNODEID, UDS_DATA_CHANNEL,
				UDS_SENDFLAG_Default, buf, len);
}

static int
udsTransportRecv (void *buf, int max)
{
	size_t actual = 0;
	u16 from = 0;

	if (!udsInNetwork || R_FAILED (udsPullPacket (&udsBind_, buf, max,
			&actual, &from)))
		return 0;
	return (int) actual;
}

static void
udsTransportClose (void)
{
	if (!udsInNetwork)
		return;
	if (udsIsHost)
		udsDestroyNetwork ();
	else
		udsDisconnectNetwork ();
	udsUnbind (&udsBind_);
	udsInNetwork = false;
}

/* ---- UDP (debug builds) ----------------------------------------------- */

#ifdef UQM3DS_DEBUG_TOOLS
static int udpFd = -1;
static struct sockaddr_in udpPeer;
static bool udpPeerKnown;

/* A bad radio, simulated: /3ds/uqm/netsim.txt, read when a test stream
 * opens, may hold "drop <percent>", "lag <ms>" and "jitter <ms>" (one a
 * line). Sent packets are then lost at random, or held back for lag ms
 * plus up to jitter ms more (which also puts some out of order). */
#define SIM_MAX_HELD 256
#define HEADER_SIZE_FOR_SIM 1100
		/* at least a stream packet: header and the largest payload */
#define UQM3DS_SIM_FILE "/3ds/uqm/netsim.txt"
typedef struct
{
	u64 due;
	int len;
	u8 data[HEADER_SIZE_FOR_SIM];
} SimPacket;
static int simDrop, simLag, simJitter;
static SimPacket *simHeld;
static int simNumHeld;

static void
simLoad (void)
{
	FILE *f = fopen (UQM3DS_SIM_FILE, "r");
	char word[16];
	int value;

	simDrop = simLag = simJitter = 0;
	if (f == NULL)
		return;
	while (fscanf (f, "%15s %d", word, &value) == 2)
	{
		if (strcmp (word, "drop") == 0)
			simDrop = value;
		else if (strcmp (word, "lag") == 0)
			simLag = value;
		else if (strcmp (word, "jitter") == 0)
			simJitter = value;
	}
	fclose (f);
	fprintf (stderr, "[3ds] test stream: simulating %d%% loss, %d ms lag, "
			"%d ms jitter\n", simDrop, simLag, simJitter);
	if ((simLag || simJitter) && simHeld == NULL)
		simHeld = malloc (SIM_MAX_HELD * sizeof *simHeld);
}

static void
udpSendNow (const void *buf, int len)
{
	if (udpFd >= 0 && udpPeerKnown)
		sendto (udpFd, buf, len, 0, (struct sockaddr *) &udpPeer,
				sizeof udpPeer);
}

/* Sends what is held back and due. */
static void
simFlush (void)
{
	const u64 now = osGetTime ();
	int i = 0;

	while (i < simNumHeld)
	{
		if (simHeld[i].due <= now)
		{
			udpSendNow (simHeld[i].data, simHeld[i].len);
			simHeld[i] = simHeld[--simNumHeld];
		}
		else
			i++;
	}
}

static void
udpTransportSend (const void *buf, int len)
{
	if (simDrop > 0 && rand () % 100 < simDrop)
		return;
	if (simHeld != NULL && (simLag || simJitter))
	{
		SimPacket *p;

		simFlush ();
		if (simNumHeld == SIM_MAX_HELD || len > (int) sizeof p->data)
			return;  /* a full queue drops, like a real one */
		p = &simHeld[simNumHeld++];
		p->due = osGetTime () + simLag
				+ (simJitter ? rand () % (simJitter + 1) : 0);
		p->len = len;
		memcpy (p->data, buf, len);
		return;
	}
	udpSendNow (buf, len);
}

static int
udpTransportRecv (void *buf, int max)
{
	struct sockaddr_in from;
	socklen_t fromLen = sizeof from;
	int n;

	if (udpFd < 0)
		return 0;
	if (simNumHeld > 0)
		simFlush ();
	n = recvfrom (udpFd, buf, max, 0, (struct sockaddr *) &from, &fromLen);
	if (n <= 0)
		return 0;
	if (!udpPeerKnown)
	{	/* The host learns who to answer from the first packet. */
		udpPeer = from;
		udpPeerKnown = true;
	}
	return n;
}

static void
udpTransportClose (void)
{
	if (udpFd >= 0)
		close (udpFd);
	udpFd = -1;
	udpPeerKnown = false;
}

static const Transport udpTransport =
		{ udpTransportSend, udpTransportRecv, udpTransportClose };

int
UQM3DS_Stream_OpenUdp (int host, const char *address, int udpPort)
{
	struct sockaddr_in addr;

	UQM3DS_Stream_Close ();
	simLoad ();
	simNumHeld = 0;
	udpFd = socket (AF_INET, SOCK_DGRAM, 0);
	if (udpFd < 0)
		return -1;
	fcntl (udpFd, F_SETFL, fcntl (udpFd, F_GETFL, 0) | O_NONBLOCK);

	memset (&addr, 0, sizeof addr);
	addr.sin_family = AF_INET;
	addr.sin_port = htons (udpPort);
	if (host)
	{
		addr.sin_addr.s_addr = htonl (INADDR_ANY);
		if (bind (udpFd, (struct sockaddr *) &addr, sizeof addr) != 0)
		{
			udpTransportClose ();
			return -1;
		}
	}
	else
	{
		if (inet_aton (address, &addr.sin_addr) == 0)
		{
			udpTransportClose ();
			return -1;
		}
		udpPeer = addr;
		udpPeerKnown = true;
	}
	streamOpen (&udpTransport, host != 0);
	return 0;
}
#else
int
UQM3DS_Stream_OpenUdp (int host, const char *address, int udpPort)
{
	(void) host;
	(void) address;
	(void) udpPort;
	return -1;
}
#endif  /* UQM3DS_DEBUG_TOOLS */

/* ======================================================================
 * The reliable stream
 *
 * Positions in each direction are byte offsets from the start of the
 * stream, as in TCP. Every packet carries the offset of the next byte its
 * sender expects, which acknowledges everything before it. The receiver
 * only takes data that starts exactly where it left off; when nothing is
 * acknowledged for a while the sender starts again from the oldest byte
 * not yet acknowledged ("go back N"). That is wasteful when packets are
 * lost, but a Super Melee game sends a few dozen bytes a frame, and it is
 * small enough to be sure of.
 * ====================================================================== */

#define STREAM_MAGIC      0x51      /* 'Q' */
#define PACKET_HELLO      0         /* "I am here", before any data */
#define PACKET_DATA       1
#define PACKET_ACK        2         /* nothing but the acknowledgement */
#define PACKET_BYE        3         /* the stream is being closed */

#define HEADER_SIZE       16
#define MAX_PAYLOAD       1000
		/* A UDS data frame holds 1478 bytes at most. */
#define BUFFER_SIZE       32768
		/* Per direction; a power of two. */
#define MAX_IN_FLIGHT     8000
		/* Bytes sent but not yet acknowledged. */

#define HELLO_INTERVAL_MS     200
#define RESEND_MS             80
		/* Well above local wireless's round trip, which is a few ms. */
#define KEEPALIVE_MS          300
#define PEER_TIMEOUT_MS       8000

typedef struct
{
	const Transport *transport;
	u16 session;
			/* Ours, random; tells this stream's packets from stale ones. */
	u16 peerSession;
			/* Theirs; 0 until heard from. */
	bool peerSeen;
	bool peerClosed;
	bool waitForever;
			/* A host waits for its opponent as long as it takes; the one
			 * joining gives up if the host does not answer. */

	u8 sendBuf[BUFFER_SIZE];
	u32 sendAcked;
			/* Everything before this has been acknowledged. */
	u32 sendNext;
			/* The next byte to (re)send. */
	u32 sendEnd;
			/* One past the last byte queued. */

	u8 recvBuf[BUFFER_SIZE];
	u32 recvRead;
			/* The next byte the application will read. */
	u32 recvNext;
			/* The next byte expected from the other side. */

	bool ackDue;
	u64 lastSendTime;
	u64 lastProgressTime;
			/* When sendAcked last moved, or sending last (re)started. */
	u64 lastHeardTime;
	u32 packetsSent, packetsResent, packetsReceived;
			/* For the log. */
} Stream;

static Stream *stream;

/* The stream is looked after by a thread of its own, as a system's TCP
 * is: it takes in packets, acknowledges them, resends and keeps the
 * other side hearing from us, also while the game thread is busy with
 * something that does not look at the network (loading a battle, a
 * screen without network code). Over local wireless the other side gives
 * up after PEER_TIMEOUT_MS of silence, which a busy game thread alone
 * could cause. streamLock guards the stream; the game thread's calls
 * take it too. */
#define STREAM_THREAD_PERIOD_MS 5
static LightLock streamLock;
static bool streamLockReady;
static Thread streamThread;
static volatile bool streamThreadStop;
static LightEvent streamEvent;
		/* Signalled when something came in, for UQM3DS_Stream_Wait(). */

static int streamPollLocked (void);

static void
streamThreadFunc (void *arg)
{
	(void) arg;
	while (!streamThreadStop)
	{
		bool uds;

		LightLock_Lock (&streamLock);
		if (stream != NULL)
			streamPollLocked ();
		uds = stream != NULL && stream->transport == &udsTransport
				&& udsInNetwork;
		LightLock_Unlock (&streamLock);
		/* Woken early by a local wireless packet. */
		if (uds)
			svcWaitSynchronization (udsBind_.event,
					STREAM_THREAD_PERIOD_MS * 1000000LL);
		else
			svcSleepThread (STREAM_THREAD_PERIOD_MS * 1000000LL);
	}
}

static void
streamThreadStart (void)
{
	s32 prio = 0x30;

	svcGetThreadPriority (&prio, CUR_THREAD_HANDLE);
	/* Above the game's threads: it only wakes for a moment at a time. */
	prio -= 3;
	if (prio < 0x19)
		prio = 0x19;
	streamThreadStop = false;
	streamThread = threadCreate (streamThreadFunc, NULL, 16 * 1024, prio,
			-2, false);
	if (streamThread == NULL)
		fprintf (stderr, "[3ds] local stream: no thread of its own; only "
				"looked after when the game polls\n");
}

static void
streamThreadStopAndJoin (void)
{
	if (streamThread == NULL)
		return;
	streamThreadStop = true;
	threadJoin (streamThread, U64_MAX);
	threadFree (streamThread);
	streamThread = NULL;
}

static void
put16 (u8 *p, u16 v)
{
	p[0] = (u8) (v >> 8);
	p[1] = (u8) v;
}

static void
put32 (u8 *p, u32 v)
{
	p[0] = (u8) (v >> 24);
	p[1] = (u8) (v >> 16);
	p[2] = (u8) (v >> 8);
	p[3] = (u8) v;
}

static u16
get16 (const u8 *p)
{
	return (u16) ((p[0] << 8) | p[1]);
}

static u32
get32 (const u8 *p)
{
	return ((u32) p[0] << 24) | ((u32) p[1] << 16) | ((u32) p[2] << 8)
			| p[3];
}

static void
streamOpen (const Transport *transport, bool waitForever)
{
	Stream *s;

	if (!streamLockReady)
	{
		LightLock_Init (&streamLock);
		LightEvent_Init (&streamEvent, RESET_ONESHOT);
		streamLockReady = true;
	}
	UQM3DS_Stream_Close ();
	s = calloc (1, sizeof *s);
	if (s == NULL)
		return;
	s->transport = transport;
	s->waitForever = waitForever;
	do
		s->session = (u16) (svcGetSystemTick () >> 4);
	while (s->session == 0);
	s->lastHeardTime = osGetTime ();
	LightLock_Lock (&streamLock);
	stream = s;
	LightLock_Unlock (&streamLock);
	streamThreadStart ();
}

/* Header: magic, type, payload length (2), our session (2), the session
 * we think we are talking to (2), offset of the payload (4), offset we
 * expect next (4). */
static void
sendPacket (int type, u32 offset, const u8 *payload, int len)
{
	u8 packet[HEADER_SIZE + MAX_PAYLOAD];

	packet[0] = STREAM_MAGIC;
	packet[1] = (u8) type;
	put16 (packet + 2, (u16) len);
	put16 (packet + 4, stream->session);
	put16 (packet + 6, stream->peerSession);
	put32 (packet + 8, offset);
	put32 (packet + 12, stream->recvNext);
	if (len > 0)
		memcpy (packet + HEADER_SIZE, payload, len);
	stream->transport->send (packet, HEADER_SIZE + len);
	stream->packetsSent++;
	stream->lastSendTime = osGetTime ();
	stream->ackDue = false;
}

static void
receivePackets (void)
{
	u8 packet[HEADER_SIZE + MAX_PAYLOAD + 64];
	int size;

	while ((size = stream->transport->recv (packet, sizeof packet)) > 0)
	{
		int type, len;
		u16 theirSession, forSession;
		u32 offset, ack;

		if (size < HEADER_SIZE || packet[0] != STREAM_MAGIC)
			continue;
		type = packet[1];
		len = get16 (packet + 2);
		theirSession = get16 (packet + 4);
		forSession = get16 (packet + 6);
		offset = get32 (packet + 8);
		ack = get32 (packet + 12);
		if (len > MAX_PAYLOAD || size < HEADER_SIZE + len
				|| theirSession == 0)
			continue;
		/* Meant for an earlier stream of ours, or from an earlier one of
		 * theirs. */
		if (forSession != 0 && forSession != stream->session)
			continue;
		if (stream->peerSession != 0
				&& theirSession != stream->peerSession)
			continue;

		stream->peerSession = theirSession;
		stream->peerSeen = true;
		stream->lastHeardTime = osGetTime ();

		/* The acknowledgement: only ever moves forward, and never past
		 * what has been sent. */
		if ((s32) (ack - stream->sendAcked) > 0
				&& (s32) (stream->sendEnd - ack) >= 0)
		{
			stream->sendAcked = ack;
			if ((s32) (stream->sendNext - ack) < 0)
				stream->sendNext = ack;
			stream->lastProgressTime = stream->lastHeardTime;
		}

		stream->packetsReceived++;
		if (type == PACKET_BYE)
		{
			stream->peerClosed = true;
			fprintf (stderr, "[3ds] local stream: the other side closed "
					"it\n");
		}
		else if (type == PACKET_DATA && len > 0)
		{
			const u32 space = BUFFER_SIZE
					- (stream->recvNext - stream->recvRead);
			/* Data may start before what we have (it is sent again with
			 * whatever is new, see UQM3DS_Stream_Poll()); the part past
			 * recvNext is taken. */
			const u32 skip = stream->recvNext - offset;
			if ((s32) skip >= 0 && skip < (u32) len
					&& (u32) len - skip <= space)
			{
				u32 i;
				for (i = skip; i < (u32) len; i++)
					stream->recvBuf[(offset + i) & (BUFFER_SIZE - 1)] =
							packet[HEADER_SIZE + i];
				stream->recvNext = offset + len;
			}
			/* In order or not, say where we are. */
			stream->ackDue = true;
		}
	}
}

int
UQM3DS_Stream_Poll (void)
{
	int flags;

	if (!streamLockReady)
		return 0;
	LightLock_Lock (&streamLock);
	flags = stream != NULL ? streamPollLocked () : 0;
	LightLock_Unlock (&streamLock);
	return flags;
}

static int
streamPollLocked (void)
{
	u64 now;
	int flags = UQM3DS_STREAM_OPEN;
	const u32 recvBefore = stream->recvNext;
	const bool closedBefore = stream->peerClosed;
	const bool seenBefore = stream->peerSeen;

	/* The bind's event says a packet came in. Cleared before taking what
	 * is waiting, so one that comes in afterwards sets it again for
	 * UQM3DS_Stream_Wait(). */
	if (stream->transport == &udsTransport && udsInNetwork)
		svcClearEvent (udsBind_.event);
	receivePackets ();
	now = osGetTime ();

	if (!stream->peerClosed && now - stream->lastHeardTime > PEER_TIMEOUT_MS
			&& (stream->peerSeen || !stream->waitForever))
	{
		stream->peerClosed = true;
		fprintf (stderr, "[3ds] local stream: nothing heard from the other "
				"side for %u ms; giving up\n",
				(unsigned) (now - stream->lastHeardTime));
	}

	if (!stream->peerClosed)
	{
		if (!stream->peerSeen)
		{
			if (now - stream->lastSendTime >= HELLO_INTERVAL_MS)
				sendPacket (PACKET_HELLO, 0, NULL, 0);
		}
		else
		{
			/* Nothing acknowledged for a while: go back. */
			if (stream->sendNext != stream->sendAcked
					&& now - stream->lastProgressTime >= RESEND_MS)
			{
				stream->packetsResent++;
				stream->sendNext = stream->sendAcked;
				stream->lastProgressTime = now;
			}

			/* Something new to send, and all that is not acknowledged yet
			 * fits in one packet: send it all again with the new data, so
			 * that a lost packet costs nothing more than the next one
			 * arriving (a battle sends a few dozen bytes a frame), rather
			 * than waiting RESEND_MS for the other side to stay quiet. */
			if (stream->sendNext != stream->sendEnd
					&& stream->sendEnd - stream->sendAcked <= MAX_PAYLOAD)
				stream->sendNext = stream->sendAcked;

			while (stream->sendNext != stream->sendEnd
					&& stream->sendNext - stream->sendAcked < MAX_IN_FLIGHT)
			{
				u8 payload[MAX_PAYLOAD];
				u32 len = stream->sendEnd - stream->sendNext;
				u32 i;

				if (len > MAX_PAYLOAD)
					len = MAX_PAYLOAD;
				for (i = 0; i < len; i++)
					payload[i] = stream->sendBuf[(stream->sendNext + i)
							& (BUFFER_SIZE - 1)];
				if (stream->sendNext == stream->sendAcked)
					stream->lastProgressTime = now;
				sendPacket (PACKET_DATA, stream->sendNext, payload,
						(int) len);
				stream->sendNext += len;
			}

			if (stream->ackDue
					|| now - stream->lastSendTime >= KEEPALIVE_MS)
				sendPacket (PACKET_ACK, 0, NULL, 0);
		}
	}

	if (stream->recvNext != recvBefore || stream->peerClosed != closedBefore
			|| stream->peerSeen != seenBefore)
		LightEvent_Signal (&streamEvent);

	if (stream->peerSeen)
		flags |= UQM3DS_STREAM_CONNECTED;
	if (stream->peerClosed)
		flags |= UQM3DS_STREAM_CLOSED;
	if (stream->recvNext != stream->recvRead || stream->peerClosed)
		flags |= UQM3DS_STREAM_READABLE;
	if (stream->peerSeen && !stream->peerClosed
			&& stream->sendEnd - stream->sendAcked < BUFFER_SIZE)
		flags |= UQM3DS_STREAM_WRITABLE;
	return flags;
}

void
UQM3DS_Stream_Wait (int ms)
{
	if (ms <= 0)
		return;
	if (streamLockReady && streamThread != NULL)
		LightEvent_WaitTimeout (&streamEvent, (s64) ms * 1000000);
	else
		svcSleepThread ((s64) ms * 1000000);
}

int
UQM3DS_Stream_Send (const void *buf, int len)
{
	const u8 *src = buf;
	u32 space;
	int i;

	if (!streamLockReady)
	{
		errno = ENOTCONN;
		return -1;
	}
	LightLock_Lock (&streamLock);
	if (stream == NULL)
	{
		LightLock_Unlock (&streamLock);
		errno = ENOTCONN;
		return -1;
	}
	if (stream->peerClosed)
	{
		LightLock_Unlock (&streamLock);
		errno = ECONNRESET;
		return -1;
	}
	/* All or nothing: UQM's sender does not cope with a part of a
	 * packet being taken. With 32 KB of buffer and a few dozen bytes a
	 * frame, "nothing" takes the other side being silent for longer than
	 * the time after which it is given up on anyway. */
	space = BUFFER_SIZE - (stream->sendEnd - stream->sendAcked);
	if ((u32) len > space)
	{
		LightLock_Unlock (&streamLock);
		errno = EWOULDBLOCK;
		return -1;
	}
	for (i = 0; i < len; i++)
		stream->sendBuf[(stream->sendEnd + i) & (BUFFER_SIZE - 1)] = src[i];
	stream->sendEnd += len;
	/* Out at once rather than at the next poll: input is sent every
	 * frame and should not wait for one. */
	streamPollLocked ();
	LightLock_Unlock (&streamLock);
	return len;
}

int
UQM3DS_Stream_Recv (void *buf, int len)
{
	u8 *dst = buf;
	u32 available;
	int i;

	if (!streamLockReady)
	{
		errno = ENOTCONN;
		return -1;
	}
	LightLock_Lock (&streamLock);
	if (stream == NULL)
	{
		LightLock_Unlock (&streamLock);
		errno = ENOTCONN;
		return -1;
	}
	available = stream->recvNext - stream->recvRead;
	if (available == 0)
	{
		const bool closed = stream->peerClosed;
		LightLock_Unlock (&streamLock);
		if (closed)
			return 0;
		errno = EWOULDBLOCK;
		return -1;
	}
	if ((u32) len > available)
		len = (int) available;
	for (i = 0; i < len; i++)
		dst[i] = stream->recvBuf[(stream->recvRead + i) & (BUFFER_SIZE - 1)];
	stream->recvRead += len;
	LightLock_Unlock (&streamLock);
	return len;
}

void
UQM3DS_Stream_Close (void)
{
	int i;

	if (!streamLockReady)
		return;
	streamThreadStopAndJoin ();
	LightLock_Lock (&streamLock);
	if (stream == NULL)
	{
		LightLock_Unlock (&streamLock);
		return;
	}
	fprintf (stderr, "[3ds] local stream closed: %u packets sent (%u times "
			"going back to resend), %u received; %u bytes sent, %u "
			"received\n", (unsigned) stream->packetsSent,
			(unsigned) stream->packetsResent,
			(unsigned) stream->packetsReceived, (unsigned) stream->sendEnd,
			(unsigned) stream->recvNext);
	if (stream->peerSeen && !stream->peerClosed)
	{	/* No acknowledgement for this one; say it a few times. */
		for (i = 0; i < 3; i++)
			sendPacket (PACKET_BYE, 0, NULL, 0);
	}
	if (stream->transport->close != udsTransportClose)
		stream->transport->close ();
	free (stream);
	stream = NULL;
	LightLock_Unlock (&streamLock);
}
