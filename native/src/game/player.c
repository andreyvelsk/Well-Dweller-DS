#include "common.h"
#include "game/player.h"
#include "game/profile.h"
#include "platform/mem.h"

static int g_pf_have = 0;
static int g_pf_origin_valid = 0;
static double g_pf_last_x, g_pf_last_y;
static double g_pf_ox, g_pf_oy;

int wd_player_read_raw(double *rx, double *ry) {
    uint64_t x_addr = wd_player_x_address();
    uint64_t y_addr = wd_player_y_address();
    if (!rx || !ry || !x_addr || !y_addr) return 0;
    if (y_addr == x_addr + 16) {
        uint8_t pbuf[24];
        if (!wd_rpm(x_addr, pbuf, sizeof(pbuf))) return 0;
        if (!wd_parse_double(pbuf, rx) || !wd_parse_double(pbuf + 16, ry)) return 0;
        return 1;
    }
    uint8_t xb[8], yb[8];
    if (!wd_rpm(x_addr, xb, sizeof(xb)) || !wd_rpm(y_addr, yb, sizeof(yb))) return 0;
    if (!wd_parse_double(xb, rx) || !wd_parse_double(yb, ry)) return 0;
    return 1;
}

int wd_player_filter(double x, double y, int have_origin, double ox, double oy,
                     double *out_x, double *out_y) {
    int zero_spike = (x == 0.0 && y == 0.0);
    int origin_changed = (g_pf_origin_valid && have_origin && (ox != g_pf_ox || oy != g_pf_oy));
    if (zero_spike && !origin_changed && g_pf_have) {
        *out_x = g_pf_last_x;
        *out_y = g_pf_last_y;
        return 1;
    }
    if (x != 0.0 || y != 0.0 || origin_changed || !g_pf_have) {
        g_pf_last_x = x;
        g_pf_last_y = y;
        g_pf_have = 1;
        if (have_origin) {
            g_pf_ox = ox;
            g_pf_oy = oy;
            g_pf_origin_valid = 1;
        }
        *out_x = x;
        *out_y = y;
        return 1;
    }
    if (g_pf_have) {
        *out_x = g_pf_last_x;
        *out_y = g_pf_last_y;
        return 1;
    }
    return 0;
}

int wd_player_filter_last(double *x, double *y) {
    if (!g_pf_have) return 0;
    *x = g_pf_last_x;
    *y = g_pf_last_y;
    return 1;
}
