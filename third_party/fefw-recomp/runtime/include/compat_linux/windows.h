#pragma once
#ifndef _WIN32

#include <stdint.h>
#include <stddef.h>
#include <stdbool.h>
#include <stdlib.h>
#include <string.h>
#include <stdio.h>
#include <errno.h>
#include <time.h>
#include <unistd.h>
#include <fcntl.h>
#include <pthread.h>
#include <sched.h>
#include <dlfcn.h>
#include <sys/mman.h>
#include <sys/stat.h>
#include <sys/types.h>
#include <sys/syscall.h>
#include <linux/futex.h>
#include <intrin.h>

// Basic Win32 scalar & handle types
typedef int                 BOOL;
typedef unsigned char       BYTE;
typedef unsigned short      WORD;
typedef uint32_t            DWORD;
typedef uint64_t            DWORD64;
typedef uint64_t            QWORD;
typedef int32_t             LONG;
typedef uint32_t            ULONG;
typedef int64_t             LONGLONG;
typedef uint64_t            ULONGLONG;
typedef int64_t             LONG64;
typedef uint64_t            ULONG64;
typedef size_t              SIZE_T;
typedef ptrdiff_t           SSIZE_T;
typedef uintptr_t           ULONG_PTR;
typedef uintptr_t           DWORD_PTR;
typedef intptr_t            LONG_PTR;
typedef uintptr_t           UINT_PTR;
typedef intptr_t            INT_PTR;
typedef unsigned int        UINT;
typedef int                 INT;
typedef short               SHORT;
typedef unsigned short      USHORT;
typedef char                CHAR;
typedef unsigned char       UCHAR;
typedef wchar_t             WCHAR;
typedef void                VOID;
typedef void*               PVOID;
typedef void*               LPVOID;
typedef const void*         LPCVOID;
typedef char*               LPSTR;
typedef const char*         LPCSTR;
typedef wchar_t*            LPWSTR;
typedef const wchar_t*      LPCWSTR;
typedef BYTE*               LPBYTE;
typedef DWORD*              LPDWORD;
typedef DWORD*              PDWORD;
typedef ULONG*              PULONG;
typedef ULONG64*            PULONG64;
typedef BOOL*               LPBOOL;
typedef LONG                HRESULT;
typedef LONG                NTSTATUS;
typedef void*               HANDLE;
typedef HANDLE              HMODULE;
typedef HANDLE              HINSTANCE;
typedef HANDLE              HWND;
typedef HANDLE              HDC;
typedef HANDLE              HMONITOR;
typedef intptr_t            (*FARPROC)(void);

#ifndef TRUE
#define TRUE 1
#endif
#ifndef FALSE
#define FALSE 0
#endif
#ifndef WINAPI
#define WINAPI
#endif
#ifndef CALLBACK
#define CALLBACK
#endif
#ifndef APIENTRY
#define APIENTRY
#endif
#ifndef MAX_PATH
#define MAX_PATH 4096
#endif
#ifndef INVALID_HANDLE_VALUE
#define INVALID_HANDLE_VALUE ((HANDLE)(intptr_t)-1)
#endif
#ifndef INFINITE
#define INFINITE 0xFFFFFFFFu
#endif

// HRESULT / Error codes
#define S_OK                        ((HRESULT)0L)
#define S_FALSE                     ((HRESULT)1L)
#define E_FAIL                      ((HRESULT)0x80004005L)
#define E_INVALIDARG                ((HRESULT)0x80070057L)
#define E_NOTIMPL                   ((HRESULT)0x80004001L)
#define E_OUTOFMEMORY               ((HRESULT)0x8007000EL)
#define SUCCEEDED(hr)               (((HRESULT)(hr)) >= 0)
#define FAILED(hr)                  (((HRESULT)(hr)) < 0)

#define ERROR_SUCCESS               0u
#define ERROR_FILE_NOT_FOUND        2u
#define ERROR_PATH_NOT_FOUND        3u
#define ERROR_ACCESS_DENIED         5u
#define ERROR_INVALID_HANDLE        6u
#define ERROR_NOT_ENOUGH_MEMORY     8u
#define ERROR_INVALID_PARAMETER     87u
#define ERROR_INSUFFICIENT_BUFFER   122u
#define ERROR_MOD_NOT_FOUND         126u
#define ERROR_ALREADY_EXISTS        183u
#define ERROR_ENVVAR_NOT_FOUND      203u
#define ERROR_TIMEOUT               1460u

// Wait return codes
#define WAIT_OBJECT_0               0x00000000u
#define WAIT_ABANDONED              0x00000080u
#define WAIT_TIMEOUT                0x00000102u
#define WAIT_FAILED                 0xFFFFFFFFu

