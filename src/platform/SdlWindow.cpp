#include "SdlWindow.h"
#include <SDL.h>
#include <SDL_vulkan.h>
#include <cstring>
#include <deque>
#include <algorithm>
#include "dik_codes.h"

namespace
{

struct PostedMessage { UINT msg; WPARAM wp; LPARAM lp; };
std::deque<PostedMessage> g_posted;
bool g_quit = false;
bool g_active = true;
bool g_keyHeld[SDL_NUM_SCANCODES];

std::deque<plat::InputKeyEvent> g_keyEvents;
int g_mouseDX = 0, g_mouseDY = 0, g_mouseWheel = 0;
SDL_Joystick* g_joystick = nullptr;

struct DikEntry { SDL_Scancode Sc; unsigned char Dik; };
const DikEntry kDikTable[] = {
	{SDL_SCANCODE_ESCAPE, DIK_ESCAPE},
	{SDL_SCANCODE_1, DIK_1}, {SDL_SCANCODE_2, DIK_2}, {SDL_SCANCODE_3, DIK_3}, {SDL_SCANCODE_4, DIK_4},
	{SDL_SCANCODE_5, DIK_5}, {SDL_SCANCODE_6, DIK_6}, {SDL_SCANCODE_7, DIK_7}, {SDL_SCANCODE_8, DIK_8},
	{SDL_SCANCODE_9, DIK_9}, {SDL_SCANCODE_0, DIK_0}, {SDL_SCANCODE_MINUS, DIK_MINUS}, {SDL_SCANCODE_EQUALS, DIK_EQUALS},
	{SDL_SCANCODE_BACKSPACE, DIK_BACK}, {SDL_SCANCODE_TAB, DIK_TAB},
	{SDL_SCANCODE_Q, DIK_Q}, {SDL_SCANCODE_W, DIK_W}, {SDL_SCANCODE_E, DIK_E}, {SDL_SCANCODE_R, DIK_R},
	{SDL_SCANCODE_T, DIK_T}, {SDL_SCANCODE_Y, DIK_Y}, {SDL_SCANCODE_U, DIK_U}, {SDL_SCANCODE_I, DIK_I},
	{SDL_SCANCODE_O, DIK_O}, {SDL_SCANCODE_P, DIK_P}, {SDL_SCANCODE_LEFTBRACKET, DIK_LBRACKET},
	{SDL_SCANCODE_RIGHTBRACKET, DIK_RBRACKET}, {SDL_SCANCODE_RETURN, DIK_RETURN}, {SDL_SCANCODE_LCTRL, DIK_LCONTROL},
	{SDL_SCANCODE_A, DIK_A}, {SDL_SCANCODE_S, DIK_S}, {SDL_SCANCODE_D, DIK_D}, {SDL_SCANCODE_F, DIK_F},
	{SDL_SCANCODE_G, DIK_G}, {SDL_SCANCODE_H, DIK_H}, {SDL_SCANCODE_J, DIK_J}, {SDL_SCANCODE_K, DIK_K},
	{SDL_SCANCODE_L, DIK_L}, {SDL_SCANCODE_SEMICOLON, DIK_SEMICOLON}, {SDL_SCANCODE_APOSTROPHE, DIK_APOSTROPHE},
	{SDL_SCANCODE_GRAVE, DIK_GRAVE}, {SDL_SCANCODE_LSHIFT, DIK_LSHIFT}, {SDL_SCANCODE_BACKSLASH, DIK_BACKSLASH},
	{SDL_SCANCODE_Z, DIK_Z}, {SDL_SCANCODE_X, DIK_X}, {SDL_SCANCODE_C, DIK_C}, {SDL_SCANCODE_V, DIK_V},
	{SDL_SCANCODE_B, DIK_B}, {SDL_SCANCODE_N, DIK_N}, {SDL_SCANCODE_M, DIK_M}, {SDL_SCANCODE_COMMA, DIK_COMMA},
	{SDL_SCANCODE_PERIOD, DIK_PERIOD}, {SDL_SCANCODE_SLASH, DIK_SLASH}, {SDL_SCANCODE_RSHIFT, DIK_RSHIFT},
	{SDL_SCANCODE_KP_MULTIPLY, DIK_MULTIPLY}, {SDL_SCANCODE_LALT, DIK_LMENU}, {SDL_SCANCODE_SPACE, DIK_SPACE},
	{SDL_SCANCODE_CAPSLOCK, DIK_CAPITAL},
	{SDL_SCANCODE_F1, DIK_F1}, {SDL_SCANCODE_F2, DIK_F2}, {SDL_SCANCODE_F3, DIK_F3}, {SDL_SCANCODE_F4, DIK_F4},
	{SDL_SCANCODE_F5, DIK_F5}, {SDL_SCANCODE_F6, DIK_F6}, {SDL_SCANCODE_F7, DIK_F7}, {SDL_SCANCODE_F8, DIK_F8},
	{SDL_SCANCODE_F9, DIK_F9}, {SDL_SCANCODE_F10, DIK_F10}, {SDL_SCANCODE_F11, DIK_F11}, {SDL_SCANCODE_F12, DIK_F12},
	{SDL_SCANCODE_NUMLOCKCLEAR, DIK_NUMLOCK}, {SDL_SCANCODE_SCROLLLOCK, DIK_SCROLL},
	{SDL_SCANCODE_KP_7, DIK_NUMPAD7}, {SDL_SCANCODE_KP_8, DIK_NUMPAD8}, {SDL_SCANCODE_KP_9, DIK_NUMPAD9},
	{SDL_SCANCODE_KP_MINUS, DIK_SUBTRACT}, {SDL_SCANCODE_KP_4, DIK_NUMPAD4}, {SDL_SCANCODE_KP_5, DIK_NUMPAD5},
	{SDL_SCANCODE_KP_6, DIK_NUMPAD6}, {SDL_SCANCODE_KP_PLUS, DIK_ADD}, {SDL_SCANCODE_KP_1, DIK_NUMPAD1},
	{SDL_SCANCODE_KP_2, DIK_NUMPAD2}, {SDL_SCANCODE_KP_3, DIK_NUMPAD3}, {SDL_SCANCODE_KP_0, DIK_NUMPAD0},
	{SDL_SCANCODE_KP_PERIOD, DIK_DECIMAL}, {SDL_SCANCODE_NONUSBACKSLASH, DIK_OEM_102},
	{SDL_SCANCODE_KP_ENTER, DIK_NUMPADENTER}, {SDL_SCANCODE_RCTRL, DIK_RCONTROL}, {SDL_SCANCODE_KP_DIVIDE, DIK_DIVIDE},
	{SDL_SCANCODE_PRINTSCREEN, DIK_SYSRQ}, {SDL_SCANCODE_RALT, DIK_RMENU}, {SDL_SCANCODE_PAUSE, DIK_PAUSE},
	{SDL_SCANCODE_HOME, DIK_HOME}, {SDL_SCANCODE_UP, DIK_UP}, {SDL_SCANCODE_PAGEUP, DIK_PRIOR},
	{SDL_SCANCODE_LEFT, DIK_LEFT}, {SDL_SCANCODE_RIGHT, DIK_RIGHT}, {SDL_SCANCODE_END, DIK_END},
	{SDL_SCANCODE_DOWN, DIK_DOWN}, {SDL_SCANCODE_PAGEDOWN, DIK_NEXT}, {SDL_SCANCODE_INSERT, DIK_INSERT},
	{SDL_SCANCODE_DELETE, DIK_DELETE}, {SDL_SCANCODE_LGUI, DIK_LWIN}, {SDL_SCANCODE_RGUI, DIK_RWIN},
	{SDL_SCANCODE_APPLICATION, DIK_APPS},
};

unsigned char ScancodeToDik(SDL_Scancode sc)
{
	static unsigned char Map[SDL_NUM_SCANCODES];
	static bool Built = false;
	if (!Built)
	{
		for (auto& e : kDikTable) Map[e.Sc] = e.Dik;
		Built = true;
	}
	return sc < SDL_NUM_SCANCODES ? Map[sc] : 0;
}

SDL_Window* W(HWND h) { return static_cast<SDL_Window*>(h); }

// SDL scancode -> Windows virtual-key code.
int ScancodeToVK(SDL_Scancode sc)
{
	if (sc >= SDL_SCANCODE_A && sc <= SDL_SCANCODE_Z) return 'A' + (sc - SDL_SCANCODE_A);
	if (sc >= SDL_SCANCODE_1 && sc <= SDL_SCANCODE_9) return '1' + (sc - SDL_SCANCODE_1);
	if (sc == SDL_SCANCODE_0) return '0';
	if (sc >= SDL_SCANCODE_F1 && sc <= SDL_SCANCODE_F12) return VK_F1 + (sc - SDL_SCANCODE_F1);
	if (sc >= SDL_SCANCODE_KP_1 && sc <= SDL_SCANCODE_KP_9) return VK_NUMPAD1 + (sc - SDL_SCANCODE_KP_1);
	switch (sc)
	{
	case SDL_SCANCODE_KP_0: return VK_NUMPAD0;
	case SDL_SCANCODE_RETURN: case SDL_SCANCODE_KP_ENTER: return VK_RETURN;
	case SDL_SCANCODE_ESCAPE: return VK_ESCAPE;
	case SDL_SCANCODE_BACKSPACE: return VK_BACK;
	case SDL_SCANCODE_TAB: return VK_TAB;
	case SDL_SCANCODE_SPACE: return VK_SPACE;
	case SDL_SCANCODE_MINUS: return VK_OEM_MINUS;
	case SDL_SCANCODE_EQUALS: return VK_OEM_PLUS;
	case SDL_SCANCODE_LEFTBRACKET: return VK_OEM_4;
	case SDL_SCANCODE_RIGHTBRACKET: return VK_OEM_6;
	case SDL_SCANCODE_BACKSLASH: return VK_OEM_5;
	case SDL_SCANCODE_SEMICOLON: return VK_OEM_1;
	case SDL_SCANCODE_APOSTROPHE: return VK_OEM_7;
	case SDL_SCANCODE_GRAVE: return VK_OEM_3;
	case SDL_SCANCODE_COMMA: return VK_OEM_COMMA;
	case SDL_SCANCODE_PERIOD: return VK_OEM_PERIOD;
	case SDL_SCANCODE_SLASH: return VK_OEM_2;
	case SDL_SCANCODE_CAPSLOCK: return VK_CAPITAL;
	case SDL_SCANCODE_PRINTSCREEN: return VK_SNAPSHOT;
	case SDL_SCANCODE_SCROLLLOCK: return VK_SCROLL;
	case SDL_SCANCODE_PAUSE: return VK_PAUSE;
	case SDL_SCANCODE_INSERT: return VK_INSERT;
	case SDL_SCANCODE_HOME: return VK_HOME;
	case SDL_SCANCODE_PAGEUP: return VK_PRIOR;
	case SDL_SCANCODE_DELETE: return VK_DELETE;
	case SDL_SCANCODE_END: return VK_END;
	case SDL_SCANCODE_PAGEDOWN: return VK_NEXT;
	case SDL_SCANCODE_RIGHT: return VK_RIGHT;
	case SDL_SCANCODE_LEFT: return VK_LEFT;
	case SDL_SCANCODE_DOWN: return VK_DOWN;
	case SDL_SCANCODE_UP: return VK_UP;
	case SDL_SCANCODE_NUMLOCKCLEAR: return VK_NUMLOCK;
	case SDL_SCANCODE_KP_DIVIDE: return VK_DIVIDE;
	case SDL_SCANCODE_KP_MULTIPLY: return VK_MULTIPLY;
	case SDL_SCANCODE_KP_MINUS: return VK_SUBTRACT;
	case SDL_SCANCODE_KP_PLUS: return VK_ADD;
	case SDL_SCANCODE_KP_PERIOD: return VK_DECIMAL;
	case SDL_SCANCODE_LSHIFT: return VK_LSHIFT;
	case SDL_SCANCODE_RSHIFT: return VK_RSHIFT;
	case SDL_SCANCODE_LCTRL: return VK_LCONTROL;
	case SDL_SCANCODE_RCTRL: return VK_RCONTROL;
	case SDL_SCANCODE_LALT: return VK_LMENU;
	case SDL_SCANCODE_RALT: return VK_RMENU;
	case SDL_SCANCODE_LGUI: return VK_LWIN;
	case SDL_SCANCODE_RGUI: return VK_RWIN;
	case SDL_SCANCODE_APPLICATION: return VK_APPS;
	default: return 0;
	}
}

bool IsExtended(SDL_Scancode sc)
{
	switch (sc)
	{
	case SDL_SCANCODE_RCTRL: case SDL_SCANCODE_RALT: case SDL_SCANCODE_INSERT: case SDL_SCANCODE_DELETE:
	case SDL_SCANCODE_HOME: case SDL_SCANCODE_END: case SDL_SCANCODE_PAGEUP: case SDL_SCANCODE_PAGEDOWN:
	case SDL_SCANCODE_LEFT: case SDL_SCANCODE_RIGHT: case SDL_SCANCODE_UP: case SDL_SCANCODE_DOWN:
	case SDL_SCANCODE_KP_DIVIDE: case SDL_SCANCODE_KP_ENTER:
		return true;
	default: return false;
	}
}

WPARAM ButtonState()
{
	Uint32 b = SDL_GetMouseState(nullptr, nullptr);
	SDL_Keymod m = SDL_GetModState();
	WPARAM w = 0;
	if (b & SDL_BUTTON_LMASK) w |= MK_LBUTTON;
	if (b & SDL_BUTTON_RMASK) w |= MK_RBUTTON;
	if (b & SDL_BUTTON_MMASK) w |= MK_MBUTTON;
	if (m & KMOD_SHIFT) w |= MK_SHIFT;
	if (m & KMOD_CTRL) w |= MK_CONTROL;
	return w;
}

void Deliver(HWND hWnd, WNDPROC Proc, UINT msg, WPARAM wp, LPARAM lp)
{
	if (Proc) Proc(hWnd, msg, wp, lp);
}

// Appends UTF-8 text as WM_CHAR messages. The client's text widgets expect single
// UTF-16 code units for non-ANSI input, which is what Windows delivers for a
// Unicode window; ASCII passes through unchanged.
void DeliverText(HWND hWnd, WNDPROC Proc, const char* utf8)
{
	const unsigned char* p = reinterpret_cast<const unsigned char*>(utf8);
	while (*p)
	{
		Uint32 cp; int n;
		if (*p < 0x80) { cp = *p; n = 1; }
		else if ((*p & 0xE0) == 0xC0) { cp = *p & 0x1F; n = 2; }
		else if ((*p & 0xF0) == 0xE0) { cp = *p & 0x0F; n = 3; }
		else if ((*p & 0xF8) == 0xF0) { cp = *p & 0x07; n = 4; }
		else { ++p; continue; }
		for (int i = 1; i < n; ++i)
		{
			if ((p[i] & 0xC0) != 0x80) { n = i; break; }
			cp = (cp << 6) | (p[i] & 0x3F);
		}
		p += n;
		if (cp < 0x20 || cp == 0x7F) continue;
		if (cp > 0xFFFF)
		{
			cp -= 0x10000;
			Deliver(hWnd, Proc, WM_CHAR, 0xD800 + (cp >> 10), 1);
			Deliver(hWnd, Proc, WM_CHAR, 0xDC00 + (cp & 0x3FF), 1);
		}
		else
			Deliver(hWnd, Proc, WM_CHAR, cp, 1);
	}
}

void HandleMouseButton(HWND hWnd, WNDPROC Proc, const SDL_MouseButtonEvent& e)
{
	UINT down, up, dbl;
	switch (e.button)
	{
	case SDL_BUTTON_LEFT: down = WM_LBUTTONDOWN; up = WM_LBUTTONUP; dbl = WM_LBUTTONDBLCLK; break;
	case SDL_BUTTON_RIGHT: down = WM_RBUTTONDOWN; up = WM_RBUTTONUP; dbl = WM_RBUTTONDBLCLK; break;
	case SDL_BUTTON_MIDDLE: down = WM_MBUTTONDOWN; up = WM_MBUTTONUP; dbl = WM_MBUTTONDBLCLK; break;
	default: return;
	}
	LPARAM lp = MAKELPARAM(e.x, e.y);
	WPARAM wp = ButtonState();
	if (e.type == SDL_MOUSEBUTTONUP)
	{
		Deliver(hWnd, Proc, up, wp, lp);
		return;
	}
	bool isDouble = e.clicks >= 2;
	if (isDouble)
		Deliver(hWnd, Proc, dbl, wp, lp);
	else
		Deliver(hWnd, Proc, down, wp, lp);
}

} // namespace

