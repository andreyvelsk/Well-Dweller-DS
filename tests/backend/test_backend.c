#include "common.h"
#include "support/stubs.h"
#include "protocol/json.h"
#include "protocol/messages.h"
#include "protocol/commands.h"
#include "platform/linebuf.h"
#include "platform/mem.h"
#include "app/backend.h"
#include "game/fast_travel.h"
#include "game/globals.h"
#include "game/map.h"
#include "game/markers.h"
#include "game/player.h"
#include "game/rvalue.h"

static int g_checks = 0;
static int g_failures = 0;

#define CK(cond) do { \
    g_checks++; \
    if (!(cond)) { \
        g_failures++; \
        fprintf(stderr, "  FAIL %s:%d: %s\n", __FILE__, __LINE__, #cond); \
    } \
} while (0)

#define CK_INT(actual, expected) do { \
    long long a_ = (long long)(actual); \
    long long e_ = (long long)(expected); \
    g_checks++; \
    if (a_ != e_) { \
        g_failures++; \
        fprintf(stderr, "  FAIL %s:%d: %s == %lld, expected %lld\n", \
                __FILE__, __LINE__, #actual, a_, e_); \
    } \
} while (0)

static void ck_str(const char *label, const char *actual, const char *expected) {
    g_checks++;
    if (!actual || strcmp(actual, expected) != 0) {
        g_failures++;
        fprintf(stderr, "  FAIL %s: got [%s], expected [%s]\n",
                label, actual ? actual : "(null)", expected);
    }
}

static void ck_contains(const char *label, const char *haystack, const char *needle) {
    g_checks++;
    if (!haystack || !strstr(haystack, needle)) {
        g_failures++;
        fprintf(stderr, "  FAIL %s: missing [%s] in [%s]\n",
                label, needle, haystack ? haystack : "(null)");
    }
}

static void ck_double(double actual, double expected) {
    g_checks++;
    if (fabs(actual - expected) > 1e-9) {
        g_failures++;
        fprintf(stderr, "  FAIL double: got %.17g, expected %.17g\n", actual, expected);
    }
}

static void put_desc(uint64_t desc, uint64_t chars, uint32_t rc, uint32_t len) {
    test_mem_write_u64(desc, chars);
    test_mem_write_u32(desc + 8, rc);
    test_mem_write_u32(desc + 12, len);
}

static uint64_t make_gm_string_len(const char *s, size_t len) {
    uint64_t chars = test_mem_alloc(len ? len : 1, 8);
    if (len) test_mem_write(chars, s, len);
    uint64_t desc = test_mem_alloc(16, 8);
    put_desc(desc, chars, 1, (uint32_t)len);
    return desc;
}

static uint64_t make_gm_string(const char *s) {
    return make_gm_string_len(s, strlen(s));
}

static uint64_t make_gm_string_len_flags(const char *s, size_t len, uint32_t flags) {
    uint64_t chars = test_mem_alloc(len ? len : 1, 8);
    if (len) test_mem_write(chars, s, len);
    uint64_t desc = test_mem_alloc(16, 8);
    put_desc(desc, chars, 1, flags | (uint32_t)len);
    return desc;
}

static void make_rv_string_at(uint64_t addr, const char *s) {
    uint64_t desc = make_gm_string(s);
    test_mem_write_u64(addr, desc);
    test_mem_write_u32(addr + 8, 0);
    test_mem_write_u32(addr + 12, 1);
}

static void make_rv_real_at(uint64_t addr, double v) {
    test_mem_write_double(addr, v);
    test_mem_write_u32(addr + 8, 0);
    test_mem_write_u32(addr + 12, 0);
}

static void make_rv_bool_at(uint64_t addr, int b) {
    test_mem_write_u64(addr, b ? 1ULL : 0ULL);
    test_mem_write_u32(addr + 8, 0);
    test_mem_write_u32(addr + 12, 13);
}

/* ------------------------------------------------------------------ JSON */

static void test_json(void) {
    char buf[64];

    CK_INT(wd_fmt_double(buf, sizeof(buf), 1.5), 1);
    ck_str("fmt 1.5", buf, "1.5");
    CK_INT(wd_fmt_double(buf, sizeof(buf), -12.25), 1);
    ck_str("fmt -12.25", buf, "-12.25");
    CK_INT(wd_fmt_double(buf, sizeof(buf), 0.0), 1);
    ck_str("fmt 0", buf, "0");
    CK_INT(wd_fmt_double(buf, sizeof(buf), NAN), 0);
    CK_INT(wd_fmt_double(buf, sizeof(buf), INFINITY), 0);
    CK_INT(wd_fmt_double(buf, sizeof(buf), -INFINITY), 0);
    CK_INT(wd_fmt_double(buf, sizeof(buf), 1e301), 0);
    CK_INT(wd_fmt_double(buf, sizeof(buf), -1e301), 0);

    wd_json_double_or_null(buf, sizeof(buf), 1, 2.5);
    ck_str("json 2.5", buf, "2.5");
    wd_json_double_or_null(buf, sizeof(buf), 0, 2.5);
    ck_str("json missing", buf, "null");
    wd_json_double_or_null(buf, sizeof(buf), 1, NAN);
    ck_str("json nan", buf, "null");
    wd_json_double_or_null(buf, sizeof(buf), 1, 1e301);
    ck_str("json huge", buf, "null");

    CK(wd_fnv1a64((const uint8_t *)"", 0) == 0xcbf29ce484222325ULL);
    CK(wd_fnv1a64((const uint8_t *)"a", 1) == 0xaf63dc4c8601ec8cULL);
    CK(wd_fnv1a64((const uint8_t *)"hello", 5) == 0xa430d84680aabd0bULL);
    CK(wd_fnv1a64((const uint8_t *)"012", 3) == 0x4e7b6a181d5dda58ULL);

    char out[32];
    size_t pos = 0;
    out[0] = 0;
    CK_INT(wd_app_fmt(out, sizeof(out), &pos, "%s=%d", "x", 42), 1);
    ck_str("app_fmt first", out, "x=42");
    CK_INT(pos, 4);
    CK_INT(wd_app_fmt(out, sizeof(out), &pos, ",%s", "y"), 1);
    ck_str("app_fmt second", out, "x=42,y");
    CK_INT(pos, 6);
    size_t before = pos;
    CK_INT(wd_app_fmt(out, sizeof(out), &pos, "%s",
                      ",1234567890123456789012345678901234567890"), 0);
    CK_INT(pos, before);
}

/* ---------------------------------------------------------------- RValue */

static void test_rvalue(void) {
    uint8_t rv[16];
    memset(rv, 0, sizeof(rv));
    uint64_t payload = 0;
    uint32_t kind = 0;
    uint64_t p = 0x1122334455667788ULL;
    uint32_t k = 0x01000005U;
    memcpy(rv, &p, 8);
    memcpy(rv + 12, &k, 4);
    CK_INT(wd_rv_kind(rv, &payload, &kind), 1);
    CK(payload == p);
    CK_INT(kind, 5);
    CK_INT(wd_rv_kind(rv, &payload, NULL), 1);

    test_mem_reset();
    uint64_t rvAddr = test_mem_alloc(16, 8);
    make_rv_string_at(rvAddr, "AN_04");
    const uint8_t *rvBytes = test_mem_at(rvAddr, 16);
    char out[32];
    CK_INT(wd_parse_rv_str(rvBytes, out, sizeof(out)), 1);
    ck_str("parse_rv_str", out, "AN_04");
    CK_INT(wd_rv_string_at(rvAddr, out, sizeof(out)), 1);
    ck_str("rv_string_at", out, "AN_04");

    // Bad t/f flags.
    uint64_t bad = test_mem_alloc(16, 8);
    uint64_t desc = make_gm_string("AB");
    test_mem_write_u64(bad, desc);
    test_mem_write_u32(bad + 8, 1);
    test_mem_write_u32(bad + 12, 1);
    CK_INT(wd_parse_rv_str(test_mem_at(bad, 16), out, sizeof(out)), 0);
    test_mem_write_u32(bad + 8, 0);
    test_mem_write_u32(bad + 12, 2);
    CK_INT(wd_parse_rv_str(test_mem_at(bad, 16), out, sizeof(out)), 0);

    // Invalid string pointer.
    uint64_t badPtr = test_mem_alloc(16, 8);
    test_mem_write_u64(badPtr, 0x10ULL);
    test_mem_write_u32(badPtr + 8, 0);
    test_mem_write_u32(badPtr + 12, 1);
    CK_INT(wd_parse_rv_str(test_mem_at(badPtr, 16), out, sizeof(out)), 0);

    // Zero / too-long descriptor lengths.
    uint64_t chars = test_mem_alloc(8, 8);
    test_mem_write(chars, "AB", 2);
    uint64_t zeroLenDesc = test_mem_alloc(16, 8);
    put_desc(zeroLenDesc, chars, 1, 0);
    uint64_t longLenDesc = test_mem_alloc(16, 8);
    put_desc(longLenDesc, chars, 1, 65);
    uint64_t rvZero = test_mem_alloc(16, 8);
    test_mem_write_u64(rvZero, zeroLenDesc);
    test_mem_write_u32(rvZero + 8, 0);
    test_mem_write_u32(rvZero + 12, 1);
    CK_INT(wd_parse_rv_str(test_mem_at(rvZero, 16), out, sizeof(out)), 0);
    uint64_t rvLong = test_mem_alloc(16, 8);
    test_mem_write_u64(rvLong, longLenDesc);
    test_mem_write_u32(rvLong + 8, 0);
    test_mem_write_u32(rvLong + 12, 1);
    CK_INT(wd_parse_rv_str(test_mem_at(rvLong, 16), out, sizeof(out)), 0);

    // Invalid characters truncate parse_rv_str but reject rv_string_at.
    uint64_t weirdChars = test_mem_alloc(8, 8);
    test_mem_write(weirdChars, "A\"B", 3);
    uint64_t weirdDesc = test_mem_alloc(16, 8);
    put_desc(weirdDesc, weirdChars, 1, 3);
    uint64_t rvWeird = test_mem_alloc(16, 8);
    test_mem_write_u64(rvWeird, weirdDesc);
    test_mem_write_u32(rvWeird + 8, 0);
    test_mem_write_u32(rvWeird + 12, 1);
    CK_INT(wd_parse_rv_str(test_mem_at(rvWeird, 16), out, sizeof(out)), 1);
    ck_str("parse truncates", out, "A");
    CK_INT(wd_rv_string_at(rvWeird, out, sizeof(out)), 0);

    uint64_t badChars = test_mem_alloc(8, 8);
    test_mem_write(badChars, "\"B", 2);
    uint64_t badCharsDesc = test_mem_alloc(16, 8);
    put_desc(badCharsDesc, badChars, 1, 2);
    uint64_t rvBadChars = test_mem_alloc(16, 8);
    test_mem_write_u64(rvBadChars, badCharsDesc);
    test_mem_write_u32(rvBadChars + 8, 0);
    test_mem_write_u32(rvBadChars + 12, 1);
    CK_INT(wd_parse_rv_str(test_mem_at(rvBadChars, 16), out, sizeof(out)), 0);

    // rv_string_at rejects wrong kind, empty length and len >= 128.
    uint64_t wrongKind = test_mem_alloc(16, 8);
    test_mem_write_u64(wrongKind, desc);
    test_mem_write_u32(wrongKind + 8, 0);
    test_mem_write_u32(wrongKind + 12, 0);
    CK_INT(wd_rv_string_at(wrongKind, out, sizeof(out)), 0);
    uint64_t emptyDesc = make_gm_string_len("", 0);
    uint64_t rvEmpty = test_mem_alloc(16, 8);
    test_mem_write_u64(rvEmpty, emptyDesc);
    test_mem_write_u32(rvEmpty + 8, 0);
    test_mem_write_u32(rvEmpty + 12, 1);
    CK_INT(wd_rv_string_at(rvEmpty, out, sizeof(out)), 0);
    uint64_t bigDesc = test_mem_alloc(16, 8);
    put_desc(bigDesc, chars, 1, 128);
    uint64_t rvBig = test_mem_alloc(16, 8);
    test_mem_write_u64(rvBig, bigDesc);
    test_mem_write_u32(rvBig + 8, 0);
    test_mem_write_u32(rvBig + 12, 1);
    CK_INT(wd_rv_string_at(rvBig, out, sizeof(out)), 0);

    // Static/const YYStrings set the top bit of the descriptor length; the
    // actual byte length is in the low 31 bits.
    uint64_t staticDesc = make_gm_string_len_flags("AD_31", 5, 0x80000000U);
    uint64_t rvStatic = test_mem_alloc(16, 8);
    test_mem_write_u64(rvStatic, staticDesc);
    test_mem_write_u32(rvStatic + 8, 0);
    test_mem_write_u32(rvStatic + 12, 1);
    CK_INT(wd_parse_rv_str(test_mem_at(rvStatic, 16), out, sizeof(out)), 1);
    ck_str("parse_rv_str static", out, "AD_31");
    CK_INT(wd_rv_string_at(rvStatic, out, sizeof(out)), 1);
    ck_str("rv_string_at static", out, "AD_31");
    uint64_t staticLongDesc = make_gm_string_len_flags("long", 4, 0x80000000U | 128U);
    uint64_t rvStaticLong = test_mem_alloc(16, 8);
    test_mem_write_u64(rvStaticLong, staticLongDesc);
    test_mem_write_u32(rvStaticLong + 8, 0);
    test_mem_write_u32(rvStaticLong + 12, 1);
    CK_INT(wd_rv_string_at(rvStaticLong, out, sizeof(out)), 0);

    // Real values.
    uint64_t realRv = test_mem_alloc(16, 8);
    make_rv_real_at(realRv, -12.5);
    double d = 0;
    CK_INT(wd_rv_real_at(realRv, &d), 1);
    ck_double(d, -12.5);
    test_mem_write_u32(realRv + 12, 1);
    CK_INT(wd_rv_real_at(realRv, &d), 0);
    make_rv_real_at(realRv, NAN);
    CK_INT(wd_rv_real_at(realRv, &d), 0);

    // Bool values: kind 13 payload, or kind 0 real.
    uint64_t boolRv = test_mem_alloc(16, 8);
    int b = 0;
    make_rv_bool_at(boolRv, 1);
    CK_INT(wd_rv_bool_at(boolRv, &b), 1);
    CK_INT(b, 1);
    make_rv_bool_at(boolRv, 0);
    CK_INT(wd_rv_bool_at(boolRv, &b), 1);
    CK_INT(b, 0);
    make_rv_real_at(boolRv, 2.5);
    CK_INT(wd_rv_bool_at(boolRv, &b), 1);
    CK_INT(b, 1);
    make_rv_real_at(boolRv, 0.0);
    CK_INT(wd_rv_bool_at(boolRv, &b), 1);
    CK_INT(b, 0);
    make_rv_real_at(boolRv, NAN);
    CK_INT(wd_rv_bool_at(boolRv, &b), 0);
    test_mem_write_u64(boolRv, 1);
    test_mem_write_u32(boolRv + 12, 7);
    CK_INT(wd_rv_bool_at(boolRv, &b), 0);
}

