#include "common.h"
#include "app/high_scan.h"
#include "platform/scan.h"

/* Background full-range scans (fallback when memory moved high). */

typedef struct {
    volatile LONG state; /* 0 idle, 1 running, 2 done */
    wd_high_job_kind kind;
    uint8_t pat[8];
    size_t plen;
    uint64_t start_addr;
    uint64_t max_addr;
    wd_scan_cb cb;
    void *ctx;
    HANDLE thread;
} high_scan_job;

static high_scan_job g_high_job;

static DWORD WINAPI high_scan_thread(LPVOID arg) {
    high_scan_job *j = (high_scan_job *)arg;
    wd_scan_range(j->pat, j->plen, j->start_addr, j->max_addr, j->cb, j->ctx);
    InterlockedExchange(&j->state, 2);
    return 0;
}

int wd_high_scan_active(void) {
    return InterlockedCompareExchange(&g_high_job.state, 0, 0) != 0;
}

int wd_high_scan_start(wd_high_job_kind kind, const uint8_t *pat, size_t plen,
                       uint64_t start_addr, wd_scan_cb cb, void *ctx) {
    if (InterlockedCompareExchange(&g_high_job.state, 0, 0) != 0) return 0;
    if (plen == 0 || plen > sizeof(g_high_job.pat)) return 0;
    memset(g_high_job.pat, 0, sizeof(g_high_job.pat));
    memcpy(g_high_job.pat, pat, plen);
    g_high_job.plen = plen;
    g_high_job.start_addr = start_addr;
    g_high_job.max_addr = 0;
    g_high_job.kind = kind;
    g_high_job.cb = cb;
    g_high_job.ctx = ctx;
    g_high_job.thread = NULL;
    InterlockedExchange(&g_high_job.state, 1);
    HANDLE h = CreateThread(NULL, 0, high_scan_thread, &g_high_job, 0, NULL);
    if (!h) {
        InterlockedExchange(&g_high_job.state, 0);
        return 0;
    }
    g_high_job.thread = h;
    return 1;
}

wd_high_job_kind wd_high_scan_collect(void) {
    if (InterlockedCompareExchange(&g_high_job.state, 0, 0) != 2) return WD_HIGH_JOB_NONE;
    if (g_high_job.thread) {
        WaitForSingleObject(g_high_job.thread, 1000);
        CloseHandle(g_high_job.thread);
        g_high_job.thread = NULL;
    }
    wd_high_job_kind kind = g_high_job.kind;
    g_high_job.kind = WD_HIGH_JOB_NONE;
    InterlockedExchange(&g_high_job.state, 0);
    return kind;
}
