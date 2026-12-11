#include "win32_system.h"
#include "SdlWindow.h"
#include <SDL.h>
#include <cstring>
#include <cstdio>
#include <cstdlib>
#include <string>
#include <vector>
#include <unistd.h>
#include <spawn.h>
#include <sys/wait.h>
#ifdef __APPLE__
#include <mach-o/dyld.h>
#include <sys/sysctl.h>
#include <mach/mach.h>
#endif

extern char** environ;

int _strtime_s(char* buf, size_t size)
{
	time_t t = time(nullptr);
	struct tm tmv;
	localtime_r(&t, &tmv);
	return strftime(buf, size, "%H:%M:%S", &tmv) ? 0 : -1;
}

int _strdate_s(char* buf, size_t size)
{
	time_t t = time(nullptr);
	struct tm tmv;
	localtime_r(&t, &tmv);
	return strftime(buf, size, "%m/%d/%y", &tmv) ? 0 : -1;
}

int MultiByteToWideChar(unsigned, DWORD, const char* Src, int SrcLen, wchar_t* Dst, int DstLen)
{
	if (SrcLen < 0) SrcLen = static_cast<int>(strlen(Src)) + 1;
	std::vector<wchar_t> Out;
	for (int i = 0; i < SrcLen;)
	{
		unsigned char c = static_cast<unsigned char>(Src[i]);
		unsigned cp; int n;
		if (c < 0x80) { cp = c; n = 1; }
		else if ((c & 0xE0) == 0xC0 && i + 1 < SrcLen) { cp = c & 0x1F; n = 2; }
		else if ((c & 0xF0) == 0xE0 && i + 2 < SrcLen) { cp = c & 0x0F; n = 3; }
		else if ((c & 0xF8) == 0xF0 && i + 3 < SrcLen) { cp = c & 0x07; n = 4; }
		else { cp = c; n = 1; }	// invalid: treat as Latin-1
		for (int k = 1; k < n; ++k)
		{
			if ((static_cast<unsigned char>(Src[i + k]) & 0xC0) != 0x80) { cp = c; n = 1; break; }
			cp = (cp << 6) | (static_cast<unsigned char>(Src[i + k]) & 0x3F);
		}
		i += n;
		Out.push_back(static_cast<wchar_t>(cp));
	}
	if (DstLen == 0) return static_cast<int>(Out.size());
	if (static_cast<int>(Out.size()) > DstLen) return 0;
	std::copy(Out.begin(), Out.end(), Dst);
	return static_cast<int>(Out.size());
}

int WideCharToMultiByte(unsigned, DWORD, const wchar_t* Src, int SrcLen, char* Dst, int DstLen, const char*, BOOL*)
{
	if (SrcLen < 0) SrcLen = static_cast<int>(wcslen(Src)) + 1;
	std::string Out;
	for (int i = 0; i < SrcLen; ++i)
	{
		unsigned cp = static_cast<unsigned>(Src[i]);
		if (cp < 0x80) Out += static_cast<char>(cp);
		else if (cp < 0x800) { Out += static_cast<char>(0xC0 | (cp >> 6)); Out += static_cast<char>(0x80 | (cp & 0x3F)); }
		else if (cp < 0x10000) { Out += static_cast<char>(0xE0 | (cp >> 12)); Out += static_cast<char>(0x80 | ((cp >> 6) & 0x3F)); Out += static_cast<char>(0x80 | (cp & 0x3F)); }
		else { Out += static_cast<char>(0xF0 | (cp >> 18)); Out += static_cast<char>(0x80 | ((cp >> 12) & 0x3F)); Out += static_cast<char>(0x80 | ((cp >> 6) & 0x3F)); Out += static_cast<char>(0x80 | (cp & 0x3F)); }
	}
	if (DstLen == 0) return static_cast<int>(Out.size());
	if (static_cast<int>(Out.size()) > DstLen) return 0;
	memcpy(Dst, Out.data(), Out.size());
	return static_cast<int>(Out.size());
}

