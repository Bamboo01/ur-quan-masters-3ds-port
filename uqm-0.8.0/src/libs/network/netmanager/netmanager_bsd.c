/*
 *  Copyright 2006  Serge van den Boom <svdb@stack.nl>
 *
 *  This program is free software; you can redistribute it and/or modify
 *  it under the terms of the GNU General Public License as published by
 *  the Free Software Foundation; either version 2 of the License, or
 *  (at your option) any later version.
 *
 *  This program is distributed in the hope that it will be useful,
 *  but WITHOUT ANY WARRANTY; without even the implied warranty of
 *  MERCHANTABILITY or FITNESS FOR A PARTICULAR PURPOSE.  See the
 *  GNU General Public License for more details.
 *
 *  You should have received a copy of the GNU General Public License
 *  along with this program; if not, write to the Free Software
 *  Foundation, Inc., 59 Temple Place, Suite 330, Boston, MA  02111-1307  USA
 */

#define SOCKET_INTERNAL
#define NETDESCRIPTOR_INTERNAL
#include "netmanager_bsd.h"
#include "ndesc.h"
#include "../socket/socket.h"

#include "ndesc.h"
#include "types.h"
#include "libs/log.h"

#include <assert.h>
#include <errno.h>
#include <stdlib.h>
#include <string.h>
#ifdef UQM_3DS
#	include <3ds.h>
#	include <poll.h>
#	include <unistd.h>
#endif

#include "netmanager_common.ci"
#include "ndindex.ci"
#ifdef UQM_3DS
#	include "netlocal.h"
extern void Lobby3DS_pump(void);
#endif


// INV: The following sets only contain sockets present in the netDescriptor
// array.
static fd_set readSet;
static fd_set writeSet;
static fd_set exceptionSet;


void
NetManager_init(void) {
	NDIndex_init();

	FD_ZERO(&readSet);
	FD_ZERO(&writeSet);
	FD_ZERO(&exceptionSet);
}

void
NetManager_uninit(void) {
	NDIndex_uninit();
}

// Register the NetDescriptor with the NetManager.
int
NetManager_addDesc(NetDescriptor *nd) {
	int fd;
	assert(nd->socket != Socket_noSocket);
	assert(!NDIndex_socketRegistered(nd->socket));

	if (NDIndex_registerNDWithSocket(nd->socket, nd) == -1) {
		// errno is set
		return -1;
	}

	fd = nd->socket->fd;
	if (nd->readCallback != NULL)
		FD_SET(fd, &readSet);
	if (nd->writeCallback != NULL)
		FD_SET(fd, &writeSet);
	if (nd->exceptionCallback != NULL)
		FD_SET(fd, &exceptionSet);
	return 0;
}

void
NetManager_removeDesc(NetDescriptor *nd) {
	int fd;
	
	assert(nd->socket != Socket_noSocket);
	assert(NDIndex_getNDForSocket(nd->socket) == nd);

	fd = nd->socket->fd;
	FD_CLR(fd, &readSet);
	FD_CLR(fd, &writeSet);
	FD_CLR(fd, &exceptionSet);

	NDIndex_unregisterNDForSocket(nd->socket);
}

void
NetManager_activateReadCallback(NetDescriptor *nd) {
	FD_SET(nd->socket->fd, &readSet);
}

void
NetManager_deactivateReadCallback(NetDescriptor *nd) {
	FD_CLR(nd->socket->fd, &readSet);
}

void
NetManager_activateWriteCallback(NetDescriptor *nd) {
	FD_SET(nd->socket->fd, &writeSet);
}

void
NetManager_deactivateWriteCallback(NetDescriptor *nd) {
	FD_CLR(nd->socket->fd, &writeSet);
}

void
NetManager_activateExceptionCallback(NetDescriptor *nd) {
	FD_SET(nd->socket->fd, &exceptionSet);
}

void
NetManager_deactivateExceptionCallback(NetDescriptor *nd) {
	FD_CLR(nd->socket->fd, &exceptionSet);
}

