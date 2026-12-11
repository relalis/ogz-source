#include "stdafx.h"
#include "ZUtil.h"


void ShowIExplorer(BOOL bShow, const char* szTitleTok)
{
	// Windows-only (minimises Internet Explorer windows); no-op on UNIX/macOS.
	(void)bShow; (void)szTitleTok;
}
