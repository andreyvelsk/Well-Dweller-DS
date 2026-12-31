#include "common.h"
#include "app/backend.h"
#include "game/map.h"
#include "game/markers.h"

const char *wd_backend_status(const wd_backend *b) {
    if (!b->anchor_found) return "waiting_for_game";
    if (!b->game_ready) return "loading_save";
    if (!wd_map_scanned()) return "searching_map";
    if (!wd_markers_found()) return "live_no_markers";
    return "live";
}
