#ifndef WD_PLATFORM_LOG_H
#define WD_PLATFORM_LOG_H

#include <windows.h>

void wd_log_init(HMODULE self);
void wd_log_line(const char *fmt, ...);

#endif