#ifdef UQM_3DS
// [3DS port] select() for the 3DS. libctru's own select() is a thin
// wrapper around poll(), and fails with EINVAL when no descriptor is
// being waited for, instead of just sleeping; UQM calls it that way on
// every frame of the Super Melee setup screen, and whenever nothing is
// connected yet. Errors and hang-ups are also reported as writability, so
// that a failed non-blocking connect() wakes its write callback up, as it
// does on other systems.
static int
select3DSOnce(int nfds, fd_set *readfds, fd_set *writefds,
		fd_set *exceptfds, int timeoutMs) {
#define MAX_POLL_FDS 16
	struct pollfd fds[MAX_POLL_FDS];
	int numFds = 0;
	int i, j;
	int pollResult;
	int result = 0;
	const int streamFd = SOCKET_3DS_STREAM_FD;

	// The local wireless stream is not a file descriptor poll() knows.
	if (streamFd < nfds && (FD_ISSET(streamFd, readfds)
			|| FD_ISSET(streamFd, writefds)
			|| FD_ISSET(streamFd, exceptfds))) {
		const int state = UQM3DS_Stream_Poll();
		bool found = false;

		if (FD_ISSET(streamFd, readfds)) {
			if (state & UQM3DS_STREAM_READABLE)
				found = true;
			else
				FD_CLR(streamFd, readfds);
		}
		if (FD_ISSET(streamFd, writefds)) {
			if (state & UQM3DS_STREAM_WRITABLE)
				found = true;
			else
				FD_CLR(streamFd, writefds);
		}
		FD_CLR(streamFd, exceptfds);
		if (found) {
			result++;
			timeoutMs = 0;
		}
	}

	for (i = 0; i < nfds && numFds < MAX_POLL_FDS; i++) {
		short events = 0;
		bool wanted = false;
		if (i == streamFd)
			continue;
		if (FD_ISSET(i, readfds)) {
			events |= POLLIN;
			wanted = true;
		}
		if (FD_ISSET(i, writefds)) {
			events |= POLLOUT;
			wanted = true;
		}
		if (FD_ISSET(i, exceptfds))
			wanted = true;
		if (!wanted)
			continue;
		fds[numFds].fd = i;
		fds[numFds].events = events;
		fds[numFds].revents = 0;
		numFds++;
	}

	if (numFds == 0) {
		if (timeoutMs > 0)
			usleep(timeoutMs * 1000);
		return result;
	}

	pollResult = poll(fds, numFds, timeoutMs);
	if (pollResult < 0)
		return -1;

	for (j = 0; j < numFds; j++) {
		const short revents = fds[j].revents;
		bool found = false;
		i = fds[j].fd;

		if (FD_ISSET(i, readfds)) {
			if (revents & (POLLIN | POLLHUP))
				found = true;
			else
				FD_CLR(i, readfds);
		}
		if (FD_ISSET(i, writefds)) {
			if (revents & (POLLOUT | POLLHUP | POLLERR))
				found = true;
			else
				FD_CLR(i, writefds);
		}
		if (FD_ISSET(i, exceptfds)) {
			if (revents & POLLERR)
				found = true;
			else
				FD_CLR(i, exceptfds);
		}
		if (found)
			result++;
	}
	return result;
}