/* ---------------------------------------------------------------- Player */

static void test_player_read_raw(void) {
    test_mem_reset();
    uint64_t a = test_mem_alloc(24, 8);
    test_mem_write_double(a, 100.5);
    test_mem_write_double(a + 16, 200.25);
    test_profile_set_player(a, a + 16);
    double x = 0, y = 0;
    CK_INT(wd_player_read_raw(&x, &y), 1);
    ck_double(x, 100.5);
    ck_double(y, 200.25);

    uint64_t bx = test_mem_alloc(8, 8);
    uint64_t by = test_mem_alloc(8, 8);
    test_mem_write_double(bx, -7.5);
    test_mem_write_double(by, 8.25);
    test_profile_set_player(bx, by);
    CK_INT(wd_player_read_raw(&x, &y), 1);
    ck_double(x, -7.5);
    ck_double(y, 8.25);

    test_profile_set_player(0, 0);
    CK_INT(wd_player_read_raw(&x, &y), 0);
    test_profile_set_player(0, by);
    CK_INT(wd_player_read_raw(&x, &y), 0);

    test_profile_set_player(0x20000000ULL, 0x20000000ULL);
    CK_INT(wd_player_read_raw(&x, &y), 0);

    uint64_t nx = test_mem_alloc(8, 8);
    uint64_t ny = test_mem_alloc(8, 8);
    test_mem_write_double(nx, NAN);
    test_mem_write_double(ny, 1.0);
    test_profile_set_player(nx, ny);
    CK_INT(wd_player_read_raw(&x, &y), 0);
    CK_INT(wd_player_read_raw(NULL, &y), 0);
    CK_INT(wd_player_read_raw(&x, NULL), 0);
}

static void test_player_resolve_dynamic(void) {
    // Profile address is unmapped, but globals-derived coordinates locate the
    // live player double pair at a relocated address.
    test_mem_reset();
    wd_player_reset_resolution();
    test_profile_set_player(0, 0);
    double px = 2080.0;
    double py = 1941.9259033203125;
    uint64_t live = test_mem_alloc(24, 8);
    test_mem_write_double(live, px);
    test_mem_write_double(live + 16, py);
    double ox = 38.0, oy = 36.0;
    double zx = ox + px / 2560.0;
    double zy = oy + py / 1440.0;
    CK_INT(wd_player_resolve_from_globals(ox, oy, zx, zy), 1);
    double rx = 0, ry = 0;
    CK_INT(wd_player_read_raw(&rx, &ry), 1);
    ck_double(rx, px);
    ck_double(ry, py);

    // If the marker is clamped (does not match profile), the still-valid
    // profile address is kept as the fallback.
    wd_player_reset_resolution();
    test_mem_reset();
    uint64_t pxaddr = test_mem_alloc(24, 8);
    test_mem_write_double(pxaddr, 100.5);
    test_mem_write_double(pxaddr + 16, 200.25);
    test_profile_set_player(pxaddr, pxaddr + 16);
    CK_INT(wd_player_resolve_from_globals(10.0, 20.0, 15.0, 25.0), 1);
    CK_INT(wd_player_read_raw(&rx, &ry), 1);
    ck_double(rx, 100.5);
    ck_double(ry, 200.25);
    wd_player_reset_resolution();
    test_profile_set_player(0, 0);
}

static void test_player_filter(void) {
    double ox = 0, oy = 0;

    CK_INT(wd_player_filter(100, 200, 1, 10, 20, &ox, &oy), 1);
    ck_double(ox, 100);
    ck_double(oy, 200);

    // Zero spike with the same origin repeats the last good position.
    CK_INT(wd_player_filter(0, 0, 1, 10, 20, &ox, &oy), 1);
    ck_double(ox, 100);
    ck_double(oy, 200);

    // Zero spike with no origin info also repeats the last position.
    CK_INT(wd_player_filter(0, 0, 0, 0, 0, &ox, &oy), 1);
    ck_double(ox, 100);
    ck_double(oy, 200);

    // Origin change makes a zero pair valid (room transition).
    CK_INT(wd_player_filter(0, 0, 1, 50, 20, &ox, &oy), 1);
    ck_double(ox, 0);
    ck_double(oy, 0);

    double lx = 0, ly = 0;
    CK_INT(wd_player_filter_last(&lx, &ly), 1);
    ck_double(lx, 0);
    ck_double(ly, 0);

    CK_INT(wd_player_filter(12, 34, 0, 0, 0, &ox, &oy), 1);
    ck_double(ox, 12);
    ck_double(oy, 34);
    CK_INT(wd_player_filter(0, 0, 0, 0, 0, &ox, &oy), 1);
    ck_double(ox, 12);
    ck_double(oy, 34);
    CK_INT(wd_player_filter_last(&lx, &ly), 1);
    ck_double(lx, 12);
    ck_double(ly, 34);
}

/* --------------------------------------------------------------- Globals */

static void write_anchor_checks(uint64_t anchor) {
    const wd_profile *p = test_profile();
    test_mem_write_u64(anchor + (uint64_t)p->globals_sig_offset, p->globals_sig_value);
    for (int i = 0; i < p->globals_check_count; i++) {
        uint64_t off = (uint64_t)p->globals_checks[i].offset;
        test_mem_write_u64(anchor + off, p->globals_checks[i].value);
    }
}

static void test_globals_anchor(void) {
    test_mem_reset();
    uint64_t anchor = TEST_MEM_BASE + 0x1000;
    write_anchor_checks(anchor);

    uint64_t sig = test_profile()->globals_sig_value;
    uint64_t hitAddr = anchor + (uint64_t)test_profile()->globals_sig_offset;
    const uint8_t *hit = test_mem_at(hitAddr, 8);
    wd_anchor_ctx ac = {0, 0};
    wd_globals_anchor_cb(hitAddr, hit, 0, &ac);
    CK_INT(ac.found, 1);
    CK(ac.addr == anchor);

    // Once found, later callbacks are ignored.
    ac.addr = 777;
    wd_globals_anchor_cb(anchor + 64, test_mem_at(anchor + 64, 8), 0, &ac);
    CK(ac.found == 1 && ac.addr == 777);

    // A bad check value rejects the anchor.
    test_mem_reset();
    write_anchor_checks(anchor);
    test_mem_write_u64(anchor + 32, 0);
    ac.found = 0;
    ac.addr = 0;
    wd_globals_anchor_cb(anchor, test_mem_at(anchor, 8), 0, &ac);
    CK_INT(ac.found, 0);

    // Bad signature also rejects.
    test_mem_reset();
    write_anchor_checks(anchor);
    test_mem_write_u64(anchor, 123);
    ac.found = 0;
    wd_globals_anchor_cb(anchor, test_mem_at(anchor, 8), 0, &ac);
    CK_INT(ac.found, 0);

    // locate_low scans memory for the signature.
    test_mem_reset();
    uint64_t anchor2 = TEST_MEM_BASE + 0x20000;
    write_anchor_checks(anchor2);
    uint64_t found = wd_globals_locate_low();
    CK(found == anchor2);

    test_mem_reset();
    CK(wd_globals_locate_low() == 0);
    (void)sig;
}

