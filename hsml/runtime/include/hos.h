/* (hhs runtime) Stands in for the recompilation's host/hos.h + a64.h when the suite's gameplay C is built as an HSML mod
   DLL instead of inside the port. Only what the suite's sources use. Every port function is reached through the
   recompilation's own exe (HSML HostOf / HostSym, resolved once in hhs_rt.c); the mod stays off when one is missing.

   The guest register context and guest pointers are the ones the port's build really compiles: a64-kit rt/a64.h AS
   nx2/rtgen.py REWRITES IT (Hookshot 3.0.2, Longshot 3.0.0, Triforce 0.6.0 alike), not the a64.h in third_party/ as
   checked in. rtgen adds `uint32_t poll` at the end of GuestContext and turns on A64_ADDR64: guest pointers are 64-bit,
   a 512 GB window (the game's heap, layouts and screens live above 4 GB). x0..x30, sp as x[31] (+0xf8), pc, NZCV bytes,
   halted, then the vector registers at +0x110 (HSML's hsml.h states the same offsets).
   (2026-11-21: the first HSML build folded addresses to 32 bits as the unrewritten header does; every read above 4 GB
   then saw other memory, and HUD of Time loaded but never found the HUD. Found with the diagnostic build, rt_diag.c.) */
#ifndef HHS_RT_HOS_H
#define HHS_RT_HOS_H
#include <stdint.h>
#include <stddef.h>
#include <string.h>
#ifdef _WIN32
#ifndef WIN32_LEAN_AND_MEAN
#define WIN32_LEAN_AND_MEAN
#endif
#include <windows.h>
#else
/* Linux: the few Windows names the suite's gameplay C uses (src/ is not changed, it still says LONG, Interlocked*,
   SRWLOCK, _stricmp; build.ps1 gives it a windows.h that includes this file). The fixed-width types keep the
   Windows ABI's sizes. */
#include <limits.h>
#include <pthread.h>
#include <strings.h>
typedef int32_t LONG;
typedef int64_t LONG64;
#define MAX_PATH PATH_MAX
#define _stricmp strcasecmp
static inline LONG InterlockedCompareExchange(volatile LONG *p, LONG ex, LONG cmp) {
    __atomic_compare_exchange_n(p, &cmp, ex, 0, __ATOMIC_SEQ_CST, __ATOMIC_SEQ_CST); return cmp;
}
static inline LONG64 InterlockedCompareExchange64(volatile LONG64 *p, LONG64 ex, LONG64 cmp) {
    __atomic_compare_exchange_n(p, &cmp, ex, 0, __ATOMIC_SEQ_CST, __ATOMIC_SEQ_CST); return cmp;
}
static inline LONG InterlockedIncrement(volatile LONG *p) { return __atomic_add_fetch(p, 1, __ATOMIC_SEQ_CST); }
static inline LONG InterlockedExchange(volatile LONG *p, LONG v) { return __atomic_exchange_n(p, v, __ATOMIC_SEQ_CST); }
static inline LONG64 InterlockedExchange64(volatile LONG64 *p, LONG64 v) { return __atomic_exchange_n(p, v, __ATOMIC_SEQ_CST); }
typedef pthread_mutex_t SRWLOCK;
#define SRWLOCK_INIT PTHREAD_MUTEX_INITIALIZER
static inline void AcquireSRWLockExclusive(SRWLOCK *l) { pthread_mutex_lock(l); }
static inline void ReleaseSRWLockExclusive(SRWLOCK *l) { pthread_mutex_unlock(l); }
#endif

typedef struct GuestContext {
    uint64_t x[32];
    uint64_t pc;
    uint8_t n, z, c, v;
    int halted;
    uint64_t vreg[32][2];
    uint64_t tpidr_el0;
    uint64_t tpidrro_el0;
    uint64_t fpcr, fpsr;
    uint64_t excl_addr, excl_lo, excl_hi;
    uint32_t excl_size;
    int excl_valid;
    void *thread;
    uint32_t poll;              /* (nx2/rtgen.py) interrupt request: A64_POLL clears it */
} GuestContext;
typedef GuestContext Ctx;
_Static_assert(offsetof(GuestContext, x[30]) == 0xf0, "lr at +0xf0");
_Static_assert(offsetof(GuestContext, x[31]) == 0xf8, "sp at +0xf8");
_Static_assert(offsetof(GuestContext, vreg) == 0x110, "v0 at +0x110");
_Static_assert(sizeof(void *) == 8 && sizeof(uintptr_t) == 8, "64-bit host");

#define A64_NOESC
typedef void (*A64Fn)(Ctx *);

/* guest memory: host = guest + memBase (HSML's; checked against 0x100000000000 at start) */
#define A64_HOST_BASE 0x100000000000ULL
#define A64_PTR(a) ((uint8_t *)A64_HOST_BASE + (uint64_t)(a))   /* (rtgen A64_ADDR64: 64-bit guest pointers) */
#define GP(a) ((void *)A64_PTR(a))
extern uint64_t hhs_rt_space_end;   /* the port's HOS_SPACE_END (hos_space_end when it has one, else 0x8000000000) */
static inline void *hos_guest_range(uint64_t a, uint64_t n) {
    return a < hhs_rt_space_end && n <= hhs_rt_space_end - a ? GP(a) : (void *)0;
}

/* the port's functions, through hhs_rt.c */
A64Fn a64_lookup(uint64_t addr);   /* a lifted function by guest address (a function this mod hooks: its original) */
uint64_t hos_sys_alloc(uint64_t size, uint64_t align);
void hos_log(const char *fmt, ...);
int64_t hos_now_ns(void);
void hhs_rt_mark_written(const void *p, size_t n);   /* hos_mark_written, and the page marks the lifted stores set */
#define HOS_WRITTEN(p, n) hhs_rt_mark_written((p), (n))
static inline void recomp_store8(Ctx *c, uint64_t a, uint64_t v) {
    (void)c; *(uint8_t *)A64_PTR(a) = (uint8_t)v; hhs_rt_mark_written(A64_PTR(a), 1);
}
static inline void recomp_store32(Ctx *c, uint64_t a, uint64_t v) {
    uint32_t t = (uint32_t)v; (void)c; memcpy(A64_PTR(a), &t, 4); hhs_rt_mark_written(A64_PTR(a), 4);
}

/* the port's frame counter (host/display.c hos_present_count), read through a pointer the runtime resolves */
extern volatile LONG64 *hhs_rt_present_count_ptr;
#define hos_present_count (*hhs_rt_present_count_ptr)

/* cross-mod facts the native build keeps as exe-wide variables: one shared block per game process (hhs_rt.c) */
volatile LONG *hhs_rt_shared_rupee_present(void);
#define hhs_rupee_present (*hhs_rt_shared_rupee_present())
#endif
