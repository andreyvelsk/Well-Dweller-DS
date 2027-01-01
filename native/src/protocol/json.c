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

int wd_json_escape(char *dst, size_t cap, const char *src) {
    if (!dst || cap == 0) return 0;
    if (!src) src = "";
    size_t n = 0;
    for (const unsigned char *p = (const unsigned char *)src; *p; p++) {
        const char *rep = NULL;
        char ubuf[8];
        switch (*p) {
        case '"': rep = "\\\""; break;
        case '\\': rep = "\\\\"; break;
        case '\b': rep = "\\b"; break;
        case '\f': rep = "\\f"; break;
        case '\n': rep = "\\n"; break;
        case '\r': rep = "\\r"; break;
        case '\t': rep = "\\t"; break;
        default:
            if (*p < 0x20) {
                _snprintf(ubuf, sizeof(ubuf), "\\u%04x", (unsigned)*p);
                rep = ubuf;
            }
            break;
        }
        if (rep) {
            size_t rl = strlen(rep);
            if (n + rl + 1 > cap) return 0;
            memcpy(dst + n, rep, rl);
            n += rl;
        } else {
            if (n + 2 > cap) return 0;
            dst[n++] = (char)*p;
        }
    }
    dst[n] = 0;
    return 1;
}

/* --------------------------------------------------------- minimal parser */

static const char *json_skip_ws(const char *p) {
    while (*p == ' ' || *p == '\t' || *p == '\r' || *p == '\n') p++;
    return p;
}

static int json_hex4(const char *p, unsigned *out) {
    unsigned v = 0;
    for (int i = 0; i < 4; i++) {
        unsigned char c = (unsigned char)p[i];
        unsigned d;
        if (c >= '0' && c <= '9') d = (unsigned)(c - '0');
        else if (c >= 'a' && c <= 'f') d = (unsigned)(c - 'a' + 10);
        else if (c >= 'A' && c <= 'F') d = (unsigned)(c - 'A' + 10);
        else return 0;
        v = (v << 4) | d;
    }
    *out = v;
    return 1;
}

static void json_put_bytes(char *out, size_t cap, size_t *n, int *fit,
                           const char *bytes, size_t len) {
    if (!out) return;
    if (*fit && *n + len < cap) {
        memcpy(out + *n, bytes, len);
        *n += len;
    } else {
        *fit = 0;
    }
}

static void json_put_utf8(char *out, size_t cap, size_t *n, int *fit, unsigned cp) {
    char b[4];
    size_t bl;
    if (cp < 0x80) {
        b[0] = (char)cp;
        bl = 1;
    } else if (cp < 0x800) {
        b[0] = (char)(0xC0 | (cp >> 6));
        b[1] = (char)(0x80 | (cp & 0x3F));
        bl = 2;
    } else if (cp < 0x10000) {
        b[0] = (char)(0xE0 | (cp >> 12));
        b[1] = (char)(0x80 | ((cp >> 6) & 0x3F));
        b[2] = (char)(0x80 | (cp & 0x3F));
        bl = 3;
    } else {
        b[0] = (char)(0xF0 | (cp >> 18));
        b[1] = (char)(0x80 | ((cp >> 12) & 0x3F));
        b[2] = (char)(0x80 | ((cp >> 6) & 0x3F));
        b[3] = (char)(0x80 | (cp & 0x3F));
        bl = 4;
    }
    json_put_bytes(out, cap, n, fit, b, bl);
}

/* Parse a JSON string at *pp. When out is NULL the string is validated and
 * skipped. Otherwise decoded bytes are stored in out; *fit is 0 when the
 * decoded string (plus NUL) did not fit. Returns 1 on valid syntax. */
static int json_parse_string(const char **pp, char *out, size_t cap, int *fit) {
    const char *p = *pp;
    if (*p != '"') return 0;
    p++;
    size_t n = 0;
    int fits = out ? 1 : 0;
    while (*p && *p != '"') {
        unsigned char c = (unsigned char)*p++;
        if (c < 0x20) return 0;
        if (c != '\\') {
            if (out) {
                char ch = (char)c;
                json_put_bytes(out, cap, &n, &fits, &ch, 1);
            }
            continue;
        }
        char e = *p++;
        unsigned cp = 0;
        if (e == '"' || e == '\\' || e == '/') cp = (unsigned char)e;
        else if (e == 'b') cp = '\b';
        else if (e == 'f') cp = '\f';
        else if (e == 'n') cp = '\n';
        else if (e == 'r') cp = '\r';
        else if (e == 't') cp = '\t';
        else if (e == 'u') {
            if (!json_hex4(p, &cp)) return 0;
            p += 4;
            if (cp >= 0xD800 && cp <= 0xDBFF) {
                unsigned lo = 0;
                if (p[0] != '\\' || p[1] != 'u' || !json_hex4(p + 2, &lo)) return 0;
                if (lo < 0xDC00 || lo > 0xDFFF) return 0;
                p += 6;
                cp = 0x10000 + ((cp - 0xD800) << 10) + (lo - 0xDC00);
            } else if (cp >= 0xDC00 && cp <= 0xDFFF) {
                return 0;
            }
        } else {
            return 0;
        }
        if (out) json_put_utf8(out, cap, &n, &fits, cp);
    }
    if (*p != '"') return 0;
    p++;
    if (out) {
        if (fits && n < cap) out[n] = 0;
        else {
            fits = 0;
            if (cap > 0) out[cap - 1] = 0;
        }
        if (fit) *fit = fits;
    }
    *pp = p;
    return 1;
}