namespace plat
{

static bool EnsureVideo()
{
	if (SDL_WasInit(SDL_INIT_VIDEO))
		return true;
	// macOS: switch to fullscreen immediately, covering the menu bar and Dock, instead of sliding into a
	// new Space. This is what makes "borderless" look like a real borderless fullscreen window.
	SDL_SetHint(SDL_HINT_VIDEO_MAC_FULLSCREEN_SPACES, "0");
	return SDL_Init(SDL_INIT_VIDEO | SDL_INIT_EVENTS) == 0;
}

bool GetDesktopSize(int* Width, int* Height)
{
	if (!EnsureVideo())
		return false;
	SDL_DisplayMode dm;
	if (SDL_GetDesktopDisplayMode(0, &dm) != 0)
		return false;
	*Width = dm.w;
	*Height = dm.h;
	return true;
}

HWND CreateGameWindow(const char* Title, int Width, int Height)
{
	if (!EnsureVideo())
		return nullptr;
	// The engine does all its layout in raw pixels, so deliberately do not request a
	// HiDPI drawable: on Retina displays macOS scales the window for us.
	SDL_Window* w = SDL_CreateWindow(Title, SDL_WINDOWPOS_CENTERED, SDL_WINDOWPOS_CENTERED,
		Width, Height, SDL_WINDOW_VULKAN | SDL_WINDOW_SHOWN);
	if (w)
		SDL_StartTextInput();
	return w;
}

void DestroyGameWindow(HWND hWnd)
{
	if (hWnd) SDL_DestroyWindow(W(hWnd));
}

bool IsWindowActive(HWND hWnd)
{
	return g_active;
}

bool PumpEvents(HWND hWnd, WNDPROC Proc)
{
	// Messages posted by the game (PostMessage) are delivered first, like a Win32 queue.
	while (!g_posted.empty())
	{
		auto m = g_posted.front();
		g_posted.pop_front();
		Deliver(hWnd, Proc, m.msg, m.wp, m.lp);
	}

	SDL_Event e;
	while (SDL_PollEvent(&e))
	{
		switch (e.type)
		{
		case SDL_QUIT:
			Deliver(hWnd, Proc, WM_CLOSE, 0, 0);
			break;
		case SDL_WINDOWEVENT:
			if (e.window.event == SDL_WINDOWEVENT_FOCUS_GAINED)
			{
				g_active = true;
				Deliver(hWnd, Proc, WM_ACTIVATEAPP, TRUE, 0);
			}
			else if (e.window.event == SDL_WINDOWEVENT_FOCUS_LOST)
			{
				g_active = false;
				SDL_SetRelativeMouseMode(SDL_FALSE); // give the mouse back; the game re-enables it on the next frame in a match
				Deliver(hWnd, Proc, WM_ACTIVATEAPP, FALSE, 0);
			}
			else if (e.window.event == SDL_WINDOWEVENT_CLOSE)
				Deliver(hWnd, Proc, WM_CLOSE, 0, 0);
			break;
		case SDL_KEYDOWN:
		case SDL_KEYUP:
		{
			if (!e.key.repeat)
			{
				if (auto dik = ScancodeToDik(e.key.keysym.scancode))
				{
					if (g_keyEvents.size() < 256)
						g_keyEvents.push_back({ dik, e.type == SDL_KEYDOWN });
				}
			}
			int vk = ScancodeToVK(e.key.keysym.scancode);
			if (!vk) break;
			bool down = e.type == SDL_KEYDOWN;
			bool alt = (SDL_GetModState() & KMOD_ALT) != 0;
			bool repeat = e.key.repeat != 0;
			LPARAM lp = 1 | ((LPARAM)(e.key.keysym.scancode & 0xFF) << 16);
			if (IsExtended(e.key.keysym.scancode)) lp |= (1 << 24);
			if (repeat || !down) lp |= (1 << 30);
			if (!down) lp |= ((LPARAM)1 << 31);
			g_keyHeld[e.key.keysym.scancode] = down;
			// Plain Alt+key goes through the SYS variants on Windows.
			UINT msg = down ? (alt ? WM_SYSKEYDOWN : WM_KEYDOWN) : (alt ? WM_SYSKEYUP : WM_KEYUP);
			Deliver(hWnd, Proc, msg, vk, lp);
			if (down)
			{
				// Control characters are delivered as WM_CHAR on Windows; text proper arrives via SDL_TEXTINPUT.
				switch (vk)
				{
				case VK_BACK: Deliver(hWnd, Proc, WM_CHAR, 8, lp); break;
				case VK_TAB: Deliver(hWnd, Proc, WM_CHAR, 9, lp); break;
				case VK_RETURN: Deliver(hWnd, Proc, WM_CHAR, 13, lp); break;
				case VK_ESCAPE: Deliver(hWnd, Proc, WM_CHAR, 27, lp); break;
				}
			}
			break;
		}
		case SDL_TEXTINPUT:
			DeliverText(hWnd, Proc, e.text.text);
			break;
		case SDL_MOUSEMOTION:
			g_mouseDX += e.motion.xrel;
			g_mouseDY += e.motion.yrel;
			Deliver(hWnd, Proc, WM_MOUSEMOVE, ButtonState(), MAKELPARAM(e.motion.x, e.motion.y));
			break;
		case SDL_MOUSEBUTTONDOWN:
		case SDL_MOUSEBUTTONUP:
			HandleMouseButton(hWnd, Proc, e.button);
			break;
		case SDL_MOUSEWHEEL:
		{
			int x, y;
			SDL_GetMouseState(&x, &y);
			g_mouseWheel += e.wheel.direction == SDL_MOUSEWHEEL_FLIPPED ? -e.wheel.y : e.wheel.y;
			int delta = e.wheel.y * WHEEL_DELTA;
			if (e.wheel.direction == SDL_MOUSEWHEEL_FLIPPED) delta = -delta;
			// Windows reports the wheel position in screen coordinates.
			POINT pt{ x, y };
			ClientToScreen(hWnd, &pt);
			Deliver(hWnd, Proc, WM_MOUSEWHEEL, MAKEWPARAM(ButtonState(), (WORD)(short)delta), MAKELPARAM(pt.x, pt.y));
			break;
		}
		default:
			break;
		}
	}
	return !g_quit;
}

} // namespace plat

