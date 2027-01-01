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
    uint64_t room_rv; /* address of the live room RValue in the marker struct */
} wd_marker_info;

void wd_markers_set_anchor(uint64_t anchor);
int wd_markers_discover(void);
int wd_markers_read(wd_marker_info *items, int max_items, int *out_count);
int wd_markers_found(void);
void wd_markers_mark_invalid(void);

#endif
