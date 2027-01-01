#include "common.h"
#include "game/markers.h"
#include "game/profile.h"
#include "game/rvalue.h"
#include "platform/log.h"
#include "platform/mem.h"

/* Live map markers.
 *
 * Markers are GML structs stored in the live `_map_mark_wrapper` DS map.
 * The runtime resolves DS map handles through a global handle table:
 *
 *   globals anchor + profile->marker_handle_offset
 *       : RValue kind 15, payload = 0x02000002_00000000 | handle
 *   *(uint64_t *)(module_base + profile->marker_ds_maps_ptr_rva)
 *       : pointer to the DS handle array
 *   array[handle]
 *       : slot object; slot[0] = record pointer
 *   record[0]
 *       : table data pointer (table data starts 0x18 bytes after allocator magic)
 *   data_ptr - 0x18
 *       : qword TABLE_MAGIC0000SIZE (SIZE = table bytes)
 *
 * Buckets are 16-byte entries at (magic + marker_data_offset), pointing to a
 * node whose +0x18 field is the key RValue pointer; the value RValue follows
 * the key RValue (+0x10) and is kind 6 = struct object.  A marker struct
 * points via gc at +8; the gc header holds the mask at +0x08 and the entries
 * pointer at +0x10. The field table has (mask + 1) 16-byte entries:
 *   { RValue* value_ptr; uint32_t field_id; uint32_t field_id + 1; }
 * Only the live (mask + 1) entries are read (clamped to 64 entries), so a
 * smaller struct table never bleeds into an adjacent allocation.
 *
 * The live table is resolved on every read from the current handle, so table
 * reallocations and handle changes (save reload / new game) are followed
 * automatically instead of guessing among stale magic blocks in memory.
 */

#define WD_MARKER_HANDLE_KIND 15U
#define WD_MARKER_HANDLE_TAG  0x02000002U

static int g_markers_found = 0;
static uint64_t g_markers_anchor = 0;
static uint64_t g_last_magic_addr = 0;
static uint32_t g_last_handle = 0;