BOOL GetCursorPos(POINT* pt)
{
	int x, y;
	SDL_GetGlobalMouseState(&x, &y);
	pt->x = x; pt->y = y;
	return TRUE;
}

BOOL SetCursorPos(int x, int y)
{
	// In relative mode the game's per-frame "recentre the cursor" is unnecessary and would only add bogus motion.
	if (SDL_GetRelativeMouseMode() == SDL_TRUE)
		return TRUE;
	SDL_WarpMouseGlobal(x, y);
	return TRUE;
}

BOOL ClientToScreen(HWND hWnd, POINT* pt)
{
	int wx = 0, wy = 0;
	if (hWnd) SDL_GetWindowPosition(W(hWnd), &wx, &wy);
	pt->x += wx; pt->y += wy;
	return TRUE;
}

BOOL ScreenToClient(HWND hWnd, POINT* pt)
{
	int wx = 0, wy = 0;
	if (hWnd) SDL_GetWindowPosition(W(hWnd), &wx, &wy);
	pt->x -= wx; pt->y -= wy;
	return TRUE;
}

BOOL GetClientRect(HWND hWnd, RECT* rc)
{
	int w = 0, h = 0;
	if (hWnd) SDL_GetWindowSize(W(hWnd), &w, &h);
	rc->left = rc->top = 0; rc->right = w; rc->bottom = h;
	return TRUE;
}

