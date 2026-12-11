#include "stdafx.h"

#ifdef RS_CLIENT

#include "MDebug.h"
#include "RealSpace2.h"
#include "RParticleSystem.h"
#include "RFont.h"
#include "RMeshUtil.h"
#include "RS2.h"
#include "RBspObject.h"
#include "SdlWindow.h"

#ifndef _PUBLISH
#define __BP(i,n)	MBeginProfile(i,n);
#define __EP(i)		MEndProfile(i);
#else
#define __BP(i,n) ;
#define __EP(i) ;
#endif

#define RTOOLTIP_GAP 700
static u64 g_last_mouse_move_time;
static bool g_tool_tip;

bool IsToolTipEnable() {
	return g_tool_tip;
}

_NAMESPACE_REALSPACE2_BEGIN

extern HWND g_hWnd;

#ifdef GAME_FOCUS_CHECK
static bool g_bActiveg_bActive;
#endif

static WNDPROC g_WinProc;
static RFFUNCTION g_pFunctions[RF_ENDOFRFUNCTIONTYPE];

void RSetFunction(RFUNCTIONTYPE ft, RFFUNCTION pfunc) {
	g_pFunctions[ft] = pfunc;
}

bool RIsActive() {
	return plat::IsWindowActive(g_hWnd);
}

RRESULT RFrame_Error()
{
	if (!g_pFunctions[RF_ERROR])
		return R_OK;
	return g_pFunctions[RF_ERROR](nullptr);
}

void RFrame_Create()
{
}

void RFrame_Restore()
{
	RParticleSystem::Restore();
	if(g_pFunctions[RF_RESTORE])
		g_pFunctions[RF_RESTORE](NULL);
}

void RFrame_Destroy()
{
	if(g_pFunctions[RF_DESTROY])
		g_pFunctions[RF_DESTROY](NULL);
	RCloseDisplay();
}

void RFrame_Invalidate()
{
	RParticleSystem::Invalidate();
	if(g_pFunctions[RF_INVALIDATE])
		g_pFunctions[RF_INVALIDATE](NULL);
}

void RFrame_Update()
{
	if (g_pFunctions[RF_UPDATE])
		g_pFunctions[RF_UPDATE](NULL);
}

void RFrame_RenderD3D9()
{
	RRESULT isOK = RIsReadyToRender();
	if (isOK == R_NOTREADY)
		return;

	if (isOK == R_RESTORED)
	{
		RMODEPARAMS ModeParams = {
			RGetScreenWidth(),
			RGetScreenHeight(),
			RGetFullscreenMode(),
			RGetPixelFormat()
		};
		RResetDevice(&ModeParams);
	}

	if (GetGlobalTimeMS() > g_last_mouse_move_time + RTOOLTIP_GAP)
		g_tool_tip = true;

	RRESULT ret{};
	if (g_pFunctions[RF_RENDER])
		ret = g_pFunctions[RF_RENDER](nullptr);

	RGetDevice()->SetStreamSource(0, nullptr, 0, 0);
	RGetDevice()->SetIndices(0);
	RGetDevice()->SetTexture(0, nullptr);
	RGetDevice()->SetTexture(1, nullptr);

	__BP(5007, "RFlip");
	if (ret != R_NOFLIP)
		RFlip();
	__EP(5007);
}

void RFrame_Render()
{
	if (!RIsActive() && RIsFullscreen()) return;

	return RFrame_RenderD3D9();
}

void RFrame_PrePresent()
{
	if (g_pFunctions[RF_PREPRESENT])
		g_pFunctions[RF_PREPRESENT](nullptr);
}

// Window-level handling that used to live in the Win32 WndProc wrapper.
static void HandleFrameworkMessage(HWND hWnd, UINT message, WPARAM wParam, LPARAM lParam)
{
	switch (message)
	{
	case WM_ACTIVATEAPP:
	{
		if (wParam == TRUE) {
			if (g_pFunctions[RF_ACTIVATE])
				g_pFunctions[RF_ACTIVATE](NULL);
		}
		else {
			if (g_pFunctions[RF_DEACTIVATE])
				g_pFunctions[RF_DEACTIVATE](NULL);

			if (RIsFullscreen())
				ShowWindow(hWnd, SW_MINIMIZE);
		}
	}
	break;

	case WM_MOUSEMOVE:
	{
		g_last_mouse_move_time = GetGlobalTimeMS();
		g_tool_tip = false;
	}
	break;

	case WM_CLOSE:
	{
		mlog("Received WM_CLOSE, exiting\n");
		RFrame_Destroy();
		PostQuitMessage(0);
	}
	break;
	}
}

static LRESULT DispatchWindowMessage(HWND hWnd, UINT message, WPARAM wParam, LPARAM lParam)
{
	HandleFrameworkMessage(hWnd, message, wParam, lParam);
	return g_WinProc ? g_WinProc(hWnd, message, wParam, lParam) : 0;
}

static bool InitGraphicsAPI(const RMODEPARAMS* ModeParams, HWND hWnd)
{
	RFrame_Create();

	ShowWindow(g_hWnd, SW_SHOW);
	if (!RInitDisplay(g_hWnd, ModeParams))
	{
		mlog("Fatal error: Failed to initialize display\n");
		return false;
	}

	if (g_pFunctions[RF_CREATE])
	{
		if (g_pFunctions[RF_CREATE](NULL) != R_OK)
		{
			RFrame_Destroy();
			return false;
		}
	}

	return true;
}

static int RenderLoop()
{
	bool Running = true;
	do
	{
		Running = plat::PumpEvents(g_hWnd, DispatchWindowMessage);

		if (!Running)
			break;

		__BP(5006, "RMain::Run");

		RFrame_Update();
		RFrame_Render();

		__EP(5006);

		MCheckProfileCount();

		// Don't spin when minimized or in the background.
		if (!RIsActive())
			Sleep(10);
	} while (true);

	return 0;
}

int RMain(const char *AppName, RMODEPARAMS *ModeParams, WNDPROC winproc)
{
	g_WinProc = winproc;

	g_hWnd = plat::CreateGameWindow(AppName, ModeParams->nWidth, ModeParams->nHeight);
	if (!g_hWnd)
	{
		mlog("Failed to create window\n");
		return 1;
	}

	RAdjustWindow(ModeParams);

	ShowCursor(FALSE);

	// The game creates its cursor/UI state on WM_CREATE under Windows.
	if (g_WinProc)
		g_WinProc(g_hWnd, WM_CREATE, 0, 0);

	if (!InitGraphicsAPI(ModeParams, g_hWnd))
		return 1;

	auto ret = RenderLoop();

	if (g_WinProc)
		g_WinProc(g_hWnd, WM_DESTROY, 0, 0);
	plat::DestroyGameWindow(g_hWnd);
	g_hWnd = nullptr;

	return ret;
}

_NAMESPACE_REALSPACE2_END

#endif

#undef __BP
