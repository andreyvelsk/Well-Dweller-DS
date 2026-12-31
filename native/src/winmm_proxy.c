#include "common.h"

/* ------------------------------------------------------------------ */
/* WINMM exports used by WellDweller.exe                               */
/* ------------------------------------------------------------------ */

typedef struct {
    UINT wPeriodMin;
    UINT wPeriodMax;
} WD_TIMECAPS;

typedef struct {
    UINT wMid;
    UINT wPid;
    CHAR szPname[32];
    UINT wXpos;
    UINT wYpos;
    UINT wZpos;
    UINT wButtons;
} WD_JOYINFO;

typedef struct {
    DWORD dwSize;
    DWORD dwFlags;
    DWORD dwXpos;
    DWORD dwYpos;
    DWORD dwZpos;
    DWORD dwRpos;
    DWORD dwUpos;
    DWORD dwVpos;
    DWORD dwButtons;
    DWORD dwButtonNumber;
    DWORD dwPOV;
    DWORD dwReserved1;
    DWORD dwReserved2;
} WD_JOYINFOEX;

#define WD_JOYERR_UNPLUGGED 167
#define WD_TIMERR_NOCANDO 97

__declspec(dllexport) DWORD WINAPI timeGetTime(void) {
    return GetTickCount();
}

__declspec(dllexport) UINT WINAPI timeBeginPeriod(UINT uPeriod) {
    (void)uPeriod;
    return 0;
}

__declspec(dllexport) UINT WINAPI timeEndPeriod(UINT uPeriod) {
    (void)uPeriod;
    return 0;
}

__declspec(dllexport) UINT WINAPI timeGetDevCaps(WD_TIMECAPS *ptc, UINT cbtc) {
    if (!ptc || cbtc < sizeof(WD_TIMECAPS)) return WD_TIMERR_NOCANDO;
    ptc->wPeriodMin = 1;
    ptc->wPeriodMax = 1000000;
    return 0;
}

__declspec(dllexport) UINT WINAPI joyGetPos(UINT uJoyID, WD_JOYINFO *pji) {
    (void)uJoyID;
    (void)pji;
    return WD_JOYERR_UNPLUGGED;
}

__declspec(dllexport) UINT WINAPI joyGetPosEx(UINT uJoyID, WD_JOYINFOEX *pji) {
    (void)uJoyID;
    (void)pji;
    return WD_JOYERR_UNPLUGGED;
}