// Memory protection & allocation constants
#define PAGE_NOACCESS               0x01u
#define PAGE_READONLY               0x02u
#define PAGE_READWRITE              0x04u
#define PAGE_WRITECOPY              0x08u
#define PAGE_EXECUTE                0x10u
#define PAGE_EXECUTE_READ           0x20u
#define PAGE_EXECUTE_READWRITE      0x40u
#define PAGE_EXECUTE_WRITECOPY      0x80u
#define PAGE_GUARD                  0x100u

#define MEM_COMMIT                  0x00001000u
#define MEM_RESERVE                 0x00002000u
#define MEM_DECOMMIT                0x00004000u
#define MEM_RELEASE                 0x00008000u
#define MEM_FREE                    0x00010000u
#define MEM_PRIVATE                 0x00020000u
#define MEM_MAPPED                  0x00040000u
#define MEM_RESET                   0x00080000u
#define MEM_WRITE_WATCH             0x00200000u

// File creation/access flags
#define GENERIC_READ                0x80000000u
#define GENERIC_WRITE               0x40000000u
#define FILE_SHARE_READ             0x00000001u
#define FILE_SHARE_WRITE            0x00000002u
#define FILE_SHARE_DELETE           0x00000004u
#define CREATE_NEW                  1u
#define CREATE_ALWAYS               2u
#define OPEN_EXISTING               3u
#define OPEN_ALWAYS                 4u
#define TRUNCATE_EXISTING           5u
#define FILE_ATTRIBUTE_NORMAL       0x00000080u
#define FILE_ATTRIBUTE_DIRECTORY    0x00000010u
#define INVALID_FILE_ATTRIBUTES     0xFFFFFFFFu
#define FILE_BEGIN                  0u
#define FILE_CURRENT                1u
#define FILE_END                    2u

// Thread priorities
#define THREAD_PRIORITY_IDLE            (-15)
#define THREAD_PRIORITY_LOWEST          (-2)
#define THREAD_PRIORITY_BELOW_NORMAL    (-1)
#define THREAD_PRIORITY_NORMAL          0
#define THREAD_PRIORITY_ABOVE_NORMAL    1
#define THREAD_PRIORITY_HIGHEST         2
#define THREAD_PRIORITY_TIME_CRITICAL   15

// Standard handles
#define STD_INPUT_HANDLE            ((DWORD)-10)
#define STD_OUTPUT_HANDLE           ((DWORD)-11)
#define STD_ERROR_HANDLE            ((DWORD)-12)

// Large integer & time structs
typedef union _LARGE_INTEGER {
    struct { DWORD LowPart; LONG HighPart; };
    struct { DWORD LowPart; LONG HighPart; } u;
    LONGLONG QuadPart;
} LARGE_INTEGER, *PLARGE_INTEGER;

typedef union _ULARGE_INTEGER {
    struct { DWORD LowPart; DWORD HighPart; };
    struct { DWORD LowPart; DWORD HighPart; } u;
    ULONGLONG QuadPart;
} ULARGE_INTEGER, *PULARGE_INTEGER;

typedef struct _FILETIME {
    DWORD dwLowDateTime;
    DWORD dwHighDateTime;
} FILETIME, *PFILETIME, *LPFILETIME;

typedef struct _SYSTEMTIME {
    WORD wYear;
    WORD wMonth;
    WORD wDayOfWeek;
    WORD wDay;
    WORD wHour;
    WORD wMinute;
    WORD wSecond;
    WORD wMilliseconds;
} SYSTEMTIME, *PSYSTEMTIME, *LPSYSTEMTIME;

typedef struct _SYSTEM_INFO {
    DWORD dwOemId;
    DWORD dwPageSize;
    LPVOID lpMinimumApplicationAddress;
    LPVOID lpMaximumApplicationAddress;
    DWORD_PTR dwActiveProcessorMask;
    DWORD dwNumberOfProcessors;
    DWORD dwProcessorType;
    DWORD dwAllocationGranularity;
    WORD wProcessorLevel;
    WORD wProcessorRevision;
} SYSTEM_INFO, *LPSYSTEM_INFO;

typedef struct _MEMORY_BASIC_INFORMATION {
    PVOID  BaseAddress;
    PVOID  AllocationBase;
    DWORD  AllocationProtect;
    WORD   PartitionId;
    SIZE_T RegionSize;
    DWORD  State;
    DWORD  Protect;
    DWORD  Type;
} MEMORY_BASIC_INFORMATION, *PMEMORY_BASIC_INFORMATION;

typedef struct _SECURITY_ATTRIBUTES {
    DWORD  nLength;
    LPVOID lpSecurityDescriptor;
    BOOL   bInheritHandle;
} SECURITY_ATTRIBUTES, *PSECURITY_ATTRIBUTES, *LPSECURITY_ATTRIBUTES;

