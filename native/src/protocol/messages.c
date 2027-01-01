#include "common.h"
#include "protocol/messages.h"
#include "game/globals.h"
#include "game/map.h"
#include "game/markers.h"
#include "game/player.h"
#include "game/profile.h"
#include "game/rvalue.h"
#include "platform/log.h"
#include "platform/mem.h"
#include "platform/net.h"
#include "platform/time_util.h"
#include "protocol/json.h"

static int g_hello_force = 1;
static unsigned g_last_hello_key = 0xFFFFFFFFU;
static int g_markers_sent = 0;
static int g_markers_rev = 0;
static char g_markers_last_items[65536];

void wd_msg_on_connected(void) {
    g_hello_force = 1;
    g_last_hello_key = 0xFFFFFFFFU;
    g_markers_sent = 0;
}

void wd_msg_force_hello(void) {
    g_hello_force = 1;
}

void wd_msg_mark_markers_unsent(void) {
    g_markers_sent = 0;
}

static int send_hello_line(const wd_backend *b) {
    const wd_profile *profile = wd_profile_current();
    char buf[2048];
    int n = _snprintf(
        buf, sizeof(buf),
        "{\"type\":\"hello\",\"dll\":\"%s\",\"protocol\":%d,"
        "\"profile\":\"%s\",\"profile_name\":\"%s\","
        "\"game_version\":\"%s\",\"game_build\":\"%s\","
        "\"profile_source\":\"%s\",\"profile_match\":%s,"
        "\"exe_sha256\":\"%s\",\"exe_size\":%llu,"
        "\"status\":\"%s\","
        "\"capabilities\":{\"state\":%s,\"map\":%s,\"markers\":%s,\"commands\":%s}}\n",
        WD_DLL_VERSION, WD_PROTOCOL_VERSION,
        profile->id, profile->display_name,
        profile->game_version, profile->game_build,
        wd_profile_is_exact() ? "exact" : "fallback",
        wd_profile_is_exact() ? "true" : "false",
        wd_profile_has_fingerprint() ? wd_profile_exe_sha256() : "",
        (unsigned long long)wd_profile_exe_size(),
        wd_backend_status(b),
        b->anchor_found ? "true" : "false",
        wd_map_scanned() ? "true" : "false",
        wd_markers_found() ? "true" : "false",
        (profile->fast_travel_enabled && profile->markers_enabled) ? "true" : "false");
    if (n <= 0 || n >= (int)sizeof(buf)) return 0;
    return wd_net_send(buf, (size_t)n);
}

static unsigned hello_key(const wd_backend *b) {
    unsigned key = 0;
    if (b->anchor_found) key |= 1U;
    if (b->game_ready) key |= 2U;
    if (wd_map_scanned()) key |= 4U;
    if (wd_markers_found()) key |= 8U;
    return key;
}

int wd_msg_maybe_hello(const wd_backend *b) {
    unsigned key = hello_key(b);
    if (!g_hello_force && key == g_last_hello_key) return 1;
    if (!send_hello_line(b)) return 0;
    g_last_hello_key = key;
    g_hello_force = 0;
    return 1;
}

int wd_msg_send_map(void) {
    uint32_t len = wd_map_length();
    const uint8_t *data = wd_map_data();
    size_t cap = (size_t)len + 8192;
    char *buf = (char *)malloc(cap);
    if (!buf) return 0;
    int n = _snprintf(buf, cap,
                      "{\"type\":\"map\",\"map\":{\"len\":%u,\"cols\":%u,\"rev\":%d,\"nz\":%d,"
                      "\"hash\":\"%016llx\",\"desc\":\"0x%llx\",\"slots\":[",
                      len, wd_map_columns(), wd_map_rev(), wd_map_nz(),
                      (unsigned long long)wd_fnv1a64(data, len),
                      (unsigned long long)wd_map_desc());
    if (n < 0 || (size_t)n >= cap - 32) {
        free(buf);
        return 0;
    }
    uint64_t slots[64];
    int nslots = wd_map_slots(slots, 64);
    for (int i = 0; i < nslots; i++) {
        int k = _snprintf(buf + n, cap - (size_t)n, "%s\"0x%llx\"", i ? "," : "",
                          (unsigned long long)slots[i]);
        if (k < 0 || (size_t)n + (size_t)k >= cap - 32) {
            free(buf);
            return 0;
        }
        n += k;
    }
    int k = _snprintf(buf + n, cap - (size_t)n, "],\"mask\":\"");
    if (k < 0 || (size_t)n + (size_t)k + (size_t)len + 8 >= cap) {
        free(buf);
        return 0;
    }
    n += k;
    memcpy(buf + n, data, len);
    n += (int)len;
    memcpy(buf + n, "\"}}\n", 4);
    n += 4;
    buf[n] = 0;
    int ok = wd_net_send(buf, (size_t)n);
    free(buf);
    return ok;
}