static void test_globals_block_and_ready(void) {
    test_mem_reset();
    const wd_profile *p = test_profile();
    uint64_t anchor = TEST_MEM_BASE + 0x4000;

    CK(wd_globals_block_offset(p->globals_currency_offset) == 0);
    CK(wd_globals_block_offset(p->globals_gametime_offset) == 432);
    CK(wd_globals_block_offset(p->globals_saved_room_offset) == 480);
    CK(wd_globals_block_offset(p->globals_origin_x_offset) == 576);
    CK(wd_globals_block_offset(p->globals_clamped_x_offset) == 624);

    for (int i = 0; i < 640; i++) {
        uint8_t v = (uint8_t)(i & 0xff);
        test_mem_write(anchor + p->globals_read_start + i, &v, 1);
    }
    uint8_t out[640];
    memset(out, 0, sizeof(out));
    CK_INT(wd_globals_read_block(anchor, out, sizeof(out)), 1);
    for (int i = 0; i < 640; i++) CK_INT(out[i], i & 0xff);
    CK_INT(wd_globals_read_block(anchor, out, 639), 0);
    test_mem_write_u64(anchor + (uint64_t)p->globals_gametime_offset, 1234);
    CK_INT(wd_globals_read_block(anchor, out, 640), 1);
    CK_INT(out[432], (uint8_t)(1234 & 0xff));

    // state_ready requires player, gametime and origin, saved_room optional.
    test_mem_reset();
    test_profile_set_player(0, 0);
    uint64_t px = test_mem_alloc(8, 8);
    uint64_t py = test_mem_alloc(8, 8);
    test_profile_set_player(px, py);
    test_mem_write_double(px, 2560.0);
    test_mem_write_double(py, 1440.0);
    test_mem_write_double(anchor + p->globals_gametime_offset, 100.0);
    test_mem_write_double(anchor + p->globals_origin_y_offset, 20.0);
    test_mem_write_double(anchor + p->globals_origin_x_offset, 10.0);
    make_rv_string_at(anchor + p->globals_saved_room_offset, "AN_04");
    char room[40];
    CK_INT(wd_globals_state_ready(anchor, room, sizeof(room)), 1);
    ck_str("state_ready room", room, "AN_04");
    CK_INT(wd_globals_state_ready(anchor, NULL, 0), 1);

    // Missing room is tolerated and yields an empty string.
    uint64_t savedRoom = anchor + (uint64_t)p->globals_saved_room_offset;
    memset(room, 'x', sizeof(room));
    room[0] = 'x';
    // Wipe the 16-byte RValue.
    uint8_t zeros[16] = {0};
    test_mem_write(savedRoom, zeros, sizeof(zeros));
    CK_INT(wd_globals_state_ready(anchor, room, sizeof(room)), 1);
    ck_str("state_ready no room", room, "");

    // Gametime must be > 0 and bounded.
    test_mem_write_double(anchor + p->globals_gametime_offset, 0.0);
    CK_INT(wd_globals_state_ready(anchor, room, sizeof(room)), 0);
    test_mem_write_double(anchor + p->globals_gametime_offset, 1e12 + 1.0);
    CK_INT(wd_globals_state_ready(anchor, room, sizeof(room)), 0);

    // Origin out of range is rejected.
    test_mem_write_double(anchor + p->globals_gametime_offset, 100.0);
    test_mem_write_double(anchor + p->globals_origin_x_offset, 2e7);
    CK_INT(wd_globals_state_ready(anchor, room, sizeof(room)), 0);
    test_mem_write_double(anchor + p->globals_origin_x_offset, 10.0);

    // Player zero or out of range is rejected.
    test_mem_write_double(px, 0.0);
    test_mem_write_double(py, 0.0);
    CK_INT(wd_globals_state_ready(anchor, room, sizeof(room)), 0);
    test_mem_write_double(px, 2e7);
    test_mem_write_double(py, 1440.0);
    CK_INT(wd_globals_state_ready(anchor, room, sizeof(room)), 0);
}

/* ------------------------------------------------------------------- Map */

static uint64_t make_map_string(uint32_t rc, const char *mask, uint64_t *out_desc) {
    uint64_t len = test_profile()->map_len;
    uint64_t buf = test_mem_alloc((size_t)len, 8);
    test_mem_write(buf, mask, (size_t)len);
    uint64_t desc = test_mem_alloc(16, 8);
    put_desc(desc, buf, rc, (uint32_t)len);
    if (out_desc) *out_desc = desc;
    return buf;
}

static void make_map_slot(uint64_t slot, uint64_t desc) {
    test_mem_write_u64(slot, desc);
    test_mem_write_u32(slot + 8, 0);
    test_mem_write_u32(slot + 12, 1);
}

static void feed_map_cand(wd_map_cand *mc, uint64_t desc) {
    uint64_t hitAddr = desc + 12;
    wd_map_cand_cb(hitAddr, test_mem_at(hitAddr, 1), 0, mc);
}

static void test_map_candidates(void) {
    test_mem_reset();

    wd_map_cand mc;
    CK_INT(wd_map_cand_init(&mc), 1);
    CK(mc.data != NULL && mc.scratch != NULL);
    CK_INT(mc.found, 0);
    wd_map_cand_reset(&mc);
    CK_INT(mc.found, 0);

    uint64_t desc1 = 0;
    make_map_string(1, "2200000000000000", &desc1);
    feed_map_cand(&mc, desc1);
    CK_INT(mc.found, 1);
    CK_INT(mc.nz, 2);
    CK_INT(mc.rc, 1);
    CK(mc.desc == desc1);
    CK(memcmp(mc.data, "2200000000000000", 16) == 0);

    // Invalid candidates are ignored.
    uint64_t unalignedHit = desc1 + 4 + 12;
    wd_map_cand_cb(unalignedHit, test_mem_at(unalignedHit, 1), 0, &mc);
    CK(mc.desc == desc1);

    uint64_t badMaskDesc = 0;
    make_map_string(1, "2230000000000000", &badMaskDesc);
    feed_map_cand(&mc, badMaskDesc);
    CK(mc.desc == desc1);

    uint64_t badRcDesc = 0;
    make_map_string(64, "2222222222222222", &badRcDesc);
    feed_map_cand(&mc, badRcDesc);
    CK(mc.desc == desc1);

    uint64_t badLenBuf = test_mem_alloc(16, 8);
    test_mem_write(badLenBuf, "2222222222222222", 16);
    uint64_t badLenDesc = test_mem_alloc(16, 8);
    put_desc(badLenDesc, badLenBuf, 1, 15);
    feed_map_cand(&mc, badLenDesc);
    CK(mc.desc == desc1);

    // Higher non-zero count wins even with lower rc.
    uint64_t desc2 = 0;
    make_map_string(1, "2220000000000000", &desc2);
    feed_map_cand(&mc, desc2);
    CK(mc.desc == desc2);
    CK_INT(mc.nz, 3);

    // Equal nz: higher refcount wins.
    uint64_t descHighRc = 0;
    make_map_string(2, "1112220000000000", &descHighRc);
    feed_map_cand(&mc, descHighRc);
    CK(mc.desc == descHighRc);
    CK_INT(mc.rc, 2);

    // Equal nz and rc: lower descriptor address wins.
    uint64_t descFirst = 0, descSecond = 0;
    make_map_string(2, "2220000000000000", &descFirst);
    make_map_string(2, "2220000000000000", &descSecond);
    wd_map_cand_reset(&mc);
    feed_map_cand(&mc, descSecond);
    CK(mc.desc == descSecond);
    feed_map_cand(&mc, descFirst);
    CK(mc.desc == descFirst);

    // Chunk-relative fast path (before >= 12).
    uint8_t chunk[16];
    memset(chunk, 0, sizeof(chunk));
    uint64_t fastBuf = test_mem_alloc(16, 8);
    test_mem_write(fastBuf, "2222000000000000", 16);
    memcpy(chunk, &fastBuf, 8);
    uint32_t rc = 2;
    uint32_t len = 16;
    memcpy(chunk + 8, &rc, 4);
    memcpy(chunk + 12, &len, 4);
    wd_map_cand_reset(&mc);
    wd_map_cand_cb(TEST_MEM_BASE + 0x504, chunk + 12, 12, &mc);
    CK_INT(mc.found, 1);
    CK_INT(mc.nz, 4);
    CK_INT(mc.rc, 2);

    // hit_addr < 12 and unaligned desc are rejected.
    wd_map_cand_reset(&mc);
    wd_map_cand_cb(4, chunk, 0, &mc);
    CK_INT(mc.found, 0);
    uint64_t unalignedDesc = test_mem_alloc(16, 8) + 4;
    put_desc(unalignedDesc, fastBuf, 1, 16);
    feed_map_cand(&mc, unalignedDesc);
    CK_INT(mc.found, 0);

    wd_map_cand_free(&mc);
    CK(mc.data == NULL && mc.scratch == NULL);
}

static void test_map_find_adopt_poll(void) {
    test_mem_reset();
    wd_map_mark_unscanned();

    wd_map_cand mc;
    CK_INT(wd_map_cand_init(&mc), 1);
    CK_INT(wd_map_find_best(&mc), 0);
    wd_map_cand_reset(&mc);

    uint64_t descA = 0, descB = 0;
    make_map_string(2, "2000000000000000", &descA);
    make_map_string(1, "2222000000000000", &descB);
    CK_INT(wd_map_find_best(&mc), 1);
    CK(mc.desc == descB);
    CK_INT(mc.nz, 4);
    CK_INT(mc.rc, 1);

    // Adopt without slots -> poll returns -1.
    CK_INT(wd_map_adopt(&mc, "test-no-slots"), 1);
    CK_INT(wd_map_scanned(), 1);
    int rev0 = wd_map_rev();
    CK(wd_map_data() != NULL);
    CK(memcmp(wd_map_data(), "2222000000000000", 16) == 0);
    CK_INT(wd_map_poll(), -1);

    wd_map_cand_free(&mc);

    // Adopt a candidate with one slot and poll fast path / changes.
    test_mem_reset();
    wd_map_mark_unscanned();
    uint64_t desc = 0;
    make_map_string(1, "2200000000000000", &desc);
    uint64_t slot = test_mem_alloc(16, 8);
    make_map_slot(slot, desc);
    wd_map_cand mc2;
    memset(&mc2, 0, sizeof(mc2));
    CK_INT(wd_map_cand_init(&mc2), 1);
    feed_map_cand(&mc2, desc);
    CK_INT(wd_map_adopt(&mc2, "test-with-slot"), 1);
    wd_map_cand_free(&mc2);

    int rev = wd_map_rev();
    CK(rev > rev0 || rev >= 1);
    uint64_t slots[4];
    CK_INT(wd_map_slots(slots, 4), 1);
    CK(slots[0] == slot);
    CK_INT(wd_map_rc(), 1);
    CK_INT(wd_map_nz(), 2);

    // Fast path: descriptor/buf unchanged, refcount updates.
    test_mem_write_u32(desc + 8, 7);
    CK_INT(wd_map_poll(), 0);
    CK_INT(wd_map_rc(), 7);
    CK_INT(wd_map_rev(), rev);

    // Slot now points at a new descriptor with a changed mask.
    uint64_t desc2 = 0;
    uint64_t buf2 = make_map_string(2, "2220000000000000", &desc2);
    make_map_slot(slot, desc2);
    CK_INT(wd_map_poll(), 1);
    CK_INT(wd_map_rev(), rev + 1);
    CK(wd_map_desc() == desc2);
    CK_INT(wd_map_rc(), 2);
    CK_INT(wd_map_nz(), 3);
    CK(memcmp(wd_map_data(), "2220000000000000", 16) == 0);
    (void)buf2;

    // Descriptor changes but mask stays identical: no revision bump.
    uint64_t desc3 = 0;
    make_map_string(2, "2220000000000000", &desc3);
    make_map_slot(slot, desc3);
    CK_INT(wd_map_poll(), 0);
    CK(wd_map_desc() == desc3);
    CK_INT(wd_map_rev(), rev + 1);

    // Invalid slot type makes poll fail.
    test_mem_write_u32(slot + 12, 2);
    CK_INT(wd_map_poll(), -1);

    // mark_unscanned forces re-adoption.
    test_mem_write_u32(slot + 12, 1);
    wd_map_mark_unscanned();
    CK_INT(wd_map_scanned(), 0);
    wd_map_cand mc3;
    memset(&mc3, 0, sizeof(mc3));
    CK_INT(wd_map_cand_init(&mc3), 1);
    feed_map_cand(&mc3, desc3);
    CK_INT(wd_map_adopt(&mc3, "test-readopt"), 1);
    CK_INT(wd_map_rev(), rev + 2);
    wd_map_cand_free(&mc3);
}

