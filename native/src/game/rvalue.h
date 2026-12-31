#ifndef WD_GAME_RVALUE_H
#define WD_GAME_RVALUE_H

#include <stdint.h>
#include <stddef.h>

int wd_rv_kind(const uint8_t *rv, uint64_t *payload, uint32_t *kind_out);
int wd_parse_rv_str(const uint8_t *rv, char *out, size_t outsz);
int wd_rv_string_at(uint64_t rv_addr, char *out, size_t outsz);
int wd_rv_real_at(uint64_t rv_addr, double *out);
int wd_rv_bool_at(uint64_t rv_addr, int *out);

#endif