int wd_msg_send_state(uint64_t anchor) {
    const wd_profile *profile = wd_profile_current();
    char px[64], py[64], ox[64], oy[64], gt[64], cur[64], zx[64], zy[64], mpx[64], mpy[64];
    double raw_x = 0, raw_y = 0, orig_x = 0, orig_y = 0, gtime = 0, curr = 0, zoom_x = 0, zoom_y = 0;
    int have_rx = 0, have_ry = 0, have_ox = 0, have_oy = 0, have_gt = 0, have_cur = 0;
    int have_zx = 0, have_zy = 0;
    char room[80];
    int have_room = 0;

    if (wd_player_read_raw(&raw_x, &raw_y)) {
        have_rx = 1;
        have_ry = 1;
    }
    uint8_t blk[4096];
    if (wd_globals_read_block(anchor, blk, sizeof(blk))) {
        have_cur = wd_parse_double(blk + wd_globals_block_offset(profile->globals_currency_offset), &curr);
        have_gt = wd_parse_double(blk + wd_globals_block_offset(profile->globals_gametime_offset), &gtime);
        have_room = wd_parse_rv_str(blk + wd_globals_block_offset(profile->globals_saved_room_offset),
                                    room, sizeof(room));
        have_oy = wd_parse_double(blk + wd_globals_block_offset(profile->globals_origin_y_offset), &orig_y);
        have_ox = wd_parse_double(blk + wd_globals_block_offset(profile->globals_origin_x_offset), &orig_x);
        have_zy = wd_parse_double(blk + wd_globals_block_offset(profile->globals_clamped_y_offset), &zoom_y);
        have_zx = wd_parse_double(blk + wd_globals_block_offset(profile->globals_clamped_x_offset), &zoom_x);
    }

    double out_x = 0, out_y = 0;
    int have_player = 0;
    if (have_rx && have_ry) {
        have_player = wd_player_filter(raw_x, raw_y, have_ox && have_oy, orig_x, orig_y, &out_x, &out_y);
    } else if (wd_player_filter_last(&out_x, &out_y)) {
        have_player = 1;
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
        int okx = wd_fmt_double(mpx, sizeof(mpx), map_x);
        int oky = wd_fmt_double(mpy, sizeof(mpy), map_y);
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

    wd_json_double_or_null(px, sizeof(px), have_player, out_x);
    wd_json_double_or_null(py, sizeof(py), have_player, out_y);
    wd_json_double_or_null(ox, sizeof(ox), have_ox, orig_x);
    wd_json_double_or_null(oy, sizeof(oy), have_oy, orig_y);
    wd_json_double_or_null(gt, sizeof(gt), have_gt, gtime);
    wd_json_double_or_null(cur, sizeof(cur), have_cur, curr);
    wd_json_double_or_null(zx, sizeof(zx), have_zx, zoom_x);
    wd_json_double_or_null(zy, sizeof(zy), have_zy, zoom_y);

    char raw_x_s[64], raw_y_s[64];
    wd_json_double_or_null(raw_x_s, sizeof(raw_x_s), have_rx, raw_x);
    wd_json_double_or_null(raw_y_s, sizeof(raw_y_s), have_ry, raw_y);

    uint64_t ms = wd_unix_ms();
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
        map_pos_s, zx, zy, cell_s, gt, cur, wd_map_rev());
    if (n < 0 || n >= (int)sizeof(buf)) return 0;
    return wd_net_send(buf, (size_t)n);
}

/* returns 1 ok (sent if changed), 0 socket failure, -1 table invalid */
int wd_msg_send_travel_result(int ok, const char *room, const char *error) {
    char room_esc[512];
    if (!wd_json_escape(room_esc, sizeof(room_esc), room ? room : "")) return 0;
    char buf[1024];
    int n;
    if (ok) {
        n = _snprintf(buf, sizeof(buf),
                      "{\"type\":\"travel_result\",\"ok\":true,\"room\":\"%s\"}\n",
                      room_esc);
    } else {
        char err_esc[128];
        const char *err = (error && error[0]) ? error : "error";
        if (!wd_json_escape(err_esc, sizeof(err_esc), err)) return 0;
        n = _snprintf(buf, sizeof(buf),
                      "{\"type\":\"travel_result\",\"ok\":false,\"room\":\"%s\",\"error\":\"%s\"}\n",
                      room_esc, err_esc);
    }
    if (n <= 0 || n >= (int)sizeof(buf)) return 0;
    return wd_net_send(buf, (size_t)n);
}

/* returns 1 ok (sent if changed), 0 socket failure, -1 table invalid */
int wd_msg_poll_markers(void) {
    static wd_marker_info items[256];
    int nitems = 0;
    if (!wd_markers_read(items, 256, &nitems)) return -1;

    static char arr[65536];
    size_t pos = 0;
    arr[0] = 0;
    if (!wd_app_fmt(arr, sizeof(arr), &pos, "[")) return -1;
    for (int i = 0; i < nitems; i++) {
        wd_marker_info *m = &items[i];
        char xs[64], ys[64], xzs[64], yzs[64], iis[64];
        if (!wd_fmt_double(xs, sizeof(xs), m->x) || !wd_fmt_double(ys, sizeof(ys), m->y) ||
            !wd_fmt_double(xzs, sizeof(xzs), m->x_zoom) ||
            !wd_fmt_double(yzs, sizeof(yzs), m->y_zoom)) continue;
        if (m->has_image_index) wd_fmt_double(iis, sizeof(iis), m->image_index);
        else strcpy(iis, "0");
        if (!wd_app_fmt(arr, sizeof(arr), &pos,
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
    if (!wd_app_fmt(arr, sizeof(arr), &pos, "]")) return -1;

    int content_changed = (g_markers_rev == 0) || strcmp(arr, g_markers_last_items) != 0;
    if (!g_markers_sent || content_changed) {
        if (content_changed) {
            strcpy(g_markers_last_items, arr);
            g_markers_rev++;
            wd_log_line("markers changed: rev=%d count=%d", g_markers_rev, nitems);
        }
        g_markers_sent = 1;
        static char line[70000];
        size_t lp = 0;
        if (!wd_app_fmt(line, sizeof(line), &lp,
                        "{\"type\":\"markers\",\"rev\":%d,\"count\":%d,\"items\":%s}\n",
                        g_markers_rev, nitems, arr)) return -1;
        if (!wd_net_send(line, lp)) return 0;
    }
    return 1;
}