/* --------------------------------------------------------------- Markers */

typedef struct {
    uint64_t magic_addr;
    uint64_t data;
    uint64_t record;
    uint32_t size;
    uint32_t buckets;
} MarkerTable;

static uint64_t g_marker_anchor = 0;
static uint64_t g_marker_ptr_addr = 0;
static uint64_t g_marker_array = 0;

/* Model the real GameMaker DS map runtime layout:
 *   anchor + marker_handle_offset -> RValue kind 15 with handle in payload
 *   *(image_base + marker_ds_maps_ptr_rva) -> handle array
 *   array[handle]                 -> slot { record, ... }
 *   record[0]                     -> table data pointer (magic + 0x18)
 * Stale magic blocks remain in memory but are not reachable via the handle. */
static void marker_registry_init(void) {
    g_marker_anchor = test_mem_alloc(0x200, 16);
    g_marker_ptr_addr = test_mem_alloc(8, 8);
    g_marker_array = test_mem_alloc(512 * 8, 8);
    test_mem_write_u64(g_marker_ptr_addr, g_marker_array);
    test_profile_mut()->marker_handle_offset = 96;
    test_profile_set_image_base(TEST_MEM_BASE);
    test_profile_mut()->marker_ds_maps_ptr_rva = g_marker_ptr_addr - TEST_MEM_BASE;
    wd_markers_set_anchor(g_marker_anchor);
}

static MarkerTable make_marker_table_slot(uint32_t size, uint32_t handle) {
    MarkerTable mt;
    memset(&mt, 0, sizeof(mt));
    mt.size = size;
    mt.buckets = size / 16;
    uint64_t block = test_mem_alloc(0x40 + size, 8);
    mt.magic_addr = block + 0x18;
    mt.data = mt.magic_addr + 40;
    uint64_t magicq = ((uint64_t)0xdeadc0deULL << 32) | (uint64_t)size;
    test_mem_write_u64(mt.magic_addr, magicq);
    mt.record = test_mem_alloc(16, 8);
    test_mem_write_u64(mt.record, mt.magic_addr + 0x18);
    test_mem_write_u32(mt.record + 8, 0xff);
    test_mem_write_u32(mt.record + 12, 0);
    uint64_t slot = test_mem_alloc(32, 8);
    test_mem_write_u64(slot, mt.record);
    test_mem_write_u64(slot + 0x10, 0);
    test_mem_write_u64(g_marker_array + (uint64_t)handle * 8, slot);
    return mt;
}

static void marker_set_live_handle(uint64_t anchor, uint32_t handle) {
    uint64_t payload = 0x0200000200000000ULL | (uint64_t)handle;
    uint8_t rv[16];
    memset(rv, 0, sizeof(rv));
    memcpy(rv, &payload, 8);
    uint32_t kind = 15;
    memcpy(rv + 12, &kind, 4);
    test_mem_write(anchor + (uint64_t)test_profile()->marker_handle_offset, rv, 16);
}

static void marker_table_put(MarkerTable *mt, uint32_t bucket, uint64_t node) {
    if (bucket >= mt->buckets) return;
    test_mem_write_u64(mt->data + (uint64_t)bucket * 16, node);
}

/* Real DS map buckets store { head, tail } of a collision list. Nodes are
 * doubly linked via node+0 (prev) and node+8 (next). */
static void marker_table_put_chain(MarkerTable *mt, uint32_t bucket,
                                   uint64_t head, uint64_t tail) {
    if (bucket >= mt->buckets) return;
    uint64_t addr = mt->data + (uint64_t)bucket * 16;
    test_mem_write_u64(addr, head);
    test_mem_write_u64(addr + 8, tail);
}

static void marker_node_link(uint64_t node, uint64_t prev, uint64_t next) {
    test_mem_write_u64(node, prev);
    test_mem_write_u64(node + 8, next);
}

typedef struct {
    uint64_t obj;
    uint64_t gc;
    uint64_t table;
    int idx;
} MarkerBuilder;

static void mb_start(MarkerBuilder *mb) {
    mb->obj = test_mem_alloc(16, 8);
    mb->gc = test_mem_alloc(32, 8);
    mb->table = test_mem_alloc(0x200, 16);
    test_mem_write_u64(mb->obj + 8, mb->gc);
    test_mem_write_u32(mb->gc + 8, 31); /* mask: 32 entries = 0x200 bytes */
    test_mem_write_u64(mb->gc + 0x10, mb->table);
    mb->idx = 0;
}

static void mb_put(MarkerBuilder *mb, uint32_t fid, uint64_t vptr) {
    uint64_t entry = mb->table + (uint64_t)mb->idx * 16;
    test_mem_write_u64(entry, vptr);
    test_mem_write_u32(entry + 8, fid);
    test_mem_write_u32(entry + 12, fid + 1);
    mb->idx++;
}

static uint64_t mb_field_real(MarkerBuilder *mb, uint32_t fid, double value) {
    uint64_t rv = test_mem_alloc(16, 8);
    make_rv_real_at(rv, value);
    mb_put(mb, fid, rv);
    return rv;
}

static uint64_t mb_field_bool(MarkerBuilder *mb, uint32_t fid, int value) {
    uint64_t rv = test_mem_alloc(16, 8);
    make_rv_bool_at(rv, value);
    mb_put(mb, fid, rv);
    return rv;
}

static uint64_t mb_field_string(MarkerBuilder *mb, uint32_t fid, const char *value) {
    uint64_t rv = test_mem_alloc(16, 8);
    make_rv_string_at(rv, value);
    mb_put(mb, fid, rv);
    return rv;
}

static uint64_t mb_node(MarkerBuilder *mb, const char *key) {
    uint64_t node = test_mem_alloc(32, 8);
    uint64_t keyptr = test_mem_alloc(32, 8);
    make_rv_string_at(keyptr, key);
    test_mem_write_u64(keyptr + 16, mb->obj);
    test_mem_write_u32(keyptr + 24, 0);
    test_mem_write_u32(keyptr + 28, 6);
    test_mem_write_u64(node + 24, keyptr);
    return node;
}

static uint64_t build_marker(MarkerBuilder *mb, const char *key, const char *room,
                             const char *sprite, const char *sprite_zoom,
                             double x, double y, double xz, double yz,
                             int wave, int animate, int animate_small, int destroy,
                             int has_image_index, double image_index,
                             uint64_t *x_rv_out) {
    const wd_profile *p = test_profile();
    mb_start(mb);
    mb_field_string(mb, p->fid_key, key);
    uint64_t xrv = mb_field_real(mb, p->fid_xpos, x);
    if (x_rv_out) *x_rv_out = xrv;
    mb_field_real(mb, p->fid_ypos, y);
    mb_field_real(mb, p->fid_xpos_zoom, xz);
    mb_field_real(mb, p->fid_ypos_zoom, yz);
    mb_field_string(mb, p->fid_room, room);
    mb_field_string(mb, p->fid_sprite, sprite);
    mb_field_string(mb, p->fid_sprite_zoom, sprite_zoom);
    mb_field_bool(mb, p->fid_wave, wave);
    mb_field_bool(mb, p->fid_animate, animate);
    mb_field_bool(mb, p->fid_animate_small, animate_small);
    mb_field_bool(mb, p->fid_destroy, destroy);
    if (has_image_index) mb_field_real(mb, p->fid_image_index, image_index);
    return mb_node(mb, key);
}

static void test_markers(void) {
    test_mem_reset();
    wd_markers_set_anchor(0);
    wd_markers_mark_invalid();

    CK_INT(wd_markers_discover(), 0);
    CK_INT(wd_markers_found(), 0);

    marker_registry_init();

    /* Stale/decoy magic tables exist before and after the live one. */
    MarkerTable decoy = make_marker_table_slot(64, 10);
    MarkerBuilder mb_decoy;
    uint64_t decoy_node = build_marker(&mb_decoy, "9,9", "R9", "s_decoy", "s_decoy",
                                       9, 9, 9, 9, 0, 0, 0, 0, 0, 0, NULL);
    marker_table_put(&decoy, 0, decoy_node);
    MarkerTable hidden = make_marker_table_slot(64, 20);
    MarkerBuilder mb_hidden;
    uint64_t hidden_node = build_marker(&mb_hidden, "AN_1,2", "AN_04", "s_hidden", "s_hidden",
                                        1, 2, 1, 2, 0, 0, 0, 0, 0, 0, NULL);
    marker_table_put(&hidden, 0, hidden_node);

    MarkerTable mt = make_marker_table_slot(64, 3);
    MarkerBuilder mb1;
    uint64_t node1 = build_marker(&mb1, "49,23", "AN_04", "s_marker_map_save",
                                  "s_marker_map_save", 49, 23, 49, 22.5,
                                  1, 1, 0, 0, 1, 2.5, NULL);
    MarkerBuilder mb2;
    uint64_t node2 = build_marker(&mb2, "10,2", "R2", "", "s_zoom",
                                  10, 2, 9.5, 1.5, 0, 1, 0, 0, 0, 0, NULL);
    marker_table_put(&mt, 0, node1);
    marker_table_put(&mt, 1, node2);
    marker_table_put(&mt, 2, node1); // duplicate key is deduplicated
    marker_table_put(&mt, 3, 0x1234); // invalid node pointer is skipped
    marker_set_live_handle(g_marker_anchor, 3);

    CK_INT(wd_markers_discover(), 1);
    CK_INT(wd_markers_found(), 1);

    wd_marker_info items[8];
    int count = 0;
    CK_INT(wd_markers_read(items, 8, &count), 1);
    CK_INT(count, 2);

    ck_str("marker0 key", items[0].key, "10,2");
    ck_str("marker0 room", items[0].room, "R2");
    ck_str("marker0 sprite fallback", items[0].sprite, "s_zoom");
    ck_str("marker0 sprite_zoom", items[0].sprite_zoom, "s_zoom");
    ck_double(items[0].x, 10);
    ck_double(items[0].y, 2);
    ck_double(items[0].x_zoom, 9.5);
    ck_double(items[0].y_zoom, 1.5);
    CK_INT(items[0].wave, 0);
    CK_INT(items[0].animate, 1);
    CK_INT(items[0].animate_small, 0);
    CK_INT(items[0].destroy, 0);
    CK_INT(items[0].has_image_index, 0);
    CK_INT(items[0].valid, 1);

    ck_str("marker1 key", items[1].key, "49,23");
    ck_str("marker1 room", items[1].room, "AN_04");
    ck_str("marker1 sprite", items[1].sprite, "s_marker_map_save");
    ck_str("marker1 sprite_zoom", items[1].sprite_zoom, "s_marker_map_save");
    ck_double(items[1].x, 49);
    ck_double(items[1].y, 23);
    ck_double(items[1].x_zoom, 49);
    ck_double(items[1].y_zoom, 22.5);
    CK_INT(items[1].wave, 1);
    CK_INT(items[1].animate, 1);
    CK_INT(items[1].animate_small, 0);
    CK_INT(items[1].destroy, 0);
    CK_INT(items[1].has_image_index, 1);
    ck_double(items[1].image_index, 2.5);

    // max_items limits the number of decoded markers.
    CK_INT(wd_markers_read(items, 1, &count), 1);
    CK_INT(count, 1);

    // Corrupted table magic / record pointer / handle make reads fail.
    uint64_t savedMagic = 0;
    memcpy(&savedMagic, test_mem_at(mt.magic_addr, 8), 8);
    test_mem_write_u32(mt.magic_addr + 4, 0x12345678U);
    CK_INT(wd_markers_read(items, 8, &count), 0);
    test_mem_write_u64(mt.magic_addr, savedMagic);
    CK_INT(wd_markers_read(items, 8, &count), 1);

    uint64_t savedRec0 = 0;
    memcpy(&savedRec0, test_mem_at(mt.record, 8), 8);
    test_mem_write_u64(mt.record, 0x10ULL);
    CK_INT(wd_markers_read(items, 8, &count), 0);
    test_mem_write_u64(mt.record, savedRec0);
    CK_INT(wd_markers_read(items, 8, &count), 1);

    uint64_t savedRv = 0;
    memcpy(&savedRv, test_mem_at(g_marker_anchor + 96, 8), 8);
    test_mem_write_u64(g_marker_anchor + 96, 0x0200000100000003ULL);
    CK_INT(wd_markers_read(items, 8, &count), 0);
    test_mem_write_u64(g_marker_anchor + 96, savedRv);
    CK_INT(wd_markers_read(items, 8, &count), 1);

    // An empty live table is valid (all markers removed).
    MarkerTable empty = make_marker_table_slot(64, 4);
    marker_set_live_handle(g_marker_anchor, 4);
    CK_INT(wd_markers_read(items, 8, &count), 1);
    CK_INT(count, 0);
    CK_INT(wd_markers_discover(), 1);
    (void)empty;

    // Accepting a discovered state sets found; mark_invalid clears it.
    CK_INT(wd_markers_found(), 1);
    wd_markers_mark_invalid();
    CK_INT(wd_markers_found(), 0);
    CK_INT(wd_markers_read(items, 8, &count), 0);
}

