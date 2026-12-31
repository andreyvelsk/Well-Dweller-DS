#ifndef WD_TEST_STUBS_H
#define WD_TEST_STUBS_H

#include <stdint.h>
#include <stddef.h>
#include "wd_profiles.h"

#define TEST_MEM_BASE 0x10000000ULL
#define TEST_MEM_SIZE (4u * 1024u * 1024u)

void test_mem_reset(void);
uint64_t test_mem_alloc(size_t size, size_t align);
uint8_t *test_mem_at(uint64_t addr, size_t len);
void test_mem_write(uint64_t addr, const void *src, size_t len);
void test_mem_write_u32(uint64_t addr, uint32_t value);
void test_mem_write_u64(uint64_t addr, uint64_t value);
void test_mem_write_double(uint64_t addr, double value);

void test_net_reset(void);
const char *test_net_last(void);
size_t test_net_len(void);
int test_net_count(void);
void test_net_fail_next(int fail);

const wd_profile *test_profile(void);
wd_profile *test_profile_mut(void);
void test_profile_set_player(uint64_t x_addr, uint64_t y_addr);
void test_profile_set_image_base(uint64_t base);
const char *test_last_log(void);

#endif
