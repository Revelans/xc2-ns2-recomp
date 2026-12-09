#pragma once
#ifndef _WIN32
#include <windows.h>
#define TH32CS_SNAPTHREAD 0x00000004u
#define TH32CS_SNAPMODULE 0x00000008u
typedef struct tagTHREADENTRY32 {
    DWORD dwSize;
    DWORD cntUsage;
    DWORD th32ThreadID;
    DWORD th32OwnerProcessID;
    LONG  tpBasePri;
    LONG  tpDeltaPri;
    DWORD dwFlags;
} THREADENTRY32, *LPTHREADENTRY32;
static inline HANDLE CreateToolhelp32Snapshot(DWORD, DWORD) { return INVALID_HANDLE_VALUE; }
static inline BOOL Thread32First(HANDLE, LPTHREADENTRY32) { return FALSE; }
static inline BOOL Thread32Next(HANDLE, LPTHREADENTRY32) { return FALSE; }
#endif