static int json_skip_number(const char **pp) {
    const char *p = *pp;
    if (*p == '-') p++;
    if (*p == '0') {
        p++;
    } else if (*p >= '1' && *p <= '9') {
        while (*p >= '0' && *p <= '9') p++;
    } else {
        return 0;
    }
    if (*p == '.') {
        p++;
        if (!(*p >= '0' && *p <= '9')) return 0;
        while (*p >= '0' && *p <= '9') p++;
    }
    if (*p == 'e' || *p == 'E') {
        p++;
        if (*p == '+' || *p == '-') p++;
        if (!(*p >= '0' && *p <= '9')) return 0;
        while (*p >= '0' && *p <= '9') p++;
    }
    *pp = p;
    return 1;
}

static int json_skip_value(const char **pp, int depth);

static int json_skip_container(const char **pp, int depth, char open, char close) {
    const char *p = *pp;
    if (*p != open) return 0;
    p++;
    p = json_skip_ws(p);
    if (*p == close) {
        *pp = p + 1;
        return 1;
    }
    for (;;) {
        p = json_skip_ws(p);
        if (open == '{') {
            int fit = 1;
            if (!json_parse_string(&p, NULL, 0, &fit)) return 0;
            p = json_skip_ws(p);
            if (*p != ':') return 0;
            p++;
        }
        if (!json_skip_value(&p, depth + 1)) return 0;
        p = json_skip_ws(p);
        if (*p == ',') {
            p++;
            continue;
        }
        if (*p == close) {
            *pp = p + 1;
            return 1;
        }
        return 0;
    }
}

static int json_skip_value(const char **pp, int depth) {
    if (depth > 16) return 0;
    const char *p = json_skip_ws(*pp);
    if (*p == '"') {
        int fit = 1;
        if (!json_parse_string(&p, NULL, 0, &fit)) return 0;
        *pp = p;
        return 1;
    }
    if (*p == '{') {
        int ok = json_skip_container(&p, depth, '{', '}');
        if (ok) *pp = p;
        return ok;
    }
    if (*p == '[') {
        int ok = json_skip_container(&p, depth, '[', ']');
        if (ok) *pp = p;
        return ok;
    }
    if (*p == 't' && strncmp(p, "true", 4) == 0) {
        *pp = p + 4;
        return 1;
    }
    if (*p == 'f' && strncmp(p, "false", 5) == 0) {
        *pp = p + 5;
        return 1;
    }
    if (*p == 'n' && strncmp(p, "null", 4) == 0) {
        *pp = p + 4;
        return 1;
    }
    if (*p == '-' || (*p >= '0' && *p <= '9')) {
        int ok = json_skip_number(&p);
        if (ok) *pp = p;
        return ok;
    }
    return 0;
}

int wd_json_top_string(const char *json, const char *field, char *out, size_t outsz) {
    if (!json || !field || !out || outsz == 0) return -1;
    out[0] = 0;
    const char *p = json_skip_ws(json);
    if (*p != '{') return -1;
    p = json_skip_ws(p + 1);
    if (*p == '}') {
        p = json_skip_ws(p + 1);
        return *p == 0 ? 0 : -1;
    }
    int found = 0;
    for (;;) {
        p = json_skip_ws(p);
        if (*p != '"') return -1;
        char keybuf[64];
        int kfit = 1;
        if (!json_parse_string(&p, keybuf, sizeof(keybuf), &kfit)) return -1;
        int match = kfit && strcmp(keybuf, field) == 0;
        p = json_skip_ws(p);
        if (*p != ':') return -1;
        p = json_skip_ws(p + 1);
        if (*p == '"') {
            if (match) {
                int fit = 1;
                if (!json_parse_string(&p, out, outsz, &fit)) return -1;
                if (!fit) return -1;
                found = 1;
            } else {
                int fit = 1;
                if (!json_parse_string(&p, NULL, 0, &fit)) return -1;
            }
        } else {
            if (match) found = 0;
            if (!json_skip_value(&p, 0)) return -1;
        }
        p = json_skip_ws(p);
        if (*p == ',') {
            p++;
            continue;
        }
        if (*p == '}') {
            p++;
            break;
        }
        return -1;
    }
    p = json_skip_ws(p);
    if (*p != 0) return -1;
    return found ? 1 : 0;
}
