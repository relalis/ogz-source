#pragma once
// Input-method (IME) API stubs. The SDL front-end does not generate WM_IME_* messages, so
// Mint's composition handling is never reached; these only keep the code compiling.
using HIMC = void*;
using HKL = void*;
struct CANDIDATELIST {
	DWORD dwSize, dwStyle, dwCount, dwSelection, dwPageStart, dwPageSize;
	DWORD dwOffset[1];
};
using LPCANDIDATELIST = CANDIDATELIST*;

#define GCS_COMPSTR 0x0008
#define GCS_COMPATTR 0x0010
#define GCS_CURSORPOS 0x0080
#define GCS_RESULTSTR 0x0800
#define NI_COMPOSITIONSTR 0x0015
#define CPS_CANCEL 0x0004
#define IME_CMODE_NATIVE 0x0001
#define ATTR_TARGET_CONVERTED 0x01
#define ATTR_TARGET_NOTCONVERTED 0x03
#define LANG_NEUTRAL 0x00
#define LANG_CHINESE 0x04
#define LANG_ENGLISH 0x09
#define LANG_JAPANESE 0x11
#define LANG_KOREAN 0x12
#define LANG_PORTUGUESE 0x16
#define SUBLANG_CHINESE_TRADITIONAL 0x01
#define PRIMARYLANGID(l) ((WORD)(l) & 0x3ff)
#define SUBLANGID(l) ((WORD)(l) >> 10)
#define VK_NONCONVERT 0x1D
#define VK_CONVERT 0x1C

inline HIMC ImmGetContext(HWND) { return nullptr; }
inline BOOL ImmReleaseContext(HWND, HIMC) { return TRUE; }
inline HIMC ImmAssociateContext(HWND, HIMC) { return nullptr; }
inline LONG ImmGetCompositionString(HIMC, DWORD, void*, DWORD) { return 0; }
inline BOOL ImmGetConversionStatus(HIMC, unsigned long* c, unsigned long* s) { if (c) *c = 0; if (s) *s = 0; return FALSE; }
inline BOOL ImmSetConversionStatus(HIMC, DWORD, DWORD) { return FALSE; }
inline BOOL ImmNotifyIME(HIMC, DWORD, DWORD, DWORD) { return FALSE; }
inline HWND ImmGetDefaultIMEWnd(HWND) { return nullptr; }
inline DWORD ImmGetCandidateList(HIMC, DWORD, CANDIDATELIST*, DWORD) { return 0; }
inline HKL GetKeyboardLayout(DWORD) { return nullptr; }
inline BOOL ImmGetOpenStatus(HIMC) { return FALSE; }
#define IMN_CLOSECANDIDATE 0x0004
#define IMN_OPENCANDIDATE 0x0005
#define IMN_CHANGECANDIDATE 0x0003
#define IME_CMODE_ALPHANUMERIC 0x0000
#define IMC_CLOSESTATUSWINDOW 0x0021

// Global (system wide) hotkeys are not available through SDL; registration always fails.
inline BOOL RegisterHotKey(HWND, int, UINT, UINT) { return FALSE; }
inline BOOL UnregisterHotKey(HWND, int) { return TRUE; }
using ATOM = WORD;
inline ATOM GlobalAddAtom(const char*) { return 0; }
inline ATOM GlobalDeleteAtom(ATOM) { return 0; }
inline LRESULT SendMessage(HWND, UINT, WPARAM, LPARAM) { return 0; }
inline HWND SetFocus(HWND h) { return h; }
