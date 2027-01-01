#ifndef WD_PLATFORM_MEM_H
#define WD_PLATFORM_MEM_H

#include <stdint.h>
#include <stddef.h>

int wd_ptr_ok(uint64_t p);
int wd_range_readable(uint64_t addr, size_t n);
int wd_range_writable(uint64_t addr, size_t n);
int wd_rpm(uint64_t addr, void *buf, size_t n);
int wd_wpm(uint64_t addr, const void *buf, size_t n);
int wd_u32_increment(uint64_t addr);
int wd_read_u32(uint64_t addr, uint32_t *out);
int wd_parse_double(const uint8_t *p, double *out);

#endif
