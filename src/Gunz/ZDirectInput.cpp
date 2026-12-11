#include "stdafx.h"

#include "MDebug.h"
#include "ZDirectInput.h"
#include "MUtil.h"
#include "SdlWindow.h"

ZDirectInput::ZDirectInput(void) : m_nMouseButtons(5), m_nJoyButtons(0), m_nJoyPovs(0), m_bForceFeedback(false)
{
	m_bInitialized = FALSE;
	m_bImmediateMode = TRUE;

	for (int i = 0; i < KEYNAMETABLE_COUNT; i++)
		m_szKeyNameTable[i] = NULL;
}

ZDirectInput::~ZDirectInput(void)
{
	Destroy();
}

bool ZDirectInput::CreateDirectInput()
{
	return true;
}

bool ZDirectInput::Create(HWND hWnd, BOOL bExclusive, BOOL bImmediateMode)
{
	m_bImmediateMode = bImmediateMode;

	// Key names, indexed by DIK scancode (what the key-binding UI shows).
	for (int i = 0; i < KEYNAMETABLE_COUNT; i++)
	{
		delete[] m_szKeyNameTable[i];
		m_szKeyNameTable[i] = NULL;

		const char* Name = plat::DikName(static_cast<unsigned char>(i));
		if (Name && *Name)
		{
			m_szKeyNameTable[i] = new char[strlen(Name) + 2];
			strcpy(m_szKeyNameTable[i], Name);
		}
	}

	if (plat::OpenJoystick(m_nJoyButtons, m_nJoyPovs))
		m_bForceFeedback = true;

	m_bInitialized = TRUE;
	return true;
}

void ZDirectInput::Destroy(void)
{
	plat::CloseJoystick();
	for (int i = 0; i < KEYNAMETABLE_COUNT; i++)
	{
		delete[] m_szKeyNameTable[i];
		m_szKeyNameTable[i] = NULL;
	}
	m_bInitialized = FALSE;
}

DWORD ZDirectInput::GetKeyboardBufferedData(ZDIBUFFER* pBuffer, unsigned int nBuffer)
{
	plat::InputKeyEvent Events[64];
	auto Count = plat::DrainKeyEvents(Events, std::min<unsigned>(nBuffer, 64));
	for (unsigned i = 0; i < Count; ++i)
	{
		pBuffer[i].nKey = Events[i].Dik;
		pBuffer[i].bPressed = Events[i].Pressed;
	}
	return Count;
}

DWORD ZDirectInput::GetMouseBufferedData(int* pSumX, int* pSumY, ZDIBUFFER* pBuffer, unsigned int nBuffer)
{
	int Wheel;
	plat::ConsumeMouseDelta(*pSumX, *pSumY, Wheel);

	unsigned nCount = 0;

	// wheel: reported as a press+release of virtual button 0 (up) or 1 (down)
	if (Wheel != 0 && nCount + 2 <= nBuffer)
	{
		int nButton = Wheel > 0 ? 0 : 1;
		pBuffer[nCount].bPressed = true;
		pBuffer[nCount].nKey = nButton;
		nCount++;
		pBuffer[nCount].bPressed = false;
		pBuffer[nCount].nKey = nButton;
		nCount++;
	}

	for (int i = 0; i < 5; i++)
	{
		bool bPressed = plat::IsMouseButtonDown(i);
		if (m_bMouseButtonStates[i] != bPressed && nCount < nBuffer)
		{
			m_bMouseButtonStates[i] = bPressed;
			pBuffer[nCount].bPressed = bPressed;
			pBuffer[nCount].nKey = i + 2;
			nCount++;
		}
	}

	return nCount;
}

const char* ZDirectInput::GetKeyName(u32 nKey)
{
	if (nKey >= KEYNAMETABLE_COUNT) {
		static const char* szUnknownKeyName = "N/A";
		return szUnknownKeyName;
	}
	return m_szKeyNameTable[nKey];
}

bool ZDirectInput::GetJoystickData(DIJOYSTATE2* pjs)
{
	plat::JoystickState State;
	if (!plat::ReadJoystick(State))
		return false;

	memset(pjs, 0, sizeof(*pjs));
	pjs->lX = State.X;
	pjs->lY = State.Y;
	pjs->lZ = State.Z;
	pjs->lRz = State.Rz;
	for (int i = 0; i < 4; ++i)
		pjs->rgdwPOV[i] = static_cast<DWORD>(State.Pov[i]);
	memcpy(pjs->rgbButtons, State.Buttons, sizeof(pjs->rgbButtons));
	return true;
}

void ZDirectInput::OnActivate(bool bActive)
{
}

bool ZDirectInput::SetDeviceForcesXY(int nXForce, int nYForce)
{
	if (!m_bForceFeedback) return false;
	return plat::RumbleJoystick(nXForce, nYForce);
}