BOOL GetWindowRect(HWND hWnd, RECT* rc)
{
	int x = 0, y = 0, w = 0, h = 0;
	if (hWnd) { SDL_GetWindowPosition(W(hWnd), &x, &y); SDL_GetWindowSize(W(hWnd), &w, &h); }
	rc->left = x; rc->top = y; rc->right = x + w; rc->bottom = y + h;
	return TRUE;
}

int ShowCursor(BOOL bShow)
{
	SDL_ShowCursor(bShow ? SDL_ENABLE : SDL_DISABLE);
	// Win32 returns a display counter; callers only loop `while (ShowCursor(FALSE) >= 0)`.
	return bShow ? 0 : -1;
}

HWND GetActiveWindow()
{
	return g_active ? SDL_GetKeyboardFocus() : nullptr;
}

HWND GetFocus() { return GetActiveWindow(); }

SHORT GetAsyncKeyState(int vk)
{
	if (vk == VK_LBUTTON || vk == VK_RBUTTON || vk == VK_MBUTTON)
	{
		Uint32 b = SDL_GetMouseState(nullptr, nullptr);
		Uint32 mask = vk == VK_LBUTTON ? SDL_BUTTON_LMASK : vk == VK_RBUTTON ? SDL_BUTTON_RMASK : SDL_BUTTON_MMASK;
		return (b & mask) ? (SHORT)0x8000 : 0;
	}
	const Uint8* ks = SDL_GetKeyboardState(nullptr);
	auto held = [&](SDL_Scancode a) { return ks[a] != 0; };
	bool r = false;
	switch (vk)
	{
	case VK_SHIFT: r = held(SDL_SCANCODE_LSHIFT) || held(SDL_SCANCODE_RSHIFT); break;
	case VK_CONTROL: r = held(SDL_SCANCODE_LCTRL) || held(SDL_SCANCODE_RCTRL); break;
	case VK_MENU: r = held(SDL_SCANCODE_LALT) || held(SDL_SCANCODE_RALT); break;
	default:
		for (int sc = 0; sc < SDL_NUM_SCANCODES; ++sc)
			if (ks[sc] && ScancodeToVK((SDL_Scancode)sc) == vk) { r = true; break; }
	}
	return r ? (SHORT)0x8000 : 0;
}

