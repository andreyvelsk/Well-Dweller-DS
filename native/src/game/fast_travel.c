#include "common.h"
#include "game/fast_travel.h"
#include "game/markers.h"
#include "game/profile.h"
#include "game/rvalue.h"
#include "platform/log.h"
#include "platform/mem.h"
#include "platform/scan.h"

/* Fast travel through the live o_Game_Control instance.
 *
 * The game's map screen sets load_text = 1, tel_room = <marker room string>,
 * alarm[1] = 2 on o_Game_Control; its Alarm 1 handler then performs the room
 * transition. We locate the unique live o_Game_Control by scanning RW memory
 * for its CInstance vtable (profile RVA) and verifying the instance variable
 * hash contains both tel_room and load_text variable IDs.
 *
 * All RVAs, offsets and hash layout constants come from the profile. */

#define WD_HASH_CHUNK 64

static uint64_t g_game_control = 0;

void wd_fast_travel_reset(void) {
    g_game_control = 0;
}

static int ft_fail(char *err, size_t errsz, const char *code) {
    if (err && errsz) {
        _snprintf(err, errsz, "%s", code);
        err[errsz - 1] = 0;
    }
    return 0;
}

static int hash_header(uint64_t inst, const wd_profile *p,
                       uint64_t *entries_out, uint32_t *mask_out) {
    uint64_t gc = 0;
    if (!wd_rpm(inst + p->ft_hash_ptr_offset, &gc, 8)) return 0;
    if (!wd_ptr_ok(gc)) return 0;
    uint32_t mask = 0;
    if (!wd_rpm(gc + p->ft_hash_mask_offset, &mask, 4)) return 0;
    uint64_t entries = 0;
    if (!wd_rpm(gc + p->ft_hash_entries_offset, &entries, 8)) return 0;
    if (!wd_ptr_ok(entries) || (entries & 7ULL)) return 0;
    if ((uint64_t)mask + 1ULL > (uint64_t)p->ft_hash_max_entries) return 0;
    if (entries_out) *entries_out = entries;
    if (mask_out) *mask_out = mask;
    return 1;
}

static int hash_find_var(uint64_t inst, const wd_profile *p, uint32_t var_id,
                         uint64_t *rv_out) {
    uint64_t entries = 0;
    uint32_t mask = 0;
    if (!hash_header(inst, p, &entries, &mask)) return 0;
    uint32_t count = mask + 1U;
    if (count == 0) return 0;
    uint32_t want_key = (var_id + 1U) & 0x7fffffffU;
    uint8_t buf[WD_HASH_CHUNK * 16];
    for (uint32_t base = 0; base < count; base += WD_HASH_CHUNK) {
        uint32_t n = count - base;
        if (n > WD_HASH_CHUNK) n = WD_HASH_CHUNK;
        if (!wd_rpm(entries + (uint64_t)base * 16ULL, buf, (size_t)n * 16u)) return 0;
        for (uint32_t i = 0; i < n; i++) {
            uint64_t vptr;
            uint32_t lo, hi;
            memcpy(&vptr, buf + i * 16u, 8);
            memcpy(&lo, buf + i * 16u + 8, 4);
            memcpy(&hi, buf + i * 16u + 12, 4);
            if (lo == var_id && hi == want_key && wd_ptr_ok(vptr)) {
                if (rv_out) *rv_out = vptr;
                return 1;
            }
        }
    }
    return 0;
}

static int instance_matches(uint64_t inst, uint64_t vtable, const wd_profile *p,
                            uint32_t tel_id, uint32_t load_id) {
    uint64_t vt = 0;
    if (!wd_rpm(inst, &vt, 8)) return 0;
    if (vt != vtable) return 0;
    uint64_t rv = 0;
    if (!hash_find_var(inst, p, tel_id, &rv)) return 0;
    if (!hash_find_var(inst, p, load_id, &rv)) return 0;
    return 1;
}

typedef struct {
    const wd_profile *profile;
    uint64_t vtable;
    uint32_t tel_id;
    uint32_t load_id;
    uint64_t addr;
    int found;
} travel_scan_ctx;

static void travel_scan_cb(uint64_t addr, const uint8_t *hit, size_t before, void *ctx) {
    (void)hit;
    (void)before;
    travel_scan_ctx *sc = (travel_scan_ctx *)ctx;
    if (sc->found || !wd_ptr_ok(addr)) return;
    if (!instance_matches(addr, sc->vtable, sc->profile, sc->tel_id, sc->load_id)) return;
    sc->addr = addr;
    sc->found = 1;
}

static int read_var_id(uint64_t rva, uint32_t *out) {
    uint64_t base = wd_profile_image_base();
    if (!base) return 0;
    uint32_t id = 0;
    if (!wd_read_u32(base + rva, &id)) return 0;
    if (id == 0 || id >= 0x7fffffffU) return 0;
    *out = id;
    return 1;
}

