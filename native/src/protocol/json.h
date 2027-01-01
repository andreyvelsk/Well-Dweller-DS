#ifndef WD_PROTOCOL_JSON_H
#define WD_PROTOCOL_JSON_H

#include <stdint.h>
#include <stddef.h>

int wd_fmt_double(char *out, size_t n, double v);
void wd_json_double_or_null(char *dst, size_t dstsz, int have, double v);
uint64_t wd_fnv1a64(const uint8_t *data, size_t n);
int wd_app_fmt(char *buf, size_t cap, size_t *pos, const char *fmt, ...);
int wd_json_escape(char *dst, size_t cap, const char *src);
/* Finds a top-level string field in a JSON object: 1 found, 0 absent/non-string,
 * -1 malformed JSON or value too long for out. */
int wd_json_top_string(const char *json, const char *field, char *out, size_t outsz);

#endif