typedef struct _OVERLAPPED {
    ULONG_PTR Internal;
    ULONG_PTR InternalHigh;
    union {
        struct { DWORD Offset; DWORD OffsetHigh; };
        PVOID Pointer;
    };
    HANDLE hEvent;
} OVERLAPPED, *LPOVERLAPPED;

typedef struct _RECT {
    LONG left;
    LONG top;
    LONG right;
    LONG bottom;
} RECT, *PRECT, *LPRECT;

typedef struct _POINT {
    LONG x;
    LONG y;
} POINT, *PPOINT, *LPPOINT;

// Synchronization structs (zero-initialized, futex-backed, Astral Chain style)
typedef struct _RTL_SRWLOCK {
    PVOID Ptr;
} SRWLOCK, *PSRWLOCK;
#define SRWLOCK_INIT {0}

typedef struct _RTL_CONDITION_VARIABLE {
    PVOID Ptr;
} CONDITION_VARIABLE, *PCONDITION_VARIABLE;
#define CONDITION_VARIABLE_INIT {0}
#define CONDITION_VARIABLE_LOCKMODE_SHARED 0x1u

typedef struct _CRITICAL_SECTION {
    SRWLOCK lock;
    uint32_t owner_tid;
    uint32_t recursion;
} CRITICAL_SECTION, *PCRITICAL_SECTION, *LPCRITICAL_SECTION;

typedef DWORD (WINAPI *LPTHREAD_START_ROUTINE)(LPVOID lpThreadParameter);

// String / CRT compatibility macros
#ifndef _stricmp
#define _stricmp strcasecmp
#endif
#ifndef _strnicmp
#define _strnicmp strncasecmp
#endif
#ifndef _strdup
#define _strdup strdup
#endif
#ifndef _vsnprintf
#define _vsnprintf vsnprintf
#endif
#ifndef _snprintf
#define _snprintf snprintf
#endif
#ifndef sprintf_s
#define sprintf_s snprintf
#endif
#ifndef _countof
#define _countof(arr) (sizeof(arr) / sizeof((arr)[0]))
#endif

// Interlocked intrinsics
static inline LONG InterlockedIncrement(volatile LONG* p) { return __atomic_add_fetch(p, 1, __ATOMIC_SEQ_CST); }
static inline LONG InterlockedDecrement(volatile LONG* p) { return __atomic_sub_fetch(p, 1, __ATOMIC_SEQ_CST); }
static inline LONG InterlockedExchange(volatile LONG* p, LONG v) { return __atomic_exchange_n(p, v, __ATOMIC_SEQ_CST); }
static inline LONG InterlockedExchangeAdd(volatile LONG* p, LONG v) { return __atomic_fetch_add(p, v, __ATOMIC_SEQ_CST); }
static inline LONG InterlockedCompareExchange(volatile LONG* p, LONG exch, LONG comp) {
    __atomic_compare_exchange_n(p, &comp, exch, 0, __ATOMIC_SEQ_CST, __ATOMIC_SEQ_CST);
    return comp;
}
static inline LONGLONG InterlockedIncrement64(volatile LONGLONG* p) { return __atomic_add_fetch(p, 1, __ATOMIC_SEQ_CST); }
static inline LONGLONG InterlockedDecrement64(volatile LONGLONG* p) { return __atomic_sub_fetch(p, 1, __ATOMIC_SEQ_CST); }
static inline LONGLONG InterlockedExchange64(volatile LONGLONG* p, LONGLONG v) { return __atomic_exchange_n(p, v, __ATOMIC_SEQ_CST); }
static inline LONGLONG InterlockedExchangeAdd64(volatile LONGLONG* p, LONGLONG v) { return __atomic_fetch_add(p, v, __ATOMIC_SEQ_CST); }
static inline LONGLONG InterlockedCompareExchange64(volatile LONGLONG* p, LONGLONG exch, LONGLONG comp) {
    __atomic_compare_exchange_n(p, &comp, exch, 0, __ATOMIC_SEQ_CST, __ATOMIC_SEQ_CST);
    return comp;
}
static inline PVOID InterlockedExchangePointer(PVOID volatile* p, PVOID v) { return __atomic_exchange_n(p, v, __ATOMIC_SEQ_CST); }
static inline PVOID InterlockedCompareExchangePointer(PVOID volatile* p, PVOID exch, PVOID comp) {
    __atomic_compare_exchange_n(p, &comp, exch, 0, __ATOMIC_SEQ_CST, __ATOMIC_SEQ_CST);
    return comp;
}
static inline void YieldProcessor(void) { __builtin_ia32_pause(); }

