#include "common.h"
#include "game/rvalue.h"
#include "platform/mem.h"

int wd_rv_kind(const uint8_t *rv, uint64_t *payload, uint32_t *kind_out) {
    uint32_t kind;
    memcpy(payload, rv, 8);
    memcpy(&kind, rv + 12, 4);
    if (kind_out) *kind_out = kind & 0xFFFFFFU;
    return 1;
}

int wd_parse_rv_str(const uint8_t *rv, char *out, size_t outsz) {
    uint64_t ptr;
    uint32_t t, f;
    memcpy(&ptr, rv, 8);
    memcpy(&t, rv + 8, 4);
    memcpy(&f, rv + 12, 4);
    if (!(t == 0 && f == 1 && wd_ptr_ok(ptr))) return 0;
    uint8_t hdr[16];
    if (!wd_rpm(ptr, hdr, 16)) return 0;
    uint64_t sp;
    uint32_t rc, ln;
    memcpy(&sp, hdr, 8);
    memcpy(&rc, hdr + 8, 4);
    memcpy(&ln, hdr + 12, 4);
    (void)rc;
    /* The top bit of the descriptor length marks static/const strings;
     * the actual byte length is in the low 31 bits. */
    ln &= 0x7FFFFFFFU;
    if (!(ln > 0 && ln <= 64)) return 0;
    char tmp[68];
    if (!wd_rpm(sp, tmp, ln)) return 0;
    size_t j = 0;
    for (size_t i = 0; i < ln && j + 1 < outsz; i++) {
        unsigned char c = (unsigned char)tmp[i];
        if (c < 32 || c > 126 || c == '"' || c == '\\') break;
        out[j++] = (char)c;
    }
    out[j] = 0;
    return j > 0;
}

int wd_rv_string_at(uint64_t rv_addr, char *out, size_t outsz) {
    uint8_t rv[16];
    if (!wd_rpm(rv_addr, rv, 16)) return 0;
    uint64_t desc;
    uint32_t kind;
    wd_rv_kind(rv, &desc, &kind);
    if (kind != 1 || !wd_ptr_ok(desc)) return 0;
    uint8_t hdr[16];
    if (!wd_rpm(desc, hdr, 16)) return 0;
    uint64_t chars;
    uint32_t rc, ln;
    memcpy(&chars, hdr, 8);
    memcpy(&rc, hdr + 8, 4);
    memcpy(&ln, hdr + 12, 4);
    (void)rc;
    /* Static/const string descriptors set the top length bit. */
    ln &= 0x7FFFFFFFU;
    if (!(ln > 0 && ln < 128 && ln + 1 <= outsz)) return 0;
    if (!wd_ptr_ok(chars)) return 0;
    char tmp[128];
    if (!wd_rpm(chars, tmp, ln)) return 0;
    for (uint32_t i = 0; i < ln; i++) {
        unsigned char c = (unsigned char)tmp[i];
        if (c < 32 || c > 126 || c == '"' || c == '\\') return 0;
    }
    memcpy(out, tmp, ln);
    out[ln] = 0;
    return 1;
}

int wd_rv_real_at(uint64_t rv_addr, double *out) {
    uint8_t rv[16];
    if (!wd_rpm(rv_addr, rv, 16)) return 0;
    uint64_t payload;
    uint32_t kind;
    wd_rv_kind(rv, &payload, &kind);
    if (kind != 0) return 0;
    double d;
    if (!wd_parse_double(rv, &d)) return 0;
    *out = d;
    return 1;
}

int wd_rv_bool_at(uint64_t rv_addr, int *out) {
    uint8_t rv[16];
    if (!wd_rpm(rv_addr, rv, 16)) return 0;
    uint64_t payload;
    uint32_t kind;
    wd_rv_kind(rv, &payload, &kind);
    if (kind == 13) {
        *out = payload != 0;
        return 1;
    }
    if (kind == 0) {
        double d;
        if (!wd_parse_double(rv, &d)) return 0;
        *out = (d != 0.0);
        return 1;
    }
    return 0;
}
