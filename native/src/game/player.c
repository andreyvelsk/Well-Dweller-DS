#include "common.h"
#include "game/player.h"
#include "game/profile.h"
#include "platform/log.h"
#include "platform/mem.h"
#include "platform/scan.h"

static uint64_t g_dyn_x_addr = 0;
static uint64_t g_dyn_y_addr = 0;
static int g_pf_have = 0;
static int g_pf_origin_valid = 0;
static double g_pf_last_x, g_pf_last_y;
static double g_pf_ox, g_pf_oy;

static int player_read_at(uint64_t x_addr, uint64_t y_addr,
                          double *rx, double *ry) {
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

int wd_player_read_raw(double *rx, double *ry) {
    uint64_t x_addr = g_dyn_x_addr ? g_dyn_x_addr : wd_player_x_address();
    uint64_t y_addr = g_dyn_y_addr ? g_dyn_y_addr : wd_player_y_address();
    return player_read_at(x_addr, y_addr, rx, ry);
}

void wd_player_reset_resolution(void) {
    g_dyn_x_addr = 0;
    g_dyn_y_addr = 0;
}

typedef struct {
    double target_x;
    double target_y;
    double tol_x;
    double tol_y;
    int use_y;
    uint64_t x_addr;
    uint64_t y_addr;
    int found;
} wd_player_scan_ctx;

static void player_scan_cb(uint64_t addr, const uint8_t *hit, size_t before,
                           void *vctx) {
    (void)hit;
    (void)before;
    wd_player_scan_ctx *ctx = (wd_player_scan_ctx *)vctx;
    if (ctx->found) return;
    uint64_t x_addr, y_addr;
    if (ctx->use_y) {
        if (addr < 20) return;
        y_addr = addr - 4;
        x_addr = y_addr - 16;
    } else {
        if (addr < 4) return;
        x_addr = addr - 4;
        y_addr = x_addr + 16;
    }
    if ((x_addr & 7ULL) || (y_addr & 7ULL)) return;
    uint8_t xb[8], yb[8];
    double vx, vy;
    if (!wd_rpm(x_addr, xb, sizeof(xb)) || !wd_rpm(y_addr, yb, sizeof(yb))) return;
    if (!wd_parse_double(xb, &vx) || !wd_parse_double(yb, &vy)) return;
    if (fabs(vx - ctx->target_x) <= ctx->tol_x &&
        fabs(vy - ctx->target_y) <= ctx->tol_y) {
        ctx->x_addr = x_addr;
        ctx->y_addr = y_addr;
        ctx->found = 1;
    }
}

int wd_player_resolve_from_globals(double origin_x, double origin_y,
                                   double clamped_x, double clamped_y) {
    double target_x = (clamped_x - origin_x) * 2560.0;
    double target_y = (clamped_y - origin_y) * 1440.0;
    if (!(target_x == target_x) || !(target_y == target_y)) return 0;
    if (fabs(target_x) > 1e7 || fabs(target_y) > 1e7) return 0;
    double tol_x = 1e-9 * (fabs(target_x) > 1.0 ? fabs(target_x) : 1.0);
    double tol_y = 1e-9 * (fabs(target_y) > 1.0 ? fabs(target_y) : 1.0);

    uint64_t cur_x = g_dyn_x_addr ? g_dyn_x_addr : wd_player_x_address();
    uint64_t cur_y = g_dyn_y_addr ? g_dyn_y_addr : wd_player_y_address();
    double vx = 0, vy = 0;
    if (player_read_at(cur_x, cur_y, &vx, &vy) &&
        fabs(vx - target_x) <= tol_x && fabs(vy - target_y) <= tol_y) {
        return 1;
    }

    /* The game's map marker is room_origin + player/(2560,1440); use it to
     * locate the live player double pair when the profile address is stale. */
    int use_y = fabs(target_y) >= fabs(target_x);
    double coord = use_y ? target_y : target_x;
    if (fabs(coord) < 1e-6) {
        use_y = !use_y;
        coord = use_y ? target_y : target_x;
    }
    if (fabs(coord) >= 1e-6) {
        const uint8_t *cb = (const uint8_t *)&coord;
        uint8_t pat[4];
        memcpy(pat, cb + 4, sizeof(pat));
        wd_player_scan_ctx ctx;
        memset(&ctx, 0, sizeof(ctx));
        ctx.target_x = target_x;
        ctx.target_y = target_y;
        ctx.tol_x = tol_x;
        ctx.tol_y = tol_y;
        ctx.use_y = use_y;
        wd_scan_memory(pat, sizeof(pat), wd_profile_current()->map_fast_scan_limit,
                       player_scan_cb, &ctx);
        if (ctx.found) {
            g_dyn_x_addr = ctx.x_addr;
            g_dyn_y_addr = ctx.y_addr;
            wd_log_line("player: resolved dynamically x=0x%llx y=0x%llx (profile 0x%llx/0x%llx)",
                        (unsigned long long)g_dyn_x_addr,
                        (unsigned long long)g_dyn_y_addr,
                        (unsigned long long)wd_player_x_address(),
                        (unsigned long long)wd_player_y_address());
            return 1;
        }
    }

    /* The marker can be clamped at map edges, so a leftover profile address
     * may still be the right one even when it does not match the marker. */
    if (player_read_at(wd_player_x_address(), wd_player_y_address(), &vx, &vy)) {
        return 1;
    }
    return 0;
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