SHORT GetKeyState(int vk)
{
	SHORT r = GetAsyncKeyState(vk);
	if (vk == VK_CAPITAL && (SDL_GetModState() & KMOD_CAPS)) r |= 1;
	if (vk == VK_NUMLOCK && (SDL_GetModState() & KMOD_NUM)) r |= 1;
	return r;
}

BOOL PostMessage(HWND, UINT msg, WPARAM wp, LPARAM lp)
{
	g_posted.push_back({ msg, wp, lp });
	return TRUE;
}

BOOL PostQuitMessage_(int)
{
	g_quit = true;
	return TRUE;
}

BOOL ShowWindow(HWND hWnd, int cmd)
{
	if (!hWnd) return FALSE;
	switch (cmd)
	{
	case SW_HIDE: SDL_HideWindow(W(hWnd)); break;
	case SW_SHOW: SDL_ShowWindow(W(hWnd)); break;
	case SW_MINIMIZE: SDL_MinimizeWindow(W(hWnd)); break;
	case SW_RESTORE: SDL_RestoreWindow(W(hWnd)); break;
	}
	return TRUE;
}

BOOL ClipCursor(const RECT* rc)
{
	// Confine the pointer to the window while the game wants it clipped.
	SDL_Window* w = SDL_GetKeyboardFocus();
	if (w) SDL_SetWindowGrab(w, rc ? SDL_TRUE : SDL_FALSE);
	return TRUE;
}