int MessageBox(HWND hWnd, const char* Text, const char* Caption, unsigned Type)
{
	const bool YesNo = (Type & 0x0F) == MB_YESNO;
	Uint32 Flags = (Type & 0xF0) == MB_ICONERROR ? SDL_MESSAGEBOX_ERROR :
		(Type & 0xF0) == MB_ICONWARNING ? SDL_MESSAGEBOX_WARNING : SDL_MESSAGEBOX_INFORMATION;
	if (!YesNo)
	{
		if (SDL_ShowSimpleMessageBox(Flags, Caption ? Caption : "", Text ? Text : "", static_cast<SDL_Window*>(hWnd)) != 0)
			fprintf(stderr, "%s: %s\n", Caption ? Caption : "", Text ? Text : "");
		return IDOK;
	}
	SDL_MessageBoxButtonData Buttons[] = {
		{ SDL_MESSAGEBOX_BUTTON_RETURNKEY_DEFAULT, IDYES, "Yes" },
		{ SDL_MESSAGEBOX_BUTTON_ESCAPEKEY_DEFAULT, IDNO, "No" },
	};
	SDL_MessageBoxData Data{ Flags, static_cast<SDL_Window*>(hWnd), Caption ? Caption : "", Text ? Text : "", 2, Buttons, nullptr };
	int Choice = IDNO;
	if (SDL_ShowMessageBox(&Data, &Choice) != 0) return IDNO;
	return Choice;
}

// Opens URLs (and documents) with the desktop's default handler. Arguments are passed
// directly to the opener without a shell, and only URLs / existing paths are accepted.
HINSTANCE ShellExecute(HWND, const char* Operation, const char* File, const char*, const char*, int)
{
	if (!File || !*File) return nullptr;
	const bool IsUrl = strncmp(File, "http://", 7) == 0 || strncmp(File, "https://", 8) == 0;
	if (!IsUrl && access(File, F_OK) != 0)
		return nullptr;	// e.g. the Windows-only crash reporter executable

#ifdef __APPLE__
	const char* Opener = "open";
#else
	const char* Opener = "xdg-open";
#endif
	char* Argv[] = { const_cast<char*>(Opener), const_cast<char*>(File), nullptr };
	pid_t Pid;
	if (posix_spawnp(&Pid, Opener, nullptr, nullptr, Argv, environ) != 0)
		return nullptr;
	return reinterpret_cast<HINSTANCE>(static_cast<intptr_t>(33));
}

BOOL FlashWindow(HWND hWnd, BOOL Invert)
{
	if (!hWnd) return FALSE;
#if SDL_VERSION_ATLEAST(2, 0, 16)
	SDL_FlashWindow(static_cast<SDL_Window*>(hWnd), SDL_FLASH_UNTIL_FOCUSED);
#endif
	return TRUE;
}

DWORD GetModuleFileName(HMODULE, char* Buffer, DWORD Size)
{
	// GUNZ_DATA_DIR overrides where the game looks for its data (the original treats the
	// executable's directory as the working/data directory).
	if (const char* DataDir = getenv("GUNZ_DATA_DIR"))
	{
		if (*DataDir && strlen(DataDir) + 6 < Size)
		{
			snprintf(Buffer, Size, "%s/Gunz", DataDir);
			return static_cast<DWORD>(strlen(Buffer));
		}
	}
#ifdef __APPLE__
	uint32_t N = Size;
	if (_NSGetExecutablePath(Buffer, &N) != 0) return 0;
	return static_cast<DWORD>(strlen(Buffer));
#else
	ssize_t N = readlink("/proc/self/exe", Buffer, Size - 1);
	if (N < 0) return 0;
	Buffer[N] = 0;
	return static_cast<DWORD>(N);
#endif
}

BOOL SetCurrentDirectory(const char* Path)
{
	return chdir(Path) == 0;
}

BOOL PathRemoveFileSpec(char* Path)
{
	char* Slash = strrchr(Path, '/');
	if (!Slash) return FALSE;
	*Slash = 0;
	return TRUE;
}

void GlobalMemoryStatus(MEMORYSTATUS* ms)
{
	memset(ms, 0, sizeof(*ms));
	ms->dwLength = sizeof(*ms);
	long Pages = sysconf(_SC_PHYS_PAGES), PageSize = sysconf(_SC_PAGE_SIZE);
	ms->dwTotalPhys = static_cast<size_t>(Pages) * PageSize;
#ifdef _SC_AVPHYS_PAGES
	ms->dwAvailPhys = static_cast<size_t>(sysconf(_SC_AVPHYS_PAGES)) * PageSize;
#else
	ms->dwAvailPhys = ms->dwTotalPhys / 2;
#endif
	ms->dwTotalVirtual = ms->dwTotalPhys;
	ms->dwAvailVirtual = ms->dwAvailPhys;
}

BOOL OpenClipboard(HWND) { return TRUE; }
BOOL EmptyClipboard() { return TRUE; }
BOOL CloseClipboard() { return TRUE; }
