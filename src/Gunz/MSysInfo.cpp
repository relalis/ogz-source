#include "stdafx.h"
#include "MDebug.h"
#include "RGfx.h"
#include <sys/utsname.h>

void MSysInfoLog_CPU()
{
#if defined(MSVC_VER) && defined(ENV32BIT)
	LARGE_INTEGER ulFreq, ulTicks, ulValue, ulStartCounter,
		ulEAX_EDX, ulResult;

	// it is number of ticks per seconds
	QueryPerformanceFrequency(&ulFreq);
	// current value of the performance counter

	QueryPerformanceCounter(&ulTicks);
	// calculate one-second interval
	ulValue.QuadPart = ulTicks.QuadPart + ulFreq.QuadPart;
	// read time stamp counter
	// this asm instruction load the highorder 32 bit of the
	// register into EDX and the lower order 32 bits into EAX
	_asm
	{
		rdtsc
		mov ulEAX_EDX.LowPart, EAX
		mov ulEAX_EDX.HighPart, EDX
	}

	// start number of ticks
	ulStartCounter.QuadPart = ulEAX_EDX.QuadPart;
	// loop for 1 second
	/*do
	{
		QueryPerformanceCounter(&ulTicks);
	} while (ulTicks.QuadPart <= ulValue.QuadPart);*/

	// get the actual number of ticks
	_asm
	{
		rdtsc
		mov ulEAX_EDX.LowPart, EAX
		mov ulEAX_EDX.HighPart, EDX
	}

	// calculate result
	ulResult.QuadPart = ulEAX_EDX.QuadPart
		- ulStartCounter.QuadPart;
	int nCPUClock = int(ulResult.QuadPart / 1000000);


	DWORD nCPUFamily,nCPUModel,nCPUStepping;
	static char pszCPUType[13];
	memset(pszCPUType, 0, 13);
	_asm
	{
		mov eax, 0
		cpuid

		// getting information from EBX
		mov pszCPUType[0], bl
		mov pszCPUType[1], bh
		ror ebx, 16
		mov pszCPUType[2], bl
		mov pszCPUType[3], bh

		// getting information from EDX
		mov pszCPUType[4], dl
		mov pszCPUType[5], dh
		ror edx, 16
		mov pszCPUType[6], dl
		mov pszCPUType[7], dh

		// getting information from ECX
		mov pszCPUType[8], cl
		mov pszCPUType[9], ch
		ror ecx, 16
		mov pszCPUType[10], cl
		mov pszCPUType[11], ch

		mov eax, 1
		cpuid

		mov nCPUFamily, eax
		mov nCPUModel, eax
		mov nCPUStepping, eax

	}
	pszCPUType[12] = '\0';

	nCPUFamily = (nCPUFamily >> 8);
	nCPUModel =  ((nCPUModel >> 4 ) & 0x0000000f);
	nCPUStepping = (nCPUStepping & 0x0000000f);

	char szDesc[512]="";
	sprintf_safe(szDesc, "CPU ID = %s ( family = %d , model = %d , stepping = %d ) @ %d MHz\n",
		pszCPUType,nCPUFamily,nCPUModel,nCPUStepping,nCPUClock);
	mlog(szDesc);
#endif
}

void MSysInfoLog_Display()
{
	// Vulkan needs a window to enumerate instance extensions, so the adapter is
	// logged by RealSpace2 once the device is created.
}

void MSysInfoLog_OS()
{
	MEMORYSTATUS ms;
	ms.dwLength = sizeof(MEMORYSTATUS);
	::GlobalMemoryStatus(&ms);
	DWORD dwPhysicalMemory = ms.dwTotalPhys;

	struct utsname un;
	if (uname(&un) == 0)
		mlog("OS = %s %s %s %s (%dKB)\n", un.sysname, un.release, un.version, un.machine,
			(int)(dwPhysicalMemory / 1024));
	else
		mlog("OS = unknown (%dKB)\n", (int)(dwPhysicalMemory / 1024));
}

void MSysInfoLog()
{
	MSysInfoLog_CPU();
	MSysInfoLog_Display();
	MSysInfoLog_OS();
}
