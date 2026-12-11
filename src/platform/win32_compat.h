// Minimal Win32 type/function compatibility for building the Gunz client on UNIX (macOS/Linux).
// Only the vocabulary the engine uses is provided; there is no Win32 emulation beyond that.
#pragma once

#ifndef _WIN32

// Set for every unit compiled as part of the game client (as opposed to the server tools).
#define RS_CLIENT 1

#include <cstdint>
#include <cstddef>
#include <cstring>
#include <cstdlib>
#include <cstdio>
#include <cwchar>
#include <ctime>
#include <string>
#include <algorithm>
#include <unistd.h>
#include <strings.h>
#include <cstdarg>
#include <pthread.h>
#include <chrono>
#include <cmath>
#include <cerrno>
#include <stdexcept>
#include <cstdio>
#include <cfloat>
#include <climits>

#ifndef FALSE
#define FALSE 0
#endif
#ifndef TRUE
#define TRUE 1
#endif

using BYTE = uint8_t;
using WORD = uint16_t;
using DWORD = uint32_t;     // 32-bit on every platform, like on Windows
using UINT = unsigned int;
using INT = int;
using LONG = int32_t;
using ULONG = uint32_t;
using BOOL = int;
using FLOAT = float;
using SHORT = int16_t;
using USHORT = uint16_t;
using LPVOID = void*;
using LPCVOID = const void*;
using PVOID = void*;
using VOID = void;
using LPSTR = char*;
using LPCSTR = const char*;
using LPCTSTR = const char*;
using LPTSTR = char*;
using TCHAR = char;
using WCHAR = wchar_t;
using LPWSTR = wchar_t*;
using LPCWSTR = const wchar_t*;
using HRESULT = int32_t;
using HANDLE = void*;
using HWND = void*;
using HINSTANCE = void*;
using HMODULE = void*;
using HDC = void*;
using HBITMAP = void*;
using HICON = void*;
using HCURSOR = void*;
using HMENU = void*;
using HKEY = void*;
using LPARAM = intptr_t;
using WPARAM = uintptr_t;
using LRESULT = intptr_t;
using DWORD_PTR = uintptr_t;
using INT_PTR = intptr_t;
using UINT_PTR = uintptr_t;
using LONG_PTR = intptr_t;
using ULONG_PTR = uintptr_t;
using LONGLONG = int64_t;
using ULONGLONG = uint64_t;
using __int64 = int64_t;
using QWORD = uint64_t;
using COLORREF = DWORD;
using LPDWORD = DWORD*;
using LPBYTE = BYTE*;
using PBYTE = BYTE*;
using LPBOOL = BOOL*;

#define MAX_PATH 4096
#define CALLBACK
#define WINAPI
#define APIENTRY
#define __stdcall
#define __cdecl
#define __fastcall
#define __forceinline inline __attribute__((always_inline))
#define __declspec(x)
#define _MAX_PATH MAX_PATH
#define INFINITE 0xFFFFFFFFu
#define INVALID_HANDLE_VALUE ((HANDLE)(intptr_t)-1)
#define ZeroMemory(p, n) std::memset((p), 0, (n))
#define CopyMemory(d, s, n) std::memcpy((d), (s), (n))
#define MoveMemory(d, s, n) std::memmove((d), (s), (n))
#define RGB(r, g, b) ((COLORREF)(((BYTE)(r)) | ((WORD)((BYTE)(g)) << 8) | (((DWORD)(BYTE)(b)) << 16)))
#define MAKEWORD(a, b) ((WORD)(((BYTE)(a)) | ((WORD)((BYTE)(b))) << 8))
#define MAKELONG(a, b) ((LONG)(((WORD)(a)) | ((DWORD)((WORD)(b))) << 16))
#define LOWORD(l) ((WORD)(((DWORD_PTR)(l)) & 0xffff))
#define HIWORD(l) ((WORD)((((DWORD_PTR)(l)) >> 16) & 0xffff))
#define LOBYTE(w) ((BYTE)(((DWORD_PTR)(w)) & 0xff))
#define HIBYTE(w) ((BYTE)((((DWORD_PTR)(w)) >> 8) & 0xff))
#define UNREFERENCED_PARAMETER(P) (void)(P)
#define ARRAYSIZE(a) (sizeof(a) / sizeof((a)[0]))
#ifndef _countof
#define _countof(a) (sizeof(a) / sizeof((a)[0]))
#endif
#define __FUNCTION__ __func__

#define S_OK ((HRESULT)0)
#define S_FALSE ((HRESULT)1)
#define E_FAIL ((HRESULT)0x80004005)
#define E_INVALIDARG ((HRESULT)0x80070057)
#define E_OUTOFMEMORY ((HRESULT)0x8007000E)
#define E_NOTIMPL ((HRESULT)0x80004001)
#define FAILED(hr) (((HRESULT)(hr)) < 0)
#define SUCCEEDED(hr) (((HRESULT)(hr)) >= 0)