static int discover_game_control(const wd_profile *p, uint32_t tel_id, uint32_t load_id,
                                 uint64_t *out) {
    uint64_t base = wd_profile_image_base();
    if (!base) return 0;
    uint64_t vtable = base + p->ft_cinstance_vtable_rva;
    travel_scan_ctx sc;
    memset(&sc, 0, sizeof(sc));
    sc.profile = p;
    sc.vtable = vtable;
    sc.tel_id = tel_id;
    sc.load_id = load_id;
    uint8_t pat[8];
    memcpy(pat, &vtable, sizeof(pat));
    wd_scan_memory(pat, sizeof(pat), p->ft_scan_limit, travel_scan_cb, &sc);
    if (!sc.found) return 0;
    *out = sc.addr;
    return 1;
}

static int resolve_game_control(const wd_profile *p, uint32_t tel_id, uint32_t load_id,
                                uint64_t *out) {
    uint64_t base = wd_profile_image_base();
    if (!base) return 0;
    uint64_t vtable = base + p->ft_cinstance_vtable_rva;
    if (g_game_control &&
        instance_matches(g_game_control, vtable, p, tel_id, load_id)) {
        *out = g_game_control;
        return 1;
    }
    g_game_control = 0;
    uint64_t found = 0;
    if (!discover_game_control(p, tel_id, load_id, &found)) return 0;
    g_game_control = found;
    wd_log_line("fast travel: o_Game_Control=0x%llx", (unsigned long long)found);
    *out = found;
    return 1;
}

static int marker_is_tent(const wd_marker_info *m) {
    return strcmp(m->sprite, WD_TRAVEL_MARKER_SPRITE) == 0 ||
           strcmp(m->sprite_zoom, WD_TRAVEL_MARKER_SPRITE) == 0;
}

int wd_fast_travel(const char *room, const char *key,
                   char *room_out, size_t room_sz,
                   char *err, size_t err_sz) {
    const wd_profile *p = wd_profile_current();
    if (err && err_sz) err[0] = 0;
    if (!p->fast_travel_enabled) return ft_fail(err, err_sz, "travel_disabled");
    if (!room || !room[0]) return ft_fail(err, err_sz, "missing_room");

    static wd_marker_info items[256];
    int n = 0;
    if (!wd_markers_read(items, 256, &n)) return ft_fail(err, err_sz, "markers_unavailable");

    int match = -1;
    for (int i = 0; i < n; i++) {
        wd_marker_info *m = &items[i];
        if (!m->valid || !marker_is_tent(m)) continue;
        if (strcmp(m->room, room) != 0) continue;
        if (key && key[0] && strcmp(m->key, key) != 0) continue;
        char chk[80];
        if (!m->room_rv || !wd_rv_string_at(m->room_rv, chk, sizeof(chk))) continue;
        if (strcmp(chk, room) != 0) continue;
        match = i;
        break;
    }
    if (match < 0) return ft_fail(err, err_sz, "unknown_tent");

    wd_marker_info *m = &items[match];
    uint8_t src_rv[16];
    if (!wd_rpm(m->room_rv, src_rv, sizeof(src_rv))) return ft_fail(err, err_sz, "unknown_tent");
    uint64_t desc = 0;
    uint32_t kind = 0;
    wd_rv_kind(src_rv, &desc, &kind);
    if (kind != 1 || !wd_ptr_ok(desc)) return ft_fail(err, err_sz, "unknown_tent");

    uint32_t tel_id = 0, load_id = 0;
    if (!read_var_id(p->ft_tel_room_var_rva, &tel_id) ||
        !read_var_id(p->ft_load_text_var_rva, &load_id)) {
        return ft_fail(err, err_sz, "game_control_unavailable");
    }
    uint64_t inst = 0;
    if (!resolve_game_control(p, tel_id, load_id, &inst)) {
        return ft_fail(err, err_sz, "game_control_unavailable");
    }
    uint64_t tel_rv = 0, load_rv = 0;
    if (!hash_find_var(inst, p, tel_id, &tel_rv) ||
        !hash_find_var(inst, p, load_id, &load_rv)) {
        g_game_control = 0;
        return ft_fail(err, err_sz, "game_control_unavailable");
    }

    /* Retain the marker's room YYString before pointing tel_room at it so
     * the GC cannot free the string. The previous tel_room value is not
     * released (tiny leak, avoids touching the GC from the worker thread). */
    if (!wd_u32_increment(desc + 8)) return ft_fail(err, err_sz, "write_failed");
    if (!wd_wpm(tel_rv, src_rv, sizeof(src_rv))) return ft_fail(err, err_sz, "write_failed");

    uint8_t load_new[16];
    memset(load_new, 0, sizeof(load_new));
    double one = 1.0;
    memcpy(load_new, &one, 8);
    if (!wd_wpm(load_rv, load_new, sizeof(load_new))) return ft_fail(err, err_sz, "write_failed");

    int32_t alarm_val = (int32_t)p->ft_alarm_value;
    uint64_t alarm_addr = inst + (uint64_t)p->ft_alarm_offset +
                          (uint64_t)p->ft_alarm_index * 4ULL;
    if (!wd_wpm(alarm_addr, &alarm_val, sizeof(alarm_val))) {
        return ft_fail(err, err_sz, "write_failed");
    }

    if (room_out && room_sz) {
        _snprintf(room_out, room_sz, "%s", m->room);
        room_out[room_sz - 1] = 0;
    }
    wd_log_line("fast travel: room=%s key=%s instance=0x%llx",
                m->room, m->key, (unsigned long long)inst);
    return 1;
}
