// SPDX-License-Identifier: GPL-3.0-or-later
// Native Linux platform layer backing compat_linux/windows.h:
// - Futex SRWLOCK / CONDITION_VARIABLE / WaitOnAddress (Astral Chain style)
// - x86-64 System V Fiber swap (Astral Chain style)
// - CLOCK_MONOTONIC timers & high-res waitable timers
// - mmap/mprotect virtual memory, pthread threads/events, POSIX file I/O, dlopen
#ifndef _WIN32

#include <windows.h>
#include <psapi.h>
#include <bcrypt.h>

#include <atomic>
#include <climits>
#include <csignal>
#include <cstring>
#include <string>
#include <vector>
#include <dirent.h>
#include <execinfo.h>
#include <fnmatch.h>
#include <sys/prctl.h>
#include <sys/random.h>
#include <sys/resource.h>
#include <sys/time.h>

// ---- x86-64 System V Fiber Switch (modeled on astral-chain-pc-recomp/runtime/platform/linux.c) ----
extern "C" {
void nxrt_fiber_swap(void** save, void* load);
void nxrt_fiber_entry(void);
}
__asm__(
    ".text\n"
    ".globl nxrt_fiber_swap\n"
    ".type nxrt_fiber_swap, @function\n"
    ".p2align 4\n"
    "nxrt_fiber_swap:\n"
    "    .cfi_startproc\n"
    "    pushq %rbp\n"
    "    pushq %rbx\n"
    "    pushq %r12\n"
    "    pushq %r13\n"
    "    pushq %r14\n"
    "    pushq %r15\n"
    "    subq $16, %rsp\n"
    "    stmxcsr 8(%rsp)\n"
    "    fnstcw (%rsp)\n"
    "    movq %rsp, (%rdi)\n"
    "    movq %rsi, %rsp\n"
    "    fldcw (%rsp)\n"
    "    ldmxcsr 8(%rsp)\n"
    "    addq $16, %rsp\n"
    "    popq %r15\n"
    "    popq %r14\n"
    "    popq %r13\n"
    "    popq %r12\n"
    "    popq %rbx\n"
    "    popq %rbp\n"
    "    ret\n"
    "    .cfi_endproc\n"
    ".size nxrt_fiber_swap, .-nxrt_fiber_swap\n"
    ".globl nxrt_fiber_entry\n"
    ".type nxrt_fiber_entry, @function\n"
    ".p2align 4\n"
    "nxrt_fiber_entry:\n"
    "    movq %r13, %rdi\n"
    "    callq *%r12\n"
    "    ud2\n"
    ".size nxrt_fiber_entry, .-nxrt_fiber_entry\n"
);

namespace {

struct LinuxFiber {
    void* sp = nullptr;
    void* stack = nullptr;
    size_t stack_size = 0;
    void* data = nullptr;
};

thread_local LinuxFiber* g_fiber_cur = nullptr;
thread_local LinuxFiber  g_fiber_own{};
thread_local DWORD g_last_error = 0;

inline uint64_t now_ns() {
    struct timespec ts;
    clock_gettime(CLOCK_MONOTONIC, &ts);
    return (uint64_t)ts.tv_sec * 1000000000ull + (uint64_t)ts.tv_nsec;
}

inline long futex_call(volatile uint32_t* w, int op, uint32_t val, const struct timespec* ts) {
    return syscall(SYS_futex, w, op | FUTEX_PRIVATE_FLAG, val, ts, nullptr, 0);
}

// UTF-16/wchar_t <-> UTF-8 helpers (handles Linux 32-bit wchar_t)
std::string wide_to_utf8(const wchar_t* ws, int len = -1) {
    if (!ws) return {};
    std::string out;
    for (int i = 0; (len < 0 ? ws[i] != 0 : i < len); i++) {
        uint32_t cp = (uint32_t)ws[i];
        if (cp == 0 && len >= 0) break;
        if (cp < 0x80) {
            out.push_back((char)cp);
        } else if (cp < 0x800) {
            out.push_back((char)(0xC0 | (cp >> 6)));
            out.push_back((char)(0x80 | (cp & 0x3F)));
        } else if (cp < 0x10000) {
            out.push_back((char)(0xE0 | (cp >> 12)));
            out.push_back((char)(0x80 | ((cp >> 6) & 0x3F)));
            out.push_back((char)(0x80 | (cp & 0x3F)));
        } else {
            out.push_back((char)(0xF0 | (cp >> 18)));
            out.push_back((char)(0x80 | ((cp >> 12) & 0x3F)));
            out.push_back((char)(0x80 | ((cp >> 6) & 0x3F)));
            out.push_back((char)(0x80 | (cp & 0x3F)));
        }
    }
    return out;
}

std::string normalize_path(std::string p) {
    // Strip Windows extended-length prefix \\?\ if present and flip backslashes
    if (p.size() >= 4 && p[0] == '\\' && p[1] == '\\' && p[2] == '?' && p[3] == '\\') {
        p.erase(0, 4);
    }
    for (char& c : p) {
        if (c == '\\') c = '/';
    }
    return p;
}

void utf8_to_wide(const char* s, wchar_t* dst, size_t cap) {
    if (!dst || cap == 0) return;
    size_t out = 0;
    const unsigned char* p = (const unsigned char*)s;
    while (*p && out + 1 < cap) {
        uint32_t cp = *p++;
        if (cp >= 0xF0 && p[0] && p[1] && p[2]) {
            cp = ((cp & 0x07) << 18) | ((p[0] & 0x3F) << 12) | ((p[1] & 0x3F) << 6) | (p[2] & 0x3F);
            p += 3;
        } else if (cp >= 0xE0 && p[0] && p[1]) {
            cp = ((cp & 0x0F) << 12) | ((p[0] & 0x3F) << 6) | (p[1] & 0x3F);
            p += 2;
        } else if (cp >= 0xC0 && p[0]) {
            cp = ((cp & 0x1F) << 6) | (p[0] & 0x3F);
            p += 1;
        }
        dst[out++] = (wchar_t)cp;
    }
    dst[out] = 0;
}

FILETIME timespec_to_filetime(const struct timespec& ts) {
    uint64_t t = ((uint64_t)ts.tv_sec + 11644473600ull) * 10000000ull + (uint64_t)(ts.tv_nsec / 100);
    FILETIME ft;
    ft.dwLowDateTime = (DWORD)(t & 0xFFFFFFFFu);
    ft.dwHighDateTime = (DWORD)(t >> 32);
    return ft;
}

// SRWLOCK bits (Astral Chain style)
constexpr uint32_t LK_W = 0x80000000u;
constexpr uint32_t LK_S = 0x40000000u;
constexpr uint32_t LK_R = 0x3fffffffu;
constexpr int LK_SPINS = 64;

inline volatile uint32_t* srw_word(PSRWLOCK l) { return reinterpret_cast<volatile uint32_t*>(&l->Ptr); }
inline volatile uint32_t* cv_word(PCONDITION_VARIABLE c) { return reinterpret_cast<volatile uint32_t*>(&c->Ptr); }

void srw_sleep(volatile uint32_t* w, uint32_t s) {
    if (!(s & LK_S) && !__atomic_compare_exchange_n(w, &s, s | LK_S, 0, __ATOMIC_RELAXED, __ATOMIC_RELAXED))
        return;
    futex_call(w, FUTEX_WAIT, s | LK_S, nullptr);
}

void srw_wake(volatile uint32_t* w) {
    __atomic_fetch_and(w, ~LK_S, __ATOMIC_RELAXED);
    futex_call(w, FUTEX_WAKE, INT_MAX, nullptr);
}

enum class LinuxHandleKind : uint32_t {
    Event  = 0x45564E54u,
    Thread = 0x54485244u,
    Timer  = 0x54494D52u,
    File   = 0x46494C45u,
    StdFd  = 0x53544446u,
};

struct LinuxHandle {
    LinuxHandleKind kind;
    std::atomic<int> refcount{1};
};

struct LinuxEvent : LinuxHandle {
    bool manual_reset = false;
    std::atomic<uint32_t> signaled{0};
    pthread_mutex_t mtx = PTHREAD_MUTEX_INITIALIZER;
    pthread_cond_t cond = PTHREAD_COND_INITIALIZER;
};

struct LinuxTimer : LinuxHandle {
    std::atomic<uint64_t> due_ns{0};
    std::atomic<uint64_t> period_ns{0};
    std::atomic<bool> armed{false};
};

struct LinuxFile : LinuxHandle {
    int fd = -1;
};

struct LinuxThread : LinuxHandle {
    pthread_t pt{};
    LPTHREAD_START_ROUTINE fn = nullptr;
    LPVOID param = nullptr;
    std::atomic<uint32_t> tid{0};
    std::atomic<bool> suspended{false};
    std::atomic<bool> finished{false};
    std::atomic<DWORD> exit_code{0};
    pthread_mutex_t mtx = PTHREAD_MUTEX_INITIALIZER;
    pthread_cond_t cond = PTHREAD_COND_INITIALIZER;
    bool joined = false;
};

struct LinuxStdFd : LinuxHandle {
    int fd = -1;
};

struct LinuxFind {
    DIR* dir = nullptr;
    std::string dir_path;
    std::string pattern;
};

LinuxStdFd g_stdin_handle{{LinuxHandleKind::StdFd}, STDIN_FILENO};
LinuxStdFd g_stdout_handle{{LinuxHandleKind::StdFd}, STDOUT_FILENO};
LinuxStdFd g_stderr_handle{{LinuxHandleKind::StdFd}, STDERR_FILENO};

void* linux_thread_trampoline(void* arg) {
    auto* t = static_cast<LinuxThread*>(arg);
    t->tid.store((uint32_t)syscall(SYS_gettid), std::memory_order_release);
    if (t->suspended.load(std::memory_order_acquire)) {
        pthread_mutex_lock(&t->mtx);
        while (t->suspended.load(std::memory_order_acquire)) {
            pthread_cond_wait(&t->cond, &t->mtx);
        }
        pthread_mutex_unlock(&t->mtx);
    }
    DWORD rc = t->fn ? t->fn(t->param) : 0;
    t->exit_code.store(rc, std::memory_order_release);
    pthread_mutex_lock(&t->mtx);
    t->finished.store(true, std::memory_order_release);
    pthread_cond_broadcast(&t->cond);
    pthread_mutex_unlock(&t->mtx);
    if (t->refcount.fetch_sub(1, std::memory_order_acq_rel) == 1) {
        pthread_mutex_destroy(&t->mtx);
        pthread_cond_destroy(&t->cond);
        delete t;
    }
    return nullptr;
}

int win_prot_to_posix(DWORD flProtect) {
    DWORD p = flProtect & 0xFFu;
    switch (p) {
        case PAGE_NOACCESS:          return PROT_NONE;
        case PAGE_READONLY:          return PROT_READ;
        case PAGE_READWRITE:
        case PAGE_WRITECOPY:         return PROT_READ | PROT_WRITE;
        case PAGE_EXECUTE:           return PROT_EXEC;
        case PAGE_EXECUTE_READ:      return PROT_READ | PROT_EXEC;
        case PAGE_EXECUTE_READWRITE:
        case PAGE_EXECUTE_WRITECOPY: return PROT_READ | PROT_WRITE | PROT_EXEC;
        default:                     return PROT_READ | PROT_WRITE;
    }
}

constexpr size_t kWoaBuckets = 1024;
alignas(64) std::atomic<uint32_t> g_woa_seq[kWoaBuckets];
inline volatile uint32_t* woa_bucket(const volatile void* addr) {
    uintptr_t h = (uintptr_t)addr;
    h ^= h >> 16;
    h *= 0x45d9f3bu;
    return reinterpret_cast<volatile uint32_t*>(&g_woa_seq[h & (kWoaBuckets - 1)]);
}

inline bool woa_equal(const volatile void* addr, const void* cmp, SIZE_T sz) {
    switch (sz) {
        case 1: return __atomic_load_n((const volatile uint8_t*)addr, __ATOMIC_ACQUIRE) == *(const uint8_t*)cmp;
        case 2: return __atomic_load_n((const volatile uint16_t*)addr, __ATOMIC_ACQUIRE) == *(const uint16_t*)cmp;
        case 4: return __atomic_load_n((const volatile uint32_t*)addr, __ATOMIC_ACQUIRE) == *(const uint32_t*)cmp;
        case 8: return __atomic_load_n((const volatile uint64_t*)addr, __ATOMIC_ACQUIRE) == *(const uint64_t*)cmp;
        default: return false;
    }
}

} // namespace

