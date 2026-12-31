#ifndef WD_APP_HIGH_SCAN_H
#define WD_APP_HIGH_SCAN_H

#include <stdint.h>
#include <stddef.h>
#include "platform/scan.h"

typedef enum {
    WD_HIGH_JOB_NONE = 0,
    WD_HIGH_JOB_ANCHOR,
    WD_HIGH_JOB_MAP,
    WD_HIGH_JOB_MARKERS
} wd_high_job_kind;

int wd_high_scan_active(void);
int wd_high_scan_start(wd_high_job_kind kind, const uint8_t *pat, size_t plen,
                       uint64_t start_addr, wd_scan_cb cb, void *ctx);
wd_high_job_kind wd_high_scan_collect(void);

#endif
