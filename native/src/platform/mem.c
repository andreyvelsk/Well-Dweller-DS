#include "common.h"
#include "platform/mem.h"

int wd_ptr_ok(uint64_t p) {
    return p >= WD_PTR_MIN && p < WD_SCAN_MAX;
}

int wd_range_readable(uint64_t addr, size_t n) {
    if (n == 0) return 1;
    uint64_t a = addr;
    uint64_t end = addr + (uint64_t)n;
    if (end < addr) return 0;
    while (a < end) {
        MEMORY_BASIC_INFORMATION mbi;
        if (!VirtualQuery((LPCVOID)(uintptr_t)a, &mbi, sizeof(mbi))) return 0;
        if (mbi.State != MEM_COMMIT) return 0;
        DWORD p = mbi.Protect;
        if (p & (PAGE_NOACCESS | PAGE_GUARD)) return 0;
        DWORD readable = PAGE_READONLY | PAGE_READWRITE | PAGE_WRITECOPY |
                         PAGE_EXECUTE_READ | PAGE_EXECUTE_READWRITE | PAGE_EXECUTE_WRITECOPY;
        if (!(p & readable)) return 0;
        uint64_t base = (uint64_t)(uintptr_t)mbi.BaseAddress;
        uint64_t rend = base + (uint64_t)mbi.RegionSize;
        if (rend <= a) return 0;
        a = rend < end ? rend : end;
    }
    return 1;
}

int wd_rpm(uint64_t addr, void *buf, size_t n) {
    if (!wd_range_readable(addr, n)) return 0;
    SIZE_T got = 0;
    if (!ReadProcessMemory(GetCurrentProcess(), (LPCVOID)(uintptr_t)addr, buf, n, &got)) return 0;
    return got == n;
}

int wd_read_u32(uint64_t addr, uint32_t *out) {
    return wd_rpm(addr, out, 4);
}

int wd_parse_double(const uint8_t *p, double *out) {
    double v;
    memcpy(&v, p, 8);
    if (!(v == v) || v > 1e300 || v < -1e300) return 0;
    *out = v;
    return 1;
}
