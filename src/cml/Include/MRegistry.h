#pragma once

#ifdef WIN32

class MRegistry {
public:
	static char*	szRegistryBasePath;
	static char*	szApplicationName;
public:
	// hRegKey = HKEY_LOCAL_MACHINE or HKEY_CURRENT_USER
	template<size_t size>
	static bool Read(HKEY hRegKey, const char* szRegString, char(&pOutBuffer)[size]) {
		return Read(hRegKey, szRegString, pOutBuffer, size);
	}
	static bool Read(HKEY hRegKey, const char* szRegString, char* pOutBuffer, int maxlen);
	static void Write(HKEY hRegKey, const char* szRegString, const char* pInBuffer);
	static bool ReadBinary(HKEY hRegKey, const char* szRegString, char* pOutBuffer, DWORD* pdwBufferLen);
	static void WriteBinary(HKEY hRegKey, const char* szRegString, const char* pInBuffer, DWORD dwBufferLen);

	template<size_t size>
	static bool Read(HKEY hRegKey, const char* szPath, const char* szValueName, char (&pOutBuffer)[size]) {
		return Read(hRegKey, szPath, szValueName, pOutBuffer, size);
	}
	static bool Read(HKEY hRegKey, const char* szPath, const char* szValueName, char* pOutBuffer, int maxlen);
	static void Write(HKEY hRegKey, const char* szPath, const char* szValueName, const char* szValue);
};

#elif defined(RS_CLIENT)

// Non-Windows: simple file-backed key/value store.
// Location: $XDG_CONFIG_HOME or ~/.config (Linux), ~/Library/Application Support (macOS)
// under "<szApplicationName>/registry.ini".
#include <cstddef>
#ifndef HKEY_CURRENT_USER
#define HKEY_CURRENT_USER ((HKEY)(size_t)1)
#define HKEY_LOCAL_MACHINE ((HKEY)(size_t)2)
#endif
class MRegistry {
public:
	static const char* szApplicationName;
	template<size_t size>
	static bool Read(HKEY hRegKey, const char* szRegString, char(&pOutBuffer)[size]) {
		return Read(hRegKey, szRegString, pOutBuffer, (int)size);
	}
	static bool Read(HKEY hRegKey, const char* szRegString, char* pOutBuffer, int maxlen);
	static void Write(HKEY hRegKey, const char* szRegString, const char* pInBuffer);
	template<size_t size>
	static bool Read(HKEY hRegKey, const char* szPath, const char* szValueName, char(&pOutBuffer)[size]) {
		return Read(hRegKey, szPath, szValueName, pOutBuffer, (int)size);
	}
	static bool Read(HKEY hRegKey, const char* szPath, const char* szValueName, char* pOutBuffer, int maxlen);
	static void Write(HKEY hRegKey, const char* szPath, const char* szValueName, const char* szValue);
};

#endif
