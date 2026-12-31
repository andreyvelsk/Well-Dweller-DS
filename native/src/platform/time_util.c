#include "common.h"
#include "platform/time_util.h"

uint64_t wd_unix_ms(void) {
    FILETIME ft;
    GetSystemTimeAsFileTime(&ft);
    uint64_t t = ((uint64_t)ft.dwHighDateTime << 32) | (uint64_t)ft.dwLowDateTime;
    return (t - 116444736000000000ULL) / 10000ULL;
}