struct POINT { LONG x, y; };
struct SIZE { LONG cx, cy; };
struct RECT { LONG left, top, right, bottom; };
using LPRECT = RECT*;
using LPPOINT = POINT*;
using POINTL = POINT;

struct PALETTEENTRY { BYTE peRed, peGreen, peBlue, peFlags; };
using INT64 = int64_t;
using UINT64 = uint64_t;
#define _CRT_WARN 0
#define _RPT0(t, m) ((void)0)
#define _RPT1(t, m, a) ((void)0)
#define _aligned_malloc(sz, al) aligned_alloc((al), (((sz) + (al) - 1) / (al)) * (al))
#define _aligned_free(p) free(p)
#define sscanf_s sscanf
#define _snscanf sscanf
#define _MAX_DRIVE 3
#define _MAX_DIR 256
#define _MAX_FNAME 256
#define _MAX_EXT 256
inline unsigned char _BitScanReverse(unsigned long* index, unsigned long mask) {
	if (!mask) return 0; *index = 31 - __builtin_clz((unsigned)mask); return 1; }
inline unsigned char _BitScanForward(unsigned long* index, unsigned long mask) {
	if (!mask) return 0; *index = __builtin_ctz((unsigned)mask); return 1; }
// Splits "dir/name.ext" the way MSVC's _splitpath does (drive is always empty).
inline void _splitpath(const char* path, char* drive, char* dir, char* fname, char* ext) {
	if (drive) drive[0] = 0;
	const char* slash = std::strrchr(path, '/');
	const char* back = std::strrchr(path, '\\');
	if (back && (!slash || back > slash)) slash = back;
	const char* base = slash ? slash + 1 : path;
	if (dir) { size_t n = slash ? (size_t)(slash - path + 1) : 0; std::memcpy(dir, path, n); dir[n] = 0; }
	const char* dot = std::strrchr(base, '.');
	size_t nameLen = dot ? (size_t)(dot - base) : std::strlen(base);
	if (fname) { std::memcpy(fname, base, nameLen); fname[nameLen] = 0; }
	if (ext) { std::strcpy(ext, dot ? dot : ""); }
}
inline int _splitpath_s(const char* path, char* drive, char* dir, char* fname, char* ext) {
	_splitpath(path, drive, dir, fname, ext); return 0; }
template <size_t A, size_t B, size_t C, size_t D>
inline int _splitpath_s(const char* path, char(&drive)[A], char(&dir)[B], char(&fname)[C], char(&ext)[D]) {
	_splitpath(path, drive, dir, fname, ext); return 0; }
inline void _makepath(char* path, const char* drive, const char* dir, const char* fname, const char* ext) {
	path[0] = 0;
	if (dir) std::strcat(path, dir);
	if (dir && *dir && dir[std::strlen(dir) - 1] != '/' && dir[std::strlen(dir) - 1] != '\\') std::strcat(path, "/");
	if (fname) std::strcat(path, fname);
	if (ext && *ext) { if (*ext != '.') std::strcat(path, "."); std::strcat(path, ext); }
}
inline int64_t QueryPerformanceNs();
union LARGE_INTEGER { struct { DWORD LowPart; LONG HighPart; }; int64_t QuadPart; };
inline BOOL QueryPerformanceCounter(LARGE_INTEGER* li) { li->QuadPart = QueryPerformanceNs(); return TRUE; }
inline BOOL QueryPerformanceFrequency(LARGE_INTEGER* li) { li->QuadPart = 1000000000ll; return TRUE; }
struct GUID { uint32_t Data1; uint16_t Data2, Data3; uint8_t Data4[8]; };
using CLSID = GUID;

// string functions
#define _stricmp strcasecmp
#define stricmp strcasecmp
#define _strnicmp strncasecmp
#define strnicmp strncasecmp
#define _strdup strdup
#define _snprintf snprintf
#define _vsnprintf vsnprintf
#define _wcsicmp wcscasecmp
#define _atoi64 atoll
#define _unlink unlink
#define _access access
#define _getcwd getcwd
#define _chdir chdir
#define _fileno fileno
#define _isnan std::isnan
#define _finite std::isfinite

inline char* _strlwr(char* s) { for (char* p = s; *p; ++p) *p = (char)tolower((unsigned char)*p); return s; }
inline char* _strupr(char* s) { for (char* p = s; *p; ++p) *p = (char)toupper((unsigned char)*p); return s; }
inline char* strlwr(char* s) { return _strlwr(s); }
inline char* strupr(char* s) { return _strupr(s); }
inline char* _itoa(int v, char* buf, int radix) {
	if (radix == 16) std::snprintf(buf, 34, "%x", v); else std::snprintf(buf, 34, "%d", v); return buf; }