static int marker_parse_obj(uint64_t obj, wd_marker_info *m) {
    const wd_profile *profile = wd_profile_current();
    memset(m, 0, sizeof(*m));
    if (!wd_ptr_ok(obj)) return 0;
    uint8_t ob[16];
    if (!wd_rpm(obj, ob, 16)) return 0;
    uint64_t gc;
    memcpy(&gc, ob + 8, 8);
    if (!wd_ptr_ok(gc)) return 0;
    /* Struct hash header: +0x08 mask (entry count - 1), +0x10 entries ptr.
     * Read only the live (mask + 1) entries, clamped to a sane maximum so a
     * smaller struct table cannot bleed into an adjacent allocation. */
    uint8_t gh[0x18];
    if (!wd_rpm(gc, gh, sizeof(gh))) return 0;
    uint32_t mask = 0;
    uint64_t table = 0;
    memcpy(&mask, gh + 8, 4);
    memcpy(&table, gh + 0x10, 8);
    if (!wd_ptr_ok(table) || (table & 0xFULL)) return 0;
    uint64_t n_entries = (uint64_t)mask + 1ULL;
    if (n_entries > 64ULL) n_entries = 64ULL; /* at most 0x400 bytes */
    size_t tbl_len = (size_t)n_entries * 16u;
    uint8_t tbl[0x400];
    if (!wd_rpm(table, tbl, tbl_len)) return 0;
    int got_x = 0, got_y = 0, got_xz = 0, got_yz = 0;
    for (size_t off = 0; off < tbl_len; off += 16) {
        uint64_t vptr;
        uint32_t lo, hi;
        memcpy(&vptr, tbl + off, 8);
        memcpy(&lo, tbl + off + 8, 4);
        memcpy(&hi, tbl + off + 12, 4);
        if (lo == 0 || hi != ((lo + 1U) & 0x7fffffffU)) continue;
        if (!wd_ptr_ok(vptr)) continue;
        if (lo == profile->fid_wave) wd_rv_bool_at(vptr, &m->wave);
        else if (lo == profile->fid_xpos) got_x = wd_rv_real_at(vptr, &m->x);
        else if (lo == profile->fid_xpos_zoom) got_xz = wd_rv_real_at(vptr, &m->x_zoom);
        else if (lo == profile->fid_ypos) got_y = wd_rv_real_at(vptr, &m->y);
        else if (lo == profile->fid_ypos_zoom) got_yz = wd_rv_real_at(vptr, &m->y_zoom);
        else if (lo == profile->fid_room) {
            m->room_rv = vptr;
            wd_rv_string_at(vptr, m->room, sizeof(m->room));
        }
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

static int markers_resolve_table(uint64_t *out_magic, uint64_t *out_data,
                                 uint32_t *out_size, uint32_t *out_handle) {
    const wd_profile *profile = wd_profile_current();
    if (!g_markers_anchor) return 0;
    uint64_t rv_addr = g_markers_anchor + (uint64_t)profile->marker_handle_offset;
    uint8_t rv[16];
    if (!wd_rpm(rv_addr, rv, 16)) return 0;
    uint64_t payload = 0;
    uint32_t kind = 0;
    wd_rv_kind(rv, &payload, &kind);
    if (kind != WD_MARKER_HANDLE_KIND) return 0;
    if ((uint32_t)(payload >> 32) != WD_MARKER_HANDLE_TAG) return 0;
    uint32_t handle = (uint32_t)(payload & 0xffffffffU);
    if (handle > 0x100000U) return 0;

    uint64_t array = 0;
    uint64_t ds_maps_ptr = wd_profile_image_base() + profile->marker_ds_maps_ptr_rva;
    if (!wd_rpm(ds_maps_ptr, &array, 8)) return 0;
    if (!wd_ptr_ok(array)) return 0;
    uint64_t slot = 0;
    if (!wd_rpm(array + (uint64_t)handle * 8ULL, &slot, 8)) return 0;
    if (!wd_ptr_ok(slot)) return 0;
    uint64_t record = 0;
    if (!wd_rpm(slot, &record, 8)) return 0;
    if (!wd_ptr_ok(record)) return 0;
    uint64_t data_ptr = 0;
    if (!wd_rpm(record, &data_ptr, 8)) return 0;
    if (!wd_ptr_ok(data_ptr) || data_ptr <= 0x18ULL) return 0;
    uint64_t magic_addr = data_ptr - 0x18ULL;
    uint64_t magicq = 0;
    if (!wd_rpm(magic_addr, &magicq, 8)) return 0;
    if ((uint32_t)(magicq >> 32) != profile->marker_table_magic) return 0;
    uint32_t size = (uint32_t)(magicq & 0xffffffffU);
    if (!marker_table_size_ok(size)) return 0;
    if (out_magic) *out_magic = magic_addr;
    if (out_data) *out_data = magic_addr + (uint64_t)profile->marker_data_offset;
    if (out_size) *out_size = size;
    if (out_handle) *out_handle = handle;
    return 1;
}

int wd_markers_read(wd_marker_info *items, int max_items, int *out_count) {
    if (!g_markers_found) return 0;
    const wd_profile *profile = wd_profile_current();
    int max_entries = (int)profile->marker_max_entries;
    if (max_entries > 256) max_entries = 256;
    if (max_entries > max_items) max_entries = max_items;
    uint64_t magic_addr = 0, data = 0;
    uint32_t size = 0, handle = 0;
    if (!markers_resolve_table(&magic_addr, &data, &size, &handle)) return 0;
    static uint8_t table[0x40000];
    if (!wd_rpm(data, table, size)) return 0;
    int nitems = 0;
    uint32_t nb = size / 16;
    for (uint32_t i = 0; i < nb && nitems < max_entries; i++) {
        uint64_t head, tail;
        memcpy(&head, table + i * 16, 8);
        memcpy(&tail, table + i * 16 + 8, 8);
        uint64_t node = head ? head : tail;
        /* A bucket entry holds a doubly-linked collision list:
         * { head, tail } with node+0 prev and node+8 next. Follow the
         * chain from the head so colliding keys in the same bucket are
         * all visited (the previous reader only saw the head node). */
        for (int step = 0; node != 0 && step < 64 && nitems < max_entries; step++) {
            if (!wd_ptr_ok(node)) break;
            uint8_t link[16];
            uint64_t next = 0;
            if (wd_rpm(node, link, sizeof(link))) {
                if (head) memcpy(&next, link + 8, 8);
                else memcpy(&next, link, 8);
            }
            wd_marker_info m;
            if (marker_decode_wrapper_node(node, &m)) {
                int dup = 0;
                for (int j = 0; j < nitems; j++) {
                    if (strcmp(items[j].key, m.key) == 0) {
                        dup = 1;
                        break;
                    }
                }
                if (!dup) items[nitems++] = m;
            }
            if (next == node) break;
            node = next;
        }
    }
    qsort(items, (size_t)nitems, sizeof(wd_marker_info), marker_cmp_key);
    if (out_count) *out_count = nitems;
    (void)handle;
    return 1;
}

void wd_markers_set_anchor(uint64_t anchor) {
    if (anchor != g_markers_anchor) {
        g_markers_anchor = anchor;
        if (g_markers_found) g_markers_found = 0;
    }
}

int wd_markers_discover(void) {
    uint64_t magic_addr = 0, data = 0;
    uint32_t size = 0, handle = 0;
    if (!markers_resolve_table(&magic_addr, &data, &size, &handle)) {
        const wd_profile *profile = wd_profile_current();
        wd_log_line("markers: live handle not resolved (anchor=0x%llx handle_offset=%lld image_base=0x%llx ds_maps_ptr=0x%llx)",
                    (unsigned long long)g_markers_anchor,
                    (long long)profile->marker_handle_offset,
                    (unsigned long long)wd_profile_image_base(),
                    (unsigned long long)(wd_profile_image_base() + profile->marker_ds_maps_ptr_rva));
        return 0;
    }
    g_markers_found = 1;
    g_last_magic_addr = magic_addr;
    g_last_handle = handle;
    wd_log_line("markers table: handle=%u magic=0x%llx data=0x%llx size=0x%x",
                (unsigned)handle, (unsigned long long)magic_addr,
                (unsigned long long)data, size);
    return 1;
}

int wd_markers_found(void) { return g_markers_found; }

void wd_markers_mark_invalid(void) {
    g_markers_found = 0;
    (void)g_last_magic_addr;
    (void)g_last_handle;
}