static void test_markers_collisions_and_static_strings(void) {
    test_mem_reset();
    wd_markers_set_anchor(0);
    wd_markers_mark_invalid();
    marker_registry_init();

    MarkerTable mt = make_marker_table_slot(128, 7);

    // A collision bucket holds a linked list: head in qword 0, tail in
    // qword 1, with node+8 pointing to the next colliding node. All entries
    // in the chain must be returned, not just the head.
    MarkerBuilder mb1, mb2, mb3;
    uint64_t node1 = build_marker(&mb1, "star-87.50,-25.50", "AD_10",
                                  "s_star5", "s_star5", 87.5, 25.5, 87.5, 25.5,
                                  1, 0, 1, 0, 0, 0, NULL);
    uint64_t node2 = build_marker(&mb2, "AD_244416,2336", "AD_24",
                                  "s_lockicon", "s_lockicon", 84.4, 31.85,
                                  83.86, 32.62, 1, 0, 1, 0, 0, 0, NULL);
    uint64_t node3 = build_marker(&mb3, "80,27", "AD_05",
                                  "s_marker_map_save", "s_marker_map_save",
                                  80, 27, 80, 26.5, 0, 1, 0, 0, 1, 7, NULL);
    marker_node_link(node1, 0, node2);
    marker_node_link(node2, node1, node3);
    marker_node_link(node3, node2, 0);
    marker_table_put_chain(&mt, 3, node1, node3);

    // Marker strings can be static YYStrings with the top length bit set
    // (as in the game's "custom78,30" major marker with flagged key/room
    // strings). They must still decode and be emitted.
    MarkerBuilder mb4;
    uint64_t node4 = build_marker(&mb4, "custom78,30", "AD_31",
                                  "s_map_major_mark", "s_map_major_mark",
                                  78, 30, 78, 30, 1, 0, 1, 1, 0, 0, NULL);
    const wd_profile *p = test_profile();
    for (int i = 0; i < mb4.idx; i++) {
        uint64_t entry = mb4.table + (uint64_t)i * 16;
        uint32_t lo = 0;
        memcpy(&lo, test_mem_at(entry + 8, 4), 4);
        if (lo == p->fid_key || lo == p->fid_room ||
            lo == p->fid_sprite || lo == p->fid_sprite_zoom) {
            uint64_t vptr = 0;
            memcpy(&vptr, test_mem_at(entry, 8), 8);
            uint64_t desc = 0;
            memcpy(&desc, test_mem_at(vptr, 8), 8);
            uint32_t rc = 0, ln = 0;
            memcpy(&rc, test_mem_at(desc + 8, 4), 4);
            memcpy(&ln, test_mem_at(desc + 12, 4), 4);
            test_mem_write_u32(desc + 12, ln | 0x80000000U);
            (void)rc;
        }
    }
    uint64_t node4_keyptr = 0;
    memcpy(&node4_keyptr, test_mem_at(node4 + 24, 8), 8);
    uint64_t node4_keydesc = 0;
    memcpy(&node4_keydesc, test_mem_at(node4_keyptr, 8), 8);
    uint32_t node4_keylen = 0;
    memcpy(&node4_keylen, test_mem_at(node4_keydesc + 12, 4), 4);
    test_mem_write_u32(node4_keydesc + 12, node4_keylen | 0x80000000U);
    marker_table_put(&mt, 7, node4);
    marker_set_live_handle(g_marker_anchor, 7);

    CK_INT(wd_markers_discover(), 1);
    wd_marker_info items[8];
    int count = 0;
    CK_INT(wd_markers_read(items, 8, &count), 1);
    CK_INT(count, 4);

    ck_str("chain key 0", items[0].key, "80,27");
    ck_str("chain sprite 0", items[0].sprite, "s_marker_map_save");
    ck_double(items[0].image_index, 7);
    ck_str("chain key 1", items[1].key, "AD_244416,2336");
    ck_str("chain room 1", items[1].room, "AD_24");
    ck_str("chain sprite 1", items[1].sprite, "s_lockicon");
    ck_double(items[1].y_zoom, 32.62);
    ck_str("static key", items[2].key, "custom78,30");
    ck_str("static room", items[2].room, "AD_31");
    ck_str("static sprite", items[2].sprite, "s_map_major_mark");
    ck_str("static sprite_zoom", items[2].sprite_zoom, "s_map_major_mark");
    CK_INT(items[2].destroy, 1);
    ck_str("chain key 3", items[3].key, "star-87.50,-25.50");

    // A malformed self-loop must not hang the reader.
    marker_node_link(node1, node1, node1);
    marker_table_put_chain(&mt, 3, node1, node1);
    CK_INT(wd_markers_read(items, 8, &count), 1);
    CK_INT(count, 2);
    ck_str("self-loop key 0", items[0].key, "custom78,30");
    ck_str("self-loop key 1", items[1].key, "star-87.50,-25.50");

    wd_markers_mark_invalid();
}

static void test_markers_rehash_and_restart(void) {
    // Rehash: the same live handle/record now points to a new table block;
    // the old block stays in memory with stale markers and must not be used.
    test_mem_reset();
    wd_markers_set_anchor(0);
    wd_markers_mark_invalid();
    marker_registry_init();
    MarkerTable old_table = make_marker_table_slot(64, 5);
    MarkerBuilder mb_old;
    uint64_t old_node = build_marker(&mb_old, "1,1", "R1", "s_star1", "s_star1",
                                     1, 1, 1, 1, 0, 0, 0, 0, 0, 0, NULL);
    marker_table_put(&old_table, 0, old_node);
    marker_set_live_handle(g_marker_anchor, 5);
    CK_INT(wd_markers_discover(), 1);
    wd_marker_info items[8];
    int count = 0;
    CK_INT(wd_markers_read(items, 8, &count), 1);
    CK_INT(count, 1);
    ck_str("before rehash", items[0].key, "1,1");

    MarkerTable new_table = make_marker_table_slot(128, 5);
    MarkerBuilder mb_new;
    uint64_t new_node = build_marker(&mb_new, "2,2", "R2", "s_star2", "s_star2",
                                     2, 2, 2, 2, 0, 0, 0, 0, 0, 0, NULL);
    marker_table_put(&new_table, 0, old_node);
    marker_table_put(&new_table, 1, new_node);
    CK_INT(wd_markers_read(items, 8, &count), 1);
    CK_INT(count, 2);
    ck_str("after rehash 0", items[0].key, "1,1");
    ck_str("after rehash 1", items[1].key, "2,2");
    (void)old_table;

    // Handle change (save reload / new game): reading resolves the handle
    // from the globals RValue each time, so no rescan is required.
    MarkerTable reloaded = make_marker_table_slot(64, 12);
    MarkerBuilder mb_rel;
    uint64_t rel_node = build_marker(&mb_rel, "7,7", "R7", "s_rel", "s_rel",
                                     7, 7, 7, 7, 0, 0, 0, 0, 0, 0, NULL);
    marker_table_put(&reloaded, 0, rel_node);
    marker_set_live_handle(g_marker_anchor, 12);
    CK_INT(wd_markers_read(items, 8, &count), 1);
    CK_INT(count, 1);
    ck_str("after handle change", items[0].key, "7,7");

    // Regression "restart": a new memory layout where a stale valid magic
    // block is allocated before the live table and looks like the best match.
    test_mem_reset();
    wd_markers_set_anchor(0);
    wd_markers_mark_invalid();
    marker_registry_init();
    MarkerTable stale = make_marker_table_slot(64, 2);
    MarkerBuilder mb_stale;
    uint64_t stale_node = build_marker(&mb_stale, "0,0", "R0", "s_stale", "s_stale",
                                       0, 0, 0, 0, 0, 0, 0, 0, 0, 0, NULL);
    marker_table_put(&stale, 0, stale_node);
    MarkerTable live = make_marker_table_slot(64, 9);
    MarkerBuilder mb_live;
    uint64_t live_node = build_marker(&mb_live, "8,8", "R8", "s_live", "s_live",
                                      8, 8, 8, 8, 0, 0, 0, 0, 0, 0, NULL);
    marker_table_put(&live, 0, live_node);
    marker_set_live_handle(g_marker_anchor, 9);
    CK_INT(wd_markers_discover(), 1);
    CK_INT(wd_markers_read(items, 8, &count), 1);
    CK_INT(count, 1);
    ck_str("restart uses live handle", items[0].key, "8,8");
    (void)stale;

    wd_markers_mark_invalid();
    CK_INT(wd_markers_found(), 0);
}

static void test_markers_mask_bounds(void) {
    test_mem_reset();
    wd_markers_set_anchor(0);
    wd_markers_mark_invalid();
    marker_registry_init();

    MarkerTable mt = make_marker_table_slot(64, 3);
    MarkerBuilder mb;
    uint64_t node = build_marker(&mb, "49,23", "AN_04", "s_marker_map_save",
                                 "s_marker_map_save", 49, 23, 49, 22.5,
                                 1, 1, 0, 0, 1, 0, NULL);
    const wd_profile *p = test_profile();
    uint64_t room_field_rv = 0;
    for (int i = 0; i < mb.idx; i++) {
        uint32_t lo = 0;
        memcpy(&lo, test_mem_at(mb.table + (uint64_t)i * 16 + 8, 4), 4);
        if (lo == p->fid_room) {
            memcpy(&room_field_rv, test_mem_at(mb.table + (uint64_t)i * 16, 8), 8);
        }
    }
    CK(room_field_rv != 0);

    // Shrink the live mask to exactly the fields written, then place a decoy
    // room field immediately past it. The parser must not read that slot.
    test_mem_write_u32(mb.gc + 8, (uint32_t)(mb.idx - 1));
    uint64_t decoy_rv = test_mem_alloc(16, 8);
    make_rv_string_at(decoy_rv, "ZZ_ZZ");
    uint64_t entry = mb.table + (uint64_t)mb.idx * 16;
    test_mem_write_u64(entry, decoy_rv);
    test_mem_write_u32(entry + 8, p->fid_room);
    test_mem_write_u32(entry + 12, p->fid_room + 1);

    marker_table_put(&mt, 0, node);
    marker_set_live_handle(g_marker_anchor, 3);
    CK_INT(wd_markers_discover(), 1);
    wd_marker_info items[4];
    int count = 0;
    CK_INT(wd_markers_read(items, 4, &count), 1);
    CK_INT(count, 1);
    ck_str("mask bounds room", items[0].room, "AN_04");
    CK(items[0].room_rv == room_field_rv);
    wd_markers_mark_invalid();
}