HWND SetCapture(HWND hWnd) { SDL_CaptureMouse(SDL_TRUE); return hWnd; }
BOOL ReleaseCapture() { SDL_CaptureMouse(SDL_FALSE); return TRUE; }

bool GetKeyName(char* Buffer, size_t BufferSizeSz, unsigned int vkU, bool)
{
	int BufferSize = (int)BufferSizeSz;
	int vk = (int)vkU;
	const char* Name = nullptr;
	char Single[2] = { 0, 0 };
	if ((vk >= 'A' && vk <= 'Z') || (vk >= '0' && vk <= '9')) { Single[0] = (char)vk; Name = Single; }
	else if (vk >= VK_F1 && vk <= VK_F12) { snprintf(Buffer, BufferSize, "F%d", vk - VK_F1 + 1); return true; }
	else if (vk >= VK_NUMPAD0 && vk <= VK_NUMPAD9) { snprintf(Buffer, BufferSize, "Num %d", vk - VK_NUMPAD0); return true; }
	else switch (vk)
	{
	case VK_BACK: Name = "Backspace"; break;
	case VK_TAB: Name = "Tab"; break;
	case VK_RETURN: Name = "Enter"; break;
	case VK_ESCAPE: Name = "Esc"; break;
	case VK_SPACE: Name = "Space"; break;
	case VK_PRIOR: Name = "Page Up"; break;
	case VK_NEXT: Name = "Page Down"; break;
	case VK_END: Name = "End"; break;
	case VK_HOME: Name = "Home"; break;
	case VK_LEFT: Name = "Left"; break;
	case VK_UP: Name = "Up"; break;
	case VK_RIGHT: Name = "Right"; break;
	case VK_DOWN: Name = "Down"; break;
	case VK_INSERT: Name = "Insert"; break;
	case VK_DELETE: Name = "Delete"; break;
	case VK_OEM_COMMA: Name = ","; break;
	case VK_OEM_PERIOD: Name = "."; break;
	case VK_OEM_MINUS: Name = "-"; break;
	case VK_OEM_PLUS: Name = "="; break;
	case VK_OEM_1: Name = ";"; break;
	case VK_OEM_2: Name = "/"; break;
	case VK_OEM_3: Name = "`"; break;
	case VK_OEM_4: Name = "["; break;
	case VK_OEM_5: Name = "\\"; break;
	case VK_OEM_6: Name = "]"; break;
	case VK_OEM_7: Name = "'"; break;
	default: break;
	}
	snprintf(Buffer, BufferSize, "%s", Name ? Name : "");
	return Buffer[0] != 0;
}

