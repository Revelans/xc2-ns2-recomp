// SPDX-License-Identifier: GPL-3.0-or-later
// Standalone self-test for the native Linux platform layer (platform_linux.cpp).
#ifndef _WIN32

#include <windows.h>
#include <bcrypt.h>
#include <psapi.h>

#include <atomic>
#include <cstdio>
#include <cstring>

namespace {

int g_pass = 0;
int g_fail = 0;

void check(bool cond, const char* name) {
    if (cond) {
        std::printf("  \033[32m[PASS]\033[0m %s\n", name);
        g_pass++;
    } else {
        std::printf("  \033[31m[FAIL]\033[0m %s\n", name);
        g_fail++;
    }
}

// 1. Monotonic clock + high-res waitable timer
void test_clock_and_timer() {
    LARGE_INTEGER freq{}, t0{}, t1{};
    QueryPerformanceFrequency(&freq);
    QueryPerformanceCounter(&t0);

    HANDLE timer = CreateWaitableTimerExW(nullptr, nullptr, CREATE_WAITABLE_TIMER_HIGH_RESOLUTION, TIMER_ALL_ACCESS);
    LARGE_INTEGER due{};
    due.QuadPart = -150000; // 15 ms in 100ns units (negative = relative)
    SetWaitableTimer(timer, &due, 0, nullptr, nullptr, FALSE);
    DWORD w = WaitForSingleObject(timer, INFINITE);
    CloseHandle(timer);

    QueryPerformanceCounter(&t1);
    double ms = double(t1.QuadPart - t0.QuadPart) * 1000.0 / double(freq.QuadPart);
    std::printf("         (15ms waitable timer elapsed: %.2f ms)\n", ms);
    check(freq.QuadPart == 1000000000LL && w == WAIT_OBJECT_0 && ms >= 14.0 && ms < 40.0,
          "CLOCK_MONOTONIC + high-res WaitableTimer");
}

// 2. Futex SRWLOCK + CONDITION_VARIABLE + pthread CreateThread
struct ThreadCtx {
    SRWLOCK lock = SRWLOCK_INIT;
    CONDITION_VARIABLE cv = CONDITION_VARIABLE_INIT;
    int counter = 0;
    bool ready = false;
};

DWORD WINAPI worker_fn(LPVOID arg) {
    auto* ctx = static_cast<ThreadCtx*>(arg);
    for (int i = 0; i < 5000; i++) {
        AcquireSRWLockExclusive(&ctx->lock);
        ctx->counter++;
        ReleaseSRWLockExclusive(&ctx->lock);
    }
    AcquireSRWLockExclusive(&ctx->lock);
    ctx->ready = true;
    ReleaseSRWLockExclusive(&ctx->lock);
    WakeConditionVariable(&ctx->cv);
    return 42;
}

void test_threads_and_futex() {
    ThreadCtx ctx{};
    HANDLE h = CreateThread(nullptr, 0, worker_fn, &ctx, 0, nullptr);
    for (int i = 0; i < 5000; i++) {
        AcquireSRWLockExclusive(&ctx.lock);
        ctx.counter++;
        ReleaseSRWLockExclusive(&ctx.lock);
    }
    AcquireSRWLockExclusive(&ctx.lock);
    while (!ctx.ready) {
        SleepConditionVariableSRW(&ctx.cv, &ctx.lock, INFINITE, 0);
    }
    ReleaseSRWLockExclusive(&ctx.lock);
    WaitForSingleObject(h, INFINITE);
    DWORD exit_code = 0;
    GetExitCodeThread(h, &exit_code);
    CloseHandle(h);
    check(ctx.counter == 10000 && exit_code == 42,
          "pthread CreateThread + futex SRWLOCK + CONDITION_VARIABLE");
}

// 3. Astral Chain x86-64 Fiber ping-pong (10,000 switches)
struct FiberState {
    LPVOID main_fiber = nullptr;
    int hops = 0;
};

VOID WINAPI fiber_worker(LPVOID arg) {
    auto* st = static_cast<FiberState*>(arg);
    for (int i = 0; i < 5000; i++) {
        st->hops++;
        SwitchToFiber(st->main_fiber);
    }
    SwitchToFiber(st->main_fiber);
}

void test_fibers() {
    FiberState st{};
    st.main_fiber = ConvertThreadToFiber(&st);
    LPVOID worker = CreateFiber(128 * 1024, fiber_worker, &st);
    LARGE_INTEGER t0{}, t1{};
    QueryPerformanceCounter(&t0);
    for (int i = 0; i < 5000; i++) {
        SwitchToFiber(worker);
    }
    QueryPerformanceCounter(&t1);
    DeleteFiber(worker);
    ConvertFiberToThread();
    double ns_per_switch = double(t1.QuadPart - t0.QuadPart) / 10000.0;
    std::printf("         (10,000 fiber switches: %.1f ns/switch)\n", ns_per_switch);
    check(st.hops == 5000, "Astral Chain x86-64 Fiber switching (10,000 hops)");
}

// 4. VirtualAlloc reserve + commit + VirtualProtect + VirtualFree
void test_virtual_memory() {
    void* base = VirtualAlloc(nullptr, 64 * 1024, MEM_RESERVE, PAGE_NOACCESS);
    void* committed = VirtualAlloc(base, 4096, MEM_COMMIT, PAGE_READWRITE);
    bool ok = (base != nullptr && committed == base);
    if (ok) {
        auto* bytes = static_cast<uint32_t*>(committed);
        bytes[0] = 0xDEADBEEFu;
        DWORD old_prot = 0;
        ok = ok && VirtualProtect(committed, 4096, PAGE_READONLY, &old_prot);
        ok = ok && (bytes[0] == 0xDEADBEEFu);
        VirtualFree(base, 64 * 1024, MEM_RELEASE);
    }
    check(ok, "VirtualAlloc (reserve/commit) + VirtualProtect + VirtualFree");
}

// 5. POSIX-backed File I/O with backslash normalization
void test_file_io() {
    const char* path = "/tmp\\nxrt_linux_selftest_tmp.txt";
    const char* msg = "Hello from native Steam Deck Linux!";
    HANDLE f = CreateFileA(path, GENERIC_WRITE, 0, nullptr, CREATE_ALWAYS, FILE_ATTRIBUTE_NORMAL, nullptr);
    DWORD written = 0;
    bool ok = (f != INVALID_HANDLE_VALUE) && WriteFile(f, msg, (DWORD)std::strlen(msg), &written, nullptr);
    if (f != INVALID_HANDLE_VALUE) CloseHandle(f);

    char buf[128]{};
    DWORD got = 0;
    f = CreateFileA(path, GENERIC_READ, 0, nullptr, OPEN_EXISTING, FILE_ATTRIBUTE_NORMAL, nullptr);
    ok = ok && (f != INVALID_HANDLE_VALUE) && ReadFile(f, buf, sizeof(buf) - 1, &got, nullptr);
    if (f != INVALID_HANDLE_VALUE) CloseHandle(f);
    DeleteFileA(path);

    ok = ok && (got == std::strlen(msg)) && (std::strcmp(buf, msg) == 0);
    check(ok, "POSIX File I/O (CreateFileA/WriteFile/ReadFile + \\ -> / path fix)");
}

// 6. BCryptGenRandom + System info
void test_system_and_rng() {
    SYSTEM_INFO si{};
    GetSystemInfo(&si);
    uint8_t rnd[16]{};
    NTSTATUS st = BCryptGenRandom(nullptr, rnd, sizeof(rnd), BCRYPT_USE_SYSTEM_PREFERRED_RNG);
    uint32_t sum = 0;
    for (uint8_t b : rnd) sum += b;
    std::printf("         (Detected %u logical CPUs, page size %u bytes)\n", si.dwNumberOfProcessors, si.dwPageSize);
    check(st == 0 && sum > 0 && si.dwNumberOfProcessors >= 1, "BCryptGenRandom (getrandom) + GetSystemInfo");
}

} // namespace

int main() {
    std::printf("\n=== nxrt Native Linux Platform Self-Test (Steam Deck) ===\n");
    test_clock_and_timer();
    test_threads_and_futex();
    test_fibers();
    test_virtual_memory();
    test_file_io();
    test_system_and_rng();
    std::printf("\nResult: %d passed, %d failed\n\n", g_pass, g_fail);
    return g_fail == 0 ? 0 : 1;
}

#endif
