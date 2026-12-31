/*
 * Well Dweller live-state proxy DLL (WINMM.dll).
 *
 * Placed next to WellDweller.exe by a DroidDeck companion package
 * (install.files) and loaded via WINEDLLOVERRIDES=winmm=n,b.
 *
 * Tested with Well Dweller 1.0 (v. 9.30.2026) under Wine/Proton.
 *
 * Exports the six winmm functions imported by WellDweller.exe and, in a
 * worker thread, reads live game state from the process's own memory and
 * streams JSON lines to DroidDeck's listening link (link.listen, lines,
 * token as first line):
 *
 *   state line every ~200 ms: {"type":"state",...}
 *   map line on first read and on change: {"type":"map","map":{...,"mask":"..."}}
 *   markers line on first read and on change: {"type":"markers",...}
 *
 * Protocol and build instructions: ../docs/PROTOCOL.md and README.md.
 */
#define _WIN32_WINNT 0x0601
#define WIN32_LEAN_AND_MEAN
#include <winsock2.h>
#include <ws2tcpip.h>
#include <windows.h>
#include <stdint.h>
#include <stdio.h>
#include <stdarg.h>
#include <string.h>
#include <stdlib.h>
#include <math.h>

#include "wd_profiles.h"

/* ------------------------------------------------------------------ */
/* WINMM exports                                                       */
/* ------------------------------------------------------------------ */

typedef struct {
    UINT wPeriodMin;
    UINT wPeriodMax;
} WD_TIMECAPS;

typedef struct {
    UINT wMid;
    UINT wPid;
    CHAR szPname[32];
    UINT wXpos;
    UINT wYpos;
    UINT wZpos;
    UINT wButtons;
} WD_JOYINFO;

typedef struct {
    DWORD dwSize;
    DWORD dwFlags;
    DWORD dwXpos;
    DWORD dwYpos;
    DWORD dwZpos;
    DWORD dwRpos;
    DWORD dwUpos;
    DWORD dwVpos;
    DWORD dwButtons;
    DWORD dwButtonNumber;
    DWORD dwPOV;
    DWORD dwReserved1;
    DWORD dwReserved2;
} WD_JOYINFOEX;

#define WD_JOYERR_UNPLUGGED 167
#define WD_TIMERR_NOCANDO 97

__declspec(dllexport) DWORD WINAPI timeGetTime(void) {
    return GetTickCount();
}

__declspec(dllexport) UINT WINAPI timeBeginPeriod(UINT uPeriod) {
    (void)uPeriod;
    return 0;
}

__declspec(dllexport) UINT WINAPI timeEndPeriod(UINT uPeriod) {
    (void)uPeriod;
    return 0;
}

__declspec(dllexport) UINT WINAPI timeGetDevCaps(WD_TIMECAPS *ptc, UINT cbtc) {
    if (!ptc || cbtc < sizeof(WD_TIMECAPS)) return WD_TIMERR_NOCANDO;
    ptc->wPeriodMin = 1;
    ptc->wPeriodMax = 1000000;
    return 0;
}

__declspec(dllexport) UINT WINAPI joyGetPos(UINT uJoyID, WD_JOYINFO *pji) {
    (void)uJoyID;
    (void)pji;
    return WD_JOYERR_UNPLUGGED;
}

__declspec(dllexport) UINT WINAPI joyGetPosEx(UINT uJoyID, WD_JOYINFOEX *pji) {
    (void)uJoyID;
    (void)pji;
    return WD_JOYERR_UNPLUGGED;
}

/* ------------------------------------------------------------------ */
/* Constants / state                                                   */
/* ------------------------------------------------------------------ */

#define WD_DEFAULT_PORT 27341
#define WD_DLL_VERSION "0.6.0"
#define WD_PROTOCOL_VERSION 1
#define WD_SCAN_MAX 0x7FFFFFFF0000ULL
#define WD_PTR_MIN 0x10000ULL

static const wd_profile *g_profile = &WD_PROFILES[0];
static int g_profile_exact = 0;
static uint64_t g_player_x_addr = 0;
static uint64_t g_player_y_addr = 0;
static char g_exe_sha256[65];
static uint8_t g_exe_sha256_raw[32];
static uint64_t g_exe_size = 0;
static int g_exe_fingerprint_ok = 0;
static uint32_t g_map_len = 0;
static uint32_t g_map_cols = 0;

static int ptr_ok(uint64_t p) {
    return p >= WD_PTR_MIN && p < WD_SCAN_MAX;
}

static HMODULE g_self;
static CRITICAL_SECTION g_log_lock;
static int g_log_lock_ready;
static char g_log_path[MAX_PATH];
static int g_log_file_ok;

static uint64_t unix_ms(void);

static void log_line(const char *fmt, ...) {
    if (!g_log_lock_ready) return;
    char msg[1024];
    va_list ap;
    va_start(ap, fmt);
    int n = _vsnprintf(msg, sizeof(msg) - 1, fmt, ap);
    va_end(ap);
    if (n < 0) msg[sizeof(msg) - 1] = 0; else msg[n < (int)sizeof(msg) ? n : (int)sizeof(msg) - 1] = 0;
    EnterCriticalSection(&g_log_lock);
    if (g_log_file_ok) {
        FILE *f = fopen(g_log_path, "a");
        if (f) {
            uint64_t wms = unix_ms();
            fprintf(f, "[%llu.%03llu pid=%lu] %s\n", (unsigned long long)(wms / 1000ULL),
                    (unsigned long long)(wms % 1000ULL), (unsigned long)GetCurrentProcessId(), msg);
            fclose(f);
        }
    }
    LeaveCriticalSection(&g_log_lock);
}

/* ------------------------------------------------------------------ */
/* Build fingerprint (SHA-256 of the main executable) and profile       */
/* ------------------------------------------------------------------ */

typedef struct {
    uint32_t state[8];
    uint64_t bitlen;
    uint8_t data[64];
    size_t datalen;
} wd_sha256_ctx;

static const uint32_t WD_SHA256_K[64] = {
    0x428a2f98U, 0x71374491U, 0xb5c0fbcfU, 0xe9b5dba5U,
    0x3956c25bU, 0x59f111f1U, 0x923f82a4U, 0xab1c5ed5U,
    0xd807aa98U, 0x12835b01U, 0x243185beU, 0x550c7dc3U,
    0x72be5d74U, 0x80deb1feU, 0x9bdc06a7U, 0xc19bf174U,
    0xe49b69c1U, 0xefbe4786U, 0x0fc19dc6U, 0x240ca1ccU,
    0x2de92c6fU, 0x4a7484aaU, 0x5cb0a9dcU, 0x76f988daU,
    0x983e5152U, 0xa831c66dU, 0xb00327c8U, 0xbf597fc7U,
    0xc6e00bf3U, 0xd5a79147U, 0x06ca6351U, 0x14292967U,
    0x27b70a85U, 0x2e1b2138U, 0x4d2c6dfcU, 0x53380d13U,
    0x650a7354U, 0x766a0abbU, 0x81c2c92eU, 0x92722c85U,
    0xa2bfe8a1U, 0xa81a664bU, 0xc24b8b70U, 0xc76c51a3U,
    0xd192e819U, 0xd6990624U, 0xf40e3585U, 0x106aa070U,
    0x19a4c116U, 0x1e376c08U, 0x2748774cU, 0x34b0bcb5U,
    0x391c0cb3U, 0x4ed8aa4aU, 0x5b9cca4fU, 0x682e6ff3U,
    0x748f82eeU, 0x78a5636fU, 0x84c87814U, 0x8cc70208U,
    0x90befffaU, 0xa4506cebU, 0xbef9a3f7U, 0xc67178f2U
};

#define WD_ROTR32(x, n) (((x) >> (n)) | ((x) << (32 - (n))))

static void wd_sha256_transform(wd_sha256_ctx *ctx, const uint8_t data[64]) {
    uint32_t w[64];
    for (int i = 0; i < 16; i++) {
        w[i] = ((uint32_t)data[i * 4] << 24) | ((uint32_t)data[i * 4 + 1] << 16) |
               ((uint32_t)data[i * 4 + 2] << 8) | (uint32_t)data[i * 4 + 3];
    }
    for (int i = 16; i < 64; i++) {
        uint32_t s0 = WD_ROTR32(w[i - 15], 7) ^ WD_ROTR32(w[i - 15], 18) ^ (w[i - 15] >> 3);
        uint32_t s1 = WD_ROTR32(w[i - 2], 17) ^ WD_ROTR32(w[i - 2], 19) ^ (w[i - 2] >> 10);
        w[i] = w[i - 16] + s0 + w[i - 7] + s1;
    }
    uint32_t a = ctx->state[0], b = ctx->state[1], c = ctx->state[2], d = ctx->state[3];
    uint32_t e = ctx->state[4], f = ctx->state[5], g = ctx->state[6], h = ctx->state[7];
    for (int i = 0; i < 64; i++) {
        uint32_t S1 = WD_ROTR32(e, 6) ^ WD_ROTR32(e, 11) ^ WD_ROTR32(e, 25);
        uint32_t ch = (e & f) ^ ((~e) & g);
        uint32_t temp1 = h + S1 + ch + WD_SHA256_K[i] + w[i];
        uint32_t S0 = WD_ROTR32(a, 2) ^ WD_ROTR32(a, 13) ^ WD_ROTR32(a, 22);
        uint32_t maj = (a & b) ^ (a & c) ^ (b & c);
        uint32_t temp2 = S0 + maj;
        h = g; g = f; f = e; e = d + temp1;
        d = c; c = b; b = a; a = temp1 + temp2;
    }
    ctx->state[0] += a; ctx->state[1] += b; ctx->state[2] += c; ctx->state[3] += d;
    ctx->state[4] += e; ctx->state[5] += f; ctx->state[6] += g; ctx->state[7] += h;
}

static void wd_sha256_init(wd_sha256_ctx *ctx) {
    ctx->datalen = 0;
    ctx->bitlen = 0;
    ctx->state[0] = 0x6a09e667U; ctx->state[1] = 0xbb67ae85U;
    ctx->state[2] = 0x3c6ef372U; ctx->state[3] = 0xa54ff53aU;
    ctx->state[4] = 0x510e527fU; ctx->state[5] = 0x9b05688cU;
    ctx->state[6] = 0x1f83d9abU; ctx->state[7] = 0x5be0cd19U;
}

static void wd_sha256_update(wd_sha256_ctx *ctx, const uint8_t *data, size_t len) {
    for (size_t i = 0; i < len; i++) {
        ctx->data[ctx->datalen++] = data[i];
        if (ctx->datalen == 64) {
            wd_sha256_transform(ctx, ctx->data);
            ctx->bitlen += 512;
            ctx->datalen = 0;
        }
    }
}

