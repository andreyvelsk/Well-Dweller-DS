#ifndef WD_PROTOCOL_JSON_H
#define WD_PROTOCOL_JSON_H

#include <stdint.h>
#include <stddef.h>

int wd_fmt_double(char *out, size_t n, double v);
void wd_json_double_or_null(char *dst, size_t dstsz, int have, double v);
uint64_t wd_fnv1a64(const uint8_t *data, size_t n);
int wd_app_fmt(char *buf, size_t cap, size_t *pos, const char *fmt, ...);

#endif
