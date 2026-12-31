#include "common.h"
#include "game/markers.h"
#include "game/profile.h"
#include "game/rvalue.h"
#include "platform/log.h"
#include "platform/mem.h"
#include "platform/scan.h"

/* Live map markers (struct tables in GC heap).
 *
 * Markers live in the GML struct recorded in `_map_mark_wrapper`. The
 * wrapper is a dynamic-key hash table block with allocator header:
 *   magic_addr-0x18 : owner GC object pointer (non-zero when live)
 *   magic_addr      : qword TABLE_MAGIC0000SIZE (SIZE = table bytes)
 *   data            : magic_addr + marker data_offset, 16-byte buckets
 * Bucket -> node: node+0x10 hash, node+0x18 key RValue ptr; the key
 * RValue is followed by the value RValue (kind 6 = struct object).
 * The marker struct object points (via gcobj at +8, gcobj+0x10) to a
 * 0x200-byte fixed-field hash table. Field bucket layout:
 *   { RValue* value_ptr; uint32_t field_id; uint32_t field_id + 1; }
 */

static int g_markers_found = 0;
static uint64_t g_markers_magic_addr = 0;
static uint64_t g_markers_data = 0;
static uint32_t g_markers_size = 0;

static int marker_parse_obj(uint64_t obj, wd_marker_info *m) {
    const wd_profile *profile = wd_profile_current();
    memset(m, 0, sizeof(*m));
    if (!wd_ptr_ok(obj)) return 0;
    uint8_t ob[16];
    if (!wd_rpm(obj, ob, 16)) return 0;
    uint64_t gc;
    memcpy(&gc, ob + 8, 8);
    if (!wd_ptr_ok(gc)) return 0;
    uint64_t table = 0;
    if (!wd_rpm(gc + 0x10, &table, 8)) return 0;
    if (!wd_ptr_ok(table) || (table & 0xFULL)) return 0;
    uint8_t tbl[0x200];
    if (!wd_rpm(table, tbl, sizeof(tbl))) return 0;
    int got_x = 0, got_y = 0, got_xz = 0, got_yz = 0;
    for (int off = 0; off < 0x200; off += 16) {
        uint64_t vptr;
        uint32_t lo, hi;
        memcpy(&vptr, tbl + off, 8);
        memcpy(&lo, tbl + off + 8, 4);
        memcpy(&hi, tbl + off + 12, 4);
        if (lo == 0 || hi != lo + 1) continue;
        if (!wd_ptr_ok(vptr)) continue;
        if (lo == profile->fid_wave) wd_rv_bool_at(vptr, &m->wave);
        else if (lo == profile->fid_xpos) got_x = wd_rv_real_at(vptr, &m->x);
        else if (lo == profile->fid_xpos_zoom) got_xz = wd_rv_real_at(vptr, &m->x_zoom);
        else if (lo == profile->fid_ypos) got_y = wd_rv_real_at(vptr, &m->y);
        else if (lo == profile->fid_ypos_zoom) got_yz = wd_rv_real_at(vptr, &m->y_zoom);
        else if (lo == profile->fid_room) wd_rv_string_at(vptr, m->room, sizeof(m->room));
        else if (lo == profile->fid_sprite_zoom) wd_rv_string_at(vptr, m->sprite_zoom, sizeof(m->sprite_zoom));
        else if (lo == profile->fid_sprite) wd_rv_string_at(vptr, m->sprite, sizeof(m->sprite));
        else if (lo == profile->fid_destroy) wd_rv_bool_at(vptr, &m->destroy);
        else if (lo == profile->fid_animate) wd_rv_bool_at(vptr, &m->animate);
        else if (lo == profile->fid_animate_small) wd_rv_bool_at(vptr, &m->animate_small);
        else if (lo == profile->fid_image_index) {
            if (wd_rv_real_at(vptr, &m->image_index)) m->has_image_index = 1;
        } else if (lo == profile->fid_key) {
            wd_rv_string_at(vptr, m->key, sizeof(m->key));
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

static int marker_decode_wrapper_node(uint64_t node, wd_marker_info *out) {
    if (!wd_ptr_ok(node)) return 0;
    uint8_t nb[32];
    if (!wd_rpm(node, nb, 32)) return 0;
    uint64_t keyptr;
    memcpy(&keyptr, nb + 24, 8);
    if (!wd_ptr_ok(keyptr)) return 0;
    char keybuf[80];
    if (!wd_rv_string_at(keyptr, keybuf, sizeof(keybuf))) return 0;
    uint8_t vr[16];
    if (!wd_rpm(keyptr + 16, vr, 16)) return 0;
    uint64_t obj;
    uint32_t kind;
    wd_rv_kind(vr, &obj, &kind);
    if (kind != 6) return 0;
    wd_marker_info m;
    if (!marker_parse_obj(obj, &m)) return 0;
    if (strcmp(m.key, keybuf) != 0) return 0;
    *out = m;
    return 1;
}

static int marker_cmp_key(const void *a, const void *b) {
    const wd_marker_info *ma = (const wd_marker_info *)a;
    const wd_marker_info *mb = (const wd_marker_info *)b;
    return strcmp(ma->key, mb->key);
}

static int marker_table_size_ok(uint32_t sz) {
    const wd_profile *profile = wd_profile_current();
    uint32_t min_sz = profile->marker_min_table_size;
    uint32_t max_sz = profile->marker_max_table_size;
    uint32_t align = profile->marker_size_alignment;
    if (max_sz > 0x40000U) max_sz = 0x40000U;
    if (sz < min_sz || sz > max_sz) return 0;
    if (align > 1 && (sz & (align - 1U)) != 0) return 0;
    return 1;
}

int wd_markers_read(wd_marker_info *items, int max_items, int *out_count) {
    if (!g_markers_found) return 0;
    const wd_profile *profile = wd_profile_current();
    int max_entries = (int)profile->marker_max_entries;
    if (max_entries > 256) max_entries = 256;
    if (max_entries > max_items) max_entries = max_items;
    uint64_t magicq = 0;
    if (!wd_rpm(g_markers_magic_addr, &magicq, 8) ||
        (uint32_t)(magicq >> 32) != profile->marker_table_magic ||
        (uint32_t)(magicq & 0xffffffffU) != g_markers_size) return 0;
    uint64_t owner = 0;
    if (!wd_rpm(g_markers_magic_addr + profile->marker_owner_offset, &owner, 8) ||
        !wd_ptr_ok(owner)) return 0;
    if (!marker_table_size_ok(g_markers_size)) return 0;
    static uint8_t table[0x40000];
    if (!wd_rpm(g_markers_data, table, g_markers_size)) return 0;
    int nitems = 0;
    uint32_t nbuckets = g_markers_size / 16;
    for (uint32_t i = 0; i < nbuckets && nitems < max_entries; i++) {
        uint64_t node;
        memcpy(&node, table + i * 16, 8);
        if (node == 0) continue;
        wd_marker_info m;
        if (!marker_decode_wrapper_node(node, &m)) continue;
        int dup = 0;
        for (int j = 0; j < nitems; j++) {
            if (strcmp(items[j].key, m.key) == 0) {
                dup = 1;
                break;
            }
        }
        if (!dup) items[nitems++] = m;
    }
    qsort(items, (size_t)nitems, sizeof(wd_marker_info), marker_cmp_key);
    if (out_count) *out_count = nitems;
    return 1;
}

#define WD_MARKER_MAX_CANDIDATES 4096
#define WD_MARKER_MAX_NODES 65536

void wd_markers_magic_cb(uint64_t hit, const uint8_t *hitchunk, size_t before, void *ctx) {
    (void)hitchunk;
    (void)before;
    const wd_profile *profile = wd_profile_current();
    wd_markers_scan_ctx *mx = (wd_markers_scan_ctx *)ctx;
    if (mx->found || mx->abort) return;
    if (hit < 4) return;
    uint64_t magic_addr = hit - 4;
    uint64_t magicq = 0, owner = 0;
    if (!wd_rpm(magic_addr, &magicq, 8)) return;
    if ((uint32_t)(magicq >> 32) != profile->marker_table_magic) return;
    uint32_t sz = (uint32_t)(magicq & 0xffffffffU);
    int max_entries = (int)profile->marker_max_entries;
    if (max_entries > 256) max_entries = 256;
    if (!marker_table_size_ok(sz)) return;
    if (++mx->candidates > WD_MARKER_MAX_CANDIDATES) {
        mx->abort = 1;
        return;
    }
    if (!wd_rpm(magic_addr + profile->marker_owner_offset, &owner, 8)) return;
    if (!wd_ptr_ok(owner)) return;
    uint64_t data = magic_addr + profile->marker_data_offset;
    uint8_t *buf = (uint8_t *)malloc(sz);
    if (!buf) return;
    int cnt = 0;
    if (wd_rpm(data, buf, sz)) {
        uint32_t nb = sz / 16;
        for (uint32_t i = 0; i < nb && cnt < max_entries; i++) {
            uint64_t node;
            memcpy(&node, buf + i * 16, 8);
            if (node == 0) continue;
            if (++mx->nodes > WD_MARKER_MAX_NODES) {
                mx->abort = 1;
                break;
            }
            wd_marker_info mi;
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

void wd_markers_pattern(uint8_t pat[4]) {
    uint32_t magic = wd_profile_current()->marker_table_magic;
    memcpy(pat, &magic, 4);
}

int wd_markers_accept(const wd_markers_scan_ctx *mx) {
    if (!mx->found) return 0;
    g_markers_magic_addr = mx->magic_addr;
    g_markers_data = mx->data;
    g_markers_size = mx->size;
    g_markers_found = 1;
    wd_log_line("markers table: magic=0x%llx data=0x%llx size=0x%x entries=%d",
                (unsigned long long)mx->magic_addr, (unsigned long long)mx->data,
                mx->size, mx->count);
    return 1;
}

int wd_markers_discover(void) {
    /* Keep the scan pattern in read-only memory: a stack/global copy would be
     * inside the RW range being scanned and would match itself. */
    static const uint8_t magic_pat[4] = {0xde, 0xc0, 0xad, 0xde};
    const wd_profile *profile = wd_profile_current();
    if (profile->marker_table_magic != 0xdeadc0deU) {
        wd_log_line("markers: profile magic 0x%x is not supported by this build",
                    (unsigned)profile->marker_table_magic);
        return 0;
    }
    wd_markers_scan_ctx mx;
    memset(&mx, 0, sizeof(mx));
    wd_log_line("markers: scan start limit=0x%llx",
                (unsigned long long)profile->map_fast_scan_limit);
    wd_scan_memory(magic_pat, sizeof(magic_pat), profile->map_fast_scan_limit,
                   wd_markers_magic_cb, &mx);
    wd_log_line("markers: scan done found=%d abort=%d candidates=%d nodes=%d",
                mx.found, mx.abort, mx.candidates, mx.nodes);
    if (mx.found) return wd_markers_accept(&mx);
    if (mx.abort) {
        wd_log_line("markers: scan limit reached; keeping markers unavailable");
    }
    return 0;
}

int wd_markers_found(void) { return g_markers_found; }

void wd_markers_mark_invalid(void) {
    g_markers_found = 0;
}