/* --------------------------------------------------------------- Travel */

typedef struct {
    uint64_t inst;
    uint64_t gc;
    uint64_t entries;
    uint64_t tel_rv;
    uint64_t load_rv;
} TravelGC;

typedef struct {
    TravelGC gc;
    uint64_t src_room_rv;
    uint64_t src_room_desc;
    uint64_t vtable;
    uint32_t tel_id;
    uint32_t load_id;
} TravelScene;

static void make_game_control(TravelGC *out, uint32_t tel_id, uint32_t load_id,
                              uint64_t vtable) {
    memset(out, 0, sizeof(*out));
    out->inst = test_mem_alloc(0x200, 8);
    test_mem_write_u64(out->inst, vtable);
    out->gc = test_mem_alloc(0x20, 8);
    out->entries = test_mem_alloc(16 * 16, 8);
    test_mem_write_u64(out->inst + 8, out->gc);
    test_mem_write_u32(out->gc + 8, 15); /* 16 entries */
    test_mem_write_u64(out->gc + 0x10, out->entries);
    out->tel_rv = test_mem_alloc(16, 8);
    out->load_rv = test_mem_alloc(16, 8);
    // Old tel_room is a handle kind; old load_text is a bool.
    test_mem_write_u64(out->tel_rv, 0x0200000200000001ULL);
    test_mem_write_u32(out->tel_rv + 8, 0);
    test_mem_write_u32(out->tel_rv + 12, 15);
    test_mem_write_u64(out->load_rv, 0);
    test_mem_write_u32(out->load_rv + 8, 0);
    test_mem_write_u32(out->load_rv + 12, 13);

    uint64_t e0 = out->entries;
    test_mem_write_u64(e0, out->tel_rv);
    test_mem_write_u32(e0 + 8, tel_id);
    test_mem_write_u32(e0 + 12, tel_id + 1);
    uint64_t e1 = out->entries + 16;
    test_mem_write_u64(e1, out->load_rv);
    test_mem_write_u32(e1 + 8, load_id);
    test_mem_write_u32(e1 + 12, load_id + 1);
}

static void travel_setup_scene(TravelScene *ts, int with_instance) {
    memset(ts, 0, sizeof(*ts));
    test_mem_reset();
    wd_markers_set_anchor(0);
    wd_markers_mark_invalid();
    wd_fast_travel_reset();
    test_profile_set_player(0, 0);
    marker_registry_init();

    MarkerTable mt = make_marker_table_slot(128, 3);
    MarkerBuilder mb1, mb2, mb3;
    uint64_t node1 = build_marker(&mb1, "49,23", "AN_04", "s_marker_map_save",
                                  "s_marker_map_save", 49, 23, 49, 22.5,
                                  1, 1, 0, 0, 1, 2, NULL);
    uint64_t node2 = build_marker(&mb2, "80,27", "AD_05", "s_marker_map_save",
                                  "s_marker_map_save", 80, 27, 80, 26.5,
                                  0, 1, 0, 0, 1, 7, NULL);
    uint64_t node3 = build_marker(&mb3, "1,1", "AN_04", "s_star1", "s_star1",
                                  1, 1, 1, 1, 0, 0, 0, 0, 0, 0, NULL);
    marker_table_put(&mt, 0, node1);
    marker_table_put(&mt, 1, node2);
    marker_table_put(&mt, 2, node3);
    marker_set_live_handle(g_marker_anchor, 3);
    CK_INT(wd_markers_discover(), 1);

    wd_marker_info items[8];
    int count = 0;
    CK_INT(wd_markers_read(items, 8, &count), 1);
    for (int i = 0; i < count; i++) {
        if (strcmp(items[i].key, "49,23") == 0) {
            ts->src_room_rv = items[i].room_rv;
            break;
        }
    }
    CK(ts->src_room_rv != 0);
    CK_INT(wd_rpm(ts->src_room_rv, &ts->src_room_desc, 8), 1);

    ts->tel_id = 0x19839;
    ts->load_id = 0x1983b;
    ts->vtable = TEST_MEM_BASE + 0x20000ULL;
    uint64_t tel_slot = test_mem_alloc(8, 8);
    uint64_t load_slot = test_mem_alloc(8, 8);
    test_mem_write_u32(tel_slot, ts->tel_id);
    test_mem_write_u32(load_slot, ts->load_id);
    wd_profile *p = test_profile_mut();
    p->ft_cinstance_vtable_rva = 0x20000ULL;
    p->ft_tel_room_var_rva = tel_slot - TEST_MEM_BASE;
    p->ft_load_text_var_rva = load_slot - TEST_MEM_BASE;
    p->ft_scan_limit = TEST_MEM_BASE + TEST_MEM_SIZE;

    if (with_instance) {
        make_game_control(&ts->gc, ts->tel_id, ts->load_id, ts->vtable);
    }
}

static int32_t read_i32(uint64_t addr) {
    int32_t v = 0;
    wd_rpm(addr, &v, 4);
    return v;
}

static void test_travel_errors(void) {
    TravelScene ts;
    travel_setup_scene(&ts, 1);
    test_net_reset();

    // Missing room, wrong type, malformed and not-ready commands.
    wd_cmd_dispatch("{\"type\":\"travel\",\"key\":\"49,23\"}", 1);
    ck_str("travel missing room", test_net_last(),
           "{\"type\":\"travel_result\",\"ok\":false,\"room\":\"\",\"error\":\"missing_room\"}\n");

    test_net_reset();
    wd_cmd_dispatch("{\"type\":\"travel\",\"room\":\"AN_04\"}", 0);
    ck_str("travel not ready", test_net_last(),
           "{\"type\":\"travel_result\",\"ok\":false,\"room\":\"AN_04\",\"error\":\"not_ready\"}\n");

    test_net_reset();
    wd_cmd_dispatch("{\"type\":\"ping\"}", 1);
    ck_str("travel unknown command", test_net_last(),
           "{\"type\":\"travel_result\",\"ok\":false,\"room\":\"\",\"error\":\"unknown_command\"}\n");

    test_net_reset();
    wd_cmd_dispatch("not json", 1);
    CK_INT(test_net_count(), 0);

    // Valid command but unknown room / key / non-tent marker.
    test_net_reset();
    wd_cmd_dispatch("{\"type\":\"travel\",\"room\":\"ZZ_99\"}", 1);
    ck_str("travel unknown room", test_net_last(),
           "{\"type\":\"travel_result\",\"ok\":false,\"room\":\"ZZ_99\",\"error\":\"unknown_tent\"}\n");
    wd_cmd_dispatch("{\"type\":\"travel\",\"room\":\"AN_04\",\"key\":\"99,99\"}", 1);
    ck_contains("travel wrong key", test_net_last(), "\"error\":\"unknown_tent\"");
    wd_cmd_dispatch("{\"type\":\"travel\",\"room\":\"AN_04\",\"key\":\"1,1\"}", 1);
    ck_contains("travel non-tent marker", test_net_last(), "\"error\":\"unknown_tent\"");

    // Nothing was written or retained on failures.
    uint8_t old_tel[16];
    wd_rpm(ts.gc.tel_rv, old_tel, 16);
    CK_INT(old_tel[0], 1);
    CK_INT(old_tel[12], 15);
    CK_INT(read_i32(ts.gc.inst + 0x134), 0);
    uint32_t rc = 0;
    wd_rpm(ts.src_room_desc + 8, &rc, 4);
    CK_INT(rc, 1);

    // Markers unavailable.
    wd_markers_mark_invalid();
    test_net_reset();
    wd_cmd_dispatch("{\"type\":\"travel\",\"room\":\"AN_04\"}", 1);
    ck_str("travel no markers", test_net_last(),
           "{\"type\":\"travel_result\",\"ok\":false,\"room\":\"AN_04\",\"error\":\"markers_unavailable\"}\n");

    // Profile without fast travel.
    travel_setup_scene(&ts, 1);
    wd_profile *p = test_profile_mut();
    p->fast_travel_enabled = 0;
    test_net_reset();
    wd_cmd_dispatch("{\"type\":\"travel\",\"room\":\"AN_04\"}", 1);
    ck_str("travel disabled", test_net_last(),
           "{\"type\":\"travel_result\",\"ok\":false,\"room\":\"AN_04\",\"error\":\"travel_disabled\"}\n");
    p->fast_travel_enabled = 1;

    // No o_Game_Control instance matching the vtable.
    travel_setup_scene(&ts, 0);
    test_net_reset();
    wd_cmd_dispatch("{\"type\":\"travel\",\"room\":\"AN_04\"}", 1);
    ck_str("travel no instance", test_net_last(),
           "{\"type\":\"travel_result\",\"ok\":false,\"room\":\"AN_04\",\"error\":\"game_control_unavailable\"}\n");
    uint32_t rc2 = 0;
    wd_rpm(ts.src_room_desc + 8, &rc2, 4);
    CK_INT(rc2, 1);

    // Write failure: tel_room RValue address is a valid-looking but unmapped pointer.
    travel_setup_scene(&ts, 1);
    uint64_t bad_tel = 0x20000000ULL;
    test_mem_write_u64(ts.gc.entries, bad_tel);
    test_net_reset();
    wd_cmd_dispatch("{\"type\":\"travel\",\"room\":\"AN_04\"}", 1);
    ck_str("travel write failed", test_net_last(),
           "{\"type\":\"travel_result\",\"ok\":false,\"room\":\"AN_04\",\"error\":\"write_failed\"}\n");
    CK_INT(read_i32(ts.gc.inst + 0x134), 0);
}

static void test_travel_success_and_rescan(void) {
    TravelScene ts;
    travel_setup_scene(&ts, 1);
    uint32_t rc0 = 0;
    wd_rpm(ts.src_room_desc + 8, &rc0, 4);
    CK_INT(rc0, 1);

    test_net_reset();
    wd_cmd_dispatch("{\"type\":\"travel\",\"key\":\"49,23\",\"room\":\"AN_04\"}", 1);
    ck_str("travel ok message", test_net_last(),
           "{\"type\":\"travel_result\",\"ok\":true,\"room\":\"AN_04\"}\n");
    CK_INT(test_net_count(), 1);

    uint8_t src[16], tel[16];
    wd_rpm(ts.src_room_rv, src, 16);
    wd_rpm(ts.gc.tel_rv, tel, 16);
    CK(memcmp(src, tel, 16) == 0);
    uint64_t desc_payload = 0;
    uint32_t kind = 0;
    memcpy(&desc_payload, tel, 8);
    memcpy(&kind, tel + 12, 4);
    CK(desc_payload == ts.src_room_desc);
    CK_INT(kind, 1);

    uint32_t rc1 = 0;
    wd_rpm(ts.src_room_desc + 8, &rc1, 4);
    CK_INT(rc1, 2);

    double lt = 0;
    CK_INT(wd_rv_real_at(ts.gc.load_rv, &lt), 1);
    ck_double(lt, 1.0);
    CK_INT(read_i32(ts.gc.inst + 0x130), 0);
    CK_INT(read_i32(ts.gc.inst + 0x134), 2);
    ck_contains("travel log", test_last_log(), "AN_04");
    CK(strstr(test_last_log(), "token") == NULL);

    // Key is optional; a second tent resolves by room alone.
    test_net_reset();
    wd_cmd_dispatch("{\"type\":\"travel\",\"room\":\"AD_05\"}", 1);
    ck_str("travel second room", test_net_last(),
           "{\"type\":\"travel_result\",\"ok\":true,\"room\":\"AD_05\"}\n");

    // Cached instance stops matching (vtable overwritten): scan finds the new one.
    test_mem_write_u64(ts.gc.inst, 0);
    test_mem_write_u32(ts.gc.inst + 0x134, 0);
    uint64_t old_tel_rv = ts.gc.tel_rv;
    uint8_t old_tel[16];
    wd_rpm(old_tel_rv, old_tel, 16);
    TravelGC gc2;
    make_game_control(&gc2, ts.tel_id, ts.load_id, ts.vtable);
    test_net_reset();
    wd_cmd_dispatch("{\"type\":\"travel\",\"key\":\"49,23\",\"room\":\"AN_04\"}", 1);
    ck_str("travel rescan message", test_net_last(),
           "{\"type\":\"travel_result\",\"ok\":true,\"room\":\"AN_04\"}\n");
    CK_INT(read_i32(gc2.inst + 0x134), 2);
    CK_INT(read_i32(ts.gc.inst + 0x134), 0);
    uint8_t now_old[16];
    wd_rpm(old_tel_rv, now_old, 16);
    CK(memcmp(old_tel, now_old, 16) == 0);
    uint8_t new_tel[16];
    wd_rpm(gc2.tel_rv, new_tel, 16);
    CK(memcmp(src, new_tel, 16) == 0);
}

