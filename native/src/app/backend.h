#ifndef WD_APP_BACKEND_H
#define WD_APP_BACKEND_H

typedef struct {
    int anchor_found;
    int game_ready;
    int new_game_mode;
} wd_backend;

const char *wd_backend_status(const wd_backend *b);

#endif
