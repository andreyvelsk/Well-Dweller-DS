#ifndef WD_GAME_PLAYER_H
#define WD_GAME_PLAYER_H

int wd_player_read_raw(double *rx, double *ry);
int wd_player_resolve_from_globals(double origin_x, double origin_y,
                                   double clamped_x, double clamped_y);
void wd_player_reset_resolution(void);
int wd_player_filter(double x, double y, int have_origin, double ox, double oy,
                     double *out_x, double *out_y);
int wd_player_filter_last(double *x, double *y);

#endif
