/* The __atomic_* functions of the Xtensa L106 (ESP8266): the core has no S32C1I instruction, so GCC cannot inline a read-modify-write and calls the library
 * (`__atomic_fetch_add_4`, ...), which neither newlib nor libgcc of the SDK have. There is one core, so an operation is atomic when no interrupt (and with it no
 * task switch) happens between its load and its store: the interrupts are masked for these few instructions (`rsil`, the old level restored with `wsr.ps`). The
 * functions are weak: every unit of a program may define them (a program in units, linkage static), the linker keeps one. 8 bytes too (the runtime has 64-bit
 * counters). */
#ifndef FIRE_ATOMIC_ESP8266_H
#define FIRE_ATOMIC_ESP8266_H

#if defined(__XTENSA__) && (!defined(XCHAL_HAVE_S32C1I) || XCHAL_HAVE_S32C1I == 0) && !defined(FIRE_NO_ATOMIC_SHIM)
#include <stdint.h>
#include <stdbool.h>
#define FIRE_ATOMIC_WEAK __attribute__((weak, used))
#define FIRE_ATOMIC_LOCK() uint32_t fire_ps_; __asm__ __volatile__("rsil %0, 15" : "=a"(fire_ps_) : : "memory")
#define FIRE_ATOMIC_UNLOCK() __asm__ __volatile__("wsr.ps %0; rsync" : : "a"(fire_ps_) : "memory")

#define FIRE_ATOMIC_SIZED(N, T) \
    FIRE_ATOMIC_WEAK T __atomic_load_##N(const volatile void* p, int m) { (void)m; FIRE_ATOMIC_LOCK(); T r = *(const volatile T*)p; FIRE_ATOMIC_UNLOCK(); return r; } \
    FIRE_ATOMIC_WEAK void __atomic_store_##N(volatile void* p, T v, int m) { (void)m; FIRE_ATOMIC_LOCK(); *(volatile T*)p = v; FIRE_ATOMIC_UNLOCK(); } \
    FIRE_ATOMIC_WEAK T __atomic_exchange_##N(volatile void* p, T v, int m) { (void)m; FIRE_ATOMIC_LOCK(); T r = *(volatile T*)p; *(volatile T*)p = v; FIRE_ATOMIC_UNLOCK(); return r; } \
    FIRE_ATOMIC_WEAK bool __atomic_compare_exchange_##N(volatile void* p, void* e, T d, bool w, int s, int f) { \
        (void)w; (void)s; (void)f; FIRE_ATOMIC_LOCK(); T cur = *(volatile T*)p; bool ok = cur == *(T*)e; if (ok) *(volatile T*)p = d; else *(T*)e = cur; FIRE_ATOMIC_UNLOCK(); return ok; } \
    FIRE_ATOMIC_WEAK T __atomic_fetch_add_##N(volatile void* p, T v, int m) { (void)m; FIRE_ATOMIC_LOCK(); T r = *(volatile T*)p; *(volatile T*)p = (T)(r + v); FIRE_ATOMIC_UNLOCK(); return r; } \
    FIRE_ATOMIC_WEAK T __atomic_fetch_sub_##N(volatile void* p, T v, int m) { (void)m; FIRE_ATOMIC_LOCK(); T r = *(volatile T*)p; *(volatile T*)p = (T)(r - v); FIRE_ATOMIC_UNLOCK(); return r; } \
    FIRE_ATOMIC_WEAK T __atomic_fetch_and_##N(volatile void* p, T v, int m) { (void)m; FIRE_ATOMIC_LOCK(); T r = *(volatile T*)p; *(volatile T*)p = (T)(r & v); FIRE_ATOMIC_UNLOCK(); return r; } \
    FIRE_ATOMIC_WEAK T __atomic_fetch_or_##N(volatile void* p, T v, int m) { (void)m; FIRE_ATOMIC_LOCK(); T r = *(volatile T*)p; *(volatile T*)p = (T)(r | v); FIRE_ATOMIC_UNLOCK(); return r; } \
    FIRE_ATOMIC_WEAK T __atomic_fetch_xor_##N(volatile void* p, T v, int m) { (void)m; FIRE_ATOMIC_LOCK(); T r = *(volatile T*)p; *(volatile T*)p = (T)(r ^ v); FIRE_ATOMIC_UNLOCK(); return r; } \
    FIRE_ATOMIC_WEAK T __atomic_add_fetch_##N(volatile void* p, T v, int m) { (void)m; FIRE_ATOMIC_LOCK(); T r = (T)(*(volatile T*)p + v); *(volatile T*)p = r; FIRE_ATOMIC_UNLOCK(); return r; } \
    FIRE_ATOMIC_WEAK T __atomic_sub_fetch_##N(volatile void* p, T v, int m) { (void)m; FIRE_ATOMIC_LOCK(); T r = (T)(*(volatile T*)p - v); *(volatile T*)p = r; FIRE_ATOMIC_UNLOCK(); return r; } \
    FIRE_ATOMIC_WEAK T __atomic_and_fetch_##N(volatile void* p, T v, int m) { (void)m; FIRE_ATOMIC_LOCK(); T r = (T)(*(volatile T*)p & v); *(volatile T*)p = r; FIRE_ATOMIC_UNLOCK(); return r; } \
    FIRE_ATOMIC_WEAK T __atomic_or_fetch_##N(volatile void* p, T v, int m) { (void)m; FIRE_ATOMIC_LOCK(); T r = (T)(*(volatile T*)p | v); *(volatile T*)p = r; FIRE_ATOMIC_UNLOCK(); return r; } \
    FIRE_ATOMIC_WEAK T __atomic_xor_fetch_##N(volatile void* p, T v, int m) { (void)m; FIRE_ATOMIC_LOCK(); T r = (T)(*(volatile T*)p ^ v); *(volatile T*)p = r; FIRE_ATOMIC_UNLOCK(); return r; }

#ifdef __cplusplus
extern "C" {
#endif
FIRE_ATOMIC_SIZED(1, uint8_t)
FIRE_ATOMIC_SIZED(2, uint16_t)
FIRE_ATOMIC_SIZED(4, uint32_t)
FIRE_ATOMIC_SIZED(8, uint64_t)
#ifdef __cplusplus
}
#endif
#endif
#endif