#ifdef __cplusplus
extern "C" {
#endif

// Error handling
DWORD GetLastError(void);
void  SetLastError(DWORD dwErrCode);

// Time & sleep
BOOL      QueryPerformanceCounter(LARGE_INTEGER* lpPerformanceCount);
BOOL      QueryPerformanceFrequency(LARGE_INTEGER* lpFrequency);
ULONGLONG GetTickCount64(void);
DWORD     GetTickCount(void);
void      Sleep(DWORD dwMilliseconds);
BOOL      SwitchToThread(void);
void      GetLocalTime(LPSYSTEMTIME lpSystemTime);
void      GetSystemTime(LPSYSTEMTIME lpSystemTime);
void      GetSystemTimeAsFileTime(LPFILETIME lpSystemTimeAsFileTime);

// SRWLOCK & CONDITION_VARIABLE & CRITICAL_SECTION
void InitializeSRWLock(PSRWLOCK SRWLock);
void AcquireSRWLockExclusive(PSRWLOCK SRWLock);
void ReleaseSRWLockExclusive(PSRWLOCK SRWLock);
BOOL TryAcquireSRWLockExclusive(PSRWLOCK SRWLock);
void AcquireSRWLockShared(PSRWLOCK SRWLock);
void ReleaseSRWLockShared(PSRWLOCK SRWLock);
BOOL TryAcquireSRWLockShared(PSRWLOCK SRWLock);

void InitializeConditionVariable(PCONDITION_VARIABLE ConditionVariable);
BOOL SleepConditionVariableSRW(PCONDITION_VARIABLE ConditionVariable, PSRWLOCK SRWLock, DWORD dwMilliseconds, ULONG Flags);
void WakeConditionVariable(PCONDITION_VARIABLE ConditionVariable);
void WakeAllConditionVariable(PCONDITION_VARIABLE ConditionVariable);

void InitializeCriticalSection(LPCRITICAL_SECTION lpCriticalSection);
void InitializeCriticalSectionAndSpinCount(LPCRITICAL_SECTION lpCriticalSection, DWORD dwSpinCount);
void DeleteCriticalSection(LPCRITICAL_SECTION lpCriticalSection);
void EnterCriticalSection(LPCRITICAL_SECTION lpCriticalSection);
void LeaveCriticalSection(LPCRITICAL_SECTION lpCriticalSection);
BOOL TryEnterCriticalSection(LPCRITICAL_SECTION lpCriticalSection);

// Futex WaitOnAddress / WakeByAddress
BOOL WaitOnAddress(volatile VOID* Address, PVOID CompareAddress, SIZE_T AddressSize, DWORD dwMilliseconds);
void WakeByAddressSingle(PVOID Address);
void WakeByAddressAll(PVOID Address);

// Events, threads, handles
HANDLE CreateEventA(LPSECURITY_ATTRIBUTES lpEventAttributes, BOOL bManualReset, BOOL bInitialState, LPCSTR lpName);
HANDLE CreateEventW(LPSECURITY_ATTRIBUTES lpEventAttributes, BOOL bManualReset, BOOL bInitialState, LPCWSTR lpName);
BOOL   SetEvent(HANDLE hEvent);
BOOL   ResetEvent(HANDLE hEvent);
DWORD  WaitForSingleObject(HANDLE hHandle, DWORD dwMilliseconds);
DWORD  WaitForMultipleObjects(DWORD nCount, const HANDLE* lpHandles, BOOL bWaitAll, DWORD dwMilliseconds);
BOOL   CloseHandle(HANDLE hObject);

HANDLE CreateThread(LPSECURITY_ATTRIBUTES lpThreadAttributes, SIZE_T dwStackSize,
                    LPTHREAD_START_ROUTINE lpStartAddress, LPVOID lpParameter,
                    DWORD dwCreationFlags, LPDWORD lpThreadId);
DWORD  GetCurrentThreadId(void);
DWORD  GetCurrentProcessId(void);
HANDLE GetCurrentThread(void);
HANDLE GetCurrentProcess(void);
BOOL   SetThreadPriority(HANDLE hThread, int nPriority);
int    GetThreadPriority(HANDLE hThread);
DWORD_PTR SetThreadAffinityMask(HANDLE hThread, DWORD_PTR dwThreadAffinityMask);
HRESULT SetThreadDescription(HANDLE hThread, LPCWSTR lpThreadDescription);
BOOL   GetThreadTimes(HANDLE hThread, LPFILETIME lpCreationTime, LPFILETIME lpExitTime,
                      LPFILETIME lpKernelTime, LPFILETIME lpUserTime);
BOOL   GetExitCodeThread(HANDLE hThread, LPDWORD lpExitCode);

// Virtual memory
LPVOID VirtualAlloc(LPVOID lpAddress, SIZE_T dwSize, DWORD flAllocationType, DWORD flProtect);
BOOL   VirtualFree(LPVOID lpAddress, SIZE_T dwSize, DWORD dwFreeType);
BOOL   VirtualProtect(LPVOID lpAddress, SIZE_T dwSize, DWORD flNewProtect, LPDWORD lpflOldProtect);
SIZE_T VirtualQuery(LPCVOID lpAddress, PMEMORY_BASIC_INFORMATION lpBuffer, SIZE_T dwLength);

// System / Process / Modules / Env / Debug
void    GetSystemInfo(LPSYSTEM_INFO lpSystemInfo);
DWORD   GetEnvironmentVariableA(LPCSTR lpName, LPSTR lpBuffer, DWORD nSize);
BOOL    SetEnvironmentVariableA(LPCSTR lpName, LPCSTR lpValue);
DWORD   GetModuleFileNameA(HMODULE hModule, LPSTR lpFilename, DWORD nSize);
DWORD   GetModuleFileNameW(HMODULE hModule, LPWSTR lpFilename, DWORD nSize);
HMODULE GetModuleHandleA(LPCSTR lpModuleName);
HMODULE LoadLibraryA(LPCSTR lpLibFileName);
HMODULE LoadLibraryW(LPCWSTR lpLibFileName);
BOOL    FreeLibrary(HMODULE hLibModule);
FARPROC GetProcAddress(HMODULE hModule, LPCSTR lpProcName);
void    OutputDebugStringA(LPCSTR lpOutputString);
BOOL    IsDebuggerPresent(void);
void    DebugBreak(void);
void    ExitProcess(UINT uExitCode);
HANDLE  GetStdHandle(DWORD nStdHandle);
BOOL    WriteFile(HANDLE hFile, LPCVOID lpBuffer, DWORD nNumberOfBytesToWrite, LPDWORD lpNumberOfBytesWritten, LPOVERLAPPED lpOverlapped);
BOOL    ReadFile(HANDLE hFile, LPVOID lpBuffer, DWORD nNumberOfBytesToRead, LPDWORD lpNumberOfBytesRead, LPOVERLAPPED lpOverlapped);
BOOL    FlushFileBuffers(HANDLE hFile);
DWORD   GetFileAttributesA(LPCSTR lpFileName);
BOOL    CreateDirectoryA(LPCSTR lpPathName, LPSECURITY_ATTRIBUTES lpSecurityAttributes);
BOOL    DeleteFileA(LPCSTR lpFileName);
BOOL    MoveFileExA(LPCSTR lpExistingFileName, LPCSTR lpNewFileName, DWORD dwFlags);
#define MOVEFILE_REPLACE_EXISTING 0x1u

// UTF-8 / UTF-16 helpers
#define CP_UTF8 65001u
int MultiByteToWideChar(UINT CodePage, DWORD dwFlags, LPCSTR lpMultiByteStr, int cbMultiByte, LPWSTR lpWideCharStr, int cchWideChar);
int WideCharToMultiByte(UINT CodePage, DWORD dwFlags, LPCWSTR lpWideCharStr, int cchWideChar, LPSTR lpMultiByteStr, int cbMultiByte, LPCSTR lpDefaultChar, LPBOOL lpUsedDefaultChar);

// Misc multimedia timer (maps to prctl PR_SET_TIMERSLACK)
DWORD timeBeginPeriod(UINT uPeriod);
DWORD timeEndPeriod(UINT uPeriod);

#ifdef __cplusplus
}
#endif


