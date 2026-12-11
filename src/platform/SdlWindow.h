#pragma once
#include <cstddef>

// SDL2 backed window, event pump and the handful of Win32 window/input calls the
// client still makes. Only built into client targets.

#include "win32_compat.h"

namespace plat
{

// Creates the game window (Vulkan capable). Returns an SDL_Window* as an HWND.
HWND CreateGameWindow(const char* Title, int Width, int Height);
// Size of the primary display in window units (points on macOS). Returns false if it can't be queried.
bool GetDesktopSize(int* Width, int* Height);
void DestroyGameWindow(HWND hWnd);

// Drains the SDL event queue, translating events into WM_* messages that are
// delivered to Proc. Returns false once a quit was requested.
bool PumpEvents(HWND hWnd, WNDPROC Proc);

bool IsWindowActive(HWND hWnd);

}

// --- Win32-style helpers (declared with their Win32 names/signatures) ---
BOOL GetCursorPos(POINT* pt);
BOOL SetCursorPos(int x, int y);
BOOL ScreenToClient(HWND hWnd, POINT* pt);
BOOL ClientToScreen(HWND hWnd, POINT* pt);
BOOL GetClientRect(HWND hWnd, RECT* rc);
BOOL GetWindowRect(HWND hWnd, RECT* rc);
int ShowCursor(BOOL bShow);
HWND GetActiveWindow();
HWND GetFocus();
SHORT GetKeyState(int vk);
SHORT GetAsyncKeyState(int vk);
BOOL PostMessage(HWND hWnd, UINT msg, WPARAM wp, LPARAM lp);
BOOL PostQuitMessage_(int code);
#define PostQuitMessage(c) PostQuitMessage_(c)
BOOL ShowWindow(HWND hWnd, int cmd);
BOOL ClipCursor(const RECT* rc);
HWND SetCapture(HWND hWnd);
BOOL ReleaseCapture();

// Human readable name for a virtual-key code (used for hotkey labels).
bool GetKeyName(char* Buffer, size_t BufferSize, unsigned int vk, bool Extended); // matches cml/MVK.h

// ---------------------------------------------------------------------------
// Raw input state fed by the event pump (the DirectInput replacement reads it).
// Keys are reported as DirectInput scancodes (DIK_*), which is what the game's key
// bindings are stored as.
// ---------------------------------------------------------------------------
namespace plat
{

struct InputKeyEvent { unsigned char Dik; bool Pressed; };

// Removes up to Max queued keyboard events (oldest first).
unsigned DrainKeyEvents(InputKeyEvent* Out, unsigned Max);

// Accumulated pointer movement / wheel notches since the last call.
void ConsumeMouseDelta(int& dx, int& dy, int& wheel);
bool IsMouseButtonDown(int DiButton);	// 0 = left, 1 = right, 2 = middle, 3.. = extra buttons

// Relative mode keeps the pointer captured so camera control never runs into the window edge.
void SetRelativeMouse(bool Enable);

const char* DikName(unsigned char Dik);
int DikToVirtualKey(unsigned char Dik);

struct JoystickState
{
	long X, Y, Z, Rz;
	unsigned long Pov[4];
	unsigned char Buttons[128];
};
bool OpenJoystick(unsigned& Buttons, unsigned& Povs);
void CloseJoystick();
bool ReadJoystick(JoystickState& Out);
bool RumbleJoystick(int XForce, int YForce);

}
