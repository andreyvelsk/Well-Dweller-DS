#include "common.h"
#include "support/stubs.h"
#include "platform/log.h"
#include "platform/mem.h"
#include "platform/net.h"
#include "platform/scan.h"
#include "platform/time_util.h"
#include "game/profile.h"

static uint8_t g_mem[TEST_MEM_SIZE];
static size_t g_alloc_off = 0;

void test_mem_reset(void) {
    memset(g_mem, 0, sizeof(g_mem));
    g_alloc_off = 0;
}

uint8_t *test_mem_at(uint64_t addr, size_t len) {
    if (addr < TEST_MEM_BASE) return NULL;
    if (addr - TEST_MEM_BASE >= TEST_MEM_SIZE) return NULL;
    if (len > TEST_MEM_SIZE - (size_t)(addr - TEST_MEM_BASE)) return NULL;
    return g_mem + (size_t)(addr - TEST_MEM_BASE);
}

uint64_t test_mem_alloc(size_t size, size_t align) {
    if (align == 0) align = 1;
    size_t off = (g_alloc_off + align - 1) & ~(align - 1);
    if (off + size > TEST_MEM_SIZE) return 0;
    g_alloc_off = off + size;
    return TEST_MEM_BASE + (uint64_t)off;
}

void test_mem_write(uint64_t addr, const void *src, size_t len) {
    uint8_t *dst = test_mem_at(addr, len);
    if (!dst) return;
    memcpy(dst, src, len);
}

void test_mem_write_u32(uint64_t addr, uint32_t value) {
    test_mem_write(addr, &value, sizeof(value));
}

void test_mem_write_u64(uint64_t addr, uint64_t value) {
    test_mem_write(addr, &value, sizeof(value));
}

void test_mem_write_double(uint64_t addr, double value) {
    test_mem_write(addr, &value, sizeof(value));
}

int wd_ptr_ok(uint64_t p) {
    return p >= WD_PTR_MIN && p < WD_SCAN_MAX;
}

int wd_range_readable(uint64_t addr, size_t n) {
    if (n == 0) return 1;
    return test_mem_at(addr, n) != NULL;
}

int wd_range_writable(uint64_t addr, size_t n) {
    if (n == 0) return 1;
    return test_mem_at(addr, n) != NULL;
}

int wd_rpm(uint64_t addr, void *buf, size_t n) {
    const uint8_t *src = test_mem_at(addr, n);
    if (!src) return 0;
    memcpy(buf, src, n);
    return 1;
}

int wd_wpm(uint64_t addr, const void *buf, size_t n) {
    uint8_t *dst = test_mem_at(addr, n);
    if (!dst) return 0;
    memcpy(dst, buf, n);
    return 1;
}

int wd_u32_increment(uint64_t addr) {
    uint32_t v = 0;
    if (!wd_rpm(addr, &v, 4)) return 0;
    v++;
    return wd_wpm(addr, &v, 4);
}

int wd_read_u32(uint64_t addr, uint32_t *out) {
    return wd_rpm(addr, out, sizeof(*out));
}

int wd_parse_double(const uint8_t *p, double *out) {
    double v;
    memcpy(&v, p, sizeof(v));
    if (!(v == v) || v > 1e300 || v < -1e300) return 0;
    *out = v;
    return 1;
}

static void scan_fake(const uint8_t *pat, size_t plen, uint64_t start_addr,
                      uint64_t max_addr, wd_scan_cb cb, void *ctx) {
    if (!pat || plen == 0) return;
    uint64_t end = max_addr ? max_addr : (TEST_MEM_BASE + TEST_MEM_SIZE);
    uint64_t begin = start_addr ? start_addr : 0x10000ULL;
    if (begin < TEST_MEM_BASE) begin = TEST_MEM_BASE;
    if (end > TEST_MEM_BASE + TEST_MEM_SIZE) end = TEST_MEM_BASE + TEST_MEM_SIZE;
    if (begin >= end) return;
    size_t b = (size_t)(begin - TEST_MEM_BASE);
    size_t e = (size_t)(end - TEST_MEM_BASE);
    for (size_t i = b; i + plen <= e; i++) {
        if (g_mem[i] == pat[0] && memcmp(g_mem + i, pat, plen) == 0) {
            cb(TEST_MEM_BASE + i, g_mem + i, 0, ctx);
        }
    }
}

void wd_scan_range(const uint8_t *pat, size_t plen, uint64_t start_addr,
                   uint64_t max_addr, wd_scan_cb cb, void *ctx) {
    scan_fake(pat, plen, start_addr ? start_addr : 0x10000ULL, max_addr, cb, ctx);
}

void wd_scan_memory(const uint8_t *pat, size_t plen, uint64_t max_addr,
                    wd_scan_cb cb, void *ctx) {
    scan_fake(pat, plen, 0x10000ULL, max_addr, cb, ctx);
}

static char g_last_log[1024];
static char g_net_buf[131072];
static size_t g_net_len = 0;
static int g_net_count = 0;
static int g_net_fail = 0;

void wd_log_init(HMODULE self) {
    (void)self;
}

void wd_log_line(const char *fmt, ...) {
    va_list ap;
    va_start(ap, fmt);
    vsnprintf(g_last_log, sizeof(g_last_log), fmt, ap);
    va_end(ap);
}

