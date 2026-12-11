#pragma once
#include <cassert>
#ifdef _DEBUG
#define _ASSERT(x) assert(x)
#define _ASSERTE(x) assert(x)
#else
#define _ASSERT(x) ((void)0)
#define _ASSERTE(x) ((void)0)
#endif
#define _CrtDbgBreak() ((void)0)
#define _CrtSetDbgFlag(x) 0
#define _CrtSetBreakAlloc(x) ((void)0)
#define _CRTDBG_ALLOC_MEM_DF 0
#define _CRTDBG_LEAK_CHECK_DF 0
#define _CRTDBG_REPORT_FLAG (-1)
#define _CrtDumpMemoryLeaks() 0