// ---- Expanded Win32 types & constants for Linux compatibility ----
typedef WORD LANGID;
typedef DWORD LCID;
typedef HANDLE HKEY;
typedef HKEY* PHKEY;
typedef LONG LSTATUS;
typedef ULONG_PTR KAFFINITY;

#define HKEY_LOCAL_MACHINE          ((HKEY)(uintptr_t)0x80000002u)
#define HKEY_CURRENT_USER           ((HKEY)(uintptr_t)0x80000001u)
#define KEY_READ                    0x20019u
#define REG_SZ                      1u
#define REG_DWORD                   4u

#define ERROR_HANDLE_EOF            38u
#define ERROR_NO_MORE_FILES         18u
#define ERROR_SHARING_VIOLATION     32u
#define ERROR_DIR_NOT_EMPTY         145u
#define ERROR_FILE_EXISTS           80u

#define WC_ERR_INVALID_CHARS        0x00000080u
#define MB_ERR_INVALID_CHARS        0x00000008u

#define MEM_TOP_DOWN                0x00100000u
#define CREATE_SUSPENDED            0x00000004u
#define STACK_SIZE_PARAM_IS_A_RESERVATION 0x00010000u
#define STILL_ACTIVE                259u

#define THREAD_ALL_ACCESS           0x001FFFFFu
#define THREAD_SUSPEND_RESUME       0x0002u
#define THREAD_GET_CONTEXT          0x0008u
#define THREAD_QUERY_INFORMATION    0x0040u
#define THREAD_QUERY_LIMITED_INFORMATION 0x0800u
#define DUPLICATE_SAME_ACCESS       0x00000002u

#define NORMAL_PRIORITY_CLASS       0x00000020u
#define ABOVE_NORMAL_PRIORITY_CLASS 0x00008000u
#define HIGH_PRIORITY_CLASS         0x00000080u
#define REALTIME_PRIORITY_CLASS     0x00000100u

