#ifndef WD_COMMON_H
#define WD_COMMON_H

/* Host-compiler shim for backend unit tests. Only the portable parts of the
 * backend are compiled; Win32-specific modules are replaced by support/stubs.c. */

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

#define _snprintf snprintf
#define _vsnprintf vsnprintf

static inline unsigned long GetCurrentProcessId(void) {
    return 4242UL;
}

#endif