extern "C" {

DWORD GetLastError(void) { return g_last_error; }
void SetLastError(DWORD dwErrCode) { g_last_error = dwErrCode; }

BOOL QueryPerformanceCounter(LARGE_INTEGER* lpPerformanceCount) {
    if (!lpPerformanceCount) return FALSE;
    lpPerformanceCount->QuadPart = (LONGLONG)now_ns();
    return TRUE;
}

BOOL QueryPerformanceFrequency(LARGE_INTEGER* lpFrequency) {
    if (!lpFrequency) return FALSE;
    lpFrequency->QuadPart = 1000000000LL;
    return TRUE;
}

ULONGLONG GetTickCount64(void) { return now_ns() / 1000000ull; }
DWORD GetTickCount(void) { return (DWORD)(now_ns() / 1000000ull); }

void Sleep(DWORD dwMilliseconds) {
    if (dwMilliseconds == 0) { sched_yield(); return; }
    struct timespec req;
    req.tv_sec = dwMilliseconds / 1000;
    req.tv_nsec = (long)(dwMilliseconds % 1000) * 1000000L;
    while (nanosleep(&req, &req) == -1 && errno == EINTR) {}
}

BOOL SwitchToThread(void) { return sched_yield() == 0 ? TRUE : FALSE; }

static void fill_systemtime(const struct tm& t, WORD ms, LPSYSTEMTIME st) {
    st->wYear = (WORD)(t.tm_year + 1900);
    st->wMonth = (WORD)(t.tm_mon + 1);
    st->wDayOfWeek = (WORD)t.tm_wday;
    st->wDay = (WORD)t.tm_mday;
    st->wHour = (WORD)t.tm_hour;
    st->wMinute = (WORD)t.tm_min;
    st->wSecond = (WORD)t.tm_sec;
    st->wMilliseconds = ms;
}

void GetLocalTime(LPSYSTEMTIME lpSystemTime) {
    if (!lpSystemTime) return;
    struct timespec ts;
    clock_gettime(CLOCK_REALTIME, &ts);
    struct tm t{};
    localtime_r(&ts.tv_sec, &t);
    fill_systemtime(t, (WORD)(ts.tv_nsec / 1000000), lpSystemTime);
}

void GetSystemTime(LPSYSTEMTIME lpSystemTime) {
    if (!lpSystemTime) return;
    struct timespec ts;
    clock_gettime(CLOCK_REALTIME, &ts);
    struct tm t{};
    gmtime_r(&ts.tv_sec, &t);
    fill_systemtime(t, (WORD)(ts.tv_nsec / 1000000), lpSystemTime);
}

void GetSystemTimeAsFileTime(LPFILETIME lpSystemTimeAsFileTime) {
    if (!lpSystemTimeAsFileTime) return;
    struct timespec ts;
    clock_gettime(CLOCK_REALTIME, &ts);
    *lpSystemTimeAsFileTime = timespec_to_filetime(ts);
}

void GetSystemTimePreciseAsFileTime(LPFILETIME lpSystemTimeAsFileTime) {
    GetSystemTimeAsFileTime(lpSystemTimeAsFileTime);
}

// ---- Fibers ----
LPVOID ConvertThreadToFiber(LPVOID lpParameter) {
    g_fiber_own = LinuxFiber{};
    g_fiber_own.data = lpParameter;
    g_fiber_cur = &g_fiber_own;
    return &g_fiber_own;
}

BOOL ConvertFiberToThread(void) {
    g_fiber_cur = nullptr;
    return TRUE;
}

LPVOID CreateFiberEx(SIZE_T, SIZE_T dwStackReserveSize, DWORD, LPFIBER_START_ROUTINE lpStartAddress, LPVOID lpParameter) {
    size_t stack = dwStackReserveSize ? dwStackReserveSize : (1024 * 1024);
    if (stack < 65536) stack = 65536;
    stack = (stack + 4095) & ~(size_t)4095;
    void* m = mmap(nullptr, stack, PROT_READ | PROT_WRITE, MAP_PRIVATE | MAP_ANONYMOUS | MAP_NORESERVE | MAP_STACK, -1, 0);
    if (m == MAP_FAILED) return nullptr;
    mprotect(m, 4096, PROT_NONE);
    auto* f = new LinuxFiber();
    f->stack = m;
    f->stack_size = stack;
    f->data = lpParameter;
    uint64_t* top = (uint64_t*)(((uintptr_t)m + stack) & ~(uintptr_t)15);
    uint64_t* sp = top - 9;
    sp[0] = 0x037f;
    sp[1] = 0x1f80;
    sp[2] = 0;
    sp[3] = 0;
    sp[4] = (uint64_t)(uintptr_t)lpParameter;
    sp[5] = (uint64_t)(uintptr_t)lpStartAddress;
    sp[6] = 0;
    sp[7] = 0;
    sp[8] = (uint64_t)(uintptr_t)nxrt_fiber_entry;
    f->sp = sp;
    return f;
}

LPVOID CreateFiber(SIZE_T dwStackSize, LPFIBER_START_ROUTINE lpStartAddress, LPVOID lpParameter) {
    return CreateFiberEx(0, dwStackSize, 0, lpStartAddress, lpParameter);
}

void SwitchToFiber(LPVOID lpFiber) {
    auto* to = static_cast<LinuxFiber*>(lpFiber);
    if (!g_fiber_cur) ConvertThreadToFiber(nullptr);
    LinuxFiber* from = g_fiber_cur;
    g_fiber_cur = to;
    nxrt_fiber_swap(&from->sp, to->sp);
}

void DeleteFiber(LPVOID lpFiber) {
    auto* f = static_cast<LinuxFiber*>(lpFiber);
    if (!f || f == &g_fiber_own) return;
    if (f->stack) munmap(f->stack, f->stack_size);
    delete f;
}

LPVOID GetCurrentFiber(void) { return g_fiber_cur; }
LPVOID GetFiberData(void) { return g_fiber_cur ? g_fiber_cur->data : nullptr; }

// ---- Waitable Timers ----
HANDLE CreateWaitableTimerExW(LPSECURITY_ATTRIBUTES, LPCWSTR, DWORD, DWORD) {
    auto* t = new LinuxTimer();
    t->kind = LinuxHandleKind::Timer;
    return t;
}
HANDLE CreateWaitableTimerExA(LPSECURITY_ATTRIBUTES a, LPCSTR, DWORD f, DWORD d) {
    return CreateWaitableTimerExW(a, nullptr, f, d);
}
BOOL SetWaitableTimer(HANDLE hTimer, const LARGE_INTEGER* lpDueTime, LONG lPeriod, PVOID, LPVOID, BOOL) {
    if (!hTimer || !lpDueTime) return FALSE;
    auto* t = static_cast<LinuxTimer*>(hTimer);
    if (t->kind != LinuxHandleKind::Timer) return FALSE;
    int64_t rel100ns = lpDueTime->QuadPart;
    uint64_t wait_ns = (rel100ns < 0) ? (uint64_t)(-rel100ns) * 100ull : 0ull;
    t->due_ns.store(now_ns() + wait_ns, std::memory_order_release);
    t->period_ns.store(lPeriod > 0 ? (uint64_t)lPeriod * 1000000ull : 0ull, std::memory_order_release);
    t->armed.store(true, std::memory_order_release);
    return TRUE;
}
BOOL CancelWaitableTimer(HANDLE hTimer) {
    if (!hTimer) return FALSE;
    auto* t = static_cast<LinuxTimer*>(hTimer);
    if (t->kind != LinuxHandleKind::Timer) return FALSE;
    t->armed.store(false, std::memory_order_release);
    return TRUE;
}

// ---- SRWLOCK ----
void InitializeSRWLock(PSRWLOCK SRWLock) { SRWLock->Ptr = nullptr; }

BOOL TryAcquireSRWLockExclusive(PSRWLOCK SRWLock) {
    volatile uint32_t* w = srw_word(SRWLock);
    uint32_t s = __atomic_load_n(w, __ATOMIC_RELAXED);
    while (!(s & (LK_W | LK_R))) {
        if (__atomic_compare_exchange_n(w, &s, s | LK_W, 1, __ATOMIC_ACQUIRE, __ATOMIC_RELAXED))
            return TRUE;
    }
    return FALSE;
}

void AcquireSRWLockExclusive(PSRWLOCK SRWLock) {
    volatile uint32_t* w = srw_word(SRWLock);
    for (int spin = 0;; spin++) {
        uint32_t s = __atomic_load_n(w, __ATOMIC_RELAXED);
        if (!(s & (LK_W | LK_R))) {
            if (__atomic_compare_exchange_n(w, &s, s | LK_W, 1, __ATOMIC_ACQUIRE, __ATOMIC_RELAXED))
                return;
            continue;
        }
        if (spin < LK_SPINS) YieldProcessor();
        else srw_sleep(w, s);
    }
}

void ReleaseSRWLockExclusive(PSRWLOCK SRWLock) {
    volatile uint32_t* w = srw_word(SRWLock);
    uint32_t s = __atomic_fetch_and(w, ~LK_W, __ATOMIC_RELEASE);
    if (s & LK_S) srw_wake(w);
}

BOOL TryAcquireSRWLockShared(PSRWLOCK SRWLock) {
    volatile uint32_t* w = srw_word(SRWLock);
    uint32_t s = __atomic_load_n(w, __ATOMIC_RELAXED);
    while (!(s & (LK_W | LK_S))) {
        if (__atomic_compare_exchange_n(w, &s, s + 1, 1, __ATOMIC_ACQUIRE, __ATOMIC_RELAXED))
            return TRUE;
    }
    return FALSE;
}

void AcquireSRWLockShared(PSRWLOCK SRWLock) {
    volatile uint32_t* w = srw_word(SRWLock);
    for (int spin = 0;; spin++) {
        uint32_t s = __atomic_load_n(w, __ATOMIC_RELAXED);
        if (!(s & (LK_W | LK_S))) {
            if (__atomic_compare_exchange_n(w, &s, s + 1, 1, __ATOMIC_ACQUIRE, __ATOMIC_RELAXED))
                return;
            continue;
        }
        if (spin < LK_SPINS) YieldProcessor();
        else srw_sleep(w, s);
    }
}

void ReleaseSRWLockShared(PSRWLOCK SRWLock) {
    volatile uint32_t* w = srw_word(SRWLock);
    uint32_t s = __atomic_sub_fetch(w, 1, __ATOMIC_RELEASE);
    if (!(s & LK_R) && (s & LK_S)) srw_wake(w);
}

// ---- CONDITION_VARIABLE ----
void InitializeConditionVariable(PCONDITION_VARIABLE ConditionVariable) {
    ConditionVariable->Ptr = nullptr;
}

BOOL SleepConditionVariableSRW(PCONDITION_VARIABLE ConditionVariable, PSRWLOCK SRWLock, DWORD dwMilliseconds, ULONG Flags) {
    volatile uint32_t* w = cv_word(ConditionVariable);
    uint32_t seq = __atomic_load_n(w, __ATOMIC_RELAXED);
    bool shared = (Flags & CONDITION_VARIABLE_LOCKMODE_SHARED) != 0;
    if (shared) ReleaseSRWLockShared(SRWLock);
    else ReleaseSRWLockExclusive(SRWLock);

    long r = 0;
    if (dwMilliseconds == INFINITE) {
        r = futex_call(w, FUTEX_WAIT, seq, nullptr);
    } else {
        struct timespec ts;
        ts.tv_sec = dwMilliseconds / 1000;
        ts.tv_nsec = (long)(dwMilliseconds % 1000) * 1000000L;
        r = futex_call(w, FUTEX_WAIT, seq, &ts);
    }
    bool timed_out = (r == -1 && errno == ETIMEDOUT);

    if (shared) AcquireSRWLockShared(SRWLock);
    else AcquireSRWLockExclusive(SRWLock);

    if (timed_out) {
        g_last_error = ERROR_TIMEOUT;
        return FALSE;
    }
    return TRUE;
}

void WakeConditionVariable(PCONDITION_VARIABLE ConditionVariable) {
    volatile uint32_t* w = cv_word(ConditionVariable);
    __atomic_add_fetch(w, 1, __ATOMIC_RELEASE);
    futex_call(w, FUTEX_WAKE, 1, nullptr);
}

void WakeAllConditionVariable(PCONDITION_VARIABLE ConditionVariable) {
    volatile uint32_t* w = cv_word(ConditionVariable);
    __atomic_add_fetch(w, 1, __ATOMIC_RELEASE);
    futex_call(w, FUTEX_WAKE, INT_MAX, nullptr);
}

// ---- CRITICAL_SECTION ----
void InitializeCriticalSection(LPCRITICAL_SECTION cs) {
    cs->lock.Ptr = nullptr; cs->owner_tid = 0; cs->recursion = 0;
}
void InitializeCriticalSectionAndSpinCount(LPCRITICAL_SECTION cs, DWORD) { InitializeCriticalSection(cs); }
void DeleteCriticalSection(LPCRITICAL_SECTION) {}

void EnterCriticalSection(LPCRITICAL_SECTION cs) {
    uint32_t me = GetCurrentThreadId();
    if (__atomic_load_n(&cs->owner_tid, __ATOMIC_RELAXED) == me) { cs->recursion++; return; }
    AcquireSRWLockExclusive(&cs->lock);
    __atomic_store_n(&cs->owner_tid, me, __ATOMIC_RELAXED);
    cs->recursion = 1;
}

BOOL TryEnterCriticalSection(LPCRITICAL_SECTION cs) {
    uint32_t me = GetCurrentThreadId();
    if (__atomic_load_n(&cs->owner_tid, __ATOMIC_RELAXED) == me) { cs->recursion++; return TRUE; }
    if (!TryAcquireSRWLockExclusive(&cs->lock)) return FALSE;
    __atomic_store_n(&cs->owner_tid, me, __ATOMIC_RELAXED);
    cs->recursion = 1;
    return TRUE;
}

void LeaveCriticalSection(LPCRITICAL_SECTION cs) {
    if (--cs->recursion == 0) {
        __atomic_store_n(&cs->owner_tid, 0, __ATOMIC_RELAXED);
        ReleaseSRWLockExclusive(&cs->lock);
    }
}

// ---- WaitOnAddress / WakeByAddress ----
BOOL WaitOnAddress(volatile VOID* Address, PVOID CompareAddress, SIZE_T AddressSize, DWORD dwMilliseconds) {
    if (!Address || !CompareAddress) { g_last_error = ERROR_INVALID_PARAMETER; return FALSE; }
    if (AddressSize == 4 && (((uintptr_t)Address) & 3u) == 0) {
        uint32_t expected = *(const uint32_t*)CompareAddress;
        auto* w = reinterpret_cast<volatile uint32_t*>(Address);
        if (__atomic_load_n(w, __ATOMIC_ACQUIRE) != expected) return TRUE;
        long r;
        if (dwMilliseconds == INFINITE) {
            r = futex_call(w, FUTEX_WAIT, expected, nullptr);
        } else {
            struct timespec ts;
            ts.tv_sec = dwMilliseconds / 1000;
            ts.tv_nsec = (long)(dwMilliseconds % 1000) * 1000000L;
            r = futex_call(w, FUTEX_WAIT, expected, &ts);
        }
        if (r == -1 && errno == ETIMEDOUT) { g_last_error = ERROR_TIMEOUT; return FALSE; }
        return TRUE;
    }
    volatile uint32_t* b = woa_bucket(Address);
    uint32_t seq = __atomic_load_n(b, __ATOMIC_ACQUIRE);
    if (!woa_equal(Address, CompareAddress, AddressSize)) return TRUE;
    long r;
    if (dwMilliseconds == INFINITE) {
        r = futex_call(b, FUTEX_WAIT, seq, nullptr);
    } else {
        struct timespec ts;
        ts.tv_sec = dwMilliseconds / 1000;
        ts.tv_nsec = (long)(dwMilliseconds % 1000) * 1000000L;
        r = futex_call(b, FUTEX_WAIT, seq, &ts);
    }
    if (r == -1 && errno == ETIMEDOUT) { g_last_error = ERROR_TIMEOUT; return FALSE; }
    return TRUE;
}

void WakeByAddressSingle(PVOID Address) {
    if (!Address) return;
    if ((((uintptr_t)Address) & 3u) == 0) {
        futex_call(reinterpret_cast<volatile uint32_t*>(Address), FUTEX_WAKE, 1, nullptr);
    }
    volatile uint32_t* b = woa_bucket(Address);
    __atomic_add_fetch(b, 1, __ATOMIC_RELEASE);
    futex_call(b, FUTEX_WAKE, INT_MAX, nullptr);
}

void WakeByAddressAll(PVOID Address) {
    if (!Address) return;
    if ((((uintptr_t)Address) & 3u) == 0) {
        futex_call(reinterpret_cast<volatile uint32_t*>(Address), FUTEX_WAKE, INT_MAX, nullptr);
    }
    volatile uint32_t* b = woa_bucket(Address);
    __atomic_add_fetch(b, 1, __ATOMIC_RELEASE);
    futex_call(b, FUTEX_WAKE, INT_MAX, nullptr);
}

// ---- Events & Threads ----
HANDLE CreateEventA(LPSECURITY_ATTRIBUTES, BOOL bManualReset, BOOL bInitialState, LPCSTR) {
    auto* ev = new LinuxEvent();
    ev->kind = LinuxHandleKind::Event;
    ev->manual_reset = (bManualReset != FALSE);
    ev->signaled.store(bInitialState ? 1u : 0u, std::memory_order_relaxed);
    pthread_condattr_t attr;
    pthread_condattr_init(&attr);
    pthread_condattr_setclock(&attr, CLOCK_MONOTONIC);
    pthread_cond_init(&ev->cond, &attr);
    pthread_condattr_destroy(&attr);
    return ev;
}

HANDLE CreateEventW(LPSECURITY_ATTRIBUTES a, BOOL m, BOOL i, LPCWSTR) { return CreateEventA(a, m, i, nullptr); }

BOOL SetEvent(HANDLE hEvent) {
    if (!hEvent || hEvent == INVALID_HANDLE_VALUE) return FALSE;
    auto* ev = static_cast<LinuxEvent*>(hEvent);
    if (ev->kind != LinuxHandleKind::Event) return FALSE;
    pthread_mutex_lock(&ev->mtx);
    ev->signaled.store(1u, std::memory_order_release);
    if (ev->manual_reset) pthread_cond_broadcast(&ev->cond);
    else pthread_cond_signal(&ev->cond);
    pthread_mutex_unlock(&ev->mtx);
    return TRUE;
}

BOOL ResetEvent(HANDLE hEvent) {
    if (!hEvent || hEvent == INVALID_HANDLE_VALUE) return FALSE;
    auto* ev = static_cast<LinuxEvent*>(hEvent);
    if (ev->kind != LinuxHandleKind::Event) return FALSE;
    pthread_mutex_lock(&ev->mtx);
    ev->signaled.store(0u, std::memory_order_release);
    pthread_mutex_unlock(&ev->mtx);
    return TRUE;
}

DWORD WaitForSingleObject(HANDLE hHandle, DWORD dwMilliseconds) {
    if (!hHandle || hHandle == INVALID_HANDLE_VALUE) return WAIT_FAILED;
    auto* h = static_cast<LinuxHandle*>(hHandle);
    if (h->kind == LinuxHandleKind::Timer) {
        auto* tm = static_cast<LinuxTimer*>(h);
        if (!tm->armed.load(std::memory_order_acquire)) return WAIT_OBJECT_0;
        uint64_t target = tm->due_ns.load(std::memory_order_acquire);
        uint64_t now = now_ns();
        if (dwMilliseconds != INFINITE) {
            uint64_t lim = now + (uint64_t)dwMilliseconds * 1000000ull;
            if (lim < target) {
                struct timespec ts{(time_t)(lim / 1000000000ull), (long)(lim % 1000000000ull)};
                while (clock_nanosleep(CLOCK_MONOTONIC, TIMER_ABSTIME, &ts, nullptr) == EINTR) {}
                return WAIT_TIMEOUT;
            }
        }
        if (target > now) {
            struct timespec ts{(time_t)(target / 1000000000ull), (long)(target % 1000000000ull)};
            while (clock_nanosleep(CLOCK_MONOTONIC, TIMER_ABSTIME, &ts, nullptr) == EINTR) {}
        }
        uint64_t per = tm->period_ns.load(std::memory_order_acquire);
        if (per) tm->due_ns.store(now_ns() + per, std::memory_order_release);
        else tm->armed.store(false, std::memory_order_release);
        return WAIT_OBJECT_0;
    }

    struct timespec abs_ts{};
    if (dwMilliseconds != INFINITE && dwMilliseconds != 0) {
        clock_gettime(CLOCK_MONOTONIC, &abs_ts);
        abs_ts.tv_sec += dwMilliseconds / 1000;
        abs_ts.tv_nsec += (long)(dwMilliseconds % 1000) * 1000000L;
        if (abs_ts.tv_nsec >= 1000000000L) { abs_ts.tv_sec += 1; abs_ts.tv_nsec -= 1000000000L; }
    }
    if (h->kind == LinuxHandleKind::Event) {
        auto* ev = static_cast<LinuxEvent*>(h);
        pthread_mutex_lock(&ev->mtx);
        while (!ev->signaled.load(std::memory_order_acquire)) {
            if (dwMilliseconds == 0) { pthread_mutex_unlock(&ev->mtx); return WAIT_TIMEOUT; }
            int rc = (dwMilliseconds == INFINITE)
                ? pthread_cond_wait(&ev->cond, &ev->mtx)
                : pthread_cond_timedwait(&ev->cond, &ev->mtx, &abs_ts);
            if (rc == ETIMEDOUT && !ev->signaled.load(std::memory_order_acquire)) {
                pthread_mutex_unlock(&ev->mtx);
                return WAIT_TIMEOUT;
            }
        }
        if (!ev->manual_reset) ev->signaled.store(0u, std::memory_order_release);
        pthread_mutex_unlock(&ev->mtx);
        return WAIT_OBJECT_0;
    }
    if (h->kind == LinuxHandleKind::Thread) {
        auto* t = static_cast<LinuxThread*>(h);
        pthread_mutex_lock(&t->mtx);
        while (!t->finished.load(std::memory_order_acquire)) {
            if (dwMilliseconds == 0) { pthread_mutex_unlock(&t->mtx); return WAIT_TIMEOUT; }
            int rc = (dwMilliseconds == INFINITE)
                ? pthread_cond_wait(&t->cond, &t->mtx)
                : pthread_cond_timedwait(&t->cond, &t->mtx, &abs_ts);
            if (rc == ETIMEDOUT && !t->finished.load(std::memory_order_acquire)) {
                pthread_mutex_unlock(&t->mtx);
                return WAIT_TIMEOUT;
            }
        }
        pthread_mutex_unlock(&t->mtx);
        return WAIT_OBJECT_0;
    }
    return WAIT_FAILED;
}

DWORD WaitForMultipleObjects(DWORD nCount, const HANDLE* lpHandles, BOOL bWaitAll, DWORD dwMilliseconds) {
    if (nCount == 0 || !lpHandles) return WAIT_FAILED;
    if (nCount == 1) return WaitForSingleObject(lpHandles[0], dwMilliseconds);
    uint64_t deadline = (dwMilliseconds == INFINITE) ? UINT64_MAX : now_ns() + (uint64_t)dwMilliseconds * 1000000ull;
    if (bWaitAll) {
        for (DWORD i = 0; i < nCount; i++) {
            uint64_t rem = (deadline == UINT64_MAX) ? INFINITE : (now_ns() < deadline ? (deadline - now_ns()) / 1000000ull : 0);
            DWORD r = WaitForSingleObject(lpHandles[i], (DWORD)rem);
            if (r != WAIT_OBJECT_0) return r;
        }
        return WAIT_OBJECT_0;
    }
    for (;;) {
        for (DWORD i = 0; i < nCount; i++) {
            if (WaitForSingleObject(lpHandles[i], 0) == WAIT_OBJECT_0)
                return WAIT_OBJECT_0 + i;
        }
        if (dwMilliseconds == 0 || now_ns() >= deadline) return WAIT_TIMEOUT;
        struct timespec ts{0, 200000};
        nanosleep(&ts, nullptr);
    }
}

BOOL CloseHandle(HANDLE hObject) {
    if (!hObject || hObject == INVALID_HANDLE_VALUE) return FALSE;
    auto* h = static_cast<LinuxHandle*>(hObject);
    if (h->kind == LinuxHandleKind::StdFd) return TRUE;
    if (h->kind == LinuxHandleKind::Event) {
        auto* ev = static_cast<LinuxEvent*>(h);
        pthread_mutex_destroy(&ev->mtx);
        pthread_cond_destroy(&ev->cond);
        delete ev;
        return TRUE;
    }
    if (h->kind == LinuxHandleKind::Timer) {
        delete static_cast<LinuxTimer*>(h);
        return TRUE;
    }
    if (h->kind == LinuxHandleKind::File) {
        auto* f = static_cast<LinuxFile*>(h);
        if (f->fd >= 0) close(f->fd);
        delete f;
        return TRUE;
    }
    if (h->kind == LinuxHandleKind::Thread) {
        auto* t = static_cast<LinuxThread*>(h);
        if (!t->joined) { pthread_detach(t->pt); t->joined = true; }
        if (t->refcount.fetch_sub(1, std::memory_order_acq_rel) == 1) {
            pthread_mutex_destroy(&t->mtx);
            pthread_cond_destroy(&t->cond);
            delete t;
        }
        return TRUE;
    }
    return FALSE;
}

HANDLE CreateThread(LPSECURITY_ATTRIBUTES, SIZE_T dwStackSize,
                    LPTHREAD_START_ROUTINE lpStartAddress, LPVOID lpParameter,
                    DWORD dwCreationFlags, LPDWORD lpThreadId) {
    auto* t = new LinuxThread();
    t->kind = LinuxHandleKind::Thread;
    t->refcount.store(2, std::memory_order_relaxed);
    t->fn = lpStartAddress;
    t->param = lpParameter;
    t->suspended.store((dwCreationFlags & CREATE_SUSPENDED) != 0, std::memory_order_relaxed);
    pthread_condattr_t cattr;
    pthread_condattr_init(&cattr);
    pthread_condattr_setclock(&cattr, CLOCK_MONOTONIC);
    pthread_cond_init(&t->cond, &cattr);
    pthread_condattr_destroy(&cattr);

    pthread_attr_t attr;
    pthread_attr_init(&attr);
    if (dwStackSize >= 65536) pthread_attr_setstacksize(&attr, dwStackSize);
    int rc = pthread_create(&t->pt, &attr, linux_thread_trampoline, t);
    pthread_attr_destroy(&attr);
    if (rc != 0) {
        pthread_mutex_destroy(&t->mtx);
        pthread_cond_destroy(&t->cond);
        delete t;
        g_last_error = (DWORD)rc;
        return nullptr;
    }
    if (lpThreadId) *lpThreadId = (DWORD)(uintptr_t)t->pt;
    return t;
}

DWORD SuspendThread(HANDLE) { return 0; }
DWORD ResumeThread(HANDLE hThread) {
    if (!hThread || hThread == INVALID_HANDLE_VALUE) return (DWORD)-1;
    auto* t = static_cast<LinuxThread*>(hThread);
    if (t->kind != LinuxHandleKind::Thread) return 0;
    pthread_mutex_lock(&t->mtx);
    bool was = t->suspended.exchange(false, std::memory_order_acq_rel);
    if (was) pthread_cond_broadcast(&t->cond);
    pthread_mutex_unlock(&t->mtx);
    return was ? 1u : 0u;
}

HANDLE OpenThread(DWORD, BOOL, DWORD) { return nullptr; }
BOOL DuplicateHandle(HANDLE, HANDLE hSrc, HANDLE, HANDLE* lpDst, DWORD, BOOL, DWORD) {
    if (!lpDst) return FALSE;
    *lpDst = hSrc;
    if (hSrc && hSrc != INVALID_HANDLE_VALUE && hSrc != (HANDLE)(intptr_t)-1 && hSrc != (HANDLE)(intptr_t)-2) {
        static_cast<LinuxHandle*>(hSrc)->refcount.fetch_add(1, std::memory_order_relaxed);
    }
    return TRUE;
}
BOOL GetThreadContext(HANDLE, LPCONTEXT lpContext) {
    if (lpContext) memset(lpContext, 0, sizeof(*lpContext));
    return FALSE;
}

DWORD GetCurrentThreadId(void) { return (DWORD)syscall(SYS_gettid); }
DWORD GetCurrentProcessId(void) { return (DWORD)getpid(); }
HANDLE GetCurrentThread(void) { return (HANDLE)(intptr_t)-2; }
HANDLE GetCurrentProcess(void) { return (HANDLE)(intptr_t)-1; }
DWORD GetCurrentProcessorNumber(void) { int c = sched_getcpu(); return c >= 0 ? (DWORD)c : 0u; }

BOOL QueryThreadCycleTime(HANDLE, PULONG64 CycleTime) {
    if (!CycleTime) return FALSE;
    struct timespec ts{};
    clock_gettime(CLOCK_THREAD_CPUTIME_ID, &ts);
    *CycleTime = (ULONG64)ts.tv_sec * 1000000000ull + (ULONG64)ts.tv_nsec;
    return TRUE;
}

BOOL SetThreadPriority(HANDLE hThread, int nPriority) {
    int nice_val = 0;
    if (nPriority >= THREAD_PRIORITY_TIME_CRITICAL) nice_val = -10;
    else if (nPriority >= THREAD_PRIORITY_HIGHEST) nice_val = -5;
    else if (nPriority >= THREAD_PRIORITY_ABOVE_NORMAL) nice_val = -2;
    else if (nPriority <= THREAD_PRIORITY_LOWEST) nice_val = 5;
    else if (nPriority <= THREAD_PRIORITY_BELOW_NORMAL) nice_val = 2;
    if (hThread == (HANDLE)(intptr_t)-2) { setpriority(PRIO_PROCESS, 0, nice_val); return TRUE; }
    if (hThread && hThread != INVALID_HANDLE_VALUE) {
        auto* t = static_cast<LinuxThread*>(hThread);
        if (t->kind == LinuxHandleKind::Thread) {
            uint32_t tid = t->tid.load(std::memory_order_acquire);
            if (tid) setpriority(PRIO_PROCESS, (id_t)tid, nice_val);
            return TRUE;
        }
    }
    return TRUE;
}

int GetThreadPriority(HANDLE) { return THREAD_PRIORITY_NORMAL; }
DWORD GetPriorityClass(HANDLE) { return NORMAL_PRIORITY_CLASS; }
BOOL SetPriorityClass(HANDLE, DWORD) { return TRUE; }

DWORD_PTR SetThreadAffinityMask(HANDLE hThread, DWORD_PTR mask) {
    if (!mask) return 0;
    cpu_set_t set;
    CPU_ZERO(&set);
    for (int i = 0; i < 64; i++) {
        if (mask & (1ull << i)) CPU_SET(i, &set);
    }
    pthread_t pt = pthread_self();
    if (hThread && hThread != (HANDLE)(intptr_t)-2 && hThread != INVALID_HANDLE_VALUE) {
        auto* t = static_cast<LinuxThread*>(hThread);
        if (t->kind == LinuxHandleKind::Thread) pt = t->pt;
    }
    pthread_setaffinity_np(pt, sizeof(set), &set);
    return mask;
}

HRESULT SetThreadDescription(HANDLE hThread, LPCWSTR lpThreadDescription) {
    if (!lpThreadDescription) return S_OK;
    char name[16]{};
    for (int i = 0; i < 15 && lpThreadDescription[i]; i++) {
        name[i] = (lpThreadDescription[i] < 128) ? (char)lpThreadDescription[i] : '?';
    }
    pthread_t pt = pthread_self();
    if (hThread && hThread != (HANDLE)(intptr_t)-2 && hThread != INVALID_HANDLE_VALUE) {
        auto* t = static_cast<LinuxThread*>(hThread);
        if (t->kind == LinuxHandleKind::Thread) pt = t->pt;
    }
    pthread_setname_np(pt, name);
    return S_OK;
}

BOOL GetThreadTimes(HANDLE, LPFILETIME lpCreationTime, LPFILETIME lpExitTime,
                    LPFILETIME lpKernelTime, LPFILETIME lpUserTime) {
    struct timespec ts{};
    clock_gettime(CLOCK_THREAD_CPUTIME_ID, &ts);
    uint64_t ticks = (uint64_t)ts.tv_sec * 10000000ull + (uint64_t)(ts.tv_nsec / 100);
    if (lpCreationTime) *lpCreationTime = {0, 0};
    if (lpExitTime) *lpExitTime = {0, 0};
    if (lpKernelTime) *lpKernelTime = {0, 0};
    if (lpUserTime) {
        lpUserTime->dwLowDateTime = (DWORD)(ticks & 0xFFFFFFFFu);
        lpUserTime->dwHighDateTime = (DWORD)(ticks >> 32);
    }
    return TRUE;
}

BOOL GetExitCodeThread(HANDLE hThread, LPDWORD lpExitCode) {
    if (!hThread || !lpExitCode) return FALSE;
    auto* t = static_cast<LinuxThread*>(hThread);
    if (t->kind != LinuxHandleKind::Thread) return FALSE;
    *lpExitCode = t->finished.load(std::memory_order_acquire) ? t->exit_code.load(std::memory_order_acquire) : STILL_ACTIVE;
    return TRUE;
}

BOOL TerminateProcess(HANDLE, UINT uExitCode) { _exit((int)uExitCode); return TRUE; }

BOOL IsBadReadPtr(const VOID* lp, UINT_PTR ucb) {
    if (!lp) return TRUE;
    if (ucb == 0) return FALSE;
    size_t page = (size_t)sysconf(_SC_PAGESIZE);
    uintptr_t base = ((uintptr_t)lp) & ~(page - 1);
    unsigned char vec = 0;
    return (mincore((void*)base, page, &vec) != 0 && errno == ENOMEM) ? TRUE : FALSE;
}

BOOL ReadProcessMemory(HANDLE, LPCVOID lpBaseAddress, LPVOID lpBuffer, SIZE_T nSize, SIZE_T* lpNumberOfBytesRead) {
    if (!lpBaseAddress || !lpBuffer) return FALSE;
    if (IsBadReadPtr(lpBaseAddress, nSize)) return FALSE;
    memcpy(lpBuffer, lpBaseAddress, nSize);
    if (lpNumberOfBytesRead) *lpNumberOfBytesRead = nSize;
    return TRUE;
}

BOOL GetLogicalProcessorInformationEx(LOGICAL_PROCESSOR_RELATIONSHIP rel,
                                      PSYSTEM_LOGICAL_PROCESSOR_INFORMATION_EX buf, PDWORD len) {
    if (!len) return FALSE;
    long ncpu = sysconf(_SC_NPROCESSORS_ONLN);
    if (ncpu < 1) ncpu = 1;
    if (ncpu > 64) ncpu = 64;
    if (rel != RelationProcessorCore) {
        *len = 0;
        return TRUE;
    }
    DWORD entry_sz = sizeof(SYSTEM_LOGICAL_PROCESSOR_INFORMATION_EX);
    DWORD needed = (DWORD)ncpu * entry_sz;
    if (!buf || *len < needed) {
        *len = needed;
        g_last_error = ERROR_INSUFFICIENT_BUFFER;
        return FALSE;
    }
    auto* out = reinterpret_cast<BYTE*>(buf);
    for (long i = 0; i < ncpu; i++) {
        auto* e = reinterpret_cast<PSYSTEM_LOGICAL_PROCESSOR_INFORMATION_EX>(out + i * entry_sz);
        memset(e, 0, entry_sz);
        e->Relationship = RelationProcessorCore;
        e->Size = entry_sz;
        e->Processor.GroupCount = 1;
        e->Processor.GroupMask[0].Mask = (KAFFINITY)(1ull << i);
        e->Processor.GroupMask[0].Group = 0;
    }
    *len = needed;
    return TRUE;
}

PVOID AddVectoredExceptionHandler(ULONG, PVECTORED_EXCEPTION_HANDLER) { return (PVOID)(intptr_t)1; }
ULONG RemoveVectoredExceptionHandler(PVOID) { return 1; }
LPTOP_LEVEL_EXCEPTION_FILTER SetUnhandledExceptionFilter(LPTOP_LEVEL_EXCEPTION_FILTER) { return nullptr; }
void RaiseException(DWORD code, DWORD, DWORD, const ULONG_PTR*) {
    fprintf(stderr, "nxrt: RaiseException(0x%08x)\n", code);
    abort();
}
USHORT RtlCaptureStackBackTrace(ULONG FramesToSkip, ULONG FramesToCapture, PVOID* BackTrace, PULONG BackTraceHash) {
    if (!BackTrace || FramesToCapture == 0) return 0;
    void* tmp[128];
    int want = (int)(FramesToSkip + FramesToCapture);
    if (want > 128) want = 128;
    int got = backtrace(tmp, want);
    if (got <= (int)FramesToSkip) return 0;
    int count = got - (int)FramesToSkip;
    if (count > (int)FramesToCapture) count = (int)FramesToCapture;
    ULONG hash = 0;
    for (int i = 0; i < count; i++) {
        BackTrace[i] = tmp[FramesToSkip + i];
        hash ^= (ULONG)(uintptr_t)BackTrace[i];
    }
    if (BackTraceHash) *BackTraceHash = hash;
    return (USHORT)count;
}

// ---- Registry / Locale ----
LSTATUS RegOpenKeyExA(HKEY, LPCSTR, DWORD, DWORD, PHKEY) { return ERROR_FILE_NOT_FOUND; }
LSTATUS RegQueryValueExA(HKEY, LPCSTR, LPDWORD, LPDWORD, LPBYTE, LPDWORD) { return ERROR_FILE_NOT_FOUND; }
LSTATUS RegCloseKey(HKEY) { return ERROR_SUCCESS; }
LANGID GetUserDefaultUILanguage(void) { return 0x0409; } // en-US
int GetUserDefaultLocaleName(LPWSTR lpLocaleName, int cchLocaleName) {
    const wchar_t* loc = L"en-US";
    if (!lpLocaleName || cchLocaleName <= 0) return 6;
    int i = 0;
    for (; i < cchLocaleName - 1 && loc[i]; i++) lpLocaleName[i] = loc[i];
    lpLocaleName[i] = 0;
    return i + 1;
}

// ---- Virtual Memory ----
LPVOID VirtualAlloc(LPVOID lpAddress, SIZE_T dwSize, DWORD flAllocationType, DWORD flProtect) {
    if (dwSize == 0) return nullptr;
    size_t page = (size_t)sysconf(_SC_PAGESIZE);
    size_t sz = (dwSize + page - 1) & ~(page - 1);

    if ((flAllocationType & MEM_COMMIT) && !(flAllocationType & MEM_RESERVE) && lpAddress != nullptr) {
        uintptr_t base = ((uintptr_t)lpAddress) & ~(page - 1);
        size_t end = (((uintptr_t)lpAddress + dwSize) + page - 1) & ~(page - 1);
        if (mprotect((void*)base, end - base, win_prot_to_posix(flProtect)) != 0) {
            g_last_error = (DWORD)errno;
            return nullptr;
        }
        return lpAddress;
    }

    int prot = (flAllocationType & MEM_COMMIT) ? win_prot_to_posix(flProtect) : PROT_NONE;
    int flags = MAP_PRIVATE | MAP_ANONYMOUS;
    if (!(flAllocationType & MEM_COMMIT)) flags |= MAP_NORESERVE;
    if (lpAddress != nullptr) {
        void* p = mmap(lpAddress, sz, prot, flags | MAP_FIXED_NOREPLACE, -1, 0);
        if (p != MAP_FAILED) return p;
        g_last_error = (DWORD)errno;
        return nullptr;
    }
    void* p = mmap(nullptr, sz, prot, flags, -1, 0);
    if (p == MAP_FAILED) { g_last_error = (DWORD)errno; return nullptr; }
    return p;
}

BOOL VirtualFree(LPVOID lpAddress, SIZE_T dwSize, DWORD dwFreeType) {
    if (!lpAddress) return FALSE;
    size_t page = (size_t)sysconf(_SC_PAGESIZE);
    if (dwFreeType & MEM_DECOMMIT) {
        if (dwSize == 0) return TRUE;
        uintptr_t base = ((uintptr_t)lpAddress) & ~(page - 1);
        size_t end = (((uintptr_t)lpAddress + dwSize) + page - 1) & ~(page - 1);
        madvise((void*)base, end - base, MADV_DONTNEED);
        mprotect((void*)base, end - base, PROT_NONE);
        return TRUE;
    }
    if ((dwFreeType & MEM_RELEASE) && dwSize > 0) munmap(lpAddress, dwSize);
    return TRUE;
}

BOOL VirtualProtect(LPVOID lpAddress, SIZE_T dwSize, DWORD flNewProtect, LPDWORD lpflOldProtect) {
    if (!lpAddress || dwSize == 0) return FALSE;
    size_t page = (size_t)sysconf(_SC_PAGESIZE);
    uintptr_t base = ((uintptr_t)lpAddress) & ~(page - 1);
    size_t end = (((uintptr_t)lpAddress + dwSize) + page - 1) & ~(page - 1);
    if (lpflOldProtect) *lpflOldProtect = PAGE_READWRITE;
    if (mprotect((void*)base, end - base, win_prot_to_posix(flNewProtect)) != 0) {
        g_last_error = (DWORD)errno;
        return FALSE;
    }
    return TRUE;
}

SIZE_T VirtualQuery(LPCVOID lpAddress, PMEMORY_BASIC_INFORMATION lpBuffer, SIZE_T dwLength) {
    if (!lpBuffer || dwLength < sizeof(MEMORY_BASIC_INFORMATION)) return 0;
    memset(lpBuffer, 0, sizeof(*lpBuffer));
    FILE* f = fopen("/proc/self/maps", "r");
    if (!f) return 0;
    uintptr_t target = (uintptr_t)lpAddress;
    char line[512];
    while (fgets(line, sizeof(line), f)) {
        unsigned long long s = 0, e = 0;
        char perms[8]{};
        if (sscanf(line, "%llx-%llx %7s", &s, &e, perms) == 3) {
            if (target >= (uintptr_t)s && target < (uintptr_t)e) {
                lpBuffer->BaseAddress = (PVOID)(uintptr_t)s;
                lpBuffer->AllocationBase = (PVOID)(uintptr_t)s;
                lpBuffer->RegionSize = (SIZE_T)(e - s);
                lpBuffer->State = MEM_COMMIT;
                lpBuffer->Type = MEM_PRIVATE;
                DWORD prot = PAGE_NOACCESS;
                bool r = perms[0] == 'r', w = perms[1] == 'w', x = perms[2] == 'x';
                if (x && w) prot = PAGE_EXECUTE_READWRITE;
                else if (x && r) prot = PAGE_EXECUTE_READ;
                else if (x) prot = PAGE_EXECUTE;
                else if (w) prot = PAGE_READWRITE;
                else if (r) prot = PAGE_READONLY;
                lpBuffer->Protect = prot;
                lpBuffer->AllocationProtect = prot;
                fclose(f);
                return sizeof(MEMORY_BASIC_INFORMATION);
            }
        }
    }
    fclose(f);
    return 0;
}

// ---- System / Modules / Env / Debug ----
void GetSystemInfo(LPSYSTEM_INFO lpSystemInfo) {
    if (!lpSystemInfo) return;
    memset(lpSystemInfo, 0, sizeof(*lpSystemInfo));
    long n = sysconf(_SC_NPROCESSORS_ONLN);
    long p = sysconf(_SC_PAGESIZE);
    lpSystemInfo->dwNumberOfProcessors = (DWORD)(n > 0 ? n : 1);
    lpSystemInfo->dwPageSize = (DWORD)(p > 0 ? p : 4096);
    lpSystemInfo->dwAllocationGranularity = 65536;
}

DWORD GetEnvironmentVariableA(LPCSTR lpName, LPSTR lpBuffer, DWORD nSize) {
    if (!lpName) return 0;
    const char* v = getenv(lpName);
    if (!v) { g_last_error = ERROR_ENVVAR_NOT_FOUND; return 0; }
    size_t len = strlen(v);
    if (!lpBuffer || nSize == 0) return (DWORD)(len + 1);
    if (len + 1 > nSize) {
        memcpy(lpBuffer, v, nSize - 1);
        lpBuffer[nSize - 1] = '\0';
        return (DWORD)(len + 1);
    }
    memcpy(lpBuffer, v, len + 1);
    return (DWORD)len;
}

BOOL SetEnvironmentVariableA(LPCSTR lpName, LPCSTR lpValue) {
    if (!lpName) return FALSE;
    if (!lpValue) return unsetenv(lpName) == 0 ? TRUE : FALSE;
    return setenv(lpName, lpValue, 1) == 0 ? TRUE : FALSE;
}

DWORD GetModuleFileNameA(HMODULE hModule, LPSTR lpFilename, DWORD nSize) {
    if (!lpFilename || nSize == 0) return 0;
    if (!hModule) {
        ssize_t n = readlink("/proc/self/exe", lpFilename, nSize - 1);
        if (n < 0) return 0;
        lpFilename[n] = '\0';
        return (DWORD)n;
    }
    Dl_info info{};
    if (dladdr(hModule, &info) && info.dli_fname) {
        size_t len = strlen(info.dli_fname);
        if (len >= nSize) len = nSize - 1;
        memcpy(lpFilename, info.dli_fname, len);
        lpFilename[len] = '\0';
        return (DWORD)len;
    }
    return 0;
}

DWORD GetModuleFileNameW(HMODULE hModule, LPWSTR lpFilename, DWORD nSize) {
    char buf[MAX_PATH];
    DWORD n = GetModuleFileNameA(hModule, buf, sizeof(buf));
    if (n == 0 || !lpFilename || nSize == 0) return 0;
    utf8_to_wide(buf, lpFilename, nSize);
    size_t wlen = 0; while (lpFilename[wlen]) wlen++;
    return (DWORD)wlen;
}

HMODULE GetModuleHandleA(LPCSTR lpModuleName) {
    if (!lpModuleName) return dlopen(nullptr, RTLD_LAZY);
    return dlopen(lpModuleName, RTLD_LAZY | RTLD_NOLOAD);
}
HMODULE LoadLibraryA(LPCSTR lpLibFileName) { return lpLibFileName ? dlopen(lpLibFileName, RTLD_LAZY) : nullptr; }
HMODULE LoadLibraryW(LPCWSTR lpLibFileName) {
    if (!lpLibFileName) return nullptr;
    std::string p = normalize_path(wide_to_utf8(lpLibFileName));
    return dlopen(p.c_str(), RTLD_LAZY);
}
BOOL FreeLibrary(HMODULE hLibModule) { return (hLibModule && dlclose(hLibModule) == 0) ? TRUE : FALSE; }
FARPROC GetProcAddress(HMODULE hModule, LPCSTR lpProcName) {
    return lpProcName ? reinterpret_cast<FARPROC>(dlsym(hModule ? hModule : RTLD_DEFAULT, lpProcName)) : nullptr;
}
void OutputDebugStringA(LPCSTR lpOutputString) { if (lpOutputString) fputs(lpOutputString, stderr); }
BOOL IsDebuggerPresent(void) { return FALSE; }
void DebugBreak(void) { raise(SIGTRAP); }
void ExitProcess(UINT uExitCode) { _exit((int)uExitCode); }

HANDLE GetStdHandle(DWORD nStdHandle) {
    if (nStdHandle == STD_INPUT_HANDLE) return &g_stdin_handle;
    if (nStdHandle == STD_OUTPUT_HANDLE) return &g_stdout_handle;
    if (nStdHandle == STD_ERROR_HANDLE) return &g_stderr_handle;
    return INVALID_HANDLE_VALUE;
}

// ---- POSIX-backed File I/O ----
FILE* _wfopen(const wchar_t* filename, const wchar_t* mode) {
    if (!filename || !mode) return nullptr;
    std::string p = normalize_path(wide_to_utf8(filename));
    std::string m = wide_to_utf8(mode);
    return fopen(p.c_str(), m.c_str());
}

HANDLE CreateFileA(LPCSTR lpFileName, DWORD dwDesiredAccess, DWORD, LPSECURITY_ATTRIBUTES,
                   DWORD dwCreationDisposition, DWORD, HANDLE) {
    if (!lpFileName) return INVALID_HANDLE_VALUE;
    std::string p = normalize_path(lpFileName);
    int flags = 0;
    bool r = (dwDesiredAccess & GENERIC_READ) != 0;
    bool w = (dwDesiredAccess & GENERIC_WRITE) != 0;
    if (r && w) flags = O_RDWR;
    else if (w) flags = O_WRONLY;
    else flags = O_RDONLY;
    switch (dwCreationDisposition) {
        case CREATE_NEW:        flags |= O_CREAT | O_EXCL; break;
        case CREATE_ALWAYS:     flags |= O_CREAT | O_TRUNC; break;
        case OPEN_EXISTING:     break;
        case OPEN_ALWAYS:       flags |= O_CREAT; break;
        case TRUNCATE_EXISTING: flags |= O_TRUNC; break;
        default: break;
    }
    int fd = open(p.c_str(), flags, 0644);
    if (fd < 0) {
        g_last_error = (errno == ENOENT) ? ERROR_FILE_NOT_FOUND :
                       (errno == EEXIST) ? ERROR_ALREADY_EXISTS :
                       (errno == EACCES) ? ERROR_ACCESS_DENIED : (DWORD)errno;
        return INVALID_HANDLE_VALUE;
    }
    auto* f = new LinuxFile();
    f->kind = LinuxHandleKind::File;
    f->fd = fd;
    return f;
}

HANDLE CreateFileW(LPCWSTR lpFileName, DWORD a, DWORD s, LPSECURITY_ATTRIBUTES sa, DWORD c, DWORD fl, HANDLE t) {
    if (!lpFileName) return INVALID_HANDLE_VALUE;
    std::string p = normalize_path(wide_to_utf8(lpFileName));
    return CreateFileA(p.c_str(), a, s, sa, c, fl, t);
}

BOOL WriteFile(HANDLE hFile, LPCVOID lpBuffer, DWORD nNumberOfBytesToWrite, LPDWORD lpNumberOfBytesWritten, LPOVERLAPPED ov) {
    if (!hFile || hFile == INVALID_HANDLE_VALUE) return FALSE;
    auto* h = static_cast<LinuxHandle*>(hFile);
    int fd = -1;
    if (h->kind == LinuxHandleKind::StdFd) fd = static_cast<LinuxStdFd*>(h)->fd;
    else if (h->kind == LinuxHandleKind::File) fd = static_cast<LinuxFile*>(h)->fd;
    if (fd < 0) return FALSE;
    ssize_t n;
    if (ov) {
        off_t off = (off_t)(((uint64_t)ov->OffsetHigh << 32) | ov->Offset);
        n = pwrite(fd, lpBuffer, nNumberOfBytesToWrite, off);
    } else {
        n = write(fd, lpBuffer, nNumberOfBytesToWrite);
    }
    if (n < 0) { g_last_error = (DWORD)errno; return FALSE; }
    if (lpNumberOfBytesWritten) *lpNumberOfBytesWritten = (DWORD)n;
    return TRUE;
}

BOOL ReadFile(HANDLE hFile, LPVOID lpBuffer, DWORD nNumberOfBytesToRead, LPDWORD lpNumberOfBytesRead, LPOVERLAPPED ov) {
    if (!hFile || hFile == INVALID_HANDLE_VALUE) return FALSE;
    auto* h = static_cast<LinuxHandle*>(hFile);
    int fd = -1;
    if (h->kind == LinuxHandleKind::StdFd) fd = static_cast<LinuxStdFd*>(h)->fd;
    else if (h->kind == LinuxHandleKind::File) fd = static_cast<LinuxFile*>(h)->fd;
    if (fd < 0) return FALSE;
    ssize_t n;
    if (ov) {
        off_t off = (off_t)(((uint64_t)ov->OffsetHigh << 32) | ov->Offset);
        n = pread(fd, lpBuffer, nNumberOfBytesToRead, off);
    } else {
        n = read(fd, lpBuffer, nNumberOfBytesToRead);
    }
    if (n < 0) { g_last_error = (DWORD)errno; return FALSE; }
    if (lpNumberOfBytesRead) *lpNumberOfBytesRead = (DWORD)n;
    return TRUE;
}

BOOL FlushFileBuffers(HANDLE hFile) {
    if (!hFile || hFile == INVALID_HANDLE_VALUE) return FALSE;
    auto* h = static_cast<LinuxHandle*>(hFile);
    if (h->kind == LinuxHandleKind::File) fsync(static_cast<LinuxFile*>(h)->fd);
    return TRUE;
}

BOOL SetFilePointerEx(HANDLE hFile, LARGE_INTEGER dist, PLARGE_INTEGER newPos, DWORD moveMethod) {
    if (!hFile || hFile == INVALID_HANDLE_VALUE) return FALSE;
    auto* h = static_cast<LinuxHandle*>(hFile);
    if (h->kind != LinuxHandleKind::File) return FALSE;
    int whence = (moveMethod == FILE_BEGIN) ? SEEK_SET : (moveMethod == FILE_CURRENT) ? SEEK_CUR : SEEK_END;
    off_t r = lseek(static_cast<LinuxFile*>(h)->fd, (off_t)dist.QuadPart, whence);
    if (r == (off_t)-1) { g_last_error = (DWORD)errno; return FALSE; }
    if (newPos) newPos->QuadPart = (LONGLONG)r;
    return TRUE;
}

BOOL GetFileSizeEx(HANDLE hFile, PLARGE_INTEGER lpFileSize) {
    if (!hFile || hFile == INVALID_HANDLE_VALUE || !lpFileSize) return FALSE;
    auto* h = static_cast<LinuxHandle*>(hFile);
    if (h->kind != LinuxHandleKind::File) return FALSE;
    struct stat st{};
    if (fstat(static_cast<LinuxFile*>(h)->fd, &st) != 0) return FALSE;
    lpFileSize->QuadPart = (LONGLONG)st.st_size;
    return TRUE;
}

BOOL SetEndOfFile(HANDLE hFile) {
    if (!hFile || hFile == INVALID_HANDLE_VALUE) return FALSE;
    auto* h = static_cast<LinuxHandle*>(hFile);
    if (h->kind != LinuxHandleKind::File) return FALSE;
    int fd = static_cast<LinuxFile*>(h)->fd;
    off_t pos = lseek(fd, 0, SEEK_CUR);
    if (pos == (off_t)-1) return FALSE;
    return ftruncate(fd, pos) == 0 ? TRUE : FALSE;
}

DWORD GetFileAttributesA(LPCSTR lpFileName) {
    if (!lpFileName) return INVALID_FILE_ATTRIBUTES;
    std::string p = normalize_path(lpFileName);
    struct stat st{};
    if (stat(p.c_str(), &st) != 0) return INVALID_FILE_ATTRIBUTES;
    return S_ISDIR(st.st_mode) ? FILE_ATTRIBUTE_DIRECTORY : FILE_ATTRIBUTE_NORMAL;
}

DWORD GetFileAttributesW(LPCWSTR lpFileName) {
    if (!lpFileName) return INVALID_FILE_ATTRIBUTES;
    std::string p = normalize_path(wide_to_utf8(lpFileName));
    return GetFileAttributesA(p.c_str());
}

BOOL GetFileAttributesExA(LPCSTR lpFileName, GET_FILEEX_INFO_LEVELS, LPVOID lpFileInformation) {
    if (!lpFileName || !lpFileInformation) return FALSE;
    std::string p = normalize_path(lpFileName);
    struct stat st{};
    if (stat(p.c_str(), &st) != 0) { g_last_error = ERROR_FILE_NOT_FOUND; return FALSE; }
    auto* d = static_cast<LPWIN32_FILE_ATTRIBUTE_DATA>(lpFileInformation);
    d->dwFileAttributes = S_ISDIR(st.st_mode) ? FILE_ATTRIBUTE_DIRECTORY : FILE_ATTRIBUTE_NORMAL;
    d->ftCreationTime = timespec_to_filetime(st.st_ctim);
    d->ftLastAccessTime = timespec_to_filetime(st.st_atim);
    d->ftLastWriteTime = timespec_to_filetime(st.st_mtim);
    d->nFileSizeLow = (DWORD)((uint64_t)st.st_size & 0xFFFFFFFFu);
    d->nFileSizeHigh = (DWORD)((uint64_t)st.st_size >> 32);
    return TRUE;
}

BOOL GetFileAttributesExW(LPCWSTR lpFileName, GET_FILEEX_INFO_LEVELS lvl, LPVOID info) {
    if (!lpFileName) return FALSE;
    std::string p = normalize_path(wide_to_utf8(lpFileName));
    return GetFileAttributesExA(p.c_str(), lvl, info);
}

static bool fill_find_data(LinuxFind* lf, struct dirent* ent, LPWIN32_FIND_DATAA da, LPWIN32_FIND_DATAW dw) {
    std::string full = lf->dir_path + "/" + ent->d_name;
    struct stat st{};
    if (stat(full.c_str(), &st) != 0) return false;
    DWORD attr = S_ISDIR(st.st_mode) ? FILE_ATTRIBUTE_DIRECTORY : FILE_ATTRIBUTE_NORMAL;
    FILETIME ct = timespec_to_filetime(st.st_ctim);
    FILETIME at = timespec_to_filetime(st.st_atim);
    FILETIME mt = timespec_to_filetime(st.st_mtim);
    DWORD lo = (DWORD)((uint64_t)st.st_size & 0xFFFFFFFFu);
    DWORD hi = (DWORD)((uint64_t)st.st_size >> 32);
    if (da) {
        memset(da, 0, sizeof(*da));
        da->dwFileAttributes = attr;
        da->ftCreationTime = ct; da->ftLastAccessTime = at; da->ftLastWriteTime = mt;
        da->nFileSizeLow = lo; da->nFileSizeHigh = hi;
        strncpy(da->cFileName, ent->d_name, MAX_PATH - 1);
    }
    if (dw) {
        memset(dw, 0, sizeof(*dw));
        dw->dwFileAttributes = attr;
        dw->ftCreationTime = ct; dw->ftLastAccessTime = at; dw->ftLastWriteTime = mt;
        dw->nFileSizeLow = lo; dw->nFileSizeHigh = hi;
        utf8_to_wide(ent->d_name, dw->cFileName, MAX_PATH);
    }
    return true;
}

HANDLE FindFirstFileA(LPCSTR lpFileName, LPWIN32_FIND_DATAA lpFindFileData) {
    if (!lpFileName || !lpFindFileData) return INVALID_HANDLE_VALUE;
    std::string p = normalize_path(lpFileName);
    auto slash = p.find_last_of('/');
    std::string dir = (slash == std::string::npos) ? "." : p.substr(0, slash);
    std::string pat = (slash == std::string::npos) ? p : p.substr(slash + 1);
    if (pat == "*.*") pat = "*";
    DIR* d = opendir(dir.empty() ? "/" : dir.c_str());
    if (!d) { g_last_error = ERROR_PATH_NOT_FOUND; return INVALID_HANDLE_VALUE; }
    auto* lf = new LinuxFind{d, dir.empty() ? "/" : dir, pat};
    if (!FindNextFileA(lf, lpFindFileData)) {
        FindClose(lf);
        g_last_error = ERROR_FILE_NOT_FOUND;
        return INVALID_HANDLE_VALUE;
    }
    return lf;
}

BOOL FindNextFileA(HANDLE hFindFile, LPWIN32_FIND_DATAA lpFindFileData) {
    if (!hFindFile || hFindFile == INVALID_HANDLE_VALUE || !lpFindFileData) return FALSE;
    auto* lf = static_cast<LinuxFind*>(hFindFile);
    while (struct dirent* ent = readdir(lf->dir)) {
        if (fnmatch(lf->pattern.c_str(), ent->d_name, 0) == 0) {
            if (fill_find_data(lf, ent, lpFindFileData, nullptr)) return TRUE;
        }
    }
    g_last_error = ERROR_NO_MORE_FILES;
    return FALSE;
}

HANDLE FindFirstFileW(LPCWSTR lpFileName, LPWIN32_FIND_DATAW lpFindFileData) {
    if (!lpFileName || !lpFindFileData) return INVALID_HANDLE_VALUE;
    std::string p = normalize_path(wide_to_utf8(lpFileName));
    auto slash = p.find_last_of('/');
    std::string dir = (slash == std::string::npos) ? "." : p.substr(0, slash);
    std::string pat = (slash == std::string::npos) ? p : p.substr(slash + 1);
    if (pat == "*.*") pat = "*";
    DIR* d = opendir(dir.empty() ? "/" : dir.c_str());
    if (!d) { g_last_error = ERROR_PATH_NOT_FOUND; return INVALID_HANDLE_VALUE; }
    auto* lf = new LinuxFind{d, dir.empty() ? "/" : dir, pat};
    if (!FindNextFileW(lf, lpFindFileData)) {
        FindClose(lf);
        g_last_error = ERROR_FILE_NOT_FOUND;
        return INVALID_HANDLE_VALUE;
    }
    return lf;
}

BOOL FindNextFileW(HANDLE hFindFile, LPWIN32_FIND_DATAW lpFindFileData) {
    if (!hFindFile || hFindFile == INVALID_HANDLE_VALUE || !lpFindFileData) return FALSE;
    auto* lf = static_cast<LinuxFind*>(hFindFile);
    while (struct dirent* ent = readdir(lf->dir)) {
        if (fnmatch(lf->pattern.c_str(), ent->d_name, 0) == 0) {
            if (fill_find_data(lf, ent, nullptr, lpFindFileData)) return TRUE;
        }
    }
    g_last_error = ERROR_NO_MORE_FILES;
    return FALSE;
}

BOOL FindClose(HANDLE hFindFile) {
    if (!hFindFile || hFindFile == INVALID_HANDLE_VALUE) return FALSE;
    auto* lf = static_cast<LinuxFind*>(hFindFile);
    if (lf->dir) closedir(lf->dir);
    delete lf;
    return TRUE;
}

BOOL CreateDirectoryA(LPCSTR lpPathName, LPSECURITY_ATTRIBUTES) {
    if (!lpPathName) return FALSE;
    std::string p = normalize_path(lpPathName);
    if (mkdir(p.c_str(), 0755) == 0) return TRUE;
    g_last_error = (errno == EEXIST) ? ERROR_ALREADY_EXISTS : (DWORD)errno;
    return FALSE;
}
BOOL CreateDirectoryW(LPCWSTR lpPathName, LPSECURITY_ATTRIBUTES sa) {
    return lpPathName ? CreateDirectoryA(wide_to_utf8(lpPathName).c_str(), sa) : FALSE;
}
BOOL RemoveDirectoryA(LPCSTR lpPathName) {
    if (!lpPathName) return FALSE;
    return rmdir(normalize_path(lpPathName).c_str()) == 0 ? TRUE : FALSE;
}
BOOL RemoveDirectoryW(LPCWSTR lpPathName) {
    return lpPathName ? RemoveDirectoryA(wide_to_utf8(lpPathName).c_str()) : FALSE;
}
BOOL DeleteFileA(LPCSTR lpFileName) {
    if (!lpFileName) return FALSE;
    return unlink(normalize_path(lpFileName).c_str()) == 0 ? TRUE : FALSE;
}
BOOL DeleteFileW(LPCWSTR lpFileName) {
    return lpFileName ? DeleteFileA(wide_to_utf8(lpFileName).c_str()) : FALSE;
}
BOOL MoveFileExA(LPCSTR a, LPCSTR b, DWORD) {
    if (!a || !b) return FALSE;
    return rename(normalize_path(a).c_str(), normalize_path(b).c_str()) == 0 ? TRUE : FALSE;
}
BOOL MoveFileExW(LPCWSTR a, LPCWSTR b, DWORD f) {
    return (a && b) ? MoveFileExA(wide_to_utf8(a).c_str(), wide_to_utf8(b).c_str(), f) : FALSE;
}
BOOL CopyFileA(LPCSTR src, LPCSTR dst, BOOL failIfExists) {
    if (!src || !dst) return FALSE;
    std::string sp = normalize_path(src), dp = normalize_path(dst);
    int in_fd = open(sp.c_str(), O_RDONLY);
    if (in_fd < 0) return FALSE;
    int flags = O_WRONLY | O_CREAT | (failIfExists ? O_EXCL : O_TRUNC);
    int out_fd = open(dp.c_str(), flags, 0644);
    if (out_fd < 0) { close(in_fd); return FALSE; }
    char buf[65536];
    ssize_t n;
    bool ok = true;
    while ((n = read(in_fd, buf, sizeof(buf))) > 0) {
        if (write(out_fd, buf, (size_t)n) != n) { ok = false; break; }
    }
    close(in_fd);
    close(out_fd);
    return ok ? TRUE : FALSE;
}
BOOL CopyFileW(LPCWSTR src, LPCWSTR dst, BOOL f) {
    return (src && dst) ? CopyFileA(wide_to_utf8(src).c_str(), wide_to_utf8(dst).c_str(), f) : FALSE;
}

DWORD GetFullPathNameW(LPCWSTR lpFileName, DWORD nBufferLength, LPWSTR lpBuffer, LPWSTR* lpFilePart) {
    if (!lpFileName) return 0;
    std::string p = normalize_path(wide_to_utf8(lpFileName));
    char resolved[MAX_PATH];
    const char* out = realpath(p.c_str(), resolved) ? resolved : p.c_str();
    if (!lpBuffer || nBufferLength == 0) return (DWORD)(strlen(out) + 1);
    utf8_to_wide(out, lpBuffer, nBufferLength);
    size_t wlen = 0; while (lpBuffer[wlen]) wlen++;
    if (lpFilePart) {
        LPWSTR last = lpBuffer;
        for (size_t i = 0; i < wlen; i++) if (lpBuffer[i] == L'/') last = lpBuffer + i + 1;
        *lpFilePart = last;
    }
    return (DWORD)wlen;
}

DWORD GetCurrentDirectoryA(DWORD nBufferLength, LPSTR lpBuffer) {
    if (!lpBuffer || nBufferLength == 0) return MAX_PATH;
    if (!getcwd(lpBuffer, nBufferLength)) return 0;
    return (DWORD)strlen(lpBuffer);
}

DWORD GetCurrentDirectoryW(DWORD nBufferLength, LPWSTR lpBuffer) {
    char buf[MAX_PATH];
    if (!getcwd(buf, sizeof(buf))) return 0;
    if (!lpBuffer || nBufferLength == 0) return (DWORD)(strlen(buf) + 1);
    utf8_to_wide(buf, lpBuffer, nBufferLength);
    size_t wlen = 0; while (lpBuffer[wlen]) wlen++;
    return (DWORD)wlen;
}

int MultiByteToWideChar(UINT, DWORD, LPCSTR src, int cbMultiByte, LPWSTR dst, int cchWideChar) {
    if (!src) return 0;
    std::string s = (cbMultiByte < 0) ? std::string(src) : std::string(src, (size_t)cbMultiByte);
    std::vector<wchar_t> tmp(s.size() + 1);
    utf8_to_wide(s.c_str(), tmp.data(), tmp.size());
    size_t wlen = 0; while (tmp[wlen]) wlen++;
    if (cbMultiByte < 0) wlen++;
    if (!dst || cchWideChar == 0) return (int)wlen;
    size_t n = (wlen < (size_t)cchWideChar) ? wlen : (size_t)cchWideChar;
    memcpy(dst, tmp.data(), n * sizeof(wchar_t));
    return (int)n;
}

int WideCharToMultiByte(UINT, DWORD, LPCWSTR src, int cchWideChar, LPSTR dst, int cbMultiByte, LPCSTR, LPBOOL) {
    if (!src) return 0;
    std::string s = wide_to_utf8(src, cchWideChar);
    size_t len = (cchWideChar < 0) ? s.size() + 1 : s.size();
    if (!dst || cbMultiByte == 0) return (int)len;
    size_t n = (len < (size_t)cbMultiByte) ? len : (size_t)cbMultiByte;
    memcpy(dst, s.c_str(), n);
    return (int)n;
}

DWORD timeBeginPeriod(UINT) { prctl(PR_SET_TIMERSLACK, 1000ul, 0, 0, 0); return 0; }
DWORD timeEndPeriod(UINT) { return 0; }

// ---- BCrypt ----
NTSTATUS BCryptGenRandom(PVOID, BYTE* pbBuffer, ULONG cbBuffer, ULONG) {
    if (!pbBuffer) return (NTSTATUS)0xC000000Du;
    ULONG done = 0;
    while (done < cbBuffer) {
        ssize_t n = getrandom(pbBuffer + done, cbBuffer - done, 0);
        if (n < 0) { if (errno == EINTR) continue; return (NTSTATUS)0xC0000001u; }
        done += (ULONG)n;
    }
    return 0;
}

// ---- PSAPI ----
BOOL GetProcessMemoryInfo(HANDLE, PPROCESS_MEMORY_COUNTERS ppsmemCounters, DWORD cb) {
    if (!ppsmemCounters || cb < sizeof(PROCESS_MEMORY_COUNTERS)) return FALSE;
    memset(ppsmemCounters, 0, cb);
    ppsmemCounters->cb = cb;
    FILE* f = fopen("/proc/self/statm", "r");
    if (!f) return FALSE;
    unsigned long long size_p = 0, rss_p = 0;
    if (fscanf(f, "%llu %llu", &size_p, &rss_p) == 2) {
        size_t page = (size_t)sysconf(_SC_PAGESIZE);
        ppsmemCounters->WorkingSetSize = rss_p * page;
        ppsmemCounters->PeakWorkingSetSize = rss_p * page;
        ppsmemCounters->PagefileUsage = size_p * page;
        if (cb >= sizeof(PROCESS_MEMORY_COUNTERS_EX)) {
            reinterpret_cast<PPROCESS_MEMORY_COUNTERS_EX>(ppsmemCounters)->PrivateUsage = rss_p * page;
        }
    }
    fclose(f);
    return TRUE;
}

BOOL GetModuleInformation(HANDLE, HMODULE hModule, LPMODULEINFO lpmodinfo, DWORD cb) {
    if (!lpmodinfo || cb < sizeof(MODULEINFO)) return FALSE;
    memset(lpmodinfo, 0, sizeof(*lpmodinfo));
    Dl_info info{};
    if (hModule && dladdr(hModule, &info)) {
        lpmodinfo->lpBaseOfDll = info.dli_fbase;
    }
    return TRUE;
}

} // extern "C"
#endif // !_WIN32