#define CREATE_WAITABLE_TIMER_MANUAL_RESET     0x00000001u
#define CREATE_WAITABLE_TIMER_HIGH_RESOLUTION  0x00000002u
#define TIMER_ALL_ACCESS                       0x001F0003u
#define SYNCHRONIZE                            0x00100000u

#define FILE_FLAG_OVERLAPPED        0x40000000u
#define FILE_FLAG_SEQUENTIAL_SCAN   0x08000000u
#define FILE_FLAG_RANDOM_ACCESS     0x10000000u
#define FILE_ATTRIBUTE_READONLY     0x00000001u
#define FILE_ATTRIBUTE_HIDDEN       0x00000002u
#define FILE_ATTRIBUTE_ARCHIVE      0x00000020u

#define EXCEPTION_NONCONTINUABLE         0x1u
#define EXCEPTION_CONTINUE_SEARCH        0
#define EXCEPTION_CONTINUE_EXECUTION     (-1)
#define EXCEPTION_EXECUTE_HANDLER        1
#define EXCEPTION_ACCESS_VIOLATION       0xC0000005u
#define EXCEPTION_ILLEGAL_INSTRUCTION    0xC000001Du
#define EXCEPTION_STACK_OVERFLOW         0xC00000FDu
#define EXCEPTION_INT_DIVIDE_BY_ZERO     0xC0000094u
#define EXCEPTION_BREAKPOINT             0x80000003u
#define CONTEXT_FULL                     0x0010000Bu
#define CONTEXT_CONTROL                  0x00100001u
#define CONTEXT_INTEGER                  0x00100002u

typedef struct _EXCEPTION_RECORD {
    DWORD ExceptionCode;
    DWORD ExceptionFlags;
    struct _EXCEPTION_RECORD* ExceptionRecord;
    PVOID ExceptionAddress;
    DWORD NumberParameters;
    ULONG_PTR ExceptionInformation[15];
} EXCEPTION_RECORD, *PEXCEPTION_RECORD;

typedef struct _CONTEXT {
    DWORD64 P1Home, P2Home, P3Home, P4Home, P5Home, P6Home;
    DWORD ContextFlags;
    DWORD MxCsr;
    WORD SegCs, SegDs, SegEs, SegFs, SegGs, SegSs;
    DWORD EFlags;
    DWORD64 Dr0, Dr1, Dr2, Dr3, Dr6, Dr7;
    DWORD64 Rax, Rcx, Rdx, Rbx, Rsp, Rbp, Rsi, Rdi;
    DWORD64 R8, R9, R10, R11, R12, R13, R14, R15;
    DWORD64 Rip;
} CONTEXT, *PCONTEXT, *LPCONTEXT;

typedef struct _EXCEPTION_POINTERS {
    PEXCEPTION_RECORD ExceptionRecord;
    PCONTEXT ContextRecord;
} EXCEPTION_POINTERS, *PEXCEPTION_POINTERS;

typedef LONG (WINAPI *PVECTORED_EXCEPTION_HANDLER)(PEXCEPTION_POINTERS ExceptionInfo);
typedef LONG (WINAPI *LPTOP_LEVEL_EXCEPTION_FILTER)(PEXCEPTION_POINTERS ExceptionInfo);

typedef enum _LOGICAL_PROCESSOR_RELATIONSHIP {
    RelationProcessorCore = 0,
    RelationNumaNode = 1,
    RelationCache = 2,
    RelationProcessorPackage = 3,
    RelationGroup = 4,
    RelationAll = 0xffff
} LOGICAL_PROCESSOR_RELATIONSHIP;

typedef struct _GROUP_AFFINITY {
    KAFFINITY Mask;
    WORD Group;
    WORD Reserved[3];
} GROUP_AFFINITY, *PGROUP_AFFINITY;

typedef struct _PROCESSOR_RELATIONSHIP {
    BYTE Flags;
    BYTE EfficiencyClass;
    BYTE Reserved[20];
    WORD GroupCount;
    GROUP_AFFINITY GroupMask[1];
} PROCESSOR_RELATIONSHIP;

typedef struct _SYSTEM_LOGICAL_PROCESSOR_INFORMATION_EX {
    LOGICAL_PROCESSOR_RELATIONSHIP Relationship;
    DWORD Size;
    union {
        PROCESSOR_RELATIONSHIP Processor;
    };
} SYSTEM_LOGICAL_PROCESSOR_INFORMATION_EX, *PSYSTEM_LOGICAL_PROCESSOR_INFORMATION_EX;

typedef enum _GET_FILEEX_INFO_LEVELS {
    GetFileExInfoStandard = 0
} GET_FILEEX_INFO_LEVELS;