static void wd_sha256_final(wd_sha256_ctx *ctx, uint8_t out[32]) {
    size_t i = ctx->datalen;
    if (ctx->datalen < 56) {
        ctx->data[i++] = 0x80;
        while (i < 56) ctx->data[i++] = 0;
    } else {
        ctx->data[i++] = 0x80;
        while (i < 64) ctx->data[i++] = 0;
        wd_sha256_transform(ctx, ctx->data);
        memset(ctx->data, 0, 56);
    }
    ctx->bitlen += (uint64_t)ctx->datalen * 8ULL;
    for (int j = 0; j < 8; j++) ctx->data[63 - j] = (uint8_t)(ctx->bitlen >> (j * 8));
    wd_sha256_transform(ctx, ctx->data);
    for (int j = 0; j < 8; j++) {
        out[j * 4] = (uint8_t)(ctx->state[j] >> 24);
        out[j * 4 + 1] = (uint8_t)(ctx->state[j] >> 16);
        out[j * 4 + 2] = (uint8_t)(ctx->state[j] >> 8);
        out[j * 4 + 3] = (uint8_t)(ctx->state[j]);
    }
}

static int compute_main_exe_fingerprint(void) {
    char path[1024];
    DWORD n = GetModuleFileNameA(NULL, path, sizeof(path));
    if (n == 0 || n >= sizeof(path)) return 0;
    HANDLE h = CreateFileA(path, GENERIC_READ,
                           FILE_SHARE_READ | FILE_SHARE_WRITE | FILE_SHARE_DELETE,
                           NULL, OPEN_EXISTING, FILE_FLAG_SEQUENTIAL_SCAN, NULL);
    if (h == INVALID_HANDLE_VALUE) return 0;
    LARGE_INTEGER li;
    if (!GetFileSizeEx(h, &li) || li.QuadPart < 0) {
        CloseHandle(h);
        return 0;
    }
    g_exe_size = (uint64_t)li.QuadPart;
    wd_sha256_ctx ctx;
    wd_sha256_init(&ctx);
    uint8_t buf[64 * 1024];
    for (;;) {
        DWORD got = 0;
        if (!ReadFile(h, buf, sizeof(buf), &got, NULL)) {
            CloseHandle(h);
            return 0;
        }
        if (got == 0) break;
        wd_sha256_update(&ctx, buf, got);
    }
    CloseHandle(h);
    wd_sha256_final(&ctx, g_exe_sha256_raw);
    static const char hex[] = "0123456789abcdef";
    for (int i = 0; i < 32; i++) {
        g_exe_sha256[i * 2] = hex[g_exe_sha256_raw[i] >> 4];
        g_exe_sha256[i * 2 + 1] = hex[g_exe_sha256_raw[i] & 15];
    }
    g_exe_sha256[64] = 0;
    g_exe_fingerprint_ok = 1;
    return 1;
}

static int profile_sha_matches(const wd_profile *p) {
    if (!p->has_exe_sha256 || !g_exe_fingerprint_ok) return 0;
    if (p->exe_size && p->exe_size != g_exe_size) return 0;
    return memcmp(p->exe_sha256, g_exe_sha256_raw, 32) == 0;
}

static void select_profile(void) {
    const wd_profile *chosen = NULL;
    int exact = 0;
    for (int i = 0; i < WD_PROFILES_COUNT; i++) {
        if (profile_sha_matches(&WD_PROFILES[i])) {
            chosen = &WD_PROFILES[i];
            exact = 1;
            break;
        }
    }
    if (!chosen) {
        for (int i = 0; i < WD_PROFILES_COUNT; i++) {
            if (WD_PROFILES[i].is_default) {
                chosen = &WD_PROFILES[i];
                break;
            }
        }
    }
    if (!chosen) chosen = &WD_PROFILES[0];
    g_profile = chosen;
    g_profile_exact = exact;

    uint64_t image_base = (uint64_t)(uintptr_t)GetModuleHandleA(NULL);
    if (g_profile->player_base == WD_PLAYER_BASE_IMAGE) {
        g_player_x_addr = image_base + g_profile->player_x;
        g_player_y_addr = image_base + g_profile->player_y;
    } else {
        g_player_x_addr = g_profile->player_x;
        g_player_y_addr = g_profile->player_y;
    }
    g_map_len = g_profile->map_len;
    g_map_cols = g_profile->map_columns;

    log_line("profile: %s (%s), exe size=%llu sha256=%s", g_profile->id,
             exact ? "exact match" : "fallback",
             (unsigned long long)g_exe_size,
             g_exe_fingerprint_ok ? g_exe_sha256 : "unavailable");
    if (!exact) {
        log_line("no exact profile match for this executable; using fallback '%s'",
                 g_profile->id);
    }
}

static int rpm(uint64_t addr, void *buf, size_t n);
static int parse_double_bytes(const uint8_t *p, double *out);

static int read_player_raw(double *rx, double *ry) {
    if (!rx || !ry || !g_player_x_addr || !g_player_y_addr) return 0;
    if (g_player_y_addr == g_player_x_addr + 16) {
        uint8_t pbuf[24];
        if (!rpm(g_player_x_addr, pbuf, sizeof(pbuf))) return 0;
        if (!parse_double_bytes(pbuf, rx) || !parse_double_bytes(pbuf + 16, ry)) return 0;
        return 1;
    }
    uint8_t xb[8], yb[8];
    if (!rpm(g_player_x_addr, xb, sizeof(xb)) || !rpm(g_player_y_addr, yb, sizeof(yb))) return 0;
    if (!parse_double_bytes(xb, rx) || !parse_double_bytes(yb, ry)) return 0;
    return 1;
}

/* ------------------------------------------------------------------ */
/* Memory helpers (in-process, safe: ReadProcessMemory never faults)   */
/* ------------------------------------------------------------------ */

static int range_readable(uint64_t addr, size_t n) {
    if (n == 0) return 1;
    uint64_t a = addr;
    uint64_t end = addr + (uint64_t)n;
    if (end < addr) return 0;
    while (a < end) {
        MEMORY_BASIC_INFORMATION mbi;
        if (!VirtualQuery((LPCVOID)(uintptr_t)a, &mbi, sizeof(mbi))) return 0;
        if (mbi.State != MEM_COMMIT) return 0;
        DWORD p = mbi.Protect;
        if (p & (PAGE_NOACCESS | PAGE_GUARD)) return 0;
        DWORD readable = PAGE_READONLY | PAGE_READWRITE | PAGE_WRITECOPY |
                         PAGE_EXECUTE_READ | PAGE_EXECUTE_READWRITE | PAGE_EXECUTE_WRITECOPY;
        if (!(p & readable)) return 0;
        uint64_t base = (uint64_t)(uintptr_t)mbi.BaseAddress;
        uint64_t rend = base + (uint64_t)mbi.RegionSize;
        if (rend <= a) return 0;
        a = rend < end ? rend : end;
    }
    return 1;
}

static int rpm(uint64_t addr, void *buf, size_t n) {
    if (!range_readable(addr, n)) return 0;
    SIZE_T got = 0;
    if (!ReadProcessMemory(GetCurrentProcess(), (LPCVOID)(uintptr_t)addr, buf, n, &got)) return 0;
    return got == n;
}

static int read_u32(uint64_t addr, uint32_t *out) {
    return rpm(addr, out, 4);
}

static int parse_double_bytes(const uint8_t *p, double *out) {
    double v;
    memcpy(&v, p, 8);
    if (!(v == v) || v > 1e300 || v < -1e300) return 0;
    *out = v;
    return 1;
}

static int parse_rv_str(const uint8_t *rv, char *out, size_t outsz) {
    uint64_t ptr;
    uint32_t t, f;
    memcpy(&ptr, rv, 8);
    memcpy(&t, rv + 8, 4);
    memcpy(&f, rv + 12, 4);
    if (!(t == 0 && f == 1 && ptr_ok(ptr))) return 0;
    uint8_t hdr[16];
    if (!rpm(ptr, hdr, 16)) return 0;
    uint64_t sp;
    uint32_t rc, ln;
    memcpy(&sp, hdr, 8);
    memcpy(&rc, hdr + 8, 4);
    memcpy(&ln, hdr + 12, 4);
    if (!(ln > 0 && ln <= 64)) return 0;
    char tmp[68];
    if (!rpm(sp, tmp, ln)) return 0;
    size_t j = 0;
    for (size_t i = 0; i < ln && j + 1 < outsz; i++) {
        unsigned char c = (unsigned char)tmp[i];
        if (c < 32 || c > 126 || c == '"' || c == '\\') break;
        out[j++] = (char)c;
    }
    out[j] = 0;
    return j > 0;
}

typedef void (*scan_cb)(uint64_t addr, const uint8_t *hit, size_t before, void *ctx);
typedef struct {
    int stop;
    scan_cb cb;
    void *ctx;
} scan_ctx;

static const uint8_t *find_bytes(const uint8_t *hay, size_t hlen, const uint8_t *needle, size_t nlen) {
    if (nlen == 0 || hlen < nlen) return NULL;
    const uint8_t first = needle[0];
    size_t last = hlen - nlen;
    for (size_t i = 0; i <= last; i++) {
        if (hay[i] == first && memcmp(hay + i, needle, nlen) == 0) return hay + i;
    }
    return NULL;
}

