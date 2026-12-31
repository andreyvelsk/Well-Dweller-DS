/*
 * WinMM export stubs for documented WinMM entry points not implemented by
 * the proxy. They keep the DLL loadable if a game update imports another
 * WinMM function, and return a failure/error value rather than falsely
 * reporting success (0 is MMSYSERR_NOERROR for MMRESULT functions).
 *
 * The six functions used by the current build keep their real
 * implementations in well_dweller_proxy.c.
 */
#include <stdint.h>

#ifndef WINAPI
#define WINAPI __stdcall
#endif

#define WD_WINMM_STUB(name, failure) \
    __declspec(dllexport) uintptr_t WINAPI name(void) { return (failure); }

/* LRESULT */
WD_WINMM_STUB(CloseDriver, 0)
/* LRESULT */
WD_WINMM_STUB(DefDriverProc, 0)
/* WINBOOL */
WD_WINMM_STUB(DriverCallback, 0)
/* HMODULE */
WD_WINMM_STUB(DrvGetModuleHandle, 0)
/* HMODULE */
WD_WINMM_STUB(GetDriverModuleHandle, 0)
/* HDRVR */
WD_WINMM_STUB(OpenDriver, 0)
/* WINBOOL */
WD_WINMM_STUB(PlaySound, 0)
/* WINBOOL */
WD_WINMM_STUB(PlaySoundA, 0)
/* WINBOOL */
WD_WINMM_STUB(PlaySoundW, 0)
/* LRESULT */
WD_WINMM_STUB(SendDriverMessage, 0)
/* MMRESULT */
WD_WINMM_STUB(auxGetDevCapsA, 6)
/* MMRESULT */
WD_WINMM_STUB(auxGetDevCapsW, 6)
/* UINT */
WD_WINMM_STUB(auxGetNumDevs, 0)
/* MMRESULT */
WD_WINMM_STUB(auxGetVolume, 6)
/* MMRESULT */
WD_WINMM_STUB(auxOutMessage, 6)
/* MMRESULT */
WD_WINMM_STUB(auxSetVolume, 6)
/* MMRESULT */
WD_WINMM_STUB(joyConfigChanged, 6)
/* MMRESULT */
WD_WINMM_STUB(joyGetDevCapsA, 6)
/* MMRESULT */
WD_WINMM_STUB(joyGetDevCapsW, 6)
/* UINT */
WD_WINMM_STUB(joyGetNumDevs, 0)
/* MMRESULT */
WD_WINMM_STUB(joyGetThreshold, 6)
/* MMRESULT */
WD_WINMM_STUB(joyReleaseCapture, 6)
/* MMRESULT */
WD_WINMM_STUB(joySetCapture, 6)
/* MMRESULT */
WD_WINMM_STUB(joySetThreshold, 6)
/* WINBOOL */
WD_WINMM_STUB(mciDriverNotify, 0)
/* UINT */
WD_WINMM_STUB(mciDriverYield, 0)
/* WINBOOL */
WD_WINMM_STUB(mciExecute, 0)
/* WINBOOL */
WD_WINMM_STUB(mciFreeCommandResource, 0)
/* HTASK */
WD_WINMM_STUB(mciGetCreatorTask, 0)
/* MCIDEVICEID */
WD_WINMM_STUB(mciGetDeviceIDA, 0)
/* MCIDEVICEID */
WD_WINMM_STUB(mciGetDeviceIDFromElementIDA, 0)
/* MCIDEVICEID */
WD_WINMM_STUB(mciGetDeviceIDFromElementIDW, 0)
/* MCIDEVICEID */
WD_WINMM_STUB(mciGetDeviceIDW, 0)
/* DWORD_PTR */
WD_WINMM_STUB(mciGetDriverData, 0)
/* WINBOOL */
WD_WINMM_STUB(mciGetErrorStringA, 0)
/* WINBOOL */
WD_WINMM_STUB(mciGetErrorStringW, 0)
/* YIELDPROC */
WD_WINMM_STUB(mciGetYieldProc, 0)
/* UINT */
WD_WINMM_STUB(mciLoadCommandResource, 0)
/* MCIERROR */
WD_WINMM_STUB(mciSendCommandA, 1)
/* MCIERROR */
WD_WINMM_STUB(mciSendCommandW, 1)
/* MCIERROR */
WD_WINMM_STUB(mciSendStringA, 1)
/* MCIERROR */
WD_WINMM_STUB(mciSendStringW, 1)
/* WINBOOL */
WD_WINMM_STUB(mciSetDriverData, 0)
/* WINBOOL */
WD_WINMM_STUB(mciSetYieldProc, 0)
/* MMRESULT */
WD_WINMM_STUB(midiConnect, 6)
/* MMRESULT */
WD_WINMM_STUB(midiDisconnect, 6)
/* MMRESULT */
WD_WINMM_STUB(midiInAddBuffer, 6)
/* MMRESULT */
WD_WINMM_STUB(midiInClose, 6)
/* MMRESULT */
WD_WINMM_STUB(midiInGetDevCapsA, 6)
/* MMRESULT */
WD_WINMM_STUB(midiInGetDevCapsW, 6)
/* MMRESULT */
WD_WINMM_STUB(midiInGetErrorTextA, 6)
/* MMRESULT */
WD_WINMM_STUB(midiInGetErrorTextW, 6)
/* MMRESULT */
WD_WINMM_STUB(midiInGetID, 6)
/* UINT */
WD_WINMM_STUB(midiInGetNumDevs, 0)
/* MMRESULT */
WD_WINMM_STUB(midiInMessage, 6)
/* MMRESULT */
WD_WINMM_STUB(midiInOpen, 6)
/* MMRESULT */
WD_WINMM_STUB(midiInPrepareHeader, 6)
/* MMRESULT */
WD_WINMM_STUB(midiInReset, 6)
/* MMRESULT */
WD_WINMM_STUB(midiInStart, 6)
/* MMRESULT */
WD_WINMM_STUB(midiInStop, 6)
/* MMRESULT */
WD_WINMM_STUB(midiInUnprepareHeader, 6)
/* MMRESULT */
WD_WINMM_STUB(midiOutCacheDrumPatches, 6)
/* MMRESULT */
WD_WINMM_STUB(midiOutCachePatches, 6)
/* MMRESULT */
WD_WINMM_STUB(midiOutClose, 6)
/* MMRESULT */
WD_WINMM_STUB(midiOutGetDevCapsA, 6)
/* MMRESULT */
WD_WINMM_STUB(midiOutGetDevCapsW, 6)
/* MMRESULT */
WD_WINMM_STUB(midiOutGetErrorTextA, 6)
/* MMRESULT */
WD_WINMM_STUB(midiOutGetErrorTextW, 6)
/* MMRESULT */
WD_WINMM_STUB(midiOutGetID, 6)
/* UINT */
WD_WINMM_STUB(midiOutGetNumDevs, 0)
/* MMRESULT */
WD_WINMM_STUB(midiOutGetVolume, 6)
/* MMRESULT */
WD_WINMM_STUB(midiOutLongMsg, 6)
/* MMRESULT */
WD_WINMM_STUB(midiOutMessage, 6)
/* MMRESULT */
WD_WINMM_STUB(midiOutOpen, 6)
/* MMRESULT */
WD_WINMM_STUB(midiOutPrepareHeader, 6)
/* MMRESULT */
WD_WINMM_STUB(midiOutReset, 6)
/* MMRESULT */
WD_WINMM_STUB(midiOutSetVolume, 6)
/* MMRESULT */
WD_WINMM_STUB(midiOutShortMsg, 6)
/* MMRESULT */
WD_WINMM_STUB(midiOutUnprepareHeader, 6)
/* MMRESULT */
WD_WINMM_STUB(midiStreamClose, 6)
/* MMRESULT */
WD_WINMM_STUB(midiStreamOpen, 6)
/* MMRESULT */
WD_WINMM_STUB(midiStreamOut, 6)
/* MMRESULT */
WD_WINMM_STUB(midiStreamPause, 6)
/* MMRESULT */
WD_WINMM_STUB(midiStreamPosition, 6)
/* MMRESULT */
WD_WINMM_STUB(midiStreamProperty, 6)
/* MMRESULT */
WD_WINMM_STUB(midiStreamRestart, 6)
/* MMRESULT */
WD_WINMM_STUB(midiStreamStop, 6)
/* MMRESULT */
WD_WINMM_STUB(mixerClose, 6)
/* MMRESULT */
WD_WINMM_STUB(mixerGetControlDetailsA, 6)
/* MMRESULT */
WD_WINMM_STUB(mixerGetControlDetailsW, 6)
/* MMRESULT */
WD_WINMM_STUB(mixerGetDevCapsA, 6)
/* MMRESULT */
WD_WINMM_STUB(mixerGetDevCapsW, 6)
/* MMRESULT */
WD_WINMM_STUB(mixerGetID, 6)
/* MMRESULT */
WD_WINMM_STUB(mixerGetLineControlsA, 6)
/* MMRESULT */
WD_WINMM_STUB(mixerGetLineControlsW, 6)
/* MMRESULT */
WD_WINMM_STUB(mixerGetLineInfoA, 6)
/* MMRESULT */
WD_WINMM_STUB(mixerGetLineInfoW, 6)
/* UINT */
WD_WINMM_STUB(mixerGetNumDevs, 0)
/* DWORD */
WD_WINMM_STUB(mixerMessage, 0)
/* MMRESULT */
WD_WINMM_STUB(mixerOpen, 6)
/* MMRESULT */
WD_WINMM_STUB(mixerSetControlDetails, 6)
/* UINT */
WD_WINMM_STUB(mmDrvInstall, 0)
/* MMRESULT */
WD_WINMM_STUB(mmioAdvance, 6)
/* MMRESULT */
WD_WINMM_STUB(mmioAscend, 6)
/* MMRESULT */
WD_WINMM_STUB(mmioClose, 6)
/* MMRESULT */
WD_WINMM_STUB(mmioCreateChunk, 6)
/* MMRESULT */
WD_WINMM_STUB(mmioDescend, 6)
/* MMRESULT */
WD_WINMM_STUB(mmioFlush, 6)
/* MMRESULT */
WD_WINMM_STUB(mmioGetInfo, 6)
/* LPMMIOPROC */
WD_WINMM_STUB(mmioInstallIOProcA, 0)
/* LPMMIOPROC */
WD_WINMM_STUB(mmioInstallIOProcW, 0)
/* HMMIO */
WD_WINMM_STUB(mmioOpenA, 0)
/* HMMIO */
WD_WINMM_STUB(mmioOpenW, 0)
/* LONG */
WD_WINMM_STUB(mmioRead, (uintptr_t)-1)
/* MMRESULT */
WD_WINMM_STUB(mmioRenameA, 6)
/* MMRESULT */
WD_WINMM_STUB(mmioRenameW, 6)
/* LONG */
WD_WINMM_STUB(mmioSeek, (uintptr_t)-1)
/* LRESULT */
WD_WINMM_STUB(mmioSendMessage, 0)
/* MMRESULT */
WD_WINMM_STUB(mmioSetBuffer, 6)
/* MMRESULT */
WD_WINMM_STUB(mmioSetInfo, 6)
/* FOURCC */
WD_WINMM_STUB(mmioStringToFOURCCA, 0)
/* FOURCC */
WD_WINMM_STUB(mmioStringToFOURCCW, 0)
/* LONG */
WD_WINMM_STUB(mmioWrite, (uintptr_t)-1)
/* UINT */
WD_WINMM_STUB(mmsystemGetVersion, 0)
/* WINBOOL */
WD_WINMM_STUB(sndPlaySoundA, 0)
/* WINBOOL */
WD_WINMM_STUB(sndPlaySoundW, 0)
/* MMRESULT */
WD_WINMM_STUB(timeGetSystemTime, 6)
/* MMRESULT */
WD_WINMM_STUB(timeKillEvent, 6)
/* MMRESULT */
WD_WINMM_STUB(timeSetEvent, 6)
/* MMRESULT */
WD_WINMM_STUB(waveInAddBuffer, 6)
/* MMRESULT */
WD_WINMM_STUB(waveInClose, 6)
/* MMRESULT */
WD_WINMM_STUB(waveInGetDevCapsA, 6)
/* MMRESULT */
WD_WINMM_STUB(waveInGetDevCapsW, 6)
/* MMRESULT */
WD_WINMM_STUB(waveInGetErrorTextA, 6)
/* MMRESULT */
WD_WINMM_STUB(waveInGetErrorTextW, 6)
/* MMRESULT */
WD_WINMM_STUB(waveInGetID, 6)
/* UINT */
WD_WINMM_STUB(waveInGetNumDevs, 0)
/* MMRESULT */
WD_WINMM_STUB(waveInGetPosition, 6)
/* MMRESULT */
WD_WINMM_STUB(waveInMessage, 6)
/* MMRESULT */
WD_WINMM_STUB(waveInOpen, 6)
/* MMRESULT */
WD_WINMM_STUB(waveInPrepareHeader, 6)
/* MMRESULT */
WD_WINMM_STUB(waveInReset, 6)
/* MMRESULT */
WD_WINMM_STUB(waveInStart, 6)
/* MMRESULT */
WD_WINMM_STUB(waveInStop, 6)
/* MMRESULT */
WD_WINMM_STUB(waveInUnprepareHeader, 6)
/* MMRESULT */
WD_WINMM_STUB(waveOutBreakLoop, 6)
/* MMRESULT */
WD_WINMM_STUB(waveOutClose, 6)
/* MMRESULT */
WD_WINMM_STUB(waveOutGetDevCapsA, 6)
/* MMRESULT */
WD_WINMM_STUB(waveOutGetDevCapsW, 6)
/* MMRESULT */
WD_WINMM_STUB(waveOutGetErrorTextA, 6)
/* MMRESULT */
WD_WINMM_STUB(waveOutGetErrorTextW, 6)
/* MMRESULT */
WD_WINMM_STUB(waveOutGetID, 6)
/* UINT */
WD_WINMM_STUB(waveOutGetNumDevs, 0)
/* MMRESULT */
WD_WINMM_STUB(waveOutGetPitch, 6)
/* MMRESULT */
WD_WINMM_STUB(waveOutGetPlaybackRate, 6)
/* MMRESULT */
WD_WINMM_STUB(waveOutGetPosition, 6)
/* MMRESULT */
WD_WINMM_STUB(waveOutGetVolume, 6)
/* MMRESULT */
WD_WINMM_STUB(waveOutMessage, 6)
/* MMRESULT */
WD_WINMM_STUB(waveOutOpen, 6)
/* MMRESULT */
WD_WINMM_STUB(waveOutPause, 6)
/* MMRESULT */
WD_WINMM_STUB(waveOutPrepareHeader, 6)
/* MMRESULT */
WD_WINMM_STUB(waveOutReset, 6)
/* MMRESULT */
WD_WINMM_STUB(waveOutRestart, 6)
/* MMRESULT */
WD_WINMM_STUB(waveOutSetPitch, 6)
/* MMRESULT */
WD_WINMM_STUB(waveOutSetPlaybackRate, 6)
/* MMRESULT */
WD_WINMM_STUB(waveOutSetVolume, 6)
/* MMRESULT */
WD_WINMM_STUB(waveOutUnprepareHeader, 6)
/* MMRESULT */
WD_WINMM_STUB(waveOutWrite, 6)
