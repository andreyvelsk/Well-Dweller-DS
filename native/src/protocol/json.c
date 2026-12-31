#include "common.h"
#include "protocol/json.h"

int wd_fmt_double(char *out, size_t n, double v) {
    if (!(v == v) || v > 1e300 || v < -1e300) return 0;
    _snprintf(out, n, "%.15g", v);
    out[n - 1] = 0;
    return 1;
}

void wd_json_double_or_null(char *dst, size_t dstsz, int have, double v) {
    char buf[64];
    if (have && wd_fmt_double(buf, sizeof(buf), v)) {
        _snprintf(dst, dstsz, "%s", buf);
    } else {
        _snprintf(dst, dstsz, "null");
    }
    dst[dstsz - 1] = 0;
}

uint64_t wd_fnv1a64(const uint8_t *data, size_t n) {
    uint64_t h = 14695981039346656037ULL;
    for (size_t i = 0; i < n; i++) {
        h ^= data[i];
        h *= 1099511628211ULL;
    }
    return h;
}

int wd_app_fmt(char *buf, size_t cap, size_t *pos, const char *fmt, ...) {
    va_list ap;
    va_start(ap, fmt);
    int n = _vsnprintf(buf + *pos, cap - *pos, fmt, ap);
    va_end(ap);
    if (n < 0 || *pos + (size_t)n >= cap) return 0;
    *pos += (size_t)n;
    return 1;
}