const char *test_last_log(void) {
    return g_last_log;
}

int wd_net_startup(void) { return 1; }
int wd_net_active(void) { return 0; }
int wd_net_connect(uint16_t port) { (void)port; return 0; }
int wd_net_alive(void) { return 0; }
void wd_net_close(void) {}

int wd_net_send(const char *data, size_t len) {
    if (g_net_fail) {
        g_net_fail = 0;
        return 0;
    }
    if (len >= sizeof(g_net_buf)) len = sizeof(g_net_buf) - 1;
    memcpy(g_net_buf, data, len);
    g_net_buf[len] = 0;
    g_net_len = len;
    g_net_count++;
    return 1;
}

void test_net_reset(void) {
    g_net_buf[0] = 0;
    g_net_len = 0;
    g_net_count = 0;
    g_net_fail = 0;
}

const char *test_net_last(void) {
    return g_net_buf;
}

size_t test_net_len(void) {
    return g_net_len;
}

int test_net_count(void) {
    return g_net_count;
}

void test_net_fail_next(int fail) {
    g_net_fail = fail;
}

uint64_t wd_unix_ms(void) {
    return 1700000000123ULL;
}

static const char TEST_SHA[] =
    "aaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaa";

static uint64_t g_image_base = 0;

static wd_profile g_profile = {
    .id = "test-profile",
    .display_name = "Test Profile",
    .game_version = "1.0",
    .game_build = "test-build",
    .has_exe_sha256 = 1,
    .exe_sha256 = {0},
    .exe_size = 12345ULL,
    .is_default = 1,
    .player_base = WD_PLAYER_BASE_ABSOLUTE,
    .player_x = 0,
    .player_y = 0,
    .globals_sig_offset = 0,
    .globals_sig_value = 0x0200000200000041ULL,
    .globals_check_count = 4,
    .globals_checks = {
        {16, 0x0200000100000002ULL},
        {32, 0x0200000200000040ULL},
        {96, 0x020000020000003fULL},
        {144, 0x020000020000003eULL},
    },
    .globals_anchor_blob_len = 152,
    .globals_read_start = -496,
    .globals_read_length = 640,
    .globals_currency_offset = -496,
    .globals_gametime_offset = -64,
    .globals_saved_room_offset = -16,
    .globals_origin_y_offset = 64,
    .globals_origin_x_offset = 80,
    .globals_clamped_y_offset = 112,
    .globals_clamped_x_offset = 128,
    .map_len = 16,
    .map_columns = 4,
    .map_fast_scan_limit = 0x60000000ULL,
    .map_allow_full_scan = 0,
    .markers_enabled = 1,
    .marker_table_magic = 0xdeadc0deU,
    .marker_handle_offset = 96,
    .marker_ds_maps_ptr_rva = 0,
    .marker_data_offset = 40,
    .marker_min_table_size = 64,
    .marker_max_table_size = 256,
    .marker_size_alignment = 16,
    .marker_max_entries = 4,
    .fid_wave = 0x18b3f,
    .fid_xpos = 0x18b46,
    .fid_xpos_zoom = 0x18b47,
    .fid_ypos = 0x18b48,
    .fid_ypos_zoom = 0x18b49,
    .fid_room = 0x18b0a,
    .fid_sprite_zoom = 0x18b12,
    .fid_destroy = 0x18ad4,
    .fid_key = 0x18af5,
    .fid_sprite = 0x19796,
    .fid_animate = 0x18aba,
    .fid_animate_small = 0x18abb,
    .fid_image_index = 0x18af3,
    .fast_travel_enabled = 1,
    .ft_cinstance_vtable_rva = 0x3914410ULL,
    .ft_tel_room_var_rva = 0x4265780ULL,
    .ft_load_text_var_rva = 0x4264f50ULL,
    .ft_alarm_offset = 0x130,
    .ft_alarm_index = 1,
    .ft_alarm_value = 2,
    .ft_scan_limit = 0x60000000ULL,
    .ft_hash_ptr_offset = 8,
    .ft_hash_mask_offset = 8,
    .ft_hash_entries_offset = 16,
    .ft_hash_max_entries = 4096,
};

const wd_profile *test_profile(void) { return &g_profile; }
wd_profile *test_profile_mut(void) { return &g_profile; }

void test_profile_set_player(uint64_t x_addr, uint64_t y_addr) {
    g_profile.player_x = x_addr;
    g_profile.player_y = y_addr;
}

void test_profile_set_image_base(uint64_t base) {
    g_image_base = base;
}

void wd_profile_select(void) {}
const wd_profile *wd_profile_current(void) { return &g_profile; }
uint64_t wd_profile_image_base(void) { return g_image_base; }
int wd_profile_is_exact(void) { return 1; }
const char *wd_profile_exe_sha256(void) { return TEST_SHA; }
uint64_t wd_profile_exe_size(void) { return g_profile.exe_size; }
int wd_profile_has_fingerprint(void) { return 1; }
uint64_t wd_player_x_address(void) { return g_profile.player_x; }
uint64_t wd_player_y_address(void) { return g_profile.player_y; }
uint32_t wd_map_length(void) { return g_profile.map_len; }
uint32_t wd_map_columns(void) { return g_profile.map_columns; }
