#ifndef WD_GAME_PLAYER_H
#define WD_GAME_PLAYER_H

int wd_player_read_raw(double *rx, double *ry);
int wd_player_filter(double x, double y, int have_origin, double ox, double oy,
                     double *out_x, double *out_y);
int wd_player_filter_last(double *x, double *y);

#endif
