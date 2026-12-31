#ifndef WD_PLATFORM_SCAN_H
#define WD_PLATFORM_SCAN_H

#include <stdint.h>
#include <stddef.h>

typedef void (*wd_scan_cb)(uint64_t addr, const uint8_t *hit, size_t before, void *ctx);

void wd_scan_range(const uint8_t *pat, size_t plen, uint64_t start_addr,
                   uint64_t max_addr, wd_scan_cb cb, void *ctx);
void wd_scan_memory(const uint8_t *pat, size_t plen, uint64_t max_addr,
                    wd_scan_cb cb, void *ctx);

#endif
