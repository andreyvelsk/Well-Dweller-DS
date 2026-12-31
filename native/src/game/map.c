#include "common.h"
#include "game/map.h"
#include "game/profile.h"
#include "platform/log.h"
#include "platform/mem.h"
#include "platform/scan.h"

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

int wd_map_init(void) {
    size_t n = (size_t)wd_map_length();
    g_map_data = (uint8_t *)calloc(1, n ? n : 1);
    g_map_poll_best = (uint8_t *)calloc(1, n ? n : 1);
    g_map_poll_scratch = (uint8_t *)calloc(1, n ? n : 1);
    if (!g_map_data || !g_map_poll_best || !g_map_poll_scratch) return 0;
    return 1;
}

static int mask_ok(const uint8_t *data) {
    uint32_t len = wd_map_length();
    for (uint32_t i = 0; i < len; i++) {
        if (data[i] != '0' && data[i] != '1' && data[i] != '2') return 0;
    }
    return 1;
}

static int map_nz_count(const uint8_t *data) {
    uint32_t len = wd_map_length();
    int n = 0;
    for (uint32_t i = 0; i < len; i++) if (data[i] != '0') n++;
    return n;
}

static int read_desc_data(uint64_t desc, uint32_t *out_rc, uint64_t *out_buf, uint8_t *out_data) {
    uint32_t len = wd_map_length();
    uint64_t ptr = 0;
    uint32_t rc = 0, ln = 0;
    if (!wd_rpm(desc, &ptr, 8) || !wd_read_u32(desc + 8, &rc) || !wd_read_u32(desc + 12, &ln)) return 0;
    if (ln != len || !wd_ptr_ok(ptr) || !(rc > 0 && rc < 64)) return 0;
    if (!wd_rpm(ptr, out_data, len)) return 0;
    if (!mask_ok(out_data)) return 0;
    if (out_rc) *out_rc = rc;
    if (out_buf) *out_buf = ptr;
    return 1;
}

int wd_map_cand_init(wd_map_cand *mc) {
    memset(mc, 0, sizeof(*mc));
    size_t len = (size_t)wd_map_length();
    mc->data = (uint8_t *)calloc(1, len);
    mc->scratch = (uint8_t *)calloc(1, len);
    if (!mc->data || !mc->scratch) {
        free(mc->data);
        free(mc->scratch);
        mc->data = NULL;
        mc->scratch = NULL;
        return 0;
    }
    return 1;
}

void wd_map_cand_free(wd_map_cand *mc) {
    free(mc->data);
    free(mc->scratch);
    mc->data = NULL;
    mc->scratch = NULL;
}

void wd_map_cand_reset(wd_map_cand *mc) {
    mc->found = 0;
    mc->nz = 0;
    mc->rc = 0;
    mc->desc = 0;
    mc->buf = 0;
}

void wd_map_cand_cb(uint64_t hit_addr, const uint8_t *hit, size_t before, void *ctx) {
    wd_map_cand *mc = (wd_map_cand *)ctx;
    if (!mc->data || !mc->scratch) return;
    if (hit_addr < 12) return;
    uint64_t desc = hit_addr - 12;
    if (desc & 7) return;
    uint32_t len = wd_map_length();
    uint32_t rc = 0;
    uint64_t buf = 0;
    if (before >= 12) {
        /* Validate the descriptor fields straight from the scanned chunk
         * instead of doing an RPM per false 4-byte hit. */
        uint64_t ptr;
        memcpy(&ptr, hit - 12, 8);
        memcpy(&rc, hit - 4, 4);
        if (!wd_ptr_ok(ptr) || !(rc > 0 && rc < 64)) return;
        if (!wd_rpm(ptr, mc->scratch, len) || !mask_ok(mc->scratch)) return;
        buf = ptr;
    } else if (!read_desc_data(desc, &rc, &buf, mc->scratch)) {
        return;
    }
    int nz = map_nz_count(mc->scratch);
    if (!mc->found || nz > mc->nz ||
        (nz == mc->nz && (rc > mc->rc || (rc == mc->rc && desc < mc->desc)))) {
        mc->found = 1;
        mc->nz = nz;
        mc->rc = rc;
        mc->desc = desc;
        mc->buf = buf;
        memcpy(mc->data, mc->scratch, len);
    }
}

typedef struct {
    int count;
    uint64_t slots[64];
} slots_ctx;

static void slots_cb(uint64_t addr, const uint8_t *hit, size_t before, void *ctx) {
    (void)hit;
    (void)before;
    slots_ctx *sc = (slots_ctx *)ctx;
    if (sc->count >= 64) return;
    for (int i = 0; i < sc->count; i++) if (sc->slots[i] == addr) return;
    sc->slots[sc->count++] = addr;
}

/* Find the best map_full candidate in a memory range: max non-'0' cells,
 * then higher refcount (live string has rc=2, save snapshots rc=1), then
 * lower descriptor address. mc must be initialized with wd_map_cand_init. */
