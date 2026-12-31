#ifndef WD_GAME_GLOBALS_H
#define WD_GAME_GLOBALS_H

#include <stdint.h>
#include <stddef.h>

typedef struct {
    uint64_t addr;
    int found;
} wd_anchor_ctx;

void wd_globals_anchor_cb(uint64_t addr, const uint8_t *hit, size_t before, void *ctx);
uint64_t wd_globals_locate_low(void);
uint64_t wd_globals_block_offset(int64_t rel_offset);
int wd_globals_read_block(uint64_t anchor, uint8_t *blk, size_t cap);
int wd_globals_state_ready(uint64_t anchor, char *room_out, size_t roomsz);

#endif