typedef struct _WIN32_FILE_ATTRIBUTE_DATA {
    DWORD dwFileAttributes;
    FILETIME ftCreationTime;
    FILETIME ftLastAccessTime;
    FILETIME ftLastWriteTime;
    DWORD nFileSizeHigh;
    DWORD nFileSizeLow;
} WIN32_FILE_ATTRIBUTE_DATA, *LPWIN32_FILE_ATTRIBUTE_DATA;

typedef struct _WIN32_FIND_DATAW {
    DWORD dwFileAttributes;
    FILETIME ftCreationTime;
    FILETIME ftLastAccessTime;
    FILETIME ftLastWriteTime;
    DWORD nFileSizeHigh;
    DWORD nFileSizeLow;
    DWORD dwReserved0;
    DWORD dwReserved1;
    WCHAR cFileName[MAX_PATH];
    WCHAR cAlternateFileName[14];
} WIN32_FIND_DATAW, *LPWIN32_FIND_DATAW;

typedef struct _WIN32_FIND_DATAA {
    DWORD dwFileAttributes;
    FILETIME ftCreationTime;
    FILETIME ftLastAccessTime;
    FILETIME ftLastWriteTime;
    DWORD nFileSizeHigh;
    DWORD nFileSizeLow;
    DWORD dwReserved0;
    DWORD dwReserved1;
    CHAR cFileName[MAX_PATH];
    CHAR cAlternateFileName[14];
} WIN32_FIND_DATAA, *LPWIN32_FIND_DATAA;

typedef VOID (WINAPI *PFIBER_START_ROUTINE)(LPVOID lpFiberParameter);
typedef PFIBER_START_ROUTINE LPFIBER_START_ROUTINE;

