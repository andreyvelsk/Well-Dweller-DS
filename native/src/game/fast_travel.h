#ifndef WD_GAME_FAST_TRAVEL_H
#define WD_GAME_FAST_TRAVEL_H

#include <stdint.h>
#include <stddef.h>

#define WD_TRAVEL_MARKER_SPRITE "s_marker_map_save"

/* Trigger the game's own fast-travel path to a save-tent marker.
 * room is required; key is optional (used to disambiguate markers in the same
 * room). On success copies the matched marker room into room_out and returns 1.
 * On failure returns 0 and writes a short error code into err. */
int wd_fast_travel(const char *room, const char *key,
                   char *room_out, size_t room_sz,
                   char *err, size_t err_sz);

void wd_fast_travel_reset(void);

#endif
