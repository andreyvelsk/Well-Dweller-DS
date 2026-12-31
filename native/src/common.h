#ifndef WD_COMMON_H
#define WD_COMMON_H

#ifndef _WIN32_WINNT
#define _WIN32_WINNT 0x0601
#endif
#ifndef WIN32_LEAN_AND_MEAN
#define WIN32_LEAN_AND_MEAN
#endif

#include <winsock2.h>
#include <ws2tcpip.h>
#include <windows.h>
#include <stdint.h>
#include <stddef.h>
#include <stdio.h>
#include <stdarg.h>
#include <string.h>
#include <stdlib.h>
#include <math.h>

#define WD_DEFAULT_PORT 27341
#define WD_DLL_VERSION "0.6.0"
#define WD_PROTOCOL_VERSION 1
#define WD_SCAN_MAX 0x7FFFFFFF0000ULL
#define WD_PTR_MIN 0x10000ULL

#endif
