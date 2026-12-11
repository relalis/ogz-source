#pragma once
// Minimal <tchar.h> replacement: the port builds everything as narrow (MBCS-style) strings.
#include <cstring>
#include <cstdio>
#include <cstdlib>
#define _T(x) x
#define TEXT(x) x
#define _tcslen strlen
#define _tcscpy strcpy
#define _tcscmp strcmp
#define _tcsicmp strcasecmp
#define _tcsncpy strncpy
#define _tcscat strcat
#define _tcsstr strstr
#define _tcschr strchr
#define _tprintf printf
#define _stprintf sprintf
#define _ttoi atoi
