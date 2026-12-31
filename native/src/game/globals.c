#include "common.h"
#include "game/globals.h"
#include "game/player.h"
#include "game/profile.h"
#include "game/rvalue.h"
#include "platform/mem.h"
#include "platform/scan.h"

void wd_globals_anchor_cb(uint64_t addr, const uint8_t *hit, size_t before, void *ctx) {
    (void)hit;
    (void)before;
    wd_anchor_ctx *ac = (wd_anchor_ctx *)ctx;
    if (ac->found) return;
    const wd_profile *profile = wd_profile_current();
    uint64_t anchor = addr - (uint64_t)profile->globals_sig_offset;
    uint32_t blob_len = profile->globals_anchor_blob_len;
    if (blob_len == 0 || blob_len > WD_PROFILE_MAX_ANCHOR_BLOB) return;
    uint8_t blob[WD_PROFILE_MAX_ANCHOR_BLOB];
    if (!wd_rpm(anchor, blob, blob_len)) return;
    uint64_t sig;
    memcpy(&sig, blob + profile->globals_sig_offset, 8);
    if (sig != profile->globals_sig_value) return;
    for (int i = 0; i < profile->globals_check_count; i++) {
        uint64_t off = (uint64_t)profile->globals_checks[i].offset;
        if (off + 8 > blob_len) return;
        uint64_t v;
        memcpy(&v, blob + off, 8);
        if (v != profile->globals_checks[i].value) return;
    }
    ac->addr = anchor;
    ac->found = 1;
}

uint64_t wd_globals_locate_low(void) {
    const wd_profile *profile = wd_profile_current();
    uint8_t pat[8];
    uint64_t sig = profile->globals_sig_value;
    memcpy(pat, &sig, 8);
    wd_anchor_ctx ac = {0, 0};
    wd_scan_memory(pat, 8, profile->map_fast_scan_limit, wd_globals_anchor_cb, &ac);
    return ac.found ? ac.addr : 0;
}

uint64_t wd_globals_block_offset(int64_t rel_offset) {
    return (uint64_t)(rel_offset - wd_profile_current()->globals_read_start);
}

int wd_globals_read_block(uint64_t anchor, uint8_t *blk, size_t cap) {
    const wd_profile *profile = wd_profile_current();
    uint32_t len = profile->globals_read_length;
    if (len == 0 || len > cap) return 0;
    uint64_t addr = anchor + (uint64_t)profile->globals_read_start;
    return wd_rpm(addr, blk, len);
}

int wd_globals_state_ready(uint64_t anchor, char *room_out, size_t roomsz) {
    const wd_profile *profile = wd_profile_current();
    uint8_t blk[4096];
    double rx, ry, gt, ox, oy, zx, zy;
    if (!wd_globals_read_block(anchor, blk, sizeof(blk))) return 0;
    /* A new game has no saved_room snapshot until the first save/load;
     * require gametime > 0 so the intro/tutorial (gametime == 0) is not
     * scanned as live gameplay, and treat saved_room as optional. */
    if (!wd_parse_double(blk + wd_globals_block_offset(profile->globals_gametime_offset), &gt) ||
        !(gt > 0.0) || gt > 1e12) return 0;
    if (!wd_parse_double(blk + wd_globals_block_offset(profile->globals_origin_y_offset), &oy) ||
        !wd_parse_double(blk + wd_globals_block_offset(profile->globals_origin_x_offset), &ox)) return 0;
    if (!(oy > -1e7 && oy < 1e7 && ox > -1e7 && ox < 1e7)) return 0;
    if (wd_parse_double(blk + wd_globals_block_offset(profile->globals_clamped_y_offset), &zy) &&
        wd_parse_double(blk + wd_globals_block_offset(profile->globals_clamped_x_offset), &zx) &&
        zy > -1e7 && zy < 1e7 && zx > -1e7 && zx < 1e7) {
        wd_player_resolve_from_globals(ox, oy, zx, zy);
    }
    if (!wd_player_read_raw(&rx, &ry)) return 0;
    if (!(rx > -1e7 && rx < 1e7 && ry > -1e7 && ry < 1e7)) return 0;
    if (fabs(rx) < 1e-6 && fabs(ry) < 1e-6) return 0;
    if (roomsz) room_out[0] = 0;
    if (roomsz && !wd_parse_rv_str(blk + wd_globals_block_offset(profile->globals_saved_room_offset),
                                    room_out, roomsz)) {
        room_out[0] = 0;
    }
    return 1;
}