namespace plat
{

unsigned DrainKeyEvents(InputKeyEvent* Out, unsigned Max)
{
	unsigned n = 0;
	while (n < Max && !g_keyEvents.empty())
	{
		Out[n++] = g_keyEvents.front();
		g_keyEvents.pop_front();
	}
	return n;
}

void ConsumeMouseDelta(int& dx, int& dy, int& wheel)
{
	dx = g_mouseDX; dy = g_mouseDY; wheel = g_mouseWheel;
	g_mouseDX = g_mouseDY = g_mouseWheel = 0;
}

bool IsMouseButtonDown(int DiButton)
{
	static const Uint32 Masks[] = { SDL_BUTTON_LMASK, SDL_BUTTON_RMASK, SDL_BUTTON_MMASK, SDL_BUTTON_X1MASK, SDL_BUTTON_X2MASK };
	if (DiButton < 0 || DiButton >= 5) return false;
	return (SDL_GetMouseState(nullptr, nullptr) & Masks[DiButton]) != 0;
}

void SetRelativeMouse(bool Enable)
{
	if ((SDL_GetRelativeMouseMode() == SDL_TRUE) != Enable)
		SDL_SetRelativeMouseMode(Enable ? SDL_TRUE : SDL_FALSE);
}

const char* DikName(unsigned char Dik)
{
	for (auto& e : kDikTable)
		if (e.Dik == Dik)
			return SDL_GetScancodeName(e.Sc);
	return "";
}

int DikToVirtualKey(unsigned char Dik)
{
	for (auto& e : kDikTable)
		if (e.Dik == Dik)
			return ScancodeToVK(e.Sc);
	return 0;
}

bool OpenJoystick(unsigned& Buttons, unsigned& Povs)
{
	Buttons = Povs = 0;
	if (g_joystick) return true;
	if (SDL_InitSubSystem(SDL_INIT_JOYSTICK) != 0) return false;
	for (int i = 0; i < SDL_NumJoysticks(); ++i)
	{
		g_joystick = SDL_JoystickOpen(i);
		if (g_joystick) break;
	}
	if (!g_joystick) return false;
	Buttons = static_cast<unsigned>(std::min(SDL_JoystickNumButtons(g_joystick), 128));
	Povs = static_cast<unsigned>(std::min(SDL_JoystickNumHats(g_joystick), 4));
	return true;
}

void CloseJoystick()
{
	if (g_joystick) { SDL_JoystickClose(g_joystick); g_joystick = nullptr; }
}

bool ReadJoystick(JoystickState& Out)
{
	if (!g_joystick) return false;
	memset(&Out, 0, sizeof(Out));
	auto Axis = [&](int i) -> long {
		if (i >= SDL_JoystickNumAxes(g_joystick)) return 0;
		return static_cast<long>(SDL_JoystickGetAxis(g_joystick, i)) * 1000 / 32768;	// DirectInput range used by the game: -1000..1000
	};
	Out.X = Axis(0); Out.Y = Axis(1); Out.Z = Axis(2); Out.Rz = Axis(3);
	for (int i = 0; i < 4; ++i)
	{
		Out.Pov[i] = 0xFFFFFFFFul;
		if (i >= SDL_JoystickNumHats(g_joystick)) continue;
		Uint8 h = SDL_JoystickGetHat(g_joystick, i);
		long a = -1;
		switch (h)
		{
		case SDL_HAT_UP: a = 0; break;
		case SDL_HAT_RIGHTUP: a = 4500; break;
		case SDL_HAT_RIGHT: a = 9000; break;
		case SDL_HAT_RIGHTDOWN: a = 13500; break;
		case SDL_HAT_DOWN: a = 18000; break;
		case SDL_HAT_LEFTDOWN: a = 22500; break;
		case SDL_HAT_LEFT: a = 27000; break;
		case SDL_HAT_LEFTUP: a = 31500; break;
		}
		Out.Pov[i] = static_cast<unsigned long>(a);
	}
	int nb = std::min(SDL_JoystickNumButtons(g_joystick), 128);
	for (int i = 0; i < nb; ++i)
		Out.Buttons[i] = SDL_JoystickGetButton(g_joystick, i) ? 0x80 : 0;
	return true;
}

bool RumbleJoystick(int XForce, int YForce)
{
	if (!g_joystick) return false;
	auto Scale = [](int f) { return static_cast<Uint16>(std::min(std::abs(f) * 65535 / 10000, 65535)); };
	return SDL_JoystickRumble(g_joystick, Scale(XForce), Scale(YForce), 100) == 0;
}

}
