#include "stdafx.h"
#include "MFileBox.h"
#include <filesystem>
#include <fnmatch.h>


MFileBox::MFileBox(const char* szFilter, MWidget* pParent, MListener* pListener)
	: MListBox(szFilter, pParent, pListener)
{
	Refresh(szFilter);
}

MFileBox::~MFileBox(void)
{
}

void MFileBox::Refresh(const char* szFilter)
{
	RemoveAll();
	if(szFilter==NULL) szFilter = m_szFilter;
	else strcpy_safe(m_szFilter, szFilter);

	// szFilter is a path with a wildcard in the file part, e.g. "Replay/*.gzr".
	namespace fs = std::filesystem;
	std::error_code ec;
	fs::path Filter = szFilter;
	fs::path Dir = Filter.parent_path();
	std::string Pattern = Filter.filename().string();

	for (auto& Entry : fs::directory_iterator(Dir.empty() ? fs::path(".") : Dir, ec))
	{
		auto Name = Entry.path().filename().string();
		if (fnmatch(Pattern.c_str(), Name.c_str(), 0) == 0)
			Add(Name.c_str());
	}

	Sort();

	auto Abs = fs::absolute(Dir.empty() ? fs::path(".") : Dir, ec);
	strcpy_safe(m_szBaseDir, Abs.string().c_str());
}

const char* MFileBox::GetBaseDir(void)
{
	return m_szBaseDir;
}
