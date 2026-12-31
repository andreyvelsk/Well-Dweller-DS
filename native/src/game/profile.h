#ifndef WD_GAME_PROFILE_H
#define WD_GAME_PROFILE_H

#include "wd_profiles.h"

void wd_profile_select(void);
const wd_profile *wd_profile_current(void);
int wd_profile_is_exact(void);
const char *wd_profile_exe_sha256(void);
uint64_t wd_profile_exe_size(void);
int wd_profile_has_fingerprint(void);
uint64_t wd_profile_image_base(void);
uint64_t wd_player_x_address(void);
uint64_t wd_player_y_address(void);
uint32_t wd_map_length(void);
uint32_t wd_map_columns(void);

#endif
