#pragma once
#include <unistd.h>
#include <sys/stat.h>
inline int _mkdir(const char* p) { return mkdir(p, 0755); }
