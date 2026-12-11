#pragma once
// Process / OS level Win32 calls still referenced by the client, with POSIX (macOS/Linux)
// implementations in win32_system.cpp. Anything that has no meaningful equivalent is a
// documented no-op.

#include <ctime>

// --- strings / formatting ---
#define wsprintf sprintf
#define lstrcmpi strcasecmp
#define fscanf_s fscanf
#define _wcsnicmp wcsncasecmp
#define strtok_s strtok_r
#define _vsnprintf_s(buf, size, count, fmt, ap) vsnprintf(buf, size, fmt, ap)
inline int localtime_s(struct tm* out, const time_t* t) { return localtime_r(t, out) ? 0 : -1; }
inline int gmtime_s(struct tm* out, const time_t* t) { return gmtime_r(t, out) ? 0 : -1; }
using __time64_t = time_t;
#define _time64 time
#define _localtime64 localtime
int _strtime_s(char* buf, size_t size);
int _strdate_s(char* buf, size_t size);
template <size_t N> inline int _strtime_s(char(&b)[N]) { return _strtime_s(b, N); }
template <size_t N> inline int _strdate_s(char(&b)[N]) { return _strdate_s(b, N); }

// --- code pages (everything is UTF-8 on this platform) ---
#define CP_ACP 0
#define CP_UTF8 65001
int MultiByteToWideChar(unsigned CodePage, DWORD Flags, const char* Src, int SrcLen, wchar_t* Dst, int DstLen);
int WideCharToMultiByte(unsigned CodePage, DWORD Flags, const wchar_t* Src, int SrcLen, char* Dst, int DstLen, const char* DefChar, BOOL* UsedDefault);

// --- message boxes ---
#define MB_OK 0x0000
#define MB_YESNO 0x0004
#define MB_ICONERROR 0x0010
#define MB_ICONWARNING 0x0030
#define MB_ICONINFORMATION 0x0040
#define IDOK 1
#define IDYES 6
#define IDNO 7
int MessageBox(HWND hWnd, const char* Text, const char* Caption, unsigned Type);

// --- shell / process ---
#define SW_SHOWNORMAL 1
#define SW_SHOWMINIMIZED 2
HINSTANCE ShellExecute(HWND hWnd, const char* Operation, const char* File, const char* Params, const char* Dir, int Show);
BOOL FlashWindow(HWND hWnd, BOOL Invert);
#define NORMAL_PRIORITY_CLASS 0x20
#define ABOVE_NORMAL_PRIORITY_CLASS 0x8000
inline HANDLE GetCurrentProcess() { return nullptr; }
inline BOOL SetPriorityClass(HANDLE, DWORD) { return TRUE; }
DWORD GetModuleFileName(HMODULE, char* Buffer, DWORD Size);
BOOL SetCurrentDirectory(const char* Path);
inline int AddFontResource(const char*) { return 0; }	// fonts are located by RFont's own search path
inline BOOL RemoveFontResource(const char*) { return TRUE; }

// --- multimedia timer period (not needed: the OS timer is already fine grained) ---
struct TIMECAPS { UINT wPeriodMin, wPeriodMax; };
#define TIMERR_NOERROR 0
inline UINT timeGetDevCaps(TIMECAPS* tc, UINT) { tc->wPeriodMin = 1; tc->wPeriodMax = 1; return 0; }
inline UINT timeBeginPeriod(UINT) { return 0; }
inline UINT timeEndPeriod(UINT) { return 0; }

// --- crash handling (Windows structured exceptions); no-ops here ---
inline void* SetUnhandledExceptionFilter(void*) { return nullptr; }
using _invalid_parameter_handler = void (*)(const wchar_t*, const wchar_t*, const wchar_t*, unsigned, uintptr_t);
inline _invalid_parameter_handler _set_invalid_parameter_handler(_invalid_parameter_handler) { return nullptr; }

// --- misc ---
struct MEMORYSTATUS { DWORD dwLength, dwMemoryLoad; size_t dwTotalPhys, dwAvailPhys, dwTotalPageFile, dwAvailPageFile, dwTotalVirtual, dwAvailVirtual; };
void GlobalMemoryStatus(MEMORYSTATUS* ms);
BOOL PathRemoveFileSpec(char* Path);
BOOL OpenClipboard(HWND);
BOOL EmptyClipboard();
BOOL CloseClipboard();
