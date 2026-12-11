#include "stdafx.h"
#include "MSync.h"
#include "MSocket.h"

#ifdef WIN32

#include <Windows.h>

MCriticalSection::MCriticalSection() { InitializeCriticalSection(&cs()); }
MCriticalSection::~MCriticalSection() { DeleteCriticalSection(&cs()); }
void MCriticalSection::lock() { EnterCriticalSection(&cs()); }
void MCriticalSection::unlock() { LeaveCriticalSection(&cs()); }

CRITICAL_SECTION& MCriticalSection::cs() {
	static_assert(sizeof(buf) == sizeof(CRITICAL_SECTION) &&
		alignof(decltype(buf)) == alignof(CRITICAL_SECTION), "");
	return reinterpret_cast<CRITICAL_SECTION&>(*(char*)buf);
}

static_assert(WAIT_OBJECT_0 == 0, "");

MSignalEvent::MSignalEvent(bool ManualReset) : EventHandle{ CreateEventA(NULL, ManualReset, FALSE, NULL) } {}

MSignalEvent::~MSignalEvent() {
	if (EventHandle) {
		CloseHandle(EventHandle);
		EventHandle = NULL;
	}
}

bool MSignalEvent::SetEvent() {
	return ::SetEvent(EventHandle) != FALSE; }
bool MSignalEvent::ResetEvent() {
	return ::ResetEvent(EventHandle) != FALSE; }

u32 WaitForMultipleEvents(size_t NumEvents, MSignalEvent* const * EventArray, u32 Timeout)
{
	HANDLE Handles[MAXIMUM_WAIT_OBJECTS];
	for (size_t i = 0; i < NumEvents; ++i)
		Handles[i] = EventArray[i]->GetEventHandle();

	auto ret = WaitForMultipleObjects(NumEvents, Handles, FALSE, Timeout);

	switch (ret)
	{
	case WAIT_FAILED:
		return MSync::WaitFailed;
	case WAIT_TIMEOUT:
		return MSync::WaitTimeout;
	default:
		return ret;
	}
}

#else

#include <unistd.h>
#include <cstring>
#include <cerrno>
#include <string>
#include <atomic>
#include <sys/select.h>
#ifdef __APPLE__
#include <fcntl.h>

// macOS has no eventfd: use a non-blocking pipe. EventHandle is the read end (what select() watches).
static int MakeSignalPipe(int& WriteEnd)
{
	int fds[2];
	if (pipe(fds) != 0) { WriteEnd = -1; return -1; }
	for (int fd : fds) fcntl(fd, F_SETFL, fcntl(fd, F_GETFL, 0) | O_NONBLOCK);
	WriteEnd = fds[1];
	return fds[0];
}

// EventHandle is declared before WriteHandle, so initialising EventHandle from MakeSignalPipe(WriteHandle) in the
// member-init list had WriteHandle's own "= -1" initialiser overwrite the pipe's write end afterwards: SetEvent()
// then wrote to descriptor -1 and no event on macOS could ever be signalled. Assign in the body instead.
MSignalEvent::MSignalEvent(bool ManualReset) { EventHandle = MakeSignalPipe(WriteHandle); }
void MSignalEvent::Release() noexcept
{
	if (EventHandle >= 0) close(EventHandle);
	if (WriteHandle >= 0) close(WriteHandle);
	EventHandle = -1;
	WriteHandle = -1;
}
MSignalEvent::~MSignalEvent() { Release(); }

bool MSignalEvent::SetEvent()
{
	char buf = 1;
	return write(WriteHandle, &buf, 1) == 1;
}

bool MSignalEvent::ResetEvent()
{
	char buf[64];
	bool Any = false;
	while (read(EventHandle, buf, sizeof(buf)) > 0) Any = true;
	return Any;
}

#else
#include <sys/eventfd.h>

MSignalEvent::MSignalEvent(bool ManualReset) : EventHandle{ eventfd(0, 0) } {}
void MSignalEvent::Release() noexcept { if (EventHandle >= 0) close(EventHandle); EventHandle = -1; }
MSignalEvent::~MSignalEvent() { Release(); }

bool MSignalEvent::SetEvent()
{
	u64 buf = 1;
	return write(EventHandle, &buf, sizeof(buf)) == sizeof(buf);
}

bool MSignalEvent::ResetEvent()
{
	u64 buf = 0;
	return read(EventHandle, &buf, sizeof(buf)) == sizeof(buf);
}
#endif

u32 WaitForMultipleEvents(size_t NumEvents, MSignalEvent* const * EventArray, u32 Timeout)
{
	fd_set rfds, wfds, efds;
	for (auto fds : {&rfds, &wfds, &efds})
		FD_ZERO(fds);

	int max_fd = INT_MIN;
	for (int i = 0; i < int(NumEvents); ++i) {
		auto& e = EventArray[i];
		const auto fd = e->EventHandle;
		e->SetEvents = 0;
		auto ev = e->Events;
		if (ev & (MSignalEvent::Read | MSignalEvent::Close))
			FD_SET(fd, &rfds);
		if ((ev & (MSignalEvent::Write | MSignalEvent::Connect)) && !e->ReadyForWriting)
			FD_SET(fd, &wfds);
		if (fd + 1 > max_fd)
			max_fd = fd + 1;
	}

	if (max_fd == INT_MIN)
		return MSync::WaitFailed;

	timeval tv;
	const bool BlockIndefinitely = Timeout == MSync::Infinite;
	if (!BlockIndefinitely)
	{
		tv.tv_sec = Timeout / 1000;
		tv.tv_usec = (Timeout % 1000) * 1000;
	}

	auto ret = select(max_fd, &rfds, &wfds, &efds, BlockIndefinitely ? nullptr : &tv);
	if (ret == 0)
		return MSync::WaitTimeout;
	if (ret < 0)
	{
		static std::atomic<int> Logged{ 0 };
		if (Logged < 5)
		{
			++Logged;
			const int Err = errno;
			std::string Fds;
			for (int i = 0; i < int(NumEvents); ++i)
				Fds += std::to_string(EventArray[i]->EventHandle) + (fcntl(EventArray[i]->EventHandle, F_GETFD) < 0 ? "(closed) " : " ");
			MLog("WaitForMultipleEvents: select() failed, errno %d (%s), fds: %s\n", Err, strerror(Err), Fds.c_str());
		}
		return MSync::WaitFailed;
	}

	for (int i = 0; i < int(NumEvents); ++i) {
		auto& e = EventArray[i];
		const auto fd = e->EventHandle;
		if (FD_ISSET(fd, &rfds)) {
			e->SetEvents |= MSignalEvent::Read;
		}
		bool wset = FD_ISSET(fd, &wfds);
		if (wset && !e->ReadyForWriting)
			e->SetEvents |= MSignalEvent::Write;
		e->ReadyForWriting = wset;
		if (e->SetEvents)
			return static_cast<u32>(i);
	}

	MLog("WaitForMultipleEvents(%d, MSignalEvent[], %d) - select() returned before timeout but no events were tagged!\n", NumEvents, Timeout);
	return MSync::WaitTimeout;
}

#endif

u32 MSignalEvent::Await(u32 Timeout) {
	auto this_lvalue = this;
	return WaitForMultipleEvents(1, &this_lvalue, Timeout);
}