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
#define MAP_LEN 6719
#define LOW_LIMIT 0x60000000ULL
#define HIGH_LIMIT 0x7FFFFFFF0000ULL

static const uint64_t ADDR_PLAYER_X = 0x5ef5e8ULL;

static const uint64_t GLOB_SIG_1 = 0x0200000200000041ULL;
static const uint64_t GLOB_SIG_2 = 0x0200000100000002ULL;
static const uint64_t GLOB_SIG_3 = 0x0200000200000040ULL;
static const uint64_t GLOB_SIG_4 = 0x020000020000003fULL;
static const uint64_t GLOB_SIG_5 = 0x020000020000003eULL;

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
/* Memory helpers (in-process, safe: ReadProcessMemory never faults)   */
/* ------------------------------------------------------------------ */

static int rpm(uint64_t addr, void *buf, size_t n) {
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
    if (!(t == 0 && f == 1 && ptr > 0x1000000ULL && ptr < 0x70000000ULL)) return 0;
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

static void scan_memory(const uint8_t *pat, size_t plen, uint64_t max_addr, scan_cb cb, void *ctx) {
    scan_ctx sc = {0, cb, ctx};
    uint64_t limit = max_addr ? max_addr : HIGH_LIMIT;
    uint64_t addr = 0x10000ULL;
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
            if (base < limit) {
                uint64_t r_end = end < limit ? end : limit;
                scan_region(base, r_end, pat, plen, &sc);
            }
        }
        addr = end;
    }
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
    uint8_t blob[0xa0];
    if (!rpm(a, blob, sizeof(blob))) return;
    uint64_t v;
    memcpy(&v, blob + 0x10, 8); if (v != GLOB_SIG_2) return;
    memcpy(&v, blob + 0x20, 8); if (v != GLOB_SIG_3) return;
    memcpy(&v, blob + 0x60, 8); if (v != GLOB_SIG_4) return;
    memcpy(&v, blob + 0x90, 8); if (v != GLOB_SIG_5) return;
    ac->addr = a;
    ac->found = 1;
}