/* --------------------------------------------------------------- Linebuf */

static void test_linebuf(void) {
    wd_linebuf lb;
    wd_linebuf_init(&lb);
    char out[32];
    CK_INT(wd_linebuf_take(&lb, out, sizeof(out)), 0);

    wd_linebuf_push(&lb, "one\ntwo\r\n", sizeof("one\ntwo\r\n") - 1);
    CK_INT(wd_linebuf_take(&lb, out, sizeof(out)), 1);
    ck_str("linebuf 1", out, "one");
    CK_INT(wd_linebuf_take(&lb, out, sizeof(out)), 1);
    ck_str("linebuf 2 crlf", out, "two");
    CK_INT(wd_linebuf_take(&lb, out, sizeof(out)), 0);

    // Line split across two pushes.
    wd_linebuf_push(&lb, "{\"type\":", sizeof("{\"type\":") - 1);
    CK_INT(wd_linebuf_take(&lb, out, sizeof(out)), 0);
    wd_linebuf_push(&lb, "\"travel\"}\n", sizeof("\"travel\"}\n") - 1);
    CK_INT(wd_linebuf_take(&lb, out, sizeof(out)), 1);
    ck_str("linebuf split", out, "{\"type\":\"travel\"}");

    // Empty line between two lines.
    wd_linebuf_push(&lb, "a\n\nb\n", sizeof("a\n\nb\n") - 1);
    CK_INT(wd_linebuf_take(&lb, out, sizeof(out)), 1);
    ck_str("linebuf a", out, "a");
    CK_INT(wd_linebuf_take(&lb, out, sizeof(out)), 1);
    ck_str("linebuf empty", out, "");
    CK_INT(wd_linebuf_take(&lb, out, sizeof(out)), 1);
    ck_str("linebuf b", out, "b");

    // A line longer than the caller's buffer returns -1 and is consumed.
    wd_linebuf_push(&lb, "0123456789\nok\n", 14);
    CK_INT(wd_linebuf_take(&lb, out, 6), -1);
    CK_INT(wd_linebuf_take(&lb, out, sizeof(out)), 1);
    ck_str("linebuf after long", out, "ok");

    // Overlong stream line is discarded and framing recovers at next newline.
    char big[6000];
    memset(big, 'x', sizeof(big));
    wd_linebuf_push(&lb, big, sizeof(big));
    wd_linebuf_push(&lb, "\nnext\n", sizeof("\nnext\n") - 1);
    CK_INT(wd_linebuf_take(&lb, out, sizeof(out)), 1);
    ck_str("linebuf recover", out, "next");
    CK_INT(wd_linebuf_take(&lb, out, sizeof(out)), 0);
}

/* ---------------------------------------------------------- Command parse */

static void test_command_parse_json(void) {
    char out[64];
    CK_INT(wd_json_top_string("{\"type\":\"travel\",\"key\":\"49,23\",\"room\":\"AN_04\"}",
                              "room", out, sizeof(out)), 1);
    ck_str("json room", out, "AN_04");
    CK_INT(wd_json_top_string("{\"type\":\"travel\"}", "room", out, sizeof(out)), 0);
    CK_INT(wd_json_top_string("{\"room\":123}", "room", out, sizeof(out)), 0);
    CK_INT(wd_json_top_string("{\"room\":", "room", out, sizeof(out)), -1);
    CK_INT(wd_json_top_string("{\"room\":\"a\"} x", "room", out, sizeof(out)), -1);
    CK_INT(wd_json_top_string("[]", "room", out, sizeof(out)), -1);
    CK_INT(wd_json_top_string("{\"room\":\"0123456789012345678901234567890123456789012345678901234567890123456789\"}",
                              "room", out, sizeof(out)), -1);

    // Escapes and non-string values elsewhere in the object.
    CK_INT(wd_json_top_string(
        "{\"n\":12.5e-2,\"flag\":true,\"nested\":{\"room\":\"NO\"},\"arr\":[1,\"x\"],"
        "\"room\":\"A\\\"B\\\\C\\nD\\u0045\"}", "room", out, sizeof(out)), 1);
    ck_str("json escapes", out, "A\"B\\C\nDE");

    char esc[64];
    CK_INT(wd_json_escape(esc, sizeof(esc), "a\"b\\c\n"), 1);
    ck_str("json escape", esc, "a\\\"b\\\\c\\n");
    CK_INT(wd_json_escape(esc, 4, "abcd"), 0);

    wd_cmd cmd;
    CK_INT(wd_cmd_parse("{\"type\":\"travel\",\"key\":\"49,23\",\"room\":\"AN_04\"}", &cmd), 1);
    CK_INT(cmd.has_type, 1);
    ck_str("cmd type", cmd.type, "travel");
    CK_INT(cmd.has_room, 1);
    ck_str("cmd room", cmd.room, "AN_04");
    CK_INT(cmd.has_key, 1);
    ck_str("cmd key", cmd.key, "49,23");

    CK_INT(wd_cmd_parse("{\"type\":\"travel\",\"room\":\"AN_04\"}", &cmd), 1);
    CK_INT(cmd.has_key, 0);
    CK_INT(wd_cmd_parse("{}", &cmd), 1);
    CK_INT(cmd.has_type, 0);
    CK_INT(wd_cmd_parse("{\"type\":\"travel\"", &cmd), 0);
    CK_INT(wd_cmd_parse("not json", &cmd), 0);
    CK_INT(wd_cmd_parse("{\"type\":\"travel\",\"room\":\"012345678901234567890123456789012345678901234567890123456789012345678901234567890\"}", &cmd), 0);
}

/* --------------------------------------------------------------- Linebuf */

static void test_travel_result_message(void) {
    test_net_reset();
    CK_INT(wd_msg_send_travel_result(1, "AN_04", NULL), 1);
    ck_str("travel result ok", test_net_last(),
           "{\"type\":\"travel_result\",\"ok\":true,\"room\":\"AN_04\"}\n");
    test_net_reset();
    CK_INT(wd_msg_send_travel_result(0, "AN_04", "unknown_tent"), 1);
    ck_str("travel result fail", test_net_last(),
           "{\"type\":\"travel_result\",\"ok\":false,\"room\":\"AN_04\",\"error\":\"unknown_tent\"}\n");
    test_net_reset();
    CK_INT(wd_msg_send_travel_result(0, "bad\"room", "unknown_tent"), 1);
    ck_str("travel result escape", test_net_last(),
           "{\"type\":\"travel_result\",\"ok\":false,\"room\":\"bad\\\"room\",\"error\":\"unknown_tent\"}\n");
    test_net_reset();
    test_net_fail_next(1);
    CK_INT(wd_msg_send_travel_result(1, "AN_04", NULL), 0);
}

/* ---------------------------------------------------------------- Backend */

static void test_backend_status(void) {
    test_mem_reset();
    wd_map_mark_unscanned();
    wd_markers_mark_invalid();

    wd_backend b = {0, 0, 0};
    ck_str("status waiting", wd_backend_status(&b), "waiting_for_game");
    b.anchor_found = 1;
    ck_str("status loading", wd_backend_status(&b), "loading_save");
    b.game_ready = 1;
    ck_str("status searching", wd_backend_status(&b), "searching_map");

    wd_map_cand mc;
    memset(&mc, 0, sizeof(mc));
    CK_INT(wd_map_cand_init(&mc), 1);
    uint64_t desc = 0;
    make_map_string(1, "2200000000000000", &desc);
    feed_map_cand(&mc, desc);
    CK_INT(wd_map_adopt(&mc, "status"), 1);
    wd_map_cand_free(&mc);
    ck_str("status no markers", wd_backend_status(&b), "live_no_markers");

    marker_registry_init();
    MarkerTable mt = make_marker_table_slot(64, 3);
    MarkerBuilder mb;
    uint64_t node = build_marker(&mb, "1,1", "R1", "s", "s",
                                 1, 1, 1, 1, 0, 0, 0, 0, 0, 0, NULL);
    marker_table_put(&mt, 0, node);
    marker_set_live_handle(g_marker_anchor, 3);
    CK_INT(wd_markers_discover(), 1);
    ck_str("status live", wd_backend_status(&b), "live");
    wd_markers_mark_invalid();
}

/* --------------------------------------------------------------- Messages */

static void test_messages_state_null(void) {
    test_mem_reset();
    test_profile_set_player(0, 0);
    test_net_reset();
    uint64_t anchor = TEST_MEM_BASE + 0x1000;
    CK_INT(wd_msg_send_state(anchor), 1);
    const char *line = test_net_last();
    ck_contains("state type", line, "\"type\":\"state\"");
    ck_contains("state time", line, "\"t\":1700000000.123");
    ck_contains("state pid", line, "\"pid\":4242");
    char anchorPart[64];
    snprintf(anchorPart, sizeof(anchorPart), "\"globals_anchor\":\"0x%llx\"",
             (unsigned long long)anchor);
    ck_contains("state anchor", line, anchorPart);
    ck_contains("state player null", line, "\"player\":{\"x\":null,\"y\":null}");
    ck_contains("state raw player null", line, "\"raw_player\":{\"x\":null,\"y\":null}");
    ck_contains("state origin", line, "\"room_origin\":{\"x\":0,\"y\":0}");
    ck_contains("state room null", line, "\"saved_room\":null");
    ck_contains("state map_pos null", line, "\"map_pos\":null");
    ck_contains("state clamped", line, "\"map_marker_clamped\":{\"x\":0,\"y\":0}");
    ck_contains("state cell null", line, "\"cell\":null");
    ck_contains("state gametime", line, "\"gametime\":0");
    ck_contains("state currency", line, "\"currency\":0");
    ck_contains("state map_rev", line, "\"map_rev\":");
    CK(test_net_len() > 0 && line[test_net_len() - 1] == '\n');
}

