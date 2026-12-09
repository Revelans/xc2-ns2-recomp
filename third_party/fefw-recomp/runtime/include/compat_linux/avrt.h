#pragma once
#ifndef _WIN32
#include <windows.h>
static inline HANDLE AvSetMmThreadCharacteristicsW(LPCWSTR, LPDWORD taskIndex) {
    if (taskIndex) *taskIndex = 1;
    return (HANDLE)(intptr_t)1;
}
static inline HANDLE AvSetMmThreadCharacteristicsA(LPCSTR, LPDWORD taskIndex) {
    if (taskIndex) *taskIndex = 1;
    return (HANDLE)(intptr_t)1;
}
static inline BOOL AvRevertMmThreadCharacteristics(HANDLE) { return TRUE; }
#endif
