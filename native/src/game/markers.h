#ifndef WD_GAME_MARKERS_H
#define WD_GAME_MARKERS_H

#include <stdint.h>
#include <stddef.h>

typedef struct {
    char key[80];
    char room[80];
    char sprite[80];
    char sprite_zoom[80];
    double x, y, x_zoom, y_zoom, image_index;
    int has_image_index;
    int wave, animate, animate_small, destroy;
    int valid;
} wd_marker_info;

typedef struct {
    int found;
    int abort;
    int candidates;
    int nodes;
    uint64_t magic_addr;
    uint64_t data;
    uint32_t size;
    int count;
} wd_markers_scan_ctx;

void wd_markers_pattern(uint8_t pat[4]);
void wd_markers_magic_cb(uint64_t hit, const uint8_t *hitchunk, size_t before, void *ctx);
int wd_markers_accept(const wd_markers_scan_ctx *mx);
int wd_markers_discover(void);
int wd_markers_refresh(void);
int wd_markers_read(wd_marker_info *items, int max_items, int *out_count);
int wd_markers_found(void);
void wd_markers_mark_invalid(void);

#endif
