#ifndef WD_GAME_MAP_H
#define WD_GAME_MAP_H

#include <stdint.h>
#include <stddef.h>

typedef struct {
    uint8_t *data;
    uint8_t *scratch;
    int found;
    int nz;
    uint32_t rc;
    uint64_t desc;
    uint64_t buf;
} wd_map_cand;

int wd_map_init(void);
int wd_map_cand_init(wd_map_cand *mc);
void wd_map_cand_free(wd_map_cand *mc);
void wd_map_cand_reset(wd_map_cand *mc);
void wd_map_cand_cb(uint64_t hit, const uint8_t *hitchunk, size_t before, void *ctx);
int wd_map_find_best(wd_map_cand *mc);
int wd_map_adopt(const wd_map_cand *mc, const char *why);
int wd_map_poll(void);

int wd_map_scanned(void);
int wd_map_rc(void);
int wd_map_rev(void);
int wd_map_nz(void);
uint64_t wd_map_desc(void);
const uint8_t *wd_map_data(void);
int wd_map_slots(uint64_t *out, int cap);
void wd_map_mark_unscanned(void);

#endif
