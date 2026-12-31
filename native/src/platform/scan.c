#include "common.h"
#include "platform/scan.h"
#include "platform/mem.h"

typedef struct {
    int stop;
    wd_scan_cb cb;
    void *ctx;
} wd_scan_state;

static const uint8_t *find_bytes(const uint8_t *hay, size_t hlen,
                                 const uint8_t *needle, size_t nlen) {
    if (nlen == 0 || hlen < nlen) return NULL;
    const uint8_t first = needle[0];
    size_t last = hlen - nlen;
    for (size_t i = 0; i <= last; i++) {
        if (hay[i] == first && memcmp(hay + i, needle, nlen) == 0) return hay + i;
    }
    return NULL;
}

static void scan_region(uint64_t base, uint64_t end, const uint8_t *pat,
                        size_t plen, wd_scan_state *sc) {
    const size_t chunk = 256 * 1024;
    uint8_t *buf = (uint8_t *)malloc(chunk + 64);
    if (!buf) return;
    uint64_t pos = base;
    size_t carry = 0;
    while (pos < end && !sc->stop) {
        size_t want = chunk - carry;
        if ((uint64_t)want > end - pos) want = (size_t)(end - pos);
        if (want == 0) break;
        if (!wd_rpm(pos, buf + carry, want)) {
            /* Try 64K pieces; skip pages that are not readable. */
            uint64_t p = pos;
            carry = 0;
            while (p < pos + want && !sc->stop) {
                size_t piece = 64 * 1024;
                if (piece > end - p) piece = (size_t)(end - p);
                if (piece > want - (p - pos)) piece = (size_t)(want - (p - pos));
                if (wd_rpm(p, buf, piece)) {
                    size_t i = 0;
                    while (i + plen <= piece && !sc->stop) {
                        const uint8_t *hit = find_bytes(buf + i, piece - i, pat, plen);
                        if (!hit) break;
                        size_t k = (size_t)(hit - buf);
                        sc->cb(p + k, buf + k, k, sc->ctx);
                        i = k + 1;
                    }
                }
                p += piece;
            }
            pos += want;
            continue;
        }
        size_t have = carry + want;
        uint64_t start = pos - carry;
        size_t i = 0;
        while (i + plen <= have && !sc->stop) {
            const uint8_t *hit = find_bytes(buf + i, have - i, pat, plen);
            if (!hit) break;
            size_t k = (size_t)(hit - buf);
            sc->cb(start + k, buf + k, k, sc->ctx);
            i = k + 1;
        }
        size_t keep = plen > 1 ? plen - 1 : 0;
        if (keep > have) keep = have;
        if (keep) memmove(buf, buf + have - keep, keep);
        carry = keep;
        pos += want;
    }
    free(buf);
}

void wd_scan_range(const uint8_t *pat, size_t plen, uint64_t start_addr,
                   uint64_t max_addr, wd_scan_cb cb, void *ctx) {
    wd_scan_state sc = {0, cb, ctx};
    uint64_t limit = max_addr ? max_addr : WD_SCAN_MAX;
    uint64_t addr = start_addr ? start_addr : 0x10000ULL;
    if (addr < 0x10000ULL) addr = 0x10000ULL;
    while (addr < limit && !sc.stop) {
        MEMORY_BASIC_INFORMATION mbi;
        if (!VirtualQuery((LPCVOID)(uintptr_t)addr, &mbi, sizeof(mbi))) {
            addr += 0x10000ULL;
            continue;
        }
        uint64_t base = (uint64_t)(uintptr_t)mbi.BaseAddress;
        uint64_t size = (uint64_t)mbi.RegionSize;
        uint64_t end = base + size;
        if (end <= addr) {
            addr += 0x10000ULL;
            continue;
        }
        if (mbi.State == MEM_COMMIT && mbi.BaseAddress &&
            (mbi.Protect & (PAGE_READWRITE | PAGE_WRITECOPY |
                            PAGE_EXECUTE_READWRITE | PAGE_EXECUTE_WRITECOPY)) &&
            !(mbi.Protect & PAGE_GUARD)) {
            uint64_t scan_start = base > addr ? base : addr;
            if (scan_start < limit) {
                uint64_t r_end = end < limit ? end : limit;
                if (scan_start < r_end) scan_region(scan_start, r_end, pat, plen, &sc);
            }
        }
        addr = end;
    }
}

void wd_scan_memory(const uint8_t *pat, size_t plen, uint64_t max_addr,
                    wd_scan_cb cb, void *ctx) {
    wd_scan_range(pat, plen, 0x10000ULL, max_addr, cb, ctx);
}