template <size_t N> inline int strcpy_s(char(&d)[N], const char* s) { std::strncpy(d, s, N - 1); d[N - 1] = 0; return 0; }
inline int strcpy_s(char* d, size_t n, const char* s) { std::strncpy(d, s, n - 1); d[n - 1] = 0; return 0; }
template <size_t N> inline int strcat_s(char(&d)[N], const char* s) { std::strncat(d, s, N - std::strlen(d) - 1); return 0; }
inline int strcat_s(char* d, size_t n, const char* s) { std::strncat(d, s, n - std::strlen(d) - 1); return 0; }
template <size_t N> inline int sprintf_s(char(&d)[N], const char* fmt, ...) __attribute__((format(printf, 2, 3)));
template <size_t N> inline int sprintf_s(char(&d)[N], const char* fmt, ...) {
	va_list ap; va_start(ap, fmt); int r = std::vsnprintf(d, N, fmt, ap); va_end(ap); return r; }

// time
inline void Sleep(DWORD ms) { usleep(ms * 1000u); }

inline DWORD timeGetTime() {
	using namespace std::chrono;
	return (DWORD)duration_cast<milliseconds>(steady_clock::now().time_since_epoch()).count();
}
inline DWORD GetTickCount() { return timeGetTime(); }
inline int64_t QueryPerformanceNs() {
	using namespace std::chrono;
	return duration_cast<nanoseconds>(steady_clock::now().time_since_epoch()).count();
}
inline void OutputDebugStringA(const char* s) { std::fputs(s, stderr); }
#define OutputDebugString OutputDebugStringA
inline DWORD GetCurrentThreadId() { return (DWORD)(uintptr_t)pthread_self(); }

// ---------------------------------------------------------------------------
// Window messages. The client keeps its Win32-style message handlers (Mint's
// ProcessEvent and Gunz's WndProc); on non-Windows platforms the SDL event
// pump (platform/SdlWindow.cpp) translates SDL events into these messages.
// ---------------------------------------------------------------------------
#define WM_NULL 0x0000
#define WM_CREATE 0x0001
#define WM_DESTROY 0x0002
#define WM_SIZE 0x0005
#define WM_ACTIVATE 0x0006
#define WM_SETFOCUS 0x0007
#define WM_KILLFOCUS 0x0008
#define WM_PAINT 0x000F
#define WM_CLOSE 0x0010
#define WM_QUIT 0x0012
#define WM_ACTIVATEAPP 0x001C
#define WM_SETCURSOR 0x0020
#define WM_KEYDOWN 0x0100
#define WM_KEYUP 0x0101
#define WM_CHAR 0x0102
#define WM_SYSKEYDOWN 0x0104
#define WM_SYSKEYUP 0x0105
#define WM_SYSCHAR 0x0106
#define WM_SYSCOMMAND 0x0112
#define WM_MOUSEMOVE 0x0200
#define WM_LBUTTONDOWN 0x0201
#define WM_LBUTTONUP 0x0202
#define WM_LBUTTONDBLCLK 0x0203
#define WM_RBUTTONDOWN 0x0204
#define WM_RBUTTONUP 0x0205
#define WM_RBUTTONDBLCLK 0x0206
#define WM_MBUTTONDOWN 0x0207
#define WM_MBUTTONUP 0x0208
#define WM_MBUTTONDBLCLK 0x0209
#define WM_MOUSEWHEEL 0x020A
#define WM_HOTKEY 0x0312
#define WM_INPUTLANGCHANGE 0x0051
#define WM_IME_SETCONTEXT 0x0281
#define WM_IME_NOTIFY 0x0282
#define WM_IME_CONTROL 0x0283
#define WM_IME_STARTCOMPOSITION 0x010D
#define WM_IME_ENDCOMPOSITION 0x010E
#define WM_IME_COMPOSITION 0x010F
#define WM_USER 0x0400
#define SC_KEYMENU 0xF100
#define SC_NEXTWINDOW 0xF040
#define SC_PREVWINDOW 0xF050
#define SW_HIDE 0
#define SW_SHOW 5
#define SW_MINIMIZE 6
#define SW_RESTORE 9
#define WHEEL_DELTA 120
#define MK_LBUTTON 0x0001
#define MK_RBUTTON 0x0002
#define MK_SHIFT 0x0004
#define MK_CONTROL 0x0008
#define MK_MBUTTON 0x0010

#define MAKELPARAM(l, h) ((LPARAM)(DWORD)MAKELONG(l, h))
#define MAKEWPARAM(l, h) ((WPARAM)(DWORD)MAKELONG(l, h))
#define GET_WHEEL_DELTA_WPARAM(wp) ((short)HIWORD(wp))
#define GET_X_LPARAM(lp) ((int)(short)LOWORD(lp))
#define GET_Y_LPARAM(lp) ((int)(short)HIWORD(lp))