// The stream (local wireless) cannot be waited on with poll(), so while
// it is wanted the wait is cut into short steps, with the stream looked
// at after each; a step ends early when a local wireless packet comes in.
// (Sleeping through the whole timeout instead made a network battle
// stand still for up to half a second whenever the other side's input
// was a moment late.)
#define STREAM_WAIT_STEP_MS 4
static int
select3DS(int nfds, fd_set *readfds, fd_set *writefds, fd_set *exceptfds,
		struct timeval *timeout) {
	const int timeoutMs =
			(int) (timeout->tv_sec * 1000 + timeout->tv_usec / 1000);
	const int streamFd = SOCKET_3DS_STREAM_FD;
	fd_set readWanted, writeWanted, exceptWanted;
	u64 deadline;

	// This runs on every frame of the Super Melee screens, which makes
	// it the place to keep a hosted game announced (platform/3ds/lobby.c).
	Lobby3DS_pump();

	if (streamFd >= nfds || !(FD_ISSET(streamFd, readfds)
			|| FD_ISSET(streamFd, writefds)
			|| FD_ISSET(streamFd, exceptfds)))
		return select3DSOnce(nfds, readfds, writefds, exceptfds, timeoutMs);

	readWanted = *readfds;
	writeWanted = *writefds;
	exceptWanted = *exceptfds;
	deadline = osGetTime() + (u64) timeoutMs;
	for (;;) {
		u64 now;
		int result;

		*readfds = readWanted;
		*writefds = writeWanted;
		*exceptfds = exceptWanted;
		result = select3DSOnce(nfds, readfds, writefds, exceptfds, 0);
		if (result != 0)
			return result;
		now = osGetTime();
		if (now >= deadline)
			return 0;
		UQM3DS_Stream_Wait(deadline - now < STREAM_WAIT_STEP_MS ?
				(int) (deadline - now) : STREAM_WAIT_STEP_MS);
	}
}
#	define select select3DS
#endif  /* UQM_3DS */

// This function may be called again from inside a callback function
// triggered by this function. BUG: This may result in callbacks being
// called multiple times.
// This function should however not be called from multiple threads at once.
int
NetManager_process(uint32 *timeoutMs) {
	struct timeval timeout;
	size_t i;
	int selectResult;
	fd_set newReadSet;
	fd_set newWriteSet;
	fd_set newExceptionSet;
	bool bitSet;

	timeout.tv_sec = *timeoutMs / 1000;
	timeout.tv_usec = (*timeoutMs % 1000) * 1000;

	// Structure assignment:
	newReadSet = readSet;
	newWriteSet = writeSet;
	newExceptionSet = exceptionSet;

	do {
		selectResult = select(NDIndex_getSelectNumND(),
				&newReadSet, &newWriteSet, &newExceptionSet, &timeout);
		// BUG: If select() is restarted because of EINTR, the timeout
		//      may start over. (Linux changes 'timeout' to the time left,
		//      but most other platforms don't.)
	} while (selectResult == -1 && errno == EINTR);
	if (selectResult == -1) {
		int savedErrno = errno;
		log_add(log_Error, "select() failed: %s.", strerror(errno));
		errno = savedErrno;
		*timeoutMs = (timeout.tv_sec * 1000) + (timeout.tv_usec / 1000);
				// XXX: rounding microseconds down. Is that the correct
				// thing to do?
		return -1;
	}

	for (i = 0; i < maxND; i++) {
		NetDescriptor *nd;
	
		if (selectResult == 0) {
			// No more bits set in the fd_sets
			break;
		}

		nd = NDIndex_getNDForSocketFd(i);
		if (nd == NULL)
			continue;

		bitSet = false;
				// Is one of the bits in the fd_sets set?
		
		// A callback may cause a NetDescriptor to be closed. The deletion
		// of the structure will be scheduled, but will still be
		// available at least until this function returns.

		if (FD_ISSET(i, &newExceptionSet))
		{
			bool closed;
			bitSet = true;			
			closed = NetManager_doExceptionCallback(nd);
			if (closed)
				goto next;
		}

		if (FD_ISSET(i, &newWriteSet))
		{
			bool closed;
			bitSet = true;			
			closed = NetManager_doWriteCallback(nd);
			if (closed)
				goto next;
		}

		if (FD_ISSET(i, &newReadSet))
		{
			bool closed;
			bitSet = true;			
			closed = NetManager_doReadCallback(nd);
			if (closed)
				goto next;
		}

next:
		if (bitSet)
			selectResult--;
	}

	*timeoutMs = (timeout.tv_sec * 1000) + (timeout.tv_usec / 1000);
			// XXX: rounding microseconds down. Is that the correct
			// thing to do?
	return 0;
}