#ifdef __cplusplus
extern "C" {
#endif

// Fibers (backed by Astral Chain's x86-64 System V plat_fiber_swap)
LPVOID ConvertThreadToFiber(LPVOID lpParameter);
BOOL   ConvertFiberToThread(void);
LPVOID CreateFiber(SIZE_T dwStackSize, LPFIBER_START_ROUTINE lpStartAddress, LPVOID lpParameter);
LPVOID CreateFiberEx(SIZE_T dwStackCommitSize, SIZE_T dwStackReserveSize, DWORD dwFlags,
                     LPFIBER_START_ROUTINE lpStartAddress, LPVOID lpParameter);
void   SwitchToFiber(LPVOID lpFiber);
void   DeleteFiber(LPVOID lpFiber);
LPVOID GetCurrentFiber(void);
LPVOID GetFiberData(void);

// Waitable timers
HANDLE CreateWaitableTimerExW(LPSECURITY_ATTRIBUTES lpTimerAttributes, LPCWSTR lpTimerName, DWORD dwFlags, DWORD dwDesiredAccess);
HANDLE CreateWaitableTimerExA(LPSECURITY_ATTRIBUTES lpTimerAttributes, LPCSTR lpTimerName, DWORD dwFlags, DWORD dwDesiredAccess);
BOOL   SetWaitableTimer(HANDLE hTimer, const LARGE_INTEGER* lpDueTime, LONG lPeriod, PVOID pfnCompletionRoutine, LPVOID lpArgToCompletionRoutine, BOOL fResume);
BOOL   CancelWaitableTimer(HANDLE hTimer);

// Process / Thread extras
BOOL   TerminateProcess(HANDLE hProcess, UINT uExitCode);
DWORD  GetCurrentProcessorNumber(void);
BOOL   QueryThreadCycleTime(HANDLE ThreadHandle, PULONG64 CycleTime);
void   GetSystemTimePreciseAsFileTime(LPFILETIME lpSystemTimeAsFileTime);
BOOL   IsBadReadPtr(const VOID* lp, UINT_PTR ucb);
BOOL   ReadProcessMemory(HANDLE hProcess, LPCVOID lpBaseAddress, LPVOID lpBuffer, SIZE_T nSize, SIZE_T* lpNumberOfBytesRead);
DWORD  GetPriorityClass(HANDLE hProcess);
BOOL   SetPriorityClass(HANDLE hProcess, DWORD dwPriorityClass);
DWORD  SuspendThread(HANDLE hThread);
DWORD  ResumeThread(HANDLE hThread);
HANDLE OpenThread(DWORD dwDesiredAccess, BOOL bInheritHandle, DWORD dwThreadId);
BOOL   DuplicateHandle(HANDLE hSourceProcessHandle, HANDLE hSourceHandle, HANDLE hTargetProcessHandle,
                       HANDLE* lpTargetHandle, DWORD dwDesiredAccess, BOOL bInheritHandle, DWORD dwOptions);
BOOL   GetThreadContext(HANDLE hThread, LPCONTEXT lpContext);
BOOL   GetLogicalProcessorInformationEx(LOGICAL_PROCESSOR_RELATIONSHIP RelationshipType,
                                        PSYSTEM_LOGICAL_PROCESSOR_INFORMATION_EX Buffer, PDWORD ReturnedLength);
PVOID  AddVectoredExceptionHandler(ULONG First, PVECTORED_EXCEPTION_HANDLER Handler);
ULONG  RemoveVectoredExceptionHandler(PVOID Handle);
LPTOP_LEVEL_EXCEPTION_FILTER SetUnhandledExceptionFilter(LPTOP_LEVEL_EXCEPTION_FILTER lpTopLevelExceptionFilter);
void   RaiseException(DWORD dwExceptionCode, DWORD dwExceptionFlags, DWORD nNumberOfArguments, const ULONG_PTR* lpArguments);
USHORT RtlCaptureStackBackTrace(ULONG FramesToSkip, ULONG FramesToCapture, PVOID* BackTrace, PULONG BackTraceHash);

// Registry / Locale stubs
LSTATUS RegOpenKeyExA(HKEY hKey, LPCSTR lpSubKey, DWORD ulOptions, DWORD samDesired, PHKEY phkResult);
LSTATUS RegQueryValueExA(HKEY hKey, LPCSTR lpValueName, LPDWORD lpReserved, LPDWORD lpType, LPBYTE lpData, LPDWORD lpcbData);
LSTATUS RegCloseKey(HKEY hKey);
LANGID  GetUserDefaultUILanguage(void);
int     GetUserDefaultLocaleName(LPWSTR lpLocaleName, int cchLocaleName);

// File I/O (UTF-8 + Wide wrappers)
FILE*  _wfopen(const wchar_t* filename, const wchar_t* mode);
HANDLE CreateFileA(LPCSTR lpFileName, DWORD dwDesiredAccess, DWORD dwShareMode, LPSECURITY_ATTRIBUTES lpSecurityAttributes,
                   DWORD dwCreationDisposition, DWORD dwFlagsAndAttributes, HANDLE hTemplateFile);
HANDLE CreateFileW(LPCWSTR lpFileName, DWORD dwDesiredAccess, DWORD dwShareMode, LPSECURITY_ATTRIBUTES lpSecurityAttributes,
                   DWORD dwCreationDisposition, DWORD dwFlagsAndAttributes, HANDLE hTemplateFile);
BOOL   SetFilePointerEx(HANDLE hFile, LARGE_INTEGER liDistanceToMove, PLARGE_INTEGER lpNewFilePointer, DWORD dwMoveMethod);
BOOL   GetFileSizeEx(HANDLE hFile, PLARGE_INTEGER lpFileSize);
BOOL   SetEndOfFile(HANDLE hFile);
DWORD  GetFileAttributesW(LPCWSTR lpFileName);
BOOL   GetFileAttributesExA(LPCSTR lpFileName, GET_FILEEX_INFO_LEVELS fInfoLevelId, LPVOID lpFileInformation);
BOOL   GetFileAttributesExW(LPCWSTR lpFileName, GET_FILEEX_INFO_LEVELS fInfoLevelId, LPVOID lpFileInformation);
HANDLE FindFirstFileW(LPCWSTR lpFileName, LPWIN32_FIND_DATAW lpFindFileData);
BOOL   FindNextFileW(HANDLE hFindFile, LPWIN32_FIND_DATAW lpFindFileData);
HANDLE FindFirstFileA(LPCSTR lpFileName, LPWIN32_FIND_DATAA lpFindFileData);
BOOL   FindNextFileA(HANDLE hFindFile, LPWIN32_FIND_DATAA lpFindFileData);
BOOL   FindClose(HANDLE hFindFile);
BOOL   CreateDirectoryW(LPCWSTR lpPathName, LPSECURITY_ATTRIBUTES lpSecurityAttributes);
BOOL   RemoveDirectoryW(LPCWSTR lpPathName);
BOOL   RemoveDirectoryA(LPCSTR lpPathName);
BOOL   DeleteFileW(LPCWSTR lpFileName);
BOOL   MoveFileExW(LPCWSTR lpExistingFileName, LPCWSTR lpNewFileName, DWORD dwFlags);
BOOL   CopyFileW(LPCWSTR lpExistingFileName, LPCWSTR lpNewFileName, BOOL bFailIfExists);
BOOL   CopyFileA(LPCSTR lpExistingFileName, LPCSTR lpNewFileName, BOOL bFailIfExists);
DWORD  GetFullPathNameW(LPCWSTR lpFileName, DWORD nBufferLength, LPWSTR lpBuffer, LPWSTR* lpFilePart);
DWORD  GetCurrentDirectoryW(DWORD nBufferLength, LPWSTR lpBuffer);
DWORD  GetCurrentDirectoryA(DWORD nBufferLength, LPSTR lpBuffer);

#ifdef __cplusplus
}
#endif

#endif // !_WIN32
