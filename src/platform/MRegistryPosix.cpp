// File-backed replacement for the Windows registry wrapper (MRegistry).
#include "MRegistry.h"
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <map>
#include <string>
#include <fstream>
#include <sys/stat.h>

const char* MRegistry::szApplicationName = "OpenGunZ";

namespace {
std::string StorePath()
{
	std::string dir;
	const char* home = getenv("HOME");
	if (!home) home = ".";
#ifdef __APPLE__
	dir = std::string(home) + "/Library/Application Support/";
#else
	const char* x = getenv("XDG_CONFIG_HOME");
	dir = x && *x ? std::string(x) + "/" : std::string(home) + "/.config/";
#endif
	mkdir(dir.c_str(), 0755);
	dir += MRegistry::szApplicationName ? MRegistry::szApplicationName : "OpenGunZ";
	mkdir(dir.c_str(), 0755);
	return dir + "/registry.ini";
}

std::map<std::string, std::string> Load()
{
	std::map<std::string, std::string> m;
	std::ifstream f(StorePath());
	std::string line;
	while (std::getline(f, line)) {
		auto eq = line.find('=');
		if (eq == std::string::npos) continue;
		m[line.substr(0, eq)] = line.substr(eq + 1);
	}
	return m;
}

void Save(const std::map<std::string, std::string>& m)
{
	std::ofstream f(StorePath(), std::ios::trunc);
	for (auto& kv : m) f << kv.first << '=' << kv.second << '\n';
}

std::string Key(const char* path, const char* name)
{
	std::string k = path ? path : "";
	if (name) { k += "\\"; k += name; }
	return k;
}
}

bool MRegistry::Read(HKEY, const char* sz, char* out, int maxlen)
{
	return Read(nullptr, sz, nullptr, out, maxlen);
}

void MRegistry::Write(HKEY, const char* sz, const char* in)
{
	Write(nullptr, sz, nullptr, in);
}

bool MRegistry::Read(HKEY, const char* path, const char* name, char* out, int maxlen)
{
	auto m = Load();
	auto it = m.find(Key(path, name));
	if (it == m.end() || maxlen <= 0) return false;
	strncpy(out, it->second.c_str(), maxlen - 1);
	out[maxlen - 1] = 0;
	return true;
}

void MRegistry::Write(HKEY, const char* path, const char* name, const char* value)
{
	auto m = Load();
	m[Key(path, name)] = value ? value : "";
	Save(m);
}
