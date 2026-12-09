#pragma once
#ifndef _WIN32
#include <stdint.h>
#include <x86intrin.h>

static inline void _ReadWriteBarrier(void) { __asm__ __volatile__("" ::: "memory"); }
static inline void _ReadBarrier(void) { __asm__ __volatile__("" ::: "memory"); }
static inline void _WriteBarrier(void) { __asm__ __volatile__("" ::: "memory"); }
static inline void MemoryBarrier(void) { __sync_synchronize(); }

static inline void __cpuidex(int info[4], int leaf, int subleaf) {
    unsigned int a, b, c, d;
    __asm__ __volatile__("cpuid" : "=a"(a), "=b"(b), "=c"(c), "=d"(d) : "a"(leaf), "c"(subleaf));
    info[0] = (int)a; info[1] = (int)b; info[2] = (int)c; info[3] = (int)d;
}
static inline void __cpuid(int info[4], int leaf) {
    __cpuidex(info, leaf, 0);
}

static inline unsigned char _BitScanForward(unsigned long* index, unsigned long mask) {
    if (!mask) return 0;
    *index = (unsigned long)__builtin_ctzl(mask);
    return 1;
}
static inline unsigned char _BitScanForward64(unsigned long* index, uint64_t mask) {
    if (!mask) return 0;
    *index = (unsigned long)__builtin_ctzll(mask);
    return 1;
}
static inline unsigned char _BitScanReverse(unsigned long* index, unsigned long mask) {
    if (!mask) return 0;
    *index = (unsigned long)(63 - __builtin_clzl(mask));
    return 1;
}
static inline unsigned char _BitScanReverse64(unsigned long* index, uint64_t mask) {
    if (!mask) return 0;
    *index = (unsigned long)(63 - __builtin_clzll(mask));
    return 1;
}
static inline uint64_t __popcnt64(uint64_t x) { return (uint64_t)__builtin_popcountll(x); }
static inline uint32_t __popcnt(uint32_t x) { return (uint32_t)__builtin_popcount(x); }
static inline uint64_t _byteswap_uint64(uint64_t x) { return __builtin_bswap64(x); }
static inline uint32_t _byteswap_ulong(uint32_t x) { return __builtin_bswap32(x); }
static inline uint16_t _byteswap_ushort(uint16_t x) { return __builtin_bswap16(x); }
#endif
