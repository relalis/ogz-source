// POSIX implementations of cml helpers that are Windows-only in the shared library.
// Linked only into the UNIX/macOS client (the dedicated server never needs them).
#include "CodePageConversion.h"
#include "FileInfo.h"
#include "MZip.h"
#include <cstdlib>
#include <cstring>
#include <string>
#include <dirent.h>
#include <sys/stat.h>
#include <strings.h>

// ---- CodePageConversion: every "code page" is treated as UTF-8 (see PORTING notes) ----------

size_t CodePageConversion(wchar_t* Output, size_t OutputSize, const char* Input, int)
{
	size_t n = 0;
	const unsigned char* p = reinterpret_cast<const unsigned char*>(Input);
	while (*p)
	{
		unsigned cp;
		int extra;
		if (*p < 0x80) { cp = *p; extra = 0; }
		else if ((*p & 0xE0) == 0xC0) { cp = *p & 0x1F; extra = 1; }
		else if ((*p & 0xF0) == 0xE0) { cp = *p & 0x0F; extra = 2; }
		else if ((*p & 0xF8) == 0xF0) { cp = *p & 0x07; extra = 3; }
		else { cp = *p; extra = 0; } // invalid lead byte: treat as Latin-1
		++p;
		for (int i = 0; i < extra; ++i)
		{
			if ((*p & 0xC0) != 0x80) { cp = 0xFFFD; break; }
			cp = (cp << 6) | (*p & 0x3F);
			++p;
		}
		if (Output && OutputSize)
		{
			if (n + 1 >= OutputSize) return ConversionError;
			Output[n] = static_cast<wchar_t>(cp);
		}
		else if (Output) return ConversionError;
		++n;
	}
	if (Output && OutputSize)
	{
		if (n >= OutputSize) return ConversionError;
		Output[n] = 0;
	}
	return n;
}

size_t CodePageConversion(char* Output, size_t OutputSize, const wchar_t* Input, int)
{
	size_t n = 0;
	auto put = [&](unsigned char c) -> bool {
		if (Output && OutputSize)
		{
			if (n + 1 >= OutputSize) return false;
			Output[n] = static_cast<char>(c);
		}
		++n;
		return true;
	};
	for (; *Input; ++Input)
	{
		unsigned long cp = static_cast<unsigned long>(*Input);
		bool ok = true;
		if (cp < 0x80) ok = put(static_cast<unsigned char>(cp));
		else if (cp < 0x800) ok = put(0xC0 | (cp >> 6)) && put(0x80 | (cp & 0x3F));
		else if (cp < 0x10000) ok = put(0xE0 | (cp >> 12)) && put(0x80 | ((cp >> 6) & 0x3F)) && put(0x80 | (cp & 0x3F));
		else ok = put(0xF0 | (cp >> 18)) && put(0x80 | ((cp >> 12) & 0x3F)) &&
			put(0x80 | ((cp >> 6) & 0x3F)) && put(0x80 | (cp & 0x3F));
		if (!ok) return ConversionError;
	}
	if (Output && OutputSize)
	{
		if (n >= OutputSize) return ConversionError;
		Output[n] = 0;
	}
	return n;
}

// ---- GetMyDocumentsPath ---------------------------------------------------------------------

std::string GetMyDocumentsPath()
{
	const char* home = getenv("HOME");
	if (!home || !*home)
		return "";
	return std::string(home) + "/Documents";
}

// ---- GetFindFileListWin ---------------------------------------------------------------------
// Windows semantics: `path` is a pattern such as "dir/*"; recurse into sub-directories and add
// every file whose name ends with `ext` (case-insensitive).

bool GetFindFileListWin(const char* path, const char* ext, FFileList& pList)
{
	std::string dir = path ? path : "";
	if (!dir.empty() && (dir.back() == '*'))
		dir.pop_back();
	if (dir.empty())
		dir = "./";
	if (dir.back() != '/' && dir.back() != '\\')
		dir += '/';

	DIR* d = opendir(dir.c_str());
	if (!d)
		return true;

	const size_t extlen = strlen(ext);
	while (dirent* e = readdir(d))
	{
		if (!strcmp(e->d_name, ".") || !strcmp(e->d_name, ".."))
			continue;

		std::string full = dir + e->d_name;
		struct stat st;
		if (stat(full.c_str(), &st) != 0)
			continue;

		if (S_ISDIR(st.st_mode))
		{
			GetFindFileListWin((full + "/*").c_str(), ext, pList);
			continue;
		}

		const size_t namelen = strlen(e->d_name);
		if (namelen >= extlen && strcasecmp(e->d_name + namelen - extlen, ext) == 0)
		{
			auto* pNode = new FNode;
			pNode->SetName(full.c_str());
			pList.Add(pNode);
		}
	}
	closedir(d);
	return true;
}
