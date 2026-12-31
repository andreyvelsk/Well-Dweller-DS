#include "common.h"
#include "platform/log.h"
#include "platform/time_util.h"

static CRITICAL_SECTION g_log_lock;
static int g_log_lock_ready;
static char g_log_path[MAX_PATH];
static int g_log_file_ok;

void wd_log_init(HMODULE self) {
    InitializeCriticalSection(&g_log_lock);
    g_log_lock_ready = 1;
    char base[MAX_PATH];
    DWORD n = GetEnvironmentVariableA("LOCALAPPDATA", base, sizeof(base));
    if (n > 0 && n < sizeof(base)) {
        _snprintf(g_log_path, sizeof(g_log_path), "%s\\WellDweller\\wd_proxy.log", base);
    } else {
        char mod[MAX_PATH];
        GetModuleFileNameA(self, mod, sizeof(mod));
        char *slash = strrchr(mod, '\\');
        if (slash) *slash = 0;
        _snprintf(g_log_path, sizeof(g_log_path), "%s\\wd_proxy.log", mod);
    }
    FILE *f = fopen(g_log_path, "a");
    if (f) {
        g_log_file_ok = 1;
        fclose(f);
    }
}

void wd_log_line(const char *fmt, ...) {
    if (!g_log_lock_ready) return;
    char msg[1024];
    va_list ap;
    va_start(ap, fmt);
    int n = _vsnprintf(msg, sizeof(msg) - 1, fmt, ap);
    va_end(ap);
    if (n < 0) msg[sizeof(msg) - 1] = 0;
    else msg[n < (int)sizeof(msg) ? n : (int)sizeof(msg) - 1] = 0;
    EnterCriticalSection(&g_log_lock);
    if (g_log_file_ok) {
        FILE *f = fopen(g_log_path, "a");
        if (f) {
            uint64_t wms = wd_unix_ms();
            fprintf(f, "[%llu.%03llu pid=%lu] %s\n",
                    (unsigned long long)(wms / 1000ULL),
                    (unsigned long long)(wms % 1000ULL),
                    (unsigned long)GetCurrentProcessId(), msg);
            fclose(f);
        }
    }
    LeaveCriticalSection(&g_log_lock);
}