static uint64_t locate_globals(void) {
    uint8_t pat[8];
    memcpy(pat, &GLOB_SIG_1, 8);
    for (int pass = 0; pass < 2; pass++) {
        anchor_ctx ac = {0, 0};
        scan_memory(pat, 8, pass == 0 ? LOW_LIMIT : 0, anchor_cb, &ac);
        if (ac.found) return ac.addr;
    }
    return 0;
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
static uint8_t g_map_data[MAP_LEN];
static uint64_t g_slots[64];
static int g_nslots = 0;

static int mask_ok(const uint8_t *data) {
    for (int i = 0; i < MAP_LEN; i++) {
        if (data[i] != '0' && data[i] != '1' && data[i] != '2') return 0;
    }
    return 1;
}

static int map_nz(const uint8_t *data) {
    int n = 0;
    for (int i = 0; i < MAP_LEN; i++) if (data[i] != '0') n++;
    return n;
}

static int read_desc_data(uint64_t desc, uint32_t *out_rc, uint64_t *out_buf, uint8_t *out_data) {
    uint64_t ptr = 0;
    uint32_t rc = 0, ln = 0;
    if (!rpm(desc, &ptr, 8) || !read_u32(desc + 8, &rc) || !read_u32(desc + 12, &ln)) return 0;
    if (ln != MAP_LEN || !(ptr > 0x1000000ULL && ptr < 0x70000000ULL) || !(rc > 0 && rc < 64)) return 0;
    if (!rpm(ptr, out_data, MAP_LEN)) return 0;
    if (!mask_ok(out_data)) return 0;
    if (out_rc) *out_rc = rc;
    if (out_buf) *out_buf = ptr;
    return 1;
}

typedef struct {
    uint8_t data[MAP_LEN];
    int found;
    int nz;
    uint32_t rc;
    uint64_t desc;
    uint64_t buf;
} map_cand_ctx;

static void map_cand_cb(uint64_t h, const uint8_t *hit, size_t before, void *vctx) {
    map_cand_ctx *mc = (map_cand_ctx *)vctx;
    if (h < 12) return;
    uint64_t desc = h - 12;
    if (desc & 7) return;
    uint8_t data[MAP_LEN];
    uint32_t rc = 0;
    uint64_t buf = 0;
    if (before >= 12) {
        /* Validate the descriptor fields straight from the scanned chunk
         * instead of doing an RPM per false 4-byte hit. */
        uint64_t ptr;
        memcpy(&ptr, hit - 12, 8);
        memcpy(&rc, hit - 4, 4);
        if (!(ptr > 0x1000000ULL && ptr < 0x70000000ULL) || !(rc > 0 && rc < 64)) return;
        if (!rpm(ptr, data, MAP_LEN) || !mask_ok(data)) return;
        buf = ptr;
    } else if (!read_desc_data(desc, &rc, &buf, data)) {
        return;
    }
    int nz = map_nz(data);
    if (!mc->found || nz > mc->nz ||
        (nz == mc->nz && (rc > mc->rc || (rc == mc->rc && desc < mc->desc)))) {
        mc->found = 1;
        mc->nz = nz;
        mc->rc = rc;
        mc->desc = desc;
        mc->buf = buf;
        memcpy(mc->data, data, MAP_LEN);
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

/* Find the best map_full candidate in low RW memory: max non-'0' cells,
 * then higher refcount (live string has rc=2, save snapshots rc=1), then
 * lower descriptor address. Low scan only: the full fallback under FEX
 * takes ~19 s and blocks the stream. */
static int map_find_best(map_cand_ctx *mc) {
    uint32_t len_pat = MAP_LEN;
    memset(mc, 0, sizeof(*mc));
    scan_memory((const uint8_t *)&len_pat, 4, LOW_LIMIT, map_cand_cb, mc);
    return mc->found;
}

static int map_find_slots(uint64_t desc, slots_ctx *sc) {
    memset(sc, 0, sizeof(*sc));
    uint8_t slot_pat[16];
    memset(slot_pat, 0, sizeof(slot_pat));
    memcpy(slot_pat, &desc, 8);
    uint32_t one = 1;
    memcpy(slot_pat + 12, &one, 4);
    scan_memory(slot_pat, sizeof(slot_pat), LOW_LIMIT, slots_cb, sc);
    return sc->count;
}

/* Install a scanned candidate as the active map_full. Returns 1 if the
 * active descriptor/content changed (caller should send a map line). */
static int map_adopt(const map_cand_ctx *mc, const char *why) {
    slots_ctx sc;
    map_find_slots(mc->desc, &sc);
    int changed = 0;
    if (!g_map_scanned) {
        changed = 1;
    } else if (g_map_desc != mc->desc || memcmp(g_map_data, mc->data, MAP_LEN) != 0) {
        changed = 1;
    }
    if (!changed) return 0;
    g_map_desc = mc->desc;
    g_map_buf = mc->buf;
    g_map_rc = mc->rc;
    g_map_nz = mc->nz;
    memcpy(g_map_data, mc->data, MAP_LEN);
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
         * refcount may float. Re-read the full 6719 bytes only when the
         * descriptor moves or its buffer changes. */
        uint64_t sp = 0;
        uint32_t rc = 0, ln = 0;
        if (rpm(g_map_desc, &sp, 8) && read_u32(g_map_desc + 8, &rc) && read_u32(g_map_desc + 12, &ln) &&
            ln == MAP_LEN && sp == g_map_buf) {
            g_map_rc = rc;
            return 0;
        }
    }
    int have_best = 0;
    int best_nz = 0;
    uint64_t best_ptr = 0, best_buf = 0;
    uint32_t best_rc = 0;
    uint8_t best_data[MAP_LEN];
    for (int i = 0; i < nptrs; i++) {
        uint8_t data[MAP_LEN];
        uint32_t rc = 0;
        uint64_t buf = 0;
        if (!read_desc_data(ptrs[i], &rc, &buf, data)) continue;
        int nz = map_nz(data);
        if (!have_best || nz > best_nz || (nz == best_nz && ptrs[i] > best_ptr)) {
            have_best = 1;
            best_nz = nz;
            best_ptr = ptrs[i];
            best_buf = buf;
            best_rc = rc;
            memcpy(best_data, data, MAP_LEN);
        }
    }
    if (!have_best) return -1;
    int data_changed = (memcmp(best_data, g_map_data, MAP_LEN) != 0);
    g_map_desc = best_ptr;
    g_map_buf = best_buf;
    g_map_rc = best_rc;
    g_map_nz = best_nz;
    memcpy(g_map_data, best_data, MAP_LEN);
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
/*   magic_addr      : qword 0xdeadc0de0000SIZE (SIZE = table bytes)   */
/*   data            : magic_addr + 0x28, 256 buckets of 16 bytes      */
/* Bucket -> node: node+0x10 hash, node+0x18 key RValue ptr; the key   */
/* RValue is followed by the value RValue (kind 6 = struct object).    */
/* The marker struct object points (via gcobj at +8, gcobj+0x10) to a  */
/* 0x200-byte fixed-field hash table. Field bucket layout:             */
/*   { RValue* value_ptr; uint32_t field_id; uint32_t field_id + 1; }  */
/* ------------------------------------------------------------------ */

#define MK_FID_WAVE          0x18b3fU
#define MK_FID_XPOS          0x18b46U
#define MK_FID_XPOS_ZOOM     0x18b47U
#define MK_FID_YPOS          0x18b48U
#define MK_FID_YPOS_ZOOM     0x18b49U
#define MK_FID_ROOM          0x18b0aU
#define MK_FID_SPRITE_ZOOM   0x18b12U
#define MK_FID_DESTROY       0x18ad4U
#define MK_FID_KEY           0x18af5U
#define MK_FID_SPRITE        0x19796U
#define MK_FID_ANIMATE       0x18abaU
#define MK_FID_ANIMATE_SMALL 0x18abbU
#define MK_FID_IMAGE_INDEX   0x18af3U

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
    if (kind != 1 || desc < 0x1000000ULL || desc >= 0x70000000ULL) return 0;
    uint8_t hdr[16];
    if (!rpm(desc, hdr, 16)) return 0;
    uint64_t chars; uint32_t rc, ln;
    memcpy(&chars, hdr, 8);
    memcpy(&rc, hdr + 8, 4);
    memcpy(&ln, hdr + 12, 4);
    if (!(ln > 0 && ln < 128 && ln + 1 <= outsz)) return 0;
    if (chars < 0x1000000ULL || chars >= 0x70000000ULL) return 0;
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
    if (obj < 0x1000000ULL || obj >= 0x70000000ULL) return 0;
    uint8_t ob[16];
    if (!rpm(obj, ob, 16)) return 0;
    uint64_t gc;
    memcpy(&gc, ob + 8, 8);
    if (gc < 0x1000000ULL || gc >= 0x70000000ULL) return 0;
    uint64_t table = 0;
    if (!rpm(gc + 0x10, &table, 8)) return 0;
    if (table < 0x1000000ULL || table >= 0x70000000ULL || (table & 0xFULL)) return 0;
    uint8_t tbl[0x200];
    if (!rpm(table, tbl, sizeof(tbl))) return 0;
    int got_x = 0, got_y = 0, got_xz = 0, got_yz = 0;
    for (int off = 0; off < 0x200; off += 16) {
        uint64_t vptr; uint32_t lo, hi;
        memcpy(&vptr, tbl + off, 8);
        memcpy(&lo, tbl + off + 8, 4);
        memcpy(&hi, tbl + off + 12, 4);
        if (lo == 0 || hi != lo + 1) continue;
        if (vptr < 0x1000000ULL || vptr >= 0x70000000ULL) continue;
        switch (lo) {
            case MK_FID_WAVE: rv_rv_bool(vptr, &m->wave); break;
            case MK_FID_XPOS: got_x = rv_rv_real(vptr, &m->x); break;
            case MK_FID_XPOS_ZOOM: got_xz = rv_rv_real(vptr, &m->x_zoom); break;
            case MK_FID_YPOS: got_y = rv_rv_real(vptr, &m->y); break;
            case MK_FID_YPOS_ZOOM: got_yz = rv_rv_real(vptr, &m->y_zoom); break;
            case MK_FID_ROOM: rv_rv_string(vptr, m->room, sizeof(m->room)); break;
            case MK_FID_SPRITE_ZOOM: rv_rv_string(vptr, m->sprite_zoom, sizeof(m->sprite_zoom)); break;
            case MK_FID_SPRITE: rv_rv_string(vptr, m->sprite, sizeof(m->sprite)); break;
            case MK_FID_DESTROY: rv_rv_bool(vptr, &m->destroy); break;
            case MK_FID_ANIMATE: rv_rv_bool(vptr, &m->animate); break;
            case MK_FID_ANIMATE_SMALL: rv_rv_bool(vptr, &m->animate_small); break;
            case MK_FID_IMAGE_INDEX:
                if (rv_rv_real(vptr, &m->image_index)) m->has_image_index = 1;
                break;
            case MK_FID_KEY: rv_rv_string(vptr, m->key, sizeof(m->key)); break;
            default: break;
        }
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
    if (node < 0x1000000ULL || node >= 0x70000000ULL) return 0;
    uint8_t nb[32];
    if (!rpm(node, nb, 32)) return 0;
    uint64_t keyptr;
    memcpy(&keyptr, nb + 24, 8);
    if (keyptr < 0x1000000ULL || keyptr >= 0x70000000ULL) return 0;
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

/* returns 1 ok (sent if changed), 0 socket failure, -1 table invalid */
static int markers_poll(void) {
    if (!g_markers_found) return -1;
    uint64_t magicq = 0;
    if (!rpm(g_markers_magic_addr, &magicq, 8) ||
        (uint32_t)(magicq >> 32) != 0xdeadc0deU ||
        (uint32_t)(magicq & 0xffffffffU) != g_markers_size) return -1;
    uint64_t owner = 0;
    if (!rpm(g_markers_magic_addr - 0x18, &owner, 8) ||
        owner < 0x1000000ULL || owner >= 0x70000000ULL) return -1;
    if (g_markers_size > 0x40000U) return -1;
    static uint8_t table[0x40000];
    if (!rpm(g_markers_data, table, g_markers_size)) return -1;
    static marker_info items[256];
    int nitems = 0;
    uint32_t nbuckets = g_markers_size / 16;
    for (uint32_t i = 0; i < nbuckets && nitems < 256; i++) {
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

    if (!g_markers_sent || strcmp(arr, g_markers_last_items) != 0) {
        strcpy(g_markers_last_items, arr);
        g_markers_rev++;
        g_markers_sent = 1;
        static char line[70000];
        size_t lp = 0;
        if (!app_fmt(line, sizeof(line), &lp,
                     "{\"type\":\"markers\",\"rev\":%d,\"count\":%d,\"items\":%s}\n",
                     g_markers_rev, nitems, arr)) return -1;
        if (!send_all(line, lp)) return 0;
        log_line("markers changed: rev=%d count=%d", g_markers_rev, nitems);
    }
    return 1;
}

typedef struct {
    int found;
    uint64_t magic_addr;
    uint64_t data;
    uint32_t size;
    int count;
} markers_scan_ctx;

static void markers_magic_cb(uint64_t hit, const uint8_t *hitchunk, size_t before, void *vctx) {
    (void)hitchunk; (void)before;
    markers_scan_ctx *mx = (markers_scan_ctx *)vctx;
    if (mx->found) return;
    if (hit < 4) return;
    uint64_t magic_addr = hit - 4;
    uint64_t magicq = 0, owner = 0;
    if (!rpm(magic_addr, &magicq, 8)) return;
    if ((uint32_t)(magicq >> 32) != 0xdeadc0deU) return;
    uint32_t sz = (uint32_t)(magicq & 0xffffffffU);
    if (sz < 0x100U || sz > 0x40000U || (sz & 0xFU)) return;
    if (!rpm(magic_addr - 0x18, &owner, 8)) return;
    if (owner < 0x1000000ULL || owner >= 0x70000000ULL) return;
    uint64_t data = magic_addr + 0x28ULL;
    uint8_t *buf = (uint8_t *)malloc(sz);
    if (!buf) return;
    int cnt = 0;
    if (rpm(data, buf, sz)) {
        uint32_t nb = sz / 16;
        for (uint32_t i = 0; i < nb && cnt < 256; i++) {
            uint64_t node;
            memcpy(&node, buf + i * 16, 8);
            if (node == 0) continue;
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

static int markers_discover(void) {
    static const uint8_t magic_pat[4] = {0xde, 0xc0, 0xad, 0xde};
    markers_scan_ctx mx;
    memset(&mx, 0, sizeof(mx));
    scan_memory(magic_pat, sizeof(magic_pat), LOW_LIMIT, markers_magic_cb, &mx);
    if (mx.found) {
        g_markers_magic_addr = mx.magic_addr;
        g_markers_data = mx.data;
        g_markers_size = mx.size;
        g_markers_block_check = mx.magic_addr;
        g_markers_found = 1;
        log_line("markers table: magic=0x%llx data=0x%llx size=0x%x entries=%d",
                 (unsigned long long)mx.magic_addr, (unsigned long long)mx.data, mx.size, mx.count);
        return 1;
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
    static char buf[16384];
    int n = _snprintf(buf, sizeof(buf),
                      "{\"type\":\"map\",\"map\":{\"len\":%d,\"rev\":%d,\"nz\":%d,\"hash\":\"%016llx\",\"desc\":\"0x%llx\",\"slots\":[",
                      MAP_LEN, g_map_rev, g_map_nz,
                      (unsigned long long)fnv1a64(g_map_data, MAP_LEN),
                      (unsigned long long)g_map_desc);
    if (n < 0 || n >= (int)sizeof(buf) - 32) return 0;
    for (int i = 0; i < g_nslots; i++) {
        int k = _snprintf(buf + n, sizeof(buf) - (size_t)n, "%s\"0x%llx\"", i ? "," : "",
                          (unsigned long long)g_slots[i]);
        if (k < 0 || n + k >= (int)sizeof(buf) - 32) return 0;
        n += k;
    }
    int k = _snprintf(buf + n, sizeof(buf) - (size_t)n, "],\"mask\":\"");
    if (k < 0 || n + k + MAP_LEN + 8 >= (int)sizeof(buf)) return 0;
    n += k;
    memcpy(buf + n, g_map_data, MAP_LEN);
    n += MAP_LEN;
    memcpy(buf + n, "\"}}\n", 4);
    n += 4;
    buf[n] = 0;
    return send_all(buf, (size_t)n);
}

static int send_state_line(uint64_t anchor) {
    char px[64], py[64], ox[64], oy[64], gt[64], cur[64], zx[64], zy[64], mpx[64], mpy[64];
    double raw_x = 0, raw_y = 0, orig_x = 0, orig_y = 0, gtime = 0, curr = 0, zoom_x = 0, zoom_y = 0;
    int have_rx = 0, have_ry = 0, have_ox = 0, have_oy = 0, have_gt = 0, have_cur = 0, have_zx = 0, have_zy = 0;
    char room[80];
    int have_room = 0;

    /* One read covers player x (offset 0) and y (offset +0x10). */
    uint8_t pbuf[24];
    if (rpm(ADDR_PLAYER_X, pbuf, sizeof(pbuf))) {
        have_rx = parse_double_bytes(pbuf, &raw_x);
        have_ry = parse_double_bytes(pbuf + 0x10, &raw_y);
    }
    /* One read covers the globals block from currency (anchor-0x1f0) to
     * clamped marker x (anchor+0x80). */
    uint8_t blk[0x280];
    if (rpm(anchor - 0x1f0, blk, sizeof(blk))) {
        have_cur = parse_double_bytes(blk + 0x000, &curr);      /* anchor - 0x1f0 */
        have_gt  = parse_double_bytes(blk + 0x1b0, &gtime);     /* anchor - 0x40  */
        have_room = parse_rv_str(blk + 0x1e0, room, sizeof(room)); /* anchor - 0x10 */
        have_oy  = parse_double_bytes(blk + 0x230, &orig_y);    /* anchor + 0x40  */
        have_ox  = parse_double_bytes(blk + 0x240, &orig_x);    /* anchor + 0x50  */
        have_zy  = parse_double_bytes(blk + 0x260, &zoom_y);    /* anchor + 0x70  */
        have_zx  = parse_double_bytes(blk + 0x270, &zoom_x);    /* anchor + 0x80  */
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
    uint8_t pbuf[24], blk[0x280];
    double rx, ry, gt, ox, oy;
    if (!rpm(ADDR_PLAYER_X, pbuf, sizeof(pbuf))) return 0;
    if (!parse_double_bytes(pbuf, &rx) || !parse_double_bytes(pbuf + 0x10, &ry)) return 0;
    if (!(rx > -1e7 && rx < 1e7 && ry > -1e7 && ry < 1e7)) return 0;
    if (rx == 0.0 && ry == 0.0) return 0;
    if (!rpm(anchor - 0x1f0, blk, sizeof(blk))) return 0;
    if (!parse_double_bytes(blk + 0x1b0, &gt) || !(gt > 0)) return 0;
    if (!parse_double_bytes(blk + 0x230, &oy) || !parse_double_bytes(blk + 0x240, &ox)) return 0;
    if (!parse_rv_str(blk + 0x1e0, room_out, roomsz)) return 0;
    return 1;
}

static DWORD WINAPI worker_thread(LPVOID arg) {
    (void)arg;
    Sleep(500);
    init_log_path();
    log_line("=== WINMM proxy loaded (pid=%lu, port env/default) ===", (unsigned long)GetCurrentProcessId());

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
    int anchor_found = 0;
    uint64_t last_anchor_try = 0;
    uint64_t last_map_try = 0;
    uint64_t last_invalid_poll = 0;
    uint64_t last_map_verify = 0;
    uint64_t last_ready_check = 0;
    uint64_t last_markers_try = 0;
    int map_verify_attempts = 0;
    int anchor_settled_at = 0;
    int game_ready = 0;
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

        if (!anchor_found && now - last_anchor_try >= 2000) {
            last_anchor_try = now;
            anchor = locate_globals();
            if (anchor) {
                anchor_found = 1;
                last_ready_check = 0;
                log_line("globals anchor=0x%llx", (unsigned long long)anchor);
            } else if (strcmp(connect_state_logged, "noanchor") != 0) {
                log_line("globals anchor not found yet");
                strcpy(connect_state_logged, "noanchor");
            }
        }

        if (anchor_found && !game_ready && now - last_ready_check >= 500) {
            last_ready_check = now;
            char rroom[40];
            if (state_ready(anchor, rroom, sizeof(rroom))) {
                game_ready = 1;
                anchor_settled_at = (int)(GetTickCount64() + 1000);
                last_map_try = 0;
                log_line("game ready: saved_room=%s", rroom);
            }
        }

        if (!g_map_scanned) {
            if (game_ready && (int)GetTickCount64() >= anchor_settled_at && now - last_map_try >= 2000) {
                last_map_try = now;
                map_cand_ctx mc;
                if (map_find_best(&mc) && map_adopt(&mc, "scan")) {
                    last_map_verify = GetTickCount64();
                    map_verify_attempts = 0;
                    if (!send_map_line()) { sock_close(); continue; }
                } else if (strcmp(connect_state_logged, "nomap") != 0) {
                    log_line("map_full not found yet");
                    strcpy(connect_state_logged, "nomap");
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
                if (map_find_best(&mc)) {
                    int better = (mc.desc != g_map_desc || mc.rc > g_map_rc || mc.nz > g_map_nz);
                    log_line("map verify #%d: best desc=0x%llx rc=%u nz=%d (current 0x%llx rc=%u) better=%d",
                             map_verify_attempts, (unsigned long long)mc.desc, (unsigned)mc.rc, mc.nz,
                             (unsigned long long)g_map_desc, (unsigned)g_map_rc, better);
                    if (better && map_adopt(&mc, "verify")) {
                        if (!send_map_line()) { sock_close(); continue; }
                    }
                }
            }
            int r = map_poll();
            if (r == 1) {
                log_line("map changed: rev=%d nz=%d desc=0x%llx hash=%016llx", g_map_rev, g_map_nz,
                         (unsigned long long)g_map_desc, (unsigned long long)fnv1a64(g_map_data, MAP_LEN));
                if (!send_map_line()) { sock_close(); continue; }
            } else if (r < 0) {
                if (now - last_invalid_poll >= 2000) {
                    last_invalid_poll = now;
                    log_line("map slots invalid; rescanning");
                    g_map_scanned = 0;
                    last_map_try = 0;
                }
            }
        }

        if (game_ready) {
            if (!g_markers_found) {
                if (now - last_markers_try >= 2000) {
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

        if (anchor_found) {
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