// Virtual-key codes (values identical to Windows so Mint's key tables keep working).
#define VK_LBUTTON 0x01
#define VK_RBUTTON 0x02
#define VK_CANCEL 0x03
#define VK_MBUTTON 0x04
#define VK_BACK 0x08
#define VK_TAB 0x09
#define VK_CLEAR 0x0C
#define VK_RETURN 0x0D
#define VK_SHIFT 0x10
#define VK_CONTROL 0x11
#define VK_MENU 0x12
#define VK_PAUSE 0x13
#define VK_CAPITAL 0x14
#define VK_ESCAPE 0x1B
#define VK_SPACE 0x20
#define VK_PRIOR 0x21
#define VK_NEXT 0x22
#define VK_END 0x23
#define VK_HOME 0x24
#define VK_LEFT 0x25
#define VK_UP 0x26
#define VK_RIGHT 0x27
#define VK_DOWN 0x28
#define VK_SNAPSHOT 0x2C
#define VK_INSERT 0x2D
#define VK_DELETE 0x2E
#define VK_LWIN 0x5B
#define VK_RWIN 0x5C
#define VK_APPS 0x5D
#define VK_NUMPAD0 0x60
#define VK_NUMPAD1 0x61
#define VK_NUMPAD2 0x62
#define VK_NUMPAD3 0x63
#define VK_NUMPAD4 0x64
#define VK_NUMPAD5 0x65
#define VK_NUMPAD6 0x66
#define VK_NUMPAD7 0x67
#define VK_NUMPAD8 0x68
#define VK_NUMPAD9 0x69
#define VK_MULTIPLY 0x6A
#define VK_ADD 0x6B
#define VK_SEPARATOR 0x6C
#define VK_SUBTRACT 0x6D
#define VK_DECIMAL 0x6E
#define VK_DIVIDE 0x6F
#define VK_F1 0x70
#define VK_F2 0x71
#define VK_F3 0x72
#define VK_F4 0x73
#define VK_F5 0x74
#define VK_F6 0x75
#define VK_F7 0x76
#define VK_F8 0x77
#define VK_F9 0x78
#define VK_F10 0x79
#define VK_F11 0x7A
#define VK_F12 0x7B
#define VK_NUMLOCK 0x90
#define VK_SCROLL 0x91
#define VK_LSHIFT 0xA0
#define VK_RSHIFT 0xA1
#define VK_LCONTROL 0xA2
#define VK_RCONTROL 0xA3
#define VK_LMENU 0xA4
#define VK_RMENU 0xA5
#define VK_OEM_1 0xBA
#define VK_OEM_PLUS 0xBB
#define VK_OEM_COMMA 0xBC
#define VK_OEM_MINUS 0xBD
#define VK_OEM_PERIOD 0xBE
#define VK_OEM_2 0xBF
#define VK_OEM_3 0xC0
#define VK_OEM_4 0xDB
#define VK_OEM_5 0xDC
#define VK_OEM_6 0xDD
#define VK_OEM_7 0xDE

using WNDPROC = LRESULT (*)(HWND, unsigned int, WPARAM, LPARAM);
#define DefWindowProc(h, m, w, l) ((LRESULT)0)
#define PASCAL
#define FAR
#define IDI_ICON1 101

inline int fopen_s(FILE** f, const char* name, const char* mode) { *f = std::fopen(name, mode); return *f ? 0 : errno; }
inline int strncpy_s(char* d, size_t n, const char* s, size_t count) {
	size_t i = 0; for (; i < count && i + 1 < n && s[i]; ++i) d[i] = s[i]; d[i] = 0; return 0; }
template <size_t N> inline int strncpy_s(char(&d)[N], const char* s, size_t count) { return strncpy_s(d, N, s, count); }
template <size_t N> inline int _strupr_s(char(&d)[N]) { _strupr(d); return 0; }
template <size_t N> inline int _strlwr_s(char(&d)[N]) { _strlwr(d); return 0; }
inline int _strupr_s(char* d, size_t) { _strupr(d); return 0; }
inline int _strlwr_s(char* d, size_t) { _strlwr(d); return 0; }
template <size_t N> inline int _snprintf_s(char(&d)[N], size_t, const char* fmt, ...) __attribute__((format(printf, 3, 4)));
template <size_t N> inline int _snprintf_s(char(&d)[N], size_t, const char* fmt, ...) {
	va_list ap; va_start(ap, fmt); int r = std::vsnprintf(d, N, fmt, ap); va_end(ap); return r; }
#define _TRUNCATE ((size_t)-1)
#include "win32_ime_stub.h"
#include "win32_system.h"
#include "SdlWindow.h"

#endif // !_WIN32
