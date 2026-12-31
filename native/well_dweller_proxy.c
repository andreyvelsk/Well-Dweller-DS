/*
 * Well Dweller live-state proxy DLL (WINMM.dll).
 *
 * Thin DLL entry point. The backend is split by layers under src/:
 *   platform/  Win32, memory reads, scanning, logging, sockets, SHA-256
 *   game/      build profile, GML RValues, globals, player, map, markers
 *   protocol/  JSON helpers and protocol line builders
 *   app/       backend status, background scans, worker orchestration
 *
 * Exports live in src/winmm_proxy.c and winmm_stubs.c.
 */
#include "common.h"
#include "app/worker.h"

BOOL WINAPI DllMain(HINSTANCE hinst, DWORD reason, LPVOID reserved) {
    (void)reserved;
    if (reason == DLL_PROCESS_ATTACH) {
        DisableThreadLibraryCalls(hinst);
        HANDLE h = CreateThread(NULL, 0, wd_worker_thread, (LPVOID)(uintptr_t)hinst, 0, NULL);
        if (h) CloseHandle(h);
    }
    return TRUE;
}
