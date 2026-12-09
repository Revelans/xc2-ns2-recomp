#pragma once
#ifndef _WIN32
#include <windows.h>
#define BCRYPT_USE_SYSTEM_PREFERRED_RNG 0x00000002u
#ifdef __cplusplus
extern "C" {
#endif
NTSTATUS BCryptGenRandom(PVOID hAlgorithm, BYTE* pbBuffer, ULONG cbBuffer, ULONG dwFlags);
#ifdef __cplusplus
}
#endif
#endif