static int map_find_best_range(wd_map_cand *mc, uint64_t start_addr, uint64_t max_addr) {
    if (!mc->data || !mc->scratch) return 0;
    wd_map_cand_reset(mc);
    uint32_t len_pat = wd_map_length();
    wd_scan_range((const uint8_t *)&len_pat, 4, start_addr, max_addr, wd_map_cand_cb, mc);
    return mc->found;
}

int wd_map_find_best(wd_map_cand *mc) {
    return map_find_best_range(mc, 0x10000ULL, wd_profile_current()->map_fast_scan_limit);
}

static int map_find_slots(uint64_t desc, slots_ctx *sc, uint64_t scan_limit) {
    memset(sc, 0, sizeof(*sc));
    uint8_t slot_pat[16];
    memset(slot_pat, 0, sizeof(slot_pat));
    memcpy(slot_pat, &desc, 8);
    uint32_t one = 1;
    memcpy(slot_pat + 12, &one, 4);
    wd_scan_memory(slot_pat, sizeof(slot_pat), scan_limit, slots_cb, sc);
    return sc->count;
}

/* Install a scanned candidate as the active map_full. Returns 1 if the
 * active descriptor/content changed (caller should send a map line). */
int wd_map_adopt(const wd_map_cand *mc, const char *why) {
    uint32_t len = wd_map_length();
    slots_ctx sc;
    uint64_t slot_limit = wd_profile_current()->map_fast_scan_limit;
    if (mc->desc >= slot_limit) slot_limit = 0;
    map_find_slots(mc->desc, &sc, slot_limit);
    if (sc.count == 0 && slot_limit != 0) {
        map_find_slots(mc->desc, &sc, 0);
    }
    int changed = 0;
    if (!g_map_scanned) {
        changed = 1;
    } else if (g_map_desc != mc->desc || memcmp(g_map_data, mc->data, len) != 0) {
        changed = 1;
    }
    if (!changed) return 0;
    g_map_desc = mc->desc;
    g_map_buf = mc->buf;
    g_map_rc = mc->rc;
    g_map_nz = mc->nz;
    memcpy(g_map_data, mc->data, len);
    g_nslots = sc.count;
    for (int i = 0; i < sc.count; i++) g_slots[i] = sc.slots[i];
    g_map_rev++;
    g_map_scanned = 1;
    wd_log_line("map %s: desc=0x%llx rc=%u nz=%d rev=%d slots=%d buf=0x%llx%s",
                why, (unsigned long long)g_map_desc, (unsigned)g_map_rc, g_map_nz, g_map_rev,
                g_nslots, (unsigned long long)g_map_buf,
                g_nslots ? "" : " (no RValue slots found)");
    return 1;
}

/* returns 1 changed, 0 unchanged, -1 no valid slots */
int wd_map_poll(void) {
    uint32_t len = wd_map_length();
    if (g_nslots == 0) return -1;
    int valid_any = 0;
    int all_same = 1;
    uint64_t ptrs[64];
    int nptrs = 0;
    for (int i = 0; i < g_nslots; i++) {
        uint8_t rv[16];
        if (!wd_rpm(g_slots[i], rv, 16)) continue;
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
        if (wd_rpm(g_map_desc, &sp, 8) && wd_read_u32(g_map_desc + 8, &rc) &&
            wd_read_u32(g_map_desc + 12, &ln) && ln == len && sp == g_map_buf) {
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
        int nz = map_nz_count(g_map_poll_scratch);
        if (!have_best || nz > best_nz || (nz == best_nz && ptrs[i] > best_ptr)) {
            have_best = 1;
            best_nz = nz;
            best_ptr = ptrs[i];
            best_buf = buf;
            best_rc = rc;
            memcpy(g_map_poll_best, g_map_poll_scratch, len);
        }
    }
    if (!have_best) return -1;
    int data_changed = (memcmp(g_map_poll_best, g_map_data, len) != 0);
    g_map_desc = best_ptr;
    g_map_buf = best_buf;
    g_map_rc = best_rc;
    g_map_nz = best_nz;
    memcpy(g_map_data, g_map_poll_best, len);
    if (data_changed) {
        g_map_rev++;
        return 1;
    }
    return 0;
}

int wd_map_scanned(void) { return g_map_scanned; }
int wd_map_rc(void) { return (int)g_map_rc; }
int wd_map_rev(void) { return g_map_rev; }
int wd_map_nz(void) { return g_map_nz; }
uint64_t wd_map_desc(void) { return g_map_desc; }
const uint8_t *wd_map_data(void) { return g_map_data; }

int wd_map_slots(uint64_t *out, int cap) {
    int n = g_nslots < cap ? g_nslots : cap;
    for (int i = 0; i < n; i++) out[i] = g_slots[i];
    return n;
}

void wd_map_mark_unscanned(void) {
    g_map_scanned = 0;
}