static void test_messages_state_full(void) {
    test_mem_reset();
    const wd_profile *p = test_profile();
    uint64_t px = test_mem_alloc(8, 8);
    uint64_t py = test_mem_alloc(8, 8);
    test_mem_write_double(px, 2560.0);
    test_mem_write_double(py, 1440.0);
    test_profile_set_player(px, py);

    uint64_t anchor = TEST_MEM_BASE + 0x8000;
    test_mem_write_double(anchor + p->globals_currency_offset, 67.5);
    test_mem_write_double(anchor + p->globals_gametime_offset, 1234.5);
    make_rv_string_at(anchor + p->globals_saved_room_offset, "AN_04");
    test_mem_write_double(anchor + p->globals_origin_y_offset, 22.0);
    test_mem_write_double(anchor + p->globals_origin_x_offset, 48.0);
    test_mem_write_double(anchor + p->globals_clamped_y_offset, 23.084);
    test_mem_write_double(anchor + p->globals_clamped_x_offset, 48.639);

    test_net_reset();
    CK_INT(wd_msg_send_state(anchor), 1);
    char expected[1024];
    snprintf(expected, sizeof(expected),
             "{\"type\":\"state\",\"t\":1700000000.123,\"pid\":4242,"
             "\"globals_anchor\":\"0x%llx\","
             "\"player\":{\"x\":2560,\"y\":1440},"
             "\"raw_player\":{\"x\":2560,\"y\":1440},"
             "\"room_origin\":{\"x\":48,\"y\":22},\"saved_room\":\"AN_04\","
             "\"map_pos\":{\"x\":49,\"y\":23},"
             "\"map_marker_clamped\":{\"x\":48.639,\"y\":23.084},"
             "\"cell\":[49,23],\"gametime\":1234.5,\"currency\":67.5,"
             "\"map_rev\":%d}\n",
             (unsigned long long)anchor, wd_map_rev());
    ck_str("full state line", test_net_last(), expected);

    test_net_reset();
    test_net_fail_next(1);
    CK_INT(wd_msg_send_state(anchor), 0);
}

static void test_messages_map(void) {
    test_mem_reset();
    wd_map_mark_unscanned();
    const char *mask = "2200000000000000";
    uint64_t desc = 0;
    make_map_string(1, mask, &desc);
    uint64_t slot = test_mem_alloc(16, 8);
    make_map_slot(slot, desc);

    wd_map_cand mc;
    memset(&mc, 0, sizeof(mc));
    CK_INT(wd_map_cand_init(&mc), 1);
    feed_map_cand(&mc, desc);
    CK_INT(wd_map_adopt(&mc, "messages"), 1);
    wd_map_cand_free(&mc);

    uint64_t hash = wd_fnv1a64((const uint8_t *)mask, 16);
    char expected[512];
    snprintf(expected, sizeof(expected),
             "{\"type\":\"map\",\"map\":{\"len\":16,\"cols\":4,\"rev\":%d,\"nz\":2,"
             "\"hash\":\"%016llx\",\"desc\":\"0x%llx\",\"slots\":[\"0x%llx\"],"
             "\"mask\":\"%s\"}}\n",
             wd_map_rev(), (unsigned long long)hash,
             (unsigned long long)desc, (unsigned long long)slot, mask);
    test_net_reset();
    CK_INT(wd_msg_send_map(), 1);
    ck_str("map message", test_net_last(), expected);
    CK_INT((int)test_net_len(), (int)strlen(expected));

    test_net_reset();
    test_net_fail_next(1);
    CK_INT(wd_msg_send_map(), 0);
}

static void test_messages_hello(void) {
    test_mem_reset();
    wd_map_mark_unscanned();
    wd_markers_mark_invalid();
    test_net_reset();
    wd_msg_force_hello();
    wd_backend b = {0, 0, 0};

    CK_INT(wd_msg_maybe_hello(&b), 1);
    const char *line = test_net_last();
    ck_contains("hello type", line, "{\"type\":\"hello\"");
    ck_contains("hello dll", line, "\"dll\":\"0.6.0\"");
    ck_contains("hello protocol", line, "\"protocol\":1");
    ck_contains("hello profile", line, "\"profile\":\"test-profile\"");
    ck_contains("hello profile name", line, "\"profile_name\":\"Test Profile\"");
    ck_contains("hello version", line, "\"game_version\":\"1.0\"");
    ck_contains("hello build", line, "\"game_build\":\"test-build\"");
    ck_contains("hello source", line, "\"profile_source\":\"exact\"");
    ck_contains("hello match", line, "\"profile_match\":true");
    ck_contains("hello sha", line,
                "\"exe_sha256\":\"aaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaa\"");
    ck_contains("hello size", line, "\"exe_size\":12345");
    ck_contains("hello status", line, "\"status\":\"waiting_for_game\"");
    ck_contains("hello caps", line,
                "\"capabilities\":{\"state\":false,\"map\":false,\"markers\":false,\"commands\":true}");
    CK(test_net_len() > 0 && line[test_net_len() - 1] == '\n');

    int sends = test_net_count();
    CK_INT(wd_msg_maybe_hello(&b), 1);
    CK_INT(test_net_count(), sends);

    b.anchor_found = 1;
    CK_INT(wd_msg_maybe_hello(&b), 1);
    CK_INT(test_net_count(), sends + 1);
    ck_contains("hello loading", test_net_last(), "\"status\":\"loading_save\"");
    ck_contains("hello cap state", test_net_last(),
                "\"capabilities\":{\"state\":true,\"map\":false,\"markers\":false,\"commands\":true}");

    sends = test_net_count();
    CK_INT(wd_msg_maybe_hello(&b), 1);
    CK_INT(test_net_count(), sends);

    wd_msg_force_hello();
    CK_INT(wd_msg_maybe_hello(&b), 1);
    CK_INT(test_net_count(), sends + 1);

    b.game_ready = 1;
    CK_INT(wd_msg_maybe_hello(&b), 1);
    ck_contains("hello searching", test_net_last(), "\"status\":\"searching_map\"");

    test_net_fail_next(1);
    wd_msg_force_hello();
    CK_INT(wd_msg_maybe_hello(&b), 0);
    CK_INT(wd_msg_maybe_hello(&b), 1);

    sends = test_net_count();
    wd_msg_on_connected();
    CK_INT(wd_msg_maybe_hello(&b), 1);
    CK_INT(test_net_count(), sends + 1);
}

static void test_messages_markers(void) {
    test_mem_reset();
    wd_markers_set_anchor(0);
    wd_markers_mark_invalid();
    marker_registry_init();
    MarkerTable mt = make_marker_table_slot(64, 3);
    MarkerBuilder mb;
    uint64_t xrv = 0;
    uint64_t node = build_marker(&mb, "49,23", "AN_04", "s_marker_map_save",
                                 "s_marker_map_save", 49, 23, 49, 22.5,
                                 1, 1, 0, 0, 1, 2, &xrv);
    marker_table_put(&mt, 0, node);
    marker_set_live_handle(g_marker_anchor, 3);

    test_net_reset();
    wd_msg_on_connected();
    CK_INT(wd_markers_discover(), 1);
    CK_INT(test_net_count(), 0);

    CK_INT(wd_msg_poll_markers(), 1);
    const char *expected =
        "{\"type\":\"markers\",\"rev\":1,\"count\":1,\"items\":[{"
        "\"key\":\"49,23\",\"room\":\"AN_04\","
        "\"sprite\":\"s_marker_map_save\",\"sprite_zoom\":\"s_marker_map_save\","
        "\"x\":49,\"y\":23,\"x_zoom\":49,\"y_zoom\":22.5,"
        "\"wave\":true,\"animate\":true,\"animate_small\":false,"
        "\"destroy\":false,\"image_index\":2}]}\n";
    ck_str("markers message", test_net_last(), expected);

    int sends = test_net_count();
    CK_INT(wd_msg_poll_markers(), 1);
    CK_INT(test_net_count(), sends);

    test_mem_write_double(xrv, 50.0);
    CK_INT(wd_msg_poll_markers(), 1);
    CK_INT(test_net_count(), sends + 1);
    ck_contains("markers changed x", test_net_last(), "\"x\":50,");
    ck_contains("markers changed rev", test_net_last(), "\"rev\":2");

    wd_msg_mark_markers_unsent();
    sends = test_net_count();
    CK_INT(wd_msg_poll_markers(), 1);
    CK_INT(test_net_count(), sends + 1);
    ck_contains("markers resend rev", test_net_last(), "\"rev\":2");
    ck_contains("markers resend x", test_net_last(), "\"x\":50,");
    sends = test_net_count();
    CK_INT(wd_msg_poll_markers(), 1);
    CK_INT(test_net_count(), sends);

    // Marker added by the game: the table is repointed for the same live
    // handle and the next poll must emit a full list containing the new marker.
    MarkerTable grown = make_marker_table_slot(128, 3);
    MarkerBuilder mb2;
    uint64_t node2 = build_marker(&mb2, "50,24", "AN_04", "s_star1",
                                  "s_star1", 50, 24, 50, 24.5,
                                  0, 1, 0, 0, 0, 0, NULL);
    marker_table_put(&grown, 0, node);
    marker_table_put(&grown, 1, node2);
    CK_INT(wd_msg_poll_markers(), 1);
    CK_INT(test_net_count(), sends + 1);
    ck_contains("markers rehash count", test_net_last(), "\"count\":2");
    ck_contains("markers rehash new key", test_net_last(), "\"key\":\"50,24\"");
    ck_contains("markers rehash rev", test_net_last(), "\"rev\":3");

    test_net_fail_next(1);
    wd_msg_mark_markers_unsent();
    CK_INT(wd_msg_poll_markers(), 0);
    wd_msg_on_connected();
    CK_INT(wd_msg_poll_markers(), 1);
    ck_contains("markers resend after reconnect", test_net_last(), "\"rev\":3");
    ck_contains("markers resend after reconnect key", test_net_last(), "\"key\":\"50,24\"");

    wd_markers_mark_invalid();
    CK_INT(wd_msg_poll_markers(), -1);
}

/* ------------------------------------------------------------------ Main */

typedef struct {
    const char *name;
    void (*fn)(void);
} TestCase;

int main(void) {
    if (!wd_map_init()) {
        fprintf(stderr, "wd_map_init failed\n");
        return 1;
    }

    static const TestCase tests[] = {
        {"json helpers", test_json},
        {"rvalue decoding", test_rvalue},
        {"player read_raw", test_player_read_raw},
        {"player dynamic resolve", test_player_resolve_dynamic},
        {"globals anchor", test_globals_anchor},
        {"globals block and readiness", test_globals_block_and_ready},
        {"messages state null values", test_messages_state_null},
        {"player filter and last", test_player_filter},
        {"map candidates", test_map_candidates},
        {"map find/adopt/poll", test_map_find_adopt_poll},
        {"markers decode/read/discover", test_markers},
        {"markers bucket chains and static strings", test_markers_collisions_and_static_strings},
        {"markers rehash and restart", test_markers_rehash_and_restart},
        {"markers mask bounds and room rv", test_markers_mask_bounds},
        {"travel errors", test_travel_errors},
        {"travel success and rescan", test_travel_success_and_rescan},
        {"linebuf reassembly", test_linebuf},
        {"command parse and json", test_command_parse_json},
        {"travel result message", test_travel_result_message},
        {"backend status", test_backend_status},
        {"messages state full", test_messages_state_full},
        {"messages map", test_messages_map},
        {"messages hello", test_messages_hello},
        {"messages markers", test_messages_markers},
    };

    int n = (int)(sizeof(tests) / sizeof(tests[0]));
    for (int i = 0; i < n; i++) {
        int before = g_failures;
        tests[i].fn();
        if (g_failures == before) {
            printf("ok - %s\n", tests[i].name);
        } else {
            printf("not ok - %s\n", tests[i].name);
        }
    }
    printf("%d checks, %d failures\n", g_checks, g_failures);
    return g_failures ? 1 : 0;
}
