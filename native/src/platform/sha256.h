#ifndef WD_PLATFORM_SHA256_H
#define WD_PLATFORM_SHA256_H

#include <stdint.h>
#include <stddef.h>

typedef struct {
    uint32_t state[8];
    uint64_t bitlen;
    uint8_t data[64];
    size_t datalen;
} wd_sha256_ctx;

void wd_sha256_init(wd_sha256_ctx *ctx);
void wd_sha256_update(wd_sha256_ctx *ctx, const uint8_t *data, size_t len);
void wd_sha256_final(wd_sha256_ctx *ctx, uint8_t out[32]);

#endif
