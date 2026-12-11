// UPnP port mapping: the original implementation (upnp_win32.cpp) uses the Windows
// NATUPnP COM interfaces. On UNIX/macOS it is not available, so port mapping
// is reported as unsupported and the game falls back to its normal NAT handling.
#include "stdafx.h"
#include "upnp.h"

UPnP::UPnP() = default;

UPnP::~UPnP()
{
	Destroy();
}

bool UPnP::Create(u16)
{
	return false;
}

void UPnP::Destroy()
{
}

bool UPnP::GetIp()
{
	return false;
}
