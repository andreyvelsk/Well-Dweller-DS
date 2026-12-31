#include "common.h"
#include "game/profile.h"
#include "platform/log.h"
#include "platform/mem.h"
#include "platform/sha256.h"

static const wd_profile *g_profile = &WD_PROFILES[0];
static int g_profile_exact = 0;
static uint64_t g_image_base = 0;
static uint64_t g_player_x_addr = 0;
static uint64_t g_player_y_addr = 0;
static char g_exe_sha256[65];
static uint8_t g_exe_sha256_raw[32];
static uint64_t g_exe_size = 0;
static int g_exe_fingerprint_ok = 0;
static uint32_t g_map_len = 0;
static uint32_t g_map_cols = 0;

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

void wd_profile_select(void) {
    compute_main_exe_fingerprint();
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

    g_image_base = (uint64_t)(uintptr_t)GetModuleHandleA(NULL);
    if (g_profile->player_base == WD_PLAYER_BASE_IMAGE) {
        g_player_x_addr = g_image_base + g_profile->player_x;
        g_player_y_addr = g_image_base + g_profile->player_y;
    } else {
        g_player_x_addr = g_profile->player_x;
        g_player_y_addr = g_profile->player_y;
    }
    g_map_len = g_profile->map_len;
    g_map_cols = g_profile->map_columns;

    wd_log_line("profile: %s (%s), exe size=%llu sha256=%s", g_profile->id,
                exact ? "exact match" : "fallback",
                (unsigned long long)g_exe_size,
                g_exe_fingerprint_ok ? g_exe_sha256 : "unavailable");
    if (!exact) {
        wd_log_line("no exact profile match for this executable; using fallback '%s'",
                    g_profile->id);
    }
}

const wd_profile *wd_profile_current(void) { return g_profile; }
uint64_t wd_profile_image_base(void) { return g_image_base; }
int wd_profile_is_exact(void) { return g_profile_exact; }
const char *wd_profile_exe_sha256(void) { return g_exe_sha256; }
uint64_t wd_profile_exe_size(void) { return g_exe_size; }
int wd_profile_has_fingerprint(void) { return g_exe_fingerprint_ok; }
uint64_t wd_player_x_address(void) { return g_player_x_addr; }
uint64_t wd_player_y_address(void) { return g_player_y_addr; }
uint32_t wd_map_length(void) { return g_map_len; }
uint32_t wd_map_columns(void) { return g_map_cols; }