static void scan_region(uint64_t base, uint64_t end, const uint8_t *pat, size_t plen, scan_ctx *sc) {
    const size_t CHUNK = 256 * 1024;
    uint8_t *buf = (uint8_t *)malloc(CHUNK + 64);
    if (!buf) return;
    uint64_t pos = base;
    size_t carry = 0;
    while (pos < end && !sc->stop) {
        size_t want = CHUNK - carry;
        if ((uint64_t)want > end - pos) want = (size_t)(end - pos);
        if (want == 0) break;
        if (!rpm(pos, buf + carry, want)) {
            /* try smaller 64K pieces; skip pages that are not readable */
            uint64_t p = pos;
            carry = 0;
            while (p < pos + want && !sc->stop) {
                size_t piece = 64 * 1024;
                if (piece > end - p) piece = (size_t)(end - p);
                if (piece > want - (p - pos)) piece = (size_t)(want - (p - pos));
                if (rpm(p, buf, piece)) {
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

static void scan_memory_range(const uint8_t *pat, size_t plen, uint64_t start_addr,
                              uint64_t max_addr, scan_cb cb, void *ctx) {
    scan_ctx sc = {0, cb, ctx};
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
            (mbi.Protect & (PAGE_READWRITE | PAGE_WRITECOPY | PAGE_EXECUTE_READWRITE | PAGE_EXECUTE_WRITECOPY)) &&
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

static void scan_memory(const uint8_t *pat, size_t plen, uint64_t max_addr, scan_cb cb, void *ctx) {
    scan_memory_range(pat, plen, 0x10000ULL, max_addr, cb, ctx);
}

static uint64_t fast_scan_resume_start(void) {
    uint64_t lim = g_profile->map_fast_scan_limit;
    return lim > 64 ? lim - 64 : lim;
}

/* ------------------------------------------------------------------ */
/* Globals block anchor                                                */
/* ------------------------------------------------------------------ */

typedef struct {
    uint64_t addr;
    int found;
} anchor_ctx;

static void anchor_cb(uint64_t a, const uint8_t *hit, size_t before, void *vctx) {
    (void)hit; (void)before;
    anchor_ctx *ac = (anchor_ctx *)vctx;
    if (ac->found) return;
    uint64_t anchor = a - (uint64_t)g_profile->globals_sig_offset;
    uint32_t blob_len = g_profile->globals_anchor_blob_len;
    if (blob_len == 0 || blob_len > WD_PROFILE_MAX_ANCHOR_BLOB) return;
    uint8_t blob[WD_PROFILE_MAX_ANCHOR_BLOB];
    if (!rpm(anchor, blob, blob_len)) return;
    uint64_t sig;
    memcpy(&sig, blob + g_profile->globals_sig_offset, 8);
    if (sig != g_profile->globals_sig_value) return;
    for (int i = 0; i < g_profile->globals_check_count; i++) {
        uint64_t off = (uint64_t)g_profile->globals_checks[i].offset;
        if (off + 8 > blob_len) return;
        uint64_t v;
        memcpy(&v, blob + off, 8);
        if (v != g_profile->globals_checks[i].value) return;
    }
    ac->addr = anchor;
    ac->found = 1;
}

static uint64_t locate_globals_low(void) {
    uint8_t pat[8];
    uint64_t sig = g_profile->globals_sig_value;
    memcpy(pat, &sig, 8);
    anchor_ctx ac = {0, 0};
    scan_memory(pat, 8, g_profile->map_fast_scan_limit, anchor_cb, &ac);
    return ac.found ? ac.addr : 0;
}

/* ------------------------------------------------------------------ */
/* map_full finder                                                     */
/* ------------------------------------------------------------------ */

static uint64_t g_map_desc = 0;
static uint64_t g_map_buf = 0;
static uint32_t g_map_rc = 0;
static int g_map_nz = 0;
static int g_map_rev = 0;
static int g_map_scanned = 0;
static uint8_t *g_map_data = NULL;
static uint8_t *g_map_poll_best = NULL;
static uint8_t *g_map_poll_scratch = NULL;
static uint64_t g_slots[64];
static int g_nslots = 0;

static int map_init(void) {
    size_t n = (size_t)g_map_len;
    g_map_data = (uint8_t *)calloc(1, n ? n : 1);
    g_map_poll_best = (uint8_t *)calloc(1, n ? n : 1);
    g_map_poll_scratch = (uint8_t *)calloc(1, n ? n : 1);
    if (!g_map_data || !g_map_poll_best || !g_map_poll_scratch) return 0;
    return 1;
}

static int mask_ok(const uint8_t *data) {
    for (uint32_t i = 0; i < g_map_len; i++) {
        if (data[i] != '0' && data[i] != '1' && data[i] != '2') return 0;
    }
    return 1;
}

static int map_nz(const uint8_t *data) {
    int n = 0;
    for (uint32_t i = 0; i < g_map_len; i++) if (data[i] != '0') n++;
    return n;
}

static int read_desc_data(uint64_t desc, uint32_t *out_rc, uint64_t *out_buf, uint8_t *out_data) {
    uint64_t ptr = 0;
    uint32_t rc = 0, ln = 0;
    if (!rpm(desc, &ptr, 8) || !read_u32(desc + 8, &rc) || !read_u32(desc + 12, &ln)) return 0;
    if (ln != g_map_len || !ptr_ok(ptr) || !(rc > 0 && rc < 64)) return 0;
    if (!rpm(ptr, out_data, g_map_len)) return 0;
    if (!mask_ok(out_data)) return 0;
    if (out_rc) *out_rc = rc;
    if (out_buf) *out_buf = ptr;
    return 1;
}

typedef struct {
    uint8_t *data;
    uint8_t *scratch;
    int found;
    int nz;
    uint32_t rc;
    uint64_t desc;
    uint64_t buf;
} map_cand_ctx;

static int map_cand_ctx_init(map_cand_ctx *mc) {
    memset(mc, 0, sizeof(*mc));
    mc->data = (uint8_t *)calloc(1, g_map_len);
    mc->scratch = (uint8_t *)calloc(1, g_map_len);
    if (!mc->data || !mc->scratch) {
        free(mc->data);
        free(mc->scratch);
        mc->data = NULL;
        mc->scratch = NULL;
        return 0;
    }
    return 1;
}

static void map_cand_ctx_free(map_cand_ctx *mc) {
    free(mc->data);
    free(mc->scratch);
    mc->data = NULL;
    mc->scratch = NULL;
}

static void map_cand_ctx_reset(map_cand_ctx *mc) {
    mc->found = 0;
    mc->nz = 0;
    mc->rc = 0;
    mc->desc = 0;
    mc->buf = 0;
}

static void map_cand_cb(uint64_t h, const uint8_t *hit, size_t before, void *vctx) {
    map_cand_ctx *mc = (map_cand_ctx *)vctx;
    if (!mc->data || !mc->scratch) return;
    if (h < 12) return;
    uint64_t desc = h - 12;
    if (desc & 7) return;
    uint32_t rc = 0;
    uint64_t buf = 0;
    if (before >= 12) {
        /* Validate the descriptor fields straight from the scanned chunk
         * instead of doing an RPM per false 4-byte hit. */
        uint64_t ptr;
        memcpy(&ptr, hit - 12, 8);
        memcpy(&rc, hit - 4, 4);
        if (!ptr_ok(ptr) || !(rc > 0 && rc < 64)) return;
        if (!rpm(ptr, mc->scratch, g_map_len) || !mask_ok(mc->scratch)) return;
        buf = ptr;
    } else if (!read_desc_data(desc, &rc, &buf, mc->scratch)) {
        return;
    }
    int nz = map_nz(mc->scratch);
    if (!mc->found || nz > mc->nz ||
        (nz == mc->nz && (rc > mc->rc || (rc == mc->rc && desc < mc->desc)))) {
        mc->found = 1;
        mc->nz = nz;
        mc->rc = rc;
        mc->desc = desc;
        mc->buf = buf;
        memcpy(mc->data, mc->scratch, g_map_len);
    }
}

typedef struct {
    int count;
    uint64_t slots[64];
} slots_ctx;

static void slots_cb(uint64_t addr, const uint8_t *hit, size_t before, void *vctx) {
    (void)hit; (void)before;
    slots_ctx *sc = (slots_ctx *)vctx;
    if (sc->count >= 64) return;
    for (int i = 0; i < sc->count; i++) if (sc->slots[i] == addr) return;
    sc->slots[sc->count++] = addr;
}

/* Find the best map_full candidate in a memory range: max non-'0' cells,
 * then higher refcount (live string has rc=2, save snapshots rc=1), then
 * lower descriptor address. mc must be initialized with map_cand_ctx_init. */
static int map_find_best_range(map_cand_ctx *mc, uint64_t start_addr, uint64_t max_addr) {
    if (!mc->data || !mc->scratch) return 0;
    map_cand_ctx_reset(mc);
    uint32_t len_pat = g_map_len;
    scan_memory_range((const uint8_t *)&len_pat, 4, start_addr, max_addr, map_cand_cb, mc);
    return mc->found;
}

static int map_find_best(map_cand_ctx *mc) {
    return map_find_best_range(mc, 0x10000ULL, g_profile->map_fast_scan_limit);
}

static int map_find_slots(uint64_t desc, slots_ctx *sc, uint64_t scan_limit) {
    memset(sc, 0, sizeof(*sc));
    uint8_t slot_pat[16];
    memset(slot_pat, 0, sizeof(slot_pat));
    memcpy(slot_pat, &desc, 8);
    uint32_t one = 1;
    memcpy(slot_pat + 12, &one, 4);
    scan_memory(slot_pat, sizeof(slot_pat), scan_limit, slots_cb, sc);
    return sc->count;
}

/* Install a scanned candidate as the active map_full. Returns 1 if the
 * active descriptor/content changed (caller should send a map line). */
static int map_adopt(const map_cand_ctx *mc, const char *why) {
    slots_ctx sc;
    uint64_t slot_limit = g_profile->map_fast_scan_limit;
    if (mc->desc >= slot_limit) slot_limit = 0;
    map_find_slots(mc->desc, &sc, slot_limit);
    if (sc.count == 0 && slot_limit != 0) {
        map_find_slots(mc->desc, &sc, 0);
    }
    int changed = 0;
    if (!g_map_scanned) {
        changed = 1;
    } else if (g_map_desc != mc->desc || memcmp(g_map_data, mc->data, g_map_len) != 0) {
        changed = 1;
    }
    if (!changed) return 0;
    g_map_desc = mc->desc;
    g_map_buf = mc->buf;
    g_map_rc = mc->rc;
    g_map_nz = mc->nz;
    memcpy(g_map_data, mc->data, g_map_len);
    g_nslots = sc.count;
    for (int i = 0; i < sc.count; i++) g_slots[i] = sc.slots[i];
    g_map_rev++;
    g_map_scanned = 1;
    log_line("map %s: desc=0x%llx rc=%u nz=%d rev=%d slots=%d buf=0x%llx%s",
             why, (unsigned long long)g_map_desc, (unsigned)g_map_rc, g_map_nz, g_map_rev,
             g_nslots, (unsigned long long)g_map_buf, g_nslots ? "" : " (no RValue slots found)");
    return 1;
}

/* returns 1 changed, 0 unchanged, -1 no valid slots */
static int map_poll(void) {
    if (g_nslots == 0) return -1;
    int valid_any = 0;
    int all_same = 1;
    uint64_t ptrs[64];
    int nptrs = 0;
    for (int i = 0; i < g_nslots; i++) {
        uint8_t rv[16];
        if (!rpm(g_slots[i], rv, 16)) continue;
        uint64_t ptr;
        uint32_t t, f;
        memcpy(&ptr, rv, 8);
        memcpy(&t, rv + 8, 4);
        memcpy(&f, rv + 12, 4);
        if (!(t == 0 && f == 1)) continue;
        valid_any = 1;
        if (ptr != g_map_desc) all_same = 0;
        int dup = 0;
        for (int j = 0; j < nptrs; j++) if (ptrs[j] == ptr) dup = 1;
        if (!dup && nptrs < 64) ptrs[nptrs++] = ptr;
    }
    if (!valid_any) return -1;
    if (all_same) {
        /* Fast path: the descriptor and its buffer are still the same; only
         * refcount may float. Re-read the full mask only when the descriptor
         * moves or its buffer changes. */
        uint64_t sp = 0;
        uint32_t rc = 0, ln = 0;
        if (rpm(g_map_desc, &sp, 8) && read_u32(g_map_desc + 8, &rc) && read_u32(g_map_desc + 12, &ln) &&
            ln == g_map_len && sp == g_map_buf) {
            g_map_rc = rc;
            return 0;
        }
    }
    int have_best = 0;
    int best_nz = 0;
    uint64_t best_ptr = 0, best_buf = 0;
    uint32_t best_rc = 0;
    for (int i = 0; i < nptrs; i++) {
        uint32_t rc = 0;
        uint64_t buf = 0;
        if (!read_desc_data(ptrs[i], &rc, &buf, g_map_poll_scratch)) continue;
        int nz = map_nz(g_map_poll_scratch);
        if (!have_best || nz > best_nz || (nz == best_nz && ptrs[i] > best_ptr)) {
            have_best = 1;
            best_nz = nz;
            best_ptr = ptrs[i];
            best_buf = buf;
            best_rc = rc;
            memcpy(g_map_poll_best, g_map_poll_scratch, g_map_len);
        }
    }
    if (!have_best) return -1;
    int data_changed = (memcmp(g_map_poll_best, g_map_data, g_map_len) != 0);
    g_map_desc = best_ptr;
    g_map_buf = best_buf;
    g_map_rc = best_rc;
    g_map_nz = best_nz;
    memcpy(g_map_data, g_map_poll_best, g_map_len);
    if (data_changed) {
        g_map_rev++;
        return 1;
    }
    return 0;
}


static int send_all(const char *data, size_t len);
static int fmt_double(char *out, size_t n, double v);

/* ------------------------------------------------------------------ */
/* Live map markers (struct tables in GC heap)                         */
/*                                                                     */
/* Markers live in the GML struct recorded in `_map_mark_wrapper`. The */
/* wrapper is a dynamic-key hash table block with allocator header:    */
/*   magic_addr-0x18 : owner GC object pointer (non-zero when live)    */
/*   magic_addr      : qword TABLE_MAGIC0000SIZE (SIZE = table bytes)   */
/*   data            : magic_addr + marker data_offset, 16-byte buckets */
/* Bucket -> node: node+0x10 hash, node+0x18 key RValue ptr; the key   */
/* RValue is followed by the value RValue (kind 6 = struct object).    */
/* The marker struct object points (via gcobj at +8, gcobj+0x10) to a  */
/* 0x200-byte fixed-field hash table. Field bucket layout:             */
/*   { RValue* value_ptr; uint32_t field_id; uint32_t field_id + 1; }  */
/* ------------------------------------------------------------------ */

typedef struct {
    char key[80];
    char room[80];
    char sprite[80];
    char sprite_zoom[80];
    double x, y, x_zoom, y_zoom, image_index;
    int has_image_index;
    int wave, animate, animate_small, destroy;
    int valid;
} marker_info;

static int g_markers_found = 0;
static uint64_t g_markers_magic_addr = 0;
static uint64_t g_markers_data = 0;
static uint32_t g_markers_size = 0;
static int g_markers_rev = 0;
static int g_markers_sent = 0;
static char g_markers_last_items[65536];
static uint64_t g_markers_block_check = 0;

static int rv_kind(const uint8_t *rv, uint64_t *payload, uint32_t *kind_out) {
    uint32_t kind;
    memcpy(payload, rv, 8);
    memcpy(&kind, rv + 12, 4);
    if (kind_out) *kind_out = kind & 0xFFFFFFU;
    return 1;
}

static int rv_rv_string(uint64_t rv_addr, char *out, size_t outsz) {
    uint8_t rv[16];
    if (!rpm(rv_addr, rv, 16)) return 0;
    uint64_t desc; uint32_t kind;
    rv_kind(rv, &desc, &kind);
    if (kind != 1 || !ptr_ok(desc)) return 0;
    uint8_t hdr[16];
    if (!rpm(desc, hdr, 16)) return 0;
    uint64_t chars; uint32_t rc, ln;
    memcpy(&chars, hdr, 8);
    memcpy(&rc, hdr + 8, 4);
    memcpy(&ln, hdr + 12, 4);
    if (!(ln > 0 && ln < 128 && ln + 1 <= outsz)) return 0;
    if (!ptr_ok(chars)) return 0;
    char tmp[128];
    if (!rpm(chars, tmp, ln)) return 0;
    for (uint32_t i = 0; i < ln; i++) {
        unsigned char c = (unsigned char)tmp[i];
        if (c < 32 || c > 126 || c == '"' || c == '\\') return 0;
    }
    memcpy(out, tmp, ln);
    out[ln] = 0;
    return 1;
}

static int rv_rv_real(uint64_t rv_addr, double *out) {
    uint8_t rv[16];
    if (!rpm(rv_addr, rv, 16)) return 0;
    uint64_t payload; uint32_t kind;
    rv_kind(rv, &payload, &kind);
    if (kind != 0) return 0;
    double d;
    if (!parse_double_bytes(rv, &d)) return 0;
    *out = d;
    return 1;
}

static int rv_rv_bool(uint64_t rv_addr, int *out) {
    uint8_t rv[16];
    if (!rpm(rv_addr, rv, 16)) return 0;
    uint64_t payload; uint32_t kind;
    rv_kind(rv, &payload, &kind);
    if (kind == 13) { *out = payload != 0; return 1; }
    if (kind == 0) {
        double d;
        if (!parse_double_bytes(rv, &d)) return 0;
        *out = (d != 0.0);
        return 1;
    }
    return 0;
}

static int marker_parse_obj(uint64_t obj, marker_info *m) {
    memset(m, 0, sizeof(*m));
    if (!ptr_ok(obj)) return 0;
    uint8_t ob[16];
    if (!rpm(obj, ob, 16)) return 0;
    uint64_t gc;
    memcpy(&gc, ob + 8, 8);
    if (!ptr_ok(gc)) return 0;
    uint64_t table = 0;
    if (!rpm(gc + 0x10, &table, 8)) return 0;
    if (!ptr_ok(table) || (table & 0xFULL)) return 0;
    uint8_t tbl[0x200];
    if (!rpm(table, tbl, sizeof(tbl))) return 0;
    int got_x = 0, got_y = 0, got_xz = 0, got_yz = 0;
    for (int off = 0; off < 0x200; off += 16) {
        uint64_t vptr; uint32_t lo, hi;
        memcpy(&vptr, tbl + off, 8);
        memcpy(&lo, tbl + off + 8, 4);
        memcpy(&hi, tbl + off + 12, 4);
        if (lo == 0 || hi != lo + 1) continue;
        if (!ptr_ok(vptr)) continue;
        if (lo == g_profile->fid_wave) rv_rv_bool(vptr, &m->wave);
        else if (lo == g_profile->fid_xpos) got_x = rv_rv_real(vptr, &m->x);
        else if (lo == g_profile->fid_xpos_zoom) got_xz = rv_rv_real(vptr, &m->x_zoom);
        else if (lo == g_profile->fid_ypos) got_y = rv_rv_real(vptr, &m->y);
        else if (lo == g_profile->fid_ypos_zoom) got_yz = rv_rv_real(vptr, &m->y_zoom);
        else if (lo == g_profile->fid_room) rv_rv_string(vptr, m->room, sizeof(m->room));
        else if (lo == g_profile->fid_sprite_zoom) rv_rv_string(vptr, m->sprite_zoom, sizeof(m->sprite_zoom));
        else if (lo == g_profile->fid_sprite) rv_rv_string(vptr, m->sprite, sizeof(m->sprite));
        else if (lo == g_profile->fid_destroy) rv_rv_bool(vptr, &m->destroy);
        else if (lo == g_profile->fid_animate) rv_rv_bool(vptr, &m->animate);
        else if (lo == g_profile->fid_animate_small) rv_rv_bool(vptr, &m->animate_small);
        else if (lo == g_profile->fid_image_index) {
            if (rv_rv_real(vptr, &m->image_index)) m->has_image_index = 1;
        } else if (lo == g_profile->fid_key) rv_rv_string(vptr, m->key, sizeof(m->key));
    }
    if (!m->key[0] || !got_x || !got_y || !got_xz || !got_yz) return 0;
    if (!m->sprite[0] && !m->sprite_zoom[0]) return 0;
    if (!m->sprite[0]) {
        _snprintf(m->sprite, sizeof(m->sprite), "%s", m->sprite_zoom);
        m->sprite[sizeof(m->sprite) - 1] = 0;
    }
    if (!m->sprite_zoom[0]) {
        _snprintf(m->sprite_zoom, sizeof(m->sprite_zoom), "%s", m->sprite);
        m->sprite_zoom[sizeof(m->sprite_zoom) - 1] = 0;
    }
    m->valid = 1;
    return 1;
}

static int marker_decode_wrapper_node(uint64_t node, marker_info *out) {
    if (!ptr_ok(node)) return 0;
    uint8_t nb[32];
    if (!rpm(node, nb, 32)) return 0;
    uint64_t keyptr;
    memcpy(&keyptr, nb + 24, 8);
    if (!ptr_ok(keyptr)) return 0;
    char keybuf[80];
    if (!rv_rv_string(keyptr, keybuf, sizeof(keybuf))) return 0;
    uint8_t vr[16];
    if (!rpm(keyptr + 16, vr, 16)) return 0;
    uint64_t obj; uint32_t kind;
    rv_kind(vr, &obj, &kind);
    if (kind != 6) return 0;
    marker_info m;
    if (!marker_parse_obj(obj, &m)) return 0;
    if (strcmp(m.key, keybuf) != 0) return 0;
    *out = m;
    return 1;
}

static int app_fmt(char *buf, size_t cap, size_t *pos, const char *fmt, ...) {
    va_list ap;
    va_start(ap, fmt);
    int n = _vsnprintf(buf + *pos, cap - *pos, fmt, ap);
    va_end(ap);
    if (n < 0 || *pos + (size_t)n >= cap) return 0;
    *pos += (size_t)n;
    return 1;
}

static int marker_cmp_key(const void *a, const void *b) {
    const marker_info *ma = (const marker_info *)a;
    const marker_info *mb = (const marker_info *)b;
    return strcmp(ma->key, mb->key);
}

static int marker_table_size_ok(uint32_t sz) {
    uint32_t min_sz = g_profile->marker_min_table_size;
    uint32_t max_sz = g_profile->marker_max_table_size;
    uint32_t align = g_profile->marker_size_alignment;
    if (max_sz > 0x40000U) max_sz = 0x40000U;
    if (sz < min_sz || sz > max_sz) return 0;
    if (align > 1 && (sz & (align - 1U)) != 0) return 0;
    return 1;
}

/* returns 1 ok (sent if changed), 0 socket failure, -1 table invalid */
static int markers_poll(void) {
    if (!g_markers_found) return -1;
    int max_entries = (int)g_profile->marker_max_entries;
    if (max_entries > 256) max_entries = 256;
    uint64_t magicq = 0;
    if (!rpm(g_markers_magic_addr, &magicq, 8) ||
        (uint32_t)(magicq >> 32) != g_profile->marker_table_magic ||
        (uint32_t)(magicq & 0xffffffffU) != g_markers_size) return -1;
    uint64_t owner = 0;
    if (!rpm(g_markers_magic_addr + g_profile->marker_owner_offset, &owner, 8) ||
        !ptr_ok(owner)) return -1;
    if (!marker_table_size_ok(g_markers_size)) return -1;
    static uint8_t table[0x40000];
    if (!rpm(g_markers_data, table, g_markers_size)) return -1;
    static marker_info items[256];
    int nitems = 0;
    uint32_t nbuckets = g_markers_size / 16;
    for (uint32_t i = 0; i < nbuckets && nitems < max_entries; i++) {
        uint64_t node;
        memcpy(&node, table + i * 16, 8);
        if (node == 0) continue;
        marker_info m;
        if (!marker_decode_wrapper_node(node, &m)) continue;
        int dup = 0;
        for (int j = 0; j < nitems; j++) {
            if (strcmp(items[j].key, m.key) == 0) { dup = 1; break; }
        }
        if (!dup) items[nitems++] = m;
    }
    qsort(items, (size_t)nitems, sizeof(marker_info), marker_cmp_key);

    static char arr[65536];
    size_t pos = 0;
    arr[0] = 0;
    if (!app_fmt(arr, sizeof(arr), &pos, "[")) return -1;
    for (int i = 0; i < nitems; i++) {
        marker_info *m = &items[i];
        char xs[64], ys[64], xzs[64], yzs[64], iis[64];
        if (!fmt_double(xs, sizeof(xs), m->x) || !fmt_double(ys, sizeof(ys), m->y) ||
            !fmt_double(xzs, sizeof(xzs), m->x_zoom) || !fmt_double(yzs, sizeof(yzs), m->y_zoom))
            continue;
        if (m->has_image_index) fmt_double(iis, sizeof(iis), m->image_index);
        else strcpy(iis, "0");
        if (!app_fmt(arr, sizeof(arr), &pos,
                     "%s{\"key\":\"%s\",\"room\":\"%s\",\"sprite\":\"%s\",\"sprite_zoom\":\"%s\","
                     "\"x\":%s,\"y\":%s,\"x_zoom\":%s,\"y_zoom\":%s,"
                     "\"wave\":%s,\"animate\":%s,\"animate_small\":%s,\"destroy\":%s,\"image_index\":%s}",
                     i ? "," : "",
                     m->key, m->room, m->sprite, m->sprite_zoom,
                     xs, ys, xzs, yzs,
                     m->wave ? "true" : "false",
                     m->animate ? "true" : "false",
                     m->animate_small ? "true" : "false",
                     m->destroy ? "true" : "false",
                     iis)) return -1;
    }
    if (!app_fmt(arr, sizeof(arr), &pos, "]")) return -1;

    int content_changed = (g_markers_rev == 0) || strcmp(arr, g_markers_last_items) != 0;
    if (!g_markers_sent || content_changed) {
        if (content_changed) {
            strcpy(g_markers_last_items, arr);
            g_markers_rev++;
            log_line("markers changed: rev=%d count=%d", g_markers_rev, nitems);
        }
        g_markers_sent = 1;
        static char line[70000];
        size_t lp = 0;
        if (!app_fmt(line, sizeof(line), &lp,
                     "{\"type\":\"markers\",\"rev\":%d,\"count\":%d,\"items\":%s}\n",
                     g_markers_rev, nitems, arr)) return -1;
        if (!send_all(line, lp)) return 0;
    }
    return 1;
}

typedef struct {
    int found;
    int abort;
    int candidates;
    int nodes;
    uint64_t magic_addr;
    uint64_t data;
    uint32_t size;
    int count;
} markers_scan_ctx;

#define WD_MARKER_MAX_CANDIDATES 4096
#define WD_MARKER_MAX_NODES 65536

static void markers_magic_cb(uint64_t hit, const uint8_t *hitchunk, size_t before, void *vctx) {
    (void)hitchunk; (void)before;
    markers_scan_ctx *mx = (markers_scan_ctx *)vctx;
    if (mx->found || mx->abort) return;
    if (hit < 4) return;
    uint64_t magic_addr = hit - 4;
    uint64_t magicq = 0, owner = 0;
    if (!rpm(magic_addr, &magicq, 8)) return;
    if ((uint32_t)(magicq >> 32) != g_profile->marker_table_magic) return;
    uint32_t sz = (uint32_t)(magicq & 0xffffffffU);
    int max_entries = (int)g_profile->marker_max_entries;
    if (max_entries > 256) max_entries = 256;
    if (!marker_table_size_ok(sz)) return;
    if (++mx->candidates > WD_MARKER_MAX_CANDIDATES) {
        mx->abort = 1;
        return;
    }
    if (!rpm(magic_addr + g_profile->marker_owner_offset, &owner, 8)) return;
    if (!ptr_ok(owner)) return;
    uint64_t data = magic_addr + g_profile->marker_data_offset;
    uint8_t *buf = (uint8_t *)malloc(sz);
    if (!buf) return;
    int cnt = 0;
    if (rpm(data, buf, sz)) {
        uint32_t nb = sz / 16;
        for (uint32_t i = 0; i < nb && cnt < max_entries; i++) {
            uint64_t node;
            memcpy(&node, buf + i * 16, 8);
            if (node == 0) continue;
            if (++mx->nodes > WD_MARKER_MAX_NODES) {
                mx->abort = 1;
                break;
            }
            marker_info mi;
            if (marker_decode_wrapper_node(node, &mi)) cnt++;
        }
    }
    free(buf);
    if (cnt > 0) {
        mx->found = 1;
        mx->magic_addr = magic_addr;
        mx->data = data;
        mx->size = sz;
        mx->count = cnt;
    }
}

static void markers_pattern(uint8_t pat[4]) {
    uint32_t magic = g_profile->marker_table_magic;
    memcpy(pat, &magic, 4);
}

static int markers_accept(const markers_scan_ctx *mx) {
    if (!mx->found) return 0;
    g_markers_magic_addr = mx->magic_addr;
    g_markers_data = mx->data;
    g_markers_size = mx->size;
    g_markers_block_check = mx->magic_addr;
    g_markers_found = 1;
    log_line("markers table: magic=0x%llx data=0x%llx size=0x%x entries=%d",
             (unsigned long long)mx->magic_addr, (unsigned long long)mx->data, mx->size, mx->count);
    return 1;
}

static int markers_discover(void) {
    /* Keep the scan pattern in read-only memory: a stack/global copy would be
     * inside the RW range being scanned and would match itself. */
    static const uint8_t magic_pat[4] = {0xde, 0xc0, 0xad, 0xde};
    if (g_profile->marker_table_magic != 0xdeadc0deU) {
        log_line("markers: profile magic 0x%x is not supported by this build",
                 (unsigned)g_profile->marker_table_magic);
        return 0;
    }
    markers_scan_ctx mx;
    memset(&mx, 0, sizeof(mx));
    log_line("markers: scan start limit=0x%llx", (unsigned long long)g_profile->map_fast_scan_limit);
    scan_memory(magic_pat, sizeof(magic_pat), g_profile->map_fast_scan_limit, markers_magic_cb, &mx);
    log_line("markers: scan done found=%d abort=%d candidates=%d nodes=%d",
             mx.found, mx.abort, mx.candidates, mx.nodes);
    if (mx.found) return markers_accept(&mx);
    if (mx.abort) {
        log_line("markers: scan limit reached; keeping markers unavailable");
    }
    return 0;
}

/* ------------------------------------------------------------------ */
/* Player filter (suppresses zero / non-finite coordinate spikes)     */
/* ------------------------------------------------------------------ */

static int g_pf_have = 0;
static int g_pf_origin_valid = 0;
static double g_pf_last_x, g_pf_last_y;
static double g_pf_ox, g_pf_oy;

static int player_filter(double x, double y, int have_origin, double ox, double oy, double *out_x, double *out_y) {
    int zero_spike = (x == 0.0 && y == 0.0);
    int origin_changed = (g_pf_origin_valid && have_origin && (ox != g_pf_ox || oy != g_pf_oy));
    if (zero_spike && !origin_changed && g_pf_have) {
        *out_x = g_pf_last_x; *out_y = g_pf_last_y;
        return 1;
    }
    if (x != 0.0 || y != 0.0 || origin_changed || !g_pf_have) {
        g_pf_last_x = x; g_pf_last_y = y; g_pf_have = 1;
        if (have_origin) { g_pf_ox = ox; g_pf_oy = oy; g_pf_origin_valid = 1; }
        *out_x = x; *out_y = y;
        return 1;
    }
    if (g_pf_have) { *out_x = g_pf_last_x; *out_y = g_pf_last_y; return 1; }
    return 0;
}

/* ------------------------------------------------------------------ */
/* JSON helpers                                                        */
/* ------------------------------------------------------------------ */

static uint64_t unix_ms(void) {
    FILETIME ft;
    GetSystemTimeAsFileTime(&ft);
    uint64_t t = ((uint64_t)ft.dwHighDateTime << 32) | (uint64_t)ft.dwLowDateTime;
    return (t - 116444736000000000ULL) / 10000ULL;
}

static int fmt_double(char *out, size_t n, double v) {
    if (!(v == v) || v > 1e300 || v < -1e300) return 0;
    _snprintf(out, n, "%.15g", v);
    out[n - 1] = 0;
    return 1;
}

static void json_double_or_null(char *dst, size_t dstsz, int have, double v) {
    char buf[64];
    if (have && fmt_double(buf, sizeof(buf), v)) {
        _snprintf(dst, dstsz, "%s", buf);
    } else {
        _snprintf(dst, dstsz, "null");
    }
    dst[dstsz - 1] = 0;
}

static uint64_t fnv1a64(const uint8_t *data, size_t n) {
    uint64_t h = 14695981039346656037ULL;
    for (size_t i = 0; i < n; i++) {
        h ^= data[i];
        h *= 1099511628211ULL;
    }
    return h;
}

/* ------------------------------------------------------------------ */
/* Network                                                             */
/* ------------------------------------------------------------------ */

static SOCKET g_sock = INVALID_SOCKET;
static uint16_t g_port = WD_DEFAULT_PORT;

static int send_all(const char *data, size_t len) {
    if (g_sock == INVALID_SOCKET) return 0;
    while (len > 0) {
        int n = send(g_sock, data, (int)(len > 60000 ? 60000 : len), 0);
        if (n <= 0) return 0;
        data += n;
        len -= (size_t)n;
    }
    return 1;
}

static int sock_alive(void) {
    if (g_sock == INVALID_SOCKET) return 0;
    fd_set rfds;
    FD_ZERO(&rfds);
    FD_SET(g_sock, &rfds);
    struct timeval tv;
    tv.tv_sec = 0;
    tv.tv_usec = 0;
    int r = select(0, &rfds, NULL, NULL, &tv);
    if (r < 0) return 0;
    if (r > 0 && FD_ISSET(g_sock, &rfds)) {
        char buf[1024];
        int n = recv(g_sock, buf, sizeof(buf), 0);
        if (n <= 0) return 0;
        /* commands from the page are ignored for now */
    }
    return 1;
}

static void sock_close(void) {
    if (g_sock != INVALID_SOCKET) {
        closesocket(g_sock);
        g_sock = INVALID_SOCKET;
    }
}

static int sock_connect(void) {
    SOCKET s = socket(AF_INET, SOCK_STREAM, IPPROTO_TCP);
    if (s == INVALID_SOCKET) return 0;
    struct sockaddr_in sa;
    memset(&sa, 0, sizeof(sa));
    sa.sin_family = AF_INET;
    sa.sin_port = htons(g_port);
    sa.sin_addr.s_addr = inet_addr("127.0.0.1");
    if (connect(s, (struct sockaddr *)&sa, sizeof(sa)) != 0) {
        closesocket(s);
        return 0;
    }
    int one = 1;
    setsockopt(s, IPPROTO_TCP, TCP_NODELAY, (const char *)&one, sizeof(one));
    DWORD tmo = 1000;
    setsockopt(s, SOL_SOCKET, SO_SNDTIMEO, (const char *)&tmo, sizeof(tmo));
    g_sock = s;
    return 1;
}

/* ------------------------------------------------------------------ */
/* JSON line builders                                                  */
/* ------------------------------------------------------------------ */

static int send_map_line(void) {
    size_t cap = (size_t)g_map_len + 8192;
    char *buf = (char *)malloc(cap);
    if (!buf) return 0;
    int n = _snprintf(buf, cap,
                      "{\"type\":\"map\",\"map\":{\"len\":%u,\"cols\":%u,\"rev\":%d,\"nz\":%d,\"hash\":\"%016llx\",\"desc\":\"0x%llx\",\"slots\":[",
                      g_map_len, g_map_cols, g_map_rev, g_map_nz,
                      (unsigned long long)fnv1a64(g_map_data, g_map_len),
                      (unsigned long long)g_map_desc);
    if (n < 0 || (size_t)n >= cap - 32) { free(buf); return 0; }
    for (int i = 0; i < g_nslots; i++) {
        int k = _snprintf(buf + n, cap - (size_t)n, "%s\"0x%llx\"", i ? "," : "",
                          (unsigned long long)g_slots[i]);
        if (k < 0 || (size_t)n + (size_t)k >= cap - 32) { free(buf); return 0; }
        n += k;
    }
    int k = _snprintf(buf + n, cap - (size_t)n, "],\"mask\":\"");
    if (k < 0 || (size_t)n + (size_t)k + (size_t)g_map_len + 8 >= cap) { free(buf); return 0; }
    n += k;
    memcpy(buf + n, g_map_data, g_map_len);
    n += (int)g_map_len;
    memcpy(buf + n, "\"}}\n", 4);
    n += 4;
    buf[n] = 0;
    int ok = send_all(buf, (size_t)n);
    free(buf);
    return ok;
}

static uint64_t globals_blk_offset(int64_t rel_offset) {
    return (uint64_t)(rel_offset - g_profile->globals_read_start);
}

static int read_globals_block(uint64_t anchor, uint8_t *blk, size_t cap) {
    uint32_t len = g_profile->globals_read_length;
    if (len == 0 || len > cap) return 0;
    uint64_t addr = anchor + (uint64_t)g_profile->globals_read_start;
    return rpm(addr, blk, len);
}

static int send_state_line(uint64_t anchor) {
    char px[64], py[64], ox[64], oy[64], gt[64], cur[64], zx[64], zy[64], mpx[64], mpy[64];
    double raw_x = 0, raw_y = 0, orig_x = 0, orig_y = 0, gtime = 0, curr = 0, zoom_x = 0, zoom_y = 0;
    int have_rx = 0, have_ry = 0, have_ox = 0, have_oy = 0, have_gt = 0, have_cur = 0, have_zx = 0, have_zy = 0;
    char room[80];
    int have_room = 0;

    if (read_player_raw(&raw_x, &raw_y)) {
        have_rx = 1;
        have_ry = 1;
    }
    uint8_t blk[4096];
    if (read_globals_block(anchor, blk, sizeof(blk))) {
        have_cur = parse_double_bytes(blk + globals_blk_offset(g_profile->globals_currency_offset), &curr);
        have_gt = parse_double_bytes(blk + globals_blk_offset(g_profile->globals_gametime_offset), &gtime);
        have_room = parse_rv_str(blk + globals_blk_offset(g_profile->globals_saved_room_offset), room, sizeof(room));
        have_oy = parse_double_bytes(blk + globals_blk_offset(g_profile->globals_origin_y_offset), &orig_y);
        have_ox = parse_double_bytes(blk + globals_blk_offset(g_profile->globals_origin_x_offset), &orig_x);
        have_zy = parse_double_bytes(blk + globals_blk_offset(g_profile->globals_clamped_y_offset), &zoom_y);
        have_zx = parse_double_bytes(blk + globals_blk_offset(g_profile->globals_clamped_x_offset), &zoom_x);
    }

    double out_x = 0, out_y = 0;
    int have_player = 0;
    if (have_rx && have_ry) {
        have_player = player_filter(raw_x, raw_y, have_ox && have_oy, orig_x, orig_y, &out_x, &out_y);
    } else if (g_pf_have) {
        out_x = g_pf_last_x; out_y = g_pf_last_y; have_player = 1;
    }

    int have_map_pos = 0;
    double map_x = 0, map_y = 0;
    if (have_player && have_ox && have_oy) {
        map_x = orig_x + out_x / 2560.0;
        map_y = orig_y + out_y / 1440.0;
        have_map_pos = 1;
    }

    char map_pos_s[160], cell_s[64], room_s[96];
    if (have_map_pos) {
        int okx = fmt_double(mpx, sizeof(mpx), map_x);
        int oky = fmt_double(mpy, sizeof(mpy), map_y);
        if (okx && oky) {
            _snprintf(map_pos_s, sizeof(map_pos_s), "{\"x\":%s,\"y\":%s}", mpx, mpy);
            int col = (int)floor(map_x), row = (int)floor(map_y);
            _snprintf(cell_s, sizeof(cell_s), "[%d,%d]", col, row);
        } else {
            have_map_pos = 0;
            _snprintf(map_pos_s, sizeof(map_pos_s), "null");
            _snprintf(cell_s, sizeof(cell_s), "null");
        }
    } else {
        _snprintf(map_pos_s, sizeof(map_pos_s), "null");
        _snprintf(cell_s, sizeof(cell_s), "null");
    }
    if (have_room) _snprintf(room_s, sizeof(room_s), "\"%s\"", room);
    else _snprintf(room_s, sizeof(room_s), "null");

    json_double_or_null(px, sizeof(px), have_player, out_x);
    json_double_or_null(py, sizeof(py), have_player, out_y);
    json_double_or_null(ox, sizeof(ox), have_ox, orig_x);
    json_double_or_null(oy, sizeof(oy), have_oy, orig_y);
    json_double_or_null(gt, sizeof(gt), have_gt, gtime);
    json_double_or_null(cur, sizeof(cur), have_cur, curr);
    json_double_or_null(zx, sizeof(zx), have_zx, zoom_x);
    json_double_or_null(zy, sizeof(zy), have_zy, zoom_y);

    char raw_x_s[64], raw_y_s[64];
    json_double_or_null(raw_x_s, sizeof(raw_x_s), have_rx, raw_x);
    json_double_or_null(raw_y_s, sizeof(raw_y_s), have_ry, raw_y);

    uint64_t ms = unix_ms();
    static char buf[4096];
    int n = _snprintf(buf, sizeof(buf),
        "{\"type\":\"state\",\"t\":%llu.%03llu,\"pid\":%lu,\"globals_anchor\":\"0x%llx\","
        "\"player\":{\"x\":%s,\"y\":%s},\"raw_player\":{\"x\":%s,\"y\":%s},"
        "\"room_origin\":{\"x\":%s,\"y\":%s},\"saved_room\":%s,"
        "\"map_pos\":%s,\"map_marker_clamped\":{\"x\":%s,\"y\":%s},"
        "\"cell\":%s,\"gametime\":%s,\"currency\":%s,\"map_rev\":%d}\n",
        (unsigned long long)(ms / 1000ULL), (unsigned long long)(ms % 1000ULL),
        (unsigned long)GetCurrentProcessId(), (unsigned long long)anchor,
        px, py, raw_x_s, raw_y_s, ox, oy, room_s,
        map_pos_s, zx, zy, cell_s, gt, cur, g_map_rev);
    if (n < 0 || n >= (int)sizeof(buf)) return 0;
    return send_all(buf, (size_t)n);
}

/* ------------------------------------------------------------------ */
/* Worker thread                                                       */
/* ------------------------------------------------------------------ */

static void init_log_path(void) {
    InitializeCriticalSection(&g_log_lock);
    g_log_lock_ready = 1;
    char base[MAX_PATH];
    DWORD n = GetEnvironmentVariableA("LOCALAPPDATA", base, sizeof(base));
    if (n > 0 && n < sizeof(base)) {
        _snprintf(g_log_path, sizeof(g_log_path), "%s\\WellDweller\\wd_proxy.log", base);
    } else {
        char mod[MAX_PATH];
        GetModuleFileNameA(g_self, mod, sizeof(mod));
        char *slash = strrchr(mod, '\\');
        if (slash) *slash = 0;
        _snprintf(g_log_path, sizeof(g_log_path), "%s\\wd_proxy.log", mod);
    }
    FILE *f = fopen(g_log_path, "a");
    if (f) {
        g_log_file_ok = 1;
        fclose(f);
    }
}

static int state_ready(uint64_t anchor, char *room_out, size_t roomsz) {
    uint8_t blk[4096];
    double rx, ry, gt, ox, oy;
    if (!read_player_raw(&rx, &ry)) return 0;
    if (!(rx > -1e7 && rx < 1e7 && ry > -1e7 && ry < 1e7)) return 0;
    if (fabs(rx) < 1e-6 && fabs(ry) < 1e-6) return 0;
    if (!read_globals_block(anchor, blk, sizeof(blk))) return 0;
    /* A new game has no saved_room snapshot until the first save/load;
     * require gametime > 0 so the intro/tutorial (gametime == 0) is not
     * scanned as live gameplay, and treat saved_room as optional. */
    if (!parse_double_bytes(blk + globals_blk_offset(g_profile->globals_gametime_offset), &gt) ||
        !(gt > 0.0) || gt > 1e12) return 0;
    if (!parse_double_bytes(blk + globals_blk_offset(g_profile->globals_origin_y_offset), &oy) ||
        !parse_double_bytes(blk + globals_blk_offset(g_profile->globals_origin_x_offset), &ox)) return 0;
    if (!(oy > -1e7 && oy < 1e7 && ox > -1e7 && ox < 1e7)) return 0;
    if (roomsz) room_out[0] = 0;
    if (roomsz && !parse_rv_str(blk + globals_blk_offset(g_profile->globals_saved_room_offset), room_out, roomsz)) {
        room_out[0] = 0;
    }
    return 1;
}

/* ------------------------------------------------------------------ */
/* Background full-range scans (fallback when memory moved high)       */
/* ------------------------------------------------------------------ */

typedef enum {
    HIGH_JOB_NONE = 0,
    HIGH_JOB_ANCHOR,
    HIGH_JOB_MAP,
    HIGH_JOB_MARKERS
} high_job_kind;

typedef struct {
    volatile LONG state; /* 0 idle, 1 running, 2 done */
    high_job_kind kind;
    uint8_t pat[8];
    size_t plen;
    uint64_t start_addr;
    uint64_t max_addr;
    scan_cb cb;
    void *ctx;
    HANDLE thread;
} high_scan_job;

static high_scan_job g_high_job;
static anchor_ctx g_high_anchor_ctx;
static map_cand_ctx g_high_map_ctx;
static markers_scan_ctx g_high_markers_ctx;
static int g_anchor_found = 0;
static int g_game_ready = 0;
static int g_new_game_mode = 0;
static unsigned g_last_hello_key = 0xFFFFFFFFU;
static int g_hello_force = 1;

static DWORD WINAPI high_scan_thread(LPVOID arg) {
    high_scan_job *j = (high_scan_job *)arg;
    scan_memory_range(j->pat, j->plen, j->start_addr, j->max_addr, j->cb, j->ctx);
    InterlockedExchange(&j->state, 2);
    return 0;
}

static int high_job_active(void) {
    return InterlockedCompareExchange(&g_high_job.state, 0, 0) != 0;
}

static int high_job_start(high_job_kind kind, const uint8_t *pat, size_t plen,
                          uint64_t start_addr, scan_cb cb, void *ctx) {
    if (InterlockedCompareExchange(&g_high_job.state, 0, 0) != 0) return 0;
    if (plen == 0 || plen > sizeof(g_high_job.pat)) return 0;
    memset(g_high_job.pat, 0, sizeof(g_high_job.pat));
    memcpy(g_high_job.pat, pat, plen);
    g_high_job.plen = plen;
    g_high_job.start_addr = start_addr;
    g_high_job.max_addr = 0;
    g_high_job.kind = kind;
    g_high_job.cb = cb;
    g_high_job.ctx = ctx;
    g_high_job.thread = NULL;
    InterlockedExchange(&g_high_job.state, 1);
    HANDLE h = CreateThread(NULL, 0, high_scan_thread, &g_high_job, 0, NULL);
    if (!h) {
        InterlockedExchange(&g_high_job.state, 0);
        return 0;
    }
    g_high_job.thread = h;
    return 1;
}

static high_job_kind high_job_collect(void) {
    if (InterlockedCompareExchange(&g_high_job.state, 0, 0) != 2) return HIGH_JOB_NONE;
    if (g_high_job.thread) {
        WaitForSingleObject(g_high_job.thread, 1000);
        CloseHandle(g_high_job.thread);
        g_high_job.thread = NULL;
    }
    high_job_kind kind = g_high_job.kind;
    g_high_job.kind = HIGH_JOB_NONE;
    InterlockedExchange(&g_high_job.state, 0);
    return kind;
}

/* ------------------------------------------------------------------ */
/* Backend identity / capability snapshot (hello)                      */
/* ------------------------------------------------------------------ */

static const char *backend_status(void) {
    if (!g_anchor_found) return "waiting_for_game";
    if (!g_game_ready) return "loading_save";
    if (!g_map_scanned) return "searching_map";
    if (!g_markers_found) return "live_no_markers";
    return "live";
}

static int send_hello_line(void) {
    char buf[2048];
    int n = _snprintf(
        buf, sizeof(buf),
        "{\"type\":\"hello\",\"dll\":\"%s\",\"protocol\":%d,"
        "\"profile\":\"%s\",\"profile_name\":\"%s\","
        "\"game_version\":\"%s\",\"game_build\":\"%s\","
        "\"profile_source\":\"%s\",\"profile_match\":%s,"
        "\"exe_sha256\":\"%s\",\"exe_size\":%llu,"
        "\"status\":\"%s\","
        "\"capabilities\":{\"state\":%s,\"map\":%s,\"markers\":%s}}\n",
        WD_DLL_VERSION, WD_PROTOCOL_VERSION,
        g_profile->id, g_profile->display_name,
        g_profile->game_version, g_profile->game_build,
        g_profile_exact ? "exact" : "fallback",
        g_profile_exact ? "true" : "false",
        g_exe_fingerprint_ok ? g_exe_sha256 : "",
        (unsigned long long)g_exe_size,
        backend_status(),
        g_anchor_found ? "true" : "false",
        g_map_scanned ? "true" : "false",
        g_markers_found ? "true" : "false");
    if (n <= 0 || n >= (int)sizeof(buf)) return 0;
    return send_all(buf, (size_t)n);
}

static unsigned hello_key(void) {
    unsigned key = 0;
    if (g_anchor_found) key |= 1U;
    if (g_game_ready) key |= 2U;
    if (g_map_scanned) key |= 4U;
    if (g_markers_found) key |= 8U;
    return key;
}

static int maybe_send_hello(void) {
    unsigned key = hello_key();
    if (!g_hello_force && key == g_last_hello_key) return 1;
    if (!send_hello_line()) return 0;
    g_last_hello_key = key;
    g_hello_force = 0;
    return 1;
}

static DWORD WINAPI worker_thread(LPVOID arg) {
    (void)arg;
    Sleep(500);
    init_log_path();
    log_line("=== WINMM proxy %s loaded (pid=%lu, port env/default) ===",
             WD_DLL_VERSION, (unsigned long)GetCurrentProcessId());

    compute_main_exe_fingerprint();
    select_profile();
    if (!map_init() || !map_cand_ctx_init(&g_high_map_ctx)) {
        log_line("initialization failed: map buffers could not be allocated");
        return 0;
    }

    char env_port[32];
    DWORD np = GetEnvironmentVariableA("DROIDDECK_COMPANION_PORT", env_port, sizeof(env_port));
    if (np > 0 && np < sizeof(env_port)) {
        int p = atoi(env_port);
        if (p > 0 && p < 65536) g_port = (uint16_t)p;
    }
    char token[256];
    DWORD nt = GetEnvironmentVariableA("DROIDDECK_COMPANION_TOKEN", token, sizeof(token));
    int have_token = (nt > 0 && nt < sizeof(token));
    if (have_token) {
        while (nt > 0 && (token[nt - 1] == '\n' || token[nt - 1] == '\r')) token[--nt] = 0;
    }
    log_line("env: port=%u token=%s (len=%lu)", (unsigned)g_port, have_token ? "present" : "MISSING",
             (unsigned long)nt);

    WSADATA wsa;
    int wsa_ok = (WSAStartup(MAKEWORD(2, 2), &wsa) == 0);
    if (!wsa_ok) log_line("WSAStartup failed");

    uint64_t anchor = 0;
    uint64_t last_anchor_try = 0;
    uint64_t last_map_try = 0;
    uint64_t last_invalid_poll = 0;
    uint64_t last_map_verify = 0;
    uint64_t last_ready_check = 0;
    uint64_t last_markers_try = 0;
    uint64_t last_snapshot_resend = 0;
    int map_verify_attempts = 0;
    int anchor_settled_at = 0;
    char connect_state_logged[16] = "init";

    for (;;) {
        uint64_t tick_start = GetTickCount64();
        uint64_t now = tick_start;
        if (g_sock == INVALID_SOCKET) {
            if (sock_connect()) {
                if (have_token) {
                    char tokline[300];
                    _snprintf(tokline, sizeof(tokline), "%s\n", token);
                    if (send_all(tokline, strlen(tokline))) {
                        log_line("connected to 127.0.0.1:%u, token sent", (unsigned)g_port);
                        strcpy(connect_state_logged, "ok");
                        g_hello_force = 1;
                        g_last_hello_key = 0xFFFFFFFFU;
                        g_markers_sent = 0;
                        if (!maybe_send_hello()) {
                            log_line("send hello failed; reconnecting");
                            sock_close();
                            continue;
                        }
                        if (g_map_scanned && !send_map_line()) {
                            log_line("resend map failed; reconnecting");
                            sock_close();
                            continue;
                        }
                    } else {
                        log_line("connected but token send failed");
                        sock_close();
                    }
                } else {
                    log_line("connected to 127.0.0.1:%u but token env is missing; closing", (unsigned)g_port);
                    sock_close();
                }
            } else {
                if (strcmp(connect_state_logged, "wait") != 0) {
                    log_line("waiting for DroidDeck listener on 127.0.0.1:%u", (unsigned)g_port);
                    strcpy(connect_state_logged, "wait");
                }
                Sleep(500);
                continue;
            }
        }

        if (!sock_alive()) {
            log_line("connection closed by peer");
            sock_close();
            strcpy(connect_state_logged, "init");
            Sleep(500);
            continue;
        }

        high_job_kind done = high_job_collect();
        if (done == HIGH_JOB_ANCHOR) {
            last_anchor_try = now;
            if (!g_anchor_found && g_high_anchor_ctx.found) {
                anchor = g_high_anchor_ctx.addr;
                g_anchor_found = 1;
                last_ready_check = 0;
                log_line("globals anchor=0x%llx (full scan)", (unsigned long long)anchor);
            } else if (!g_anchor_found) {
                log_line("globals anchor not found in full scan");
            }
        } else if (done == HIGH_JOB_MAP) {
            last_map_try = now;
            if (!g_map_scanned && g_high_map_ctx.found) {
                if (map_adopt(&g_high_map_ctx, "scan-full")) {
                    last_map_verify = GetTickCount64();
                    map_verify_attempts = 0;
                    if (!send_map_line()) {
                        log_line("send map failed; reconnecting");
                        sock_close();
                        strcpy(connect_state_logged, "init");
                        Sleep(500);
                        continue;
                    }
                }
            } else if (!g_map_scanned) {
                log_line("map_full not found in full scan");
            }
        } else if (done == HIGH_JOB_MARKERS) {
            last_markers_try = now;
            if (!g_markers_found && g_high_markers_ctx.found && markers_accept(&g_high_markers_ctx)) {
                int mr = markers_poll();
                if (mr == 0) {
                    log_line("send markers failed; reconnecting");
                    sock_close();
                    strcpy(connect_state_logged, "init");
                    Sleep(500);
                    continue;
                } else if (mr < 0) {
                    log_line("markers table became invalid right after full discover");
                    g_markers_found = 0;
                }
            } else if (!g_markers_found) {
                log_line("markers table not found in full scan");
            }
        }

        if (!g_anchor_found && now - last_anchor_try >= 2000 && !high_job_active()) {
            last_anchor_try = now;
            anchor = locate_globals_low();
            if (anchor) {
                g_anchor_found = 1;
                last_ready_check = 0;
                log_line("globals anchor=0x%llx", (unsigned long long)anchor);
            } else {
                if (strcmp(connect_state_logged, "noanchor") != 0) {
                    log_line("globals anchor not found yet");
                    strcpy(connect_state_logged, "noanchor");
                }
                uint8_t sig[8];
                uint64_t sigv = g_profile->globals_sig_value;
                memcpy(sig, &sigv, sizeof(sig));
                if (g_profile->map_allow_full_scan) {
                    g_high_anchor_ctx.addr = 0;
                    g_high_anchor_ctx.found = 0;
                    if (high_job_start(HIGH_JOB_ANCHOR, sig, sizeof(sig),
                                       fast_scan_resume_start(), anchor_cb, &g_high_anchor_ctx)) {
                        log_line("starting background full scan for globals anchor");
                    }
                }
            }
        }

        if (g_anchor_found && !g_game_ready && now - last_ready_check >= 500) {
            last_ready_check = now;
            char rroom[40];
            if (state_ready(anchor, rroom, sizeof(rroom))) {
                g_game_ready = 1;
                g_new_game_mode = (rroom[0] == 0);
                anchor_settled_at = (int)(GetTickCount64() + 3000);
                last_map_try = 0;
                last_snapshot_resend = now;
                log_line("game ready: saved_room=%s", rroom[0] ? rroom : "(new game)");
            }
        }

        if (!g_map_scanned) {
            if (g_game_ready && (int)GetTickCount64() >= anchor_settled_at &&
                now - last_map_try >= 2000 && !high_job_active()) {
                last_map_try = now;
                map_cand_ctx mc;
                if (map_cand_ctx_init(&mc)) {
                    if (map_find_best(&mc)) {
                        if (map_adopt(&mc, "scan")) {
                            last_map_verify = GetTickCount64();
                            map_verify_attempts = 0;
                            map_cand_ctx_free(&mc);
                            if (!send_map_line()) {
                                log_line("send map failed; reconnecting");
                                sock_close();
                                strcpy(connect_state_logged, "init");
                                Sleep(500);
                                continue;
                            }
                        }
                    } else {
                        if (strcmp(connect_state_logged, "nomap") != 0) {
                            log_line("map_full not found in fast range; starting background full scan");
                            strcpy(connect_state_logged, "nomap");
                        }
                        if (g_profile->map_allow_full_scan) {
                            map_cand_ctx_reset(&g_high_map_ctx);
                            uint32_t len_pat = g_map_len;
                            high_job_start(HIGH_JOB_MAP, (const uint8_t *)&len_pat, sizeof(len_pat),
                                           fast_scan_resume_start(), map_cand_cb, &g_high_map_ctx);
                        }
                    }
                    map_cand_ctx_free(&mc);
                } else {
                    log_line("map scan skipped: out of memory");
                }
            }
        } else {
            /* If the first scan landed on a save snapshot (rc=1) before the
             * live string (rc=2) existed, verify a few times and switch to
             * the better candidate (live 0/1/2 string changes when it moves). */
            if (g_map_rc < 2 && map_verify_attempts < 10 && now - last_map_verify >= 2000) {
                last_map_verify = now;
                map_verify_attempts++;
                map_cand_ctx mc;
                if (map_cand_ctx_init(&mc)) {
                    if (map_find_best(&mc)) {
                        int better = (mc.desc != g_map_desc || mc.rc > g_map_rc || mc.nz > g_map_nz);
                        log_line("map verify #%d: best desc=0x%llx rc=%u nz=%d (current 0x%llx rc=%u) better=%d",
                                 map_verify_attempts, (unsigned long long)mc.desc, (unsigned)mc.rc, mc.nz,
                                 (unsigned long long)g_map_desc, (unsigned)g_map_rc, better);
                        if (better && map_adopt(&mc, "verify")) {
                            map_cand_ctx_free(&mc);
                            if (!send_map_line()) {
                                log_line("send map failed; reconnecting");
                                sock_close();
                                strcpy(connect_state_logged, "init");
                                Sleep(500);
                                continue;
                            }
                            goto map_verify_done;
                        }
                    }
                    map_cand_ctx_free(&mc);
                }
            }
map_verify_done:
            {
                int r = map_poll();
                if (r == 1) {
                    log_line("map changed: rev=%d nz=%d desc=0x%llx hash=%016llx", g_map_rev, g_map_nz,
                             (unsigned long long)g_map_desc,
                             (unsigned long long)fnv1a64(g_map_data, g_map_len));
                    if (!send_map_line()) {
                        log_line("send map failed; reconnecting");
                        sock_close();
                        strcpy(connect_state_logged, "init");
                        Sleep(500);
                        continue;
                    }
                } else if (r < 0) {
                    if (now - last_invalid_poll >= 2000) {
                        last_invalid_poll = now;
                        log_line("map slots invalid; rescanning");
                        g_map_scanned = 0;
                        last_map_try = 0;
                    }
                }
            }
        }

        if (g_game_ready && g_profile->markers_enabled && !g_new_game_mode) {
            if (!g_markers_found) {
                if ((int)GetTickCount64() >= anchor_settled_at &&
                    now - last_markers_try >= 5000 && !high_job_active()) {
                    last_markers_try = now;
                    if (markers_discover()) {
                        int mr = markers_poll();
                        if (mr == 0) {
                            log_line("send markers failed; reconnecting");
                            sock_close();
                            strcpy(connect_state_logged, "init");
                            Sleep(500);
                            continue;
                        } else if (mr < 0) {
                            log_line("markers table became invalid right after discover");
                            g_markers_found = 0;
                        }
                    } else if (g_profile->map_allow_full_scan) {
                        if (strcmp(connect_state_logged, "nomarkers") != 0) {
                            log_line("markers table not found in fast range; starting background full scan");
                            strcpy(connect_state_logged, "nomarkers");
                        }
                        memset(&g_high_markers_ctx, 0, sizeof(g_high_markers_ctx));
                        uint8_t magic_pat[4];
                        markers_pattern(magic_pat);
                        high_job_start(HIGH_JOB_MARKERS, magic_pat, sizeof(magic_pat),
                                       fast_scan_resume_start(), markers_magic_cb, &g_high_markers_ctx);
                    } else if (strcmp(connect_state_logged, "nomarkers") != 0) {
                        log_line("markers table not found in fast range");
                        strcpy(connect_state_logged, "nomarkers");
                    }
                }
            } else {
                int mr = markers_poll();
                if (mr == 0) {
                    log_line("send markers failed; reconnecting");
                    sock_close();
                    strcpy(connect_state_logged, "init");
                    Sleep(500);
                    continue;
                } else if (mr < 0) {
                    log_line("markers table invalid; rediscovering");
                    g_markers_found = 0;
                    last_markers_try = 0;
                }
            }
        }

        /* The DroidDeck bridge keeps the game TCP link open across a
         * WebView reload, so periodically refresh the cached snapshots; a
         * reloaded page recovers without a game restart or reconnect. */
        if (g_game_ready && now >= last_snapshot_resend && now - last_snapshot_resend >= 5000) {
            last_snapshot_resend = now;
            if (g_map_scanned && !send_map_line()) {
                log_line("resend map failed; reconnecting");
                sock_close();
                strcpy(connect_state_logged, "init");
                Sleep(500);
                continue;
            }
            if (g_markers_found) g_markers_sent = 0;
            g_hello_force = 1;
        }

        if (!maybe_send_hello()) {
            log_line("send hello failed; reconnecting");
            sock_close();
            strcpy(connect_state_logged, "init");
            Sleep(500);
            continue;
        }

        if (g_anchor_found) {
            if (!send_state_line(anchor)) {
                log_line("send state failed; reconnecting");
                sock_close();
                strcpy(connect_state_logged, "init");
                Sleep(500);
                continue;
            }
        }

        uint64_t elapsed = GetTickCount64() - tick_start;
        if (elapsed < 200) Sleep((DWORD)(200 - elapsed));
        else Sleep(10);
    }
    return 0;
}

BOOL WINAPI DllMain(HINSTANCE hinst, DWORD reason, LPVOID reserved) {
    (void)reserved;
    if (reason == DLL_PROCESS_ATTACH) {
        g_self = hinst;
        DisableThreadLibraryCalls(hinst);
        CreateThread(NULL, 0, worker_thread, NULL, 0, NULL);
    }
    return TRUE;
}
