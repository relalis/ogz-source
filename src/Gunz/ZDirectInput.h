#pragma once

// Input backend. This used to wrap DirectInput 8; it is now fed by SDL2 through
// platform/SdlWindow. The class name and interface are unchanged so the rest of the
// game (ZInput, key bindings stored as DIK_* scancodes) is unaffected.

#include "dik_codes.h"

struct ZDIBUFFER {
	BYTE nKey;
	bool bPressed;
};

// The subset of DIJOYSTATE2 the game reads.
struct DIJOYSTATE2 {
	LONG lX, lY, lZ, lRx, lRy, lRz;
	LONG rglSlider[2];
	DWORD rgdwPOV[4];
	BYTE rgbButtons[128];
};

#define DI_FFNOMINALMAX 10000

class ZDirectInput {
protected:
	BOOL					m_bInitialized;
	BOOL					m_bImmediateMode;

	unsigned int			m_nMouseButtons;
	bool					m_bMouseButtonStates[8]{};

	unsigned int			m_nJoyButtons;
	unsigned int			m_nJoyPovs;
	bool					m_bForceFeedback;

#define KEYNAMETABLE_COUNT	256
	char*					m_szKeyNameTable[KEYNAMETABLE_COUNT];

public:
	ZDirectInput();
	virtual ~ZDirectInput();

	bool CreateDirectInput();
	bool Create(HWND hWnd, BOOL bExclusive=TRUE, BOOL bImmediateMode=TRUE);
	void Destroy(void);

	void OnActivate(bool bActive);

	BOOL IsInitialized()	{ return m_bInitialized; }

	DWORD GetKeyboardBufferedData(ZDIBUFFER* pBuffer,unsigned int nBuffer);
	const char* GetKeyName(u32 nKey);

	unsigned int GetMouseButtonCount()		{ return m_nMouseButtons; }
	DWORD GetMouseBufferedData(int* pSumX,int* pSumY, ZDIBUFFER* pBuffer,unsigned int nBuffer);

	unsigned int GetJoystickPovCount()		{ return m_nJoyPovs; }
	unsigned int GetJoystickButtonCount()	{ return m_nJoyButtons; }
	bool GetJoystickData(DIJOYSTATE2* pjs);

	bool SetDeviceForcesXY(int nXForce, int nYForce);
};

#define ISKEYDOWN(_ScanCodeTable, _ScanCode)	((_ScanCodeTable[_ScanCode]&0x80)?true:false)
