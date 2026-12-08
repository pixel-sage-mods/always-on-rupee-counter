/* (hhs runtime) HSML attachment shared by every Hyrule HUD Suite runtime mod: the HsmlInit entry point, the port symbols
   the suite's gameplay C needs (include/hos.h), the hooks of the mod's site table, and the facts the mods share.

   Fail-closed: the mod starts only when HSML's API is the version and memory layout this was built for, every port
   symbol it needs exists, its own preparation succeeds, and every hooked function exists in this build. If HSML refuses
   a hook after others went in, hhs_rt_active stays 0, so every detour goes straight on: the game runs as without the mod. */
#include "hhs_rt.h"
#include "../third_party/hsml/hsml.h"
#include <stdarg.h>
#include <stdio.h>
#ifndef _WIN32
#include <dirent.h>
#include <errno.h>
#include <fcntl.h>
#include <signal.h>
#include <stdlib.h>
#include <sys/mman.h>
#include <sys/stat.h>
#include <unistd.h>
#define HHS_EXPORT __attribute__((visibility("default")))   /* (the build hides everything else: -fvisibility=hidden) */
#else
#define HHS_EXPORT __declspec(dllexport)
#endif

uint64_t hhs_rt_space_end = 0x8000000000ULL;   /* (the port's HOS_SPACE_END on Windows builds) */
volatile LONG64 *hhs_rt_present_count_ptr;
volatile LONG hhs_rt_active;

static const HsmlApi *api;
static char game_dir[MAX_PATH], mod_dir[MAX_PATH];
static volatile LONG64 no_count;
static A64Fn (*port_lookup)(uint64_t);
static uint64_t (*port_sys_alloc)(uint64_t, uint64_t);
static void (*port_log)(const char *, ...);
static int64_t (*port_now_ns)(void);
static void (*port_mark_written)(const void *, size_t);
static volatile float *ui_ex, *ui_ey;          /* Longshot / Hookshot: host/hos_wide_ui.c's planner moves */
static float (*wide_hud_out)(void);            /* Triforce: host/oot_wide_hud.c */

void hhs_rt_log(const char *fmt, ...) {
    char line[512];
    va_list ap;
    va_start(ap, fmt);
    vsnprintf(line, sizeof line, fmt, ap);
    va_end(ap);
    if (api) api->Log(hhs_rt_mod.name, line);
}
const char *hhs_rt_game_dir(void) { return game_dir; }
const char *hhs_rt_mod_dir(void) { return mod_dir; }
uint64_t hhs_rt_host_sym(const char *name) { return api ? api->HostSym(name) : 0; }

/* ---- include/hos.h ------------------------------------------------------------------------------------------------ */
A64Fn a64_lookup(uint64_t addr) {
    for (int i = 0; i < hhs_rt_mod.nhooks; i++)   /* (a function this mod hooks: the one HSML said to go on with) */
        if (hhs_rt_mod.hooks[i].kind != HHS_RT_CALLSITES && hhs_rt_mod.hooks[i].guest == addr && *hhs_rt_mod.hooks[i].orig)
            return *hhs_rt_mod.hooks[i].orig;
    A64Fn r = port_lookup ? port_lookup(addr) : 0;
#ifdef HHS_RT_DIAG
    hhs_rt_diag_lookup(addr, r, api ? api->HostOf(addr) : 0);
#endif
    return r;
}
uint64_t hos_sys_alloc(uint64_t size, uint64_t align) { return port_sys_alloc(size, align); }
int64_t hos_now_ns(void) { return port_now_ns(); }
void hhs_rt_mark_written(const void *p, size_t n) { if (port_mark_written) port_mark_written(p, n); }
void hos_log(const char *fmt, ...) {
    char line[1024];
    va_list ap;
    va_start(ap, fmt);
    vsnprintf(line, sizeof line, fmt, ap);
    va_end(ap);
    if (port_log) port_log("%s", line);   /* the game's own log, as the native build writes it */
}

/* the HUD planner's side and top/bottom moves (native: the accessors the suite's installer appends to hos_wide_ui.c) */
float hos_wide_ui_side_shift(void) {
    if (ui_ex) return *ui_ex;
    if (wide_hud_out) return wide_hud_out();
    return 0.0f;
}
float hos_wide_ui_vertical_shift(void) { return ui_ey ? *ui_ey : 0.0f; }

/* ---- facts shared between the suite's mods in this game process ----------------------------------------------------- */
typedef HhsRtShared Shared;   /* (include/hhs_rt.h) */
static Shared *shared;
static Shared local_shared;
volatile LONG *hhs_rt_shared_rupee_present(void) { return &(shared ? shared : &local_shared)->rupee_present; }
#ifndef _WIN32
/* POSIX shared memory named by process id (the Windows named mapping's counterpart): HyruleHUDSuite-runtime-<pid>, 4096
   bytes, mode 0600, kept for the process's life (the game ends through _exit: no handler would unlink it). Opening it first
   removes the objects of that name whose process is gone, so /dev/shm does not fill up. `start` is this process's start
   time: an object left by an earlier process that had the same pid is reset, not trusted. */
#define SHM_PREFIX "HyruleHUDSuite-runtime-"
static uint64_t process_start(void) {
    char buf[1024];
    FILE *f = fopen("/proc/self/stat", "r");
    size_t n = f ? fread(buf, 1, sizeof buf - 1, f) : 0;
    if (f) fclose(f);
    buf[n] = 0;
    const char *p = strrchr(buf, ')');   /* (the command name may hold spaces: field 22 counts from after its ')') */
    for (int field = 3; p && field < 23; field++) p = strchr(p + 1, ' ');
    return p ? strtoull(p + 1, NULL, 10) : 0;
}
static void sweep_shared(void) {
    DIR *d = opendir("/dev/shm");
    const size_t pl = strlen(SHM_PREFIX);
    for (struct dirent *e; d && (e = readdir(d)) != NULL;) {
        if (strncmp(e->d_name, SHM_PREFIX, pl)) continue;
        char *end;
        const unsigned long pid = strtoul(e->d_name + pl, &end, 10);
        if (end == e->d_name + pl || *end || pid == 0 || pid == (unsigned long)getpid()) continue;
        if (kill((pid_t)pid, 0) == -1 && errno == ESRCH) {
            char name[300];
            snprintf(name, sizeof name, "/%s", e->d_name);
            shm_unlink(name);
        }
    }
    if (d) closedir(d);
}
static void open_shared(void) {
    char name[64];
    sweep_shared();
    snprintf(name, sizeof name, "/" SHM_PREFIX "%lu", (unsigned long)getpid());
    const int fd = shm_open(name, O_RDWR | O_CREAT, 0600);
    if (fd < 0) return;   /* (no shared block: this mod counts alone, as a local one) */
    struct stat st;
    if (fstat(fd, &st) == 0 && st.st_uid == geteuid() && (st.st_size == 4096 || ftruncate(fd, 4096) == 0))
        shared = (Shared *)mmap(NULL, 4096, PROT_READ | PROT_WRITE, MAP_SHARED, fd, 0);   /* (kept for the process's life) */
    close(fd);
    if (shared == (Shared *)MAP_FAILED) shared = NULL;
    if (!shared) return;
    const uint64_t me = process_start();
    uint64_t was = __atomic_load_n(&shared->start, __ATOMIC_SEQ_CST);
    if (was != me && __atomic_compare_exchange_n(&shared->start, &was, me, 0, __ATOMIC_SEQ_CST, __ATOMIC_SEQ_CST))
        __atomic_store_n(&shared->rupee_present, 0, __ATOMIC_SEQ_CST);   /* (left by an earlier process with this pid) */
    InterlockedCompareExchange(&shared->magic, 0x53484855, 0);
}
#else
static void open_shared(void) {
    char name[64];
    snprintf(name, sizeof name, "Local\\HyruleHUDSuite-runtime-%lu", (unsigned long)GetCurrentProcessId());
    HANDLE h = CreateFileMappingA(INVALID_HANDLE_VALUE, NULL, PAGE_READWRITE, 0, 4096, name);
    if (h) shared = (Shared *)MapViewOfFile(h, FILE_MAP_ALL_ACCESS, 0, 0, 4096);   /* (kept for the process's life) */
    if (shared) InterlockedCompareExchange(&shared->magic, 0x53484855, 0);
}

#endif

#ifdef _WIN32
/* ---- call-site patches (HHS_RT_CALLSITES) ------------------------------------------------------------------------------
   For a callee whose prologue HSML cannot move. The calls are found in the caller's own code extent (.pdata, which must
   start at the caller's symbol): every E8 rel32 whose target is the callee. Only an exact count patches anything; each
   call then goes through a 14-byte jump placed within reach of the exe (rel32), which jumps on to the generated detour.
   The detour tells the sites apart by x30 (the lifted code stores it before the call) and calls *orig, the callee. */
typedef struct CallPatch { uint8_t *at[16]; int n; uint8_t *jump; } CallPatch;

static uint8_t *near_jump(uint64_t close_to, void *to) {
    SYSTEM_INFO si;
    GetSystemInfo(&si);
    const uint64_t g = si.dwAllocationGranularity, span = 0x60000000ULL;   /* within 1.5 GB: rel32 reaches it */
    const uint64_t lo = close_to > span + g ? close_to - span : g, hi = close_to + span;
    for (int dir = 0; dir < 2; dir++) {
        uint64_t p = dir ? (close_to + g) & ~(g - 1) : (close_to & ~(g - 1)) - g;
        while (dir ? p < hi : p > lo) {
            MEMORY_BASIC_INFORMATION mi;
            if (!VirtualQuery((void *)p, &mi, sizeof mi)) break;
            if (mi.State == MEM_FREE) {
                uint8_t *j = (uint8_t *)VirtualAlloc((void *)p, 4096, MEM_RESERVE | MEM_COMMIT, PAGE_READWRITE);
                if (j) {
                    static const uint8_t jmp[6] = {0xFF, 0x25, 0, 0, 0, 0};   /* jmp [rip+0]; dq to */
                    memcpy(j, jmp, 6);
                    memcpy(j + 6, &to, 8);
                    DWORD old;
                    if (VirtualProtect(j, 4096, PAGE_EXECUTE_READ, &old)) { FlushInstructionCache(GetCurrentProcess(), j, 14); return j; }
                    VirtualFree(j, 0, MEM_RELEASE);
                }
            }
            if (dir) p = ((uint64_t)mi.BaseAddress + mi.RegionSize + g - 1) & ~(g - 1);
            else p = (((uint64_t)mi.AllocationBase ? (uint64_t)mi.AllocationBase : (uint64_t)mi.BaseAddress) & ~(g - 1)) - g;
        }
    }
    return NULL;
}

static int find_calls(const HhsRtHook *h, CallPatch *cp) {
    const uint64_t caller = api->HostOf(h->guest), callee = api->HostOf(h->callee);
    DWORD64 base = 0;
    PRUNTIME_FUNCTION rf = caller ? RtlLookupFunctionEntry(caller, &base, NULL) : NULL;
    if (!callee || !rf || base + rf->BeginAddress != caller || rf->EndAddress <= rf->BeginAddress) {
        hhs_rt_log("not started: no code extent for f_%llx (%s)", (unsigned long long)h->guest, h->sites);
        return 0;
    }
    uint8_t *b = (uint8_t *)(base + rf->BeginAddress), *e = (uint8_t *)(base + rf->EndAddress);
    cp->n = 0;
    int found = 0;
    for (uint8_t *p = b; p + 5 <= e; p++) {
        int32_t rel;
        memcpy(&rel, p + 1, 4);
        if (*p == 0xE8 && (uint64_t)(p + 5) + (int64_t)rel == callee) { if (found < 16) cp->at[found] = p; found++; }
    }
    if (found != h->count) {
        hhs_rt_log("not started: f_%llx has %d direct call(s) to f_%llx where this mod expects %d (%s): another build of the game",
                   (unsigned long long)h->guest, found, (unsigned long long)h->callee, h->count, h->sites);
        return 0;
    }
    cp->n = found;
    cp->jump = near_jump(caller, h->detour);
    for (int i = 0; cp->jump && i < cp->n; i++) {
        const int64_t d = (int64_t)(cp->jump - (cp->at[i] + 5));
        if (d != (int32_t)d) cp->jump = NULL;
    }
    if (!cp->jump) { hhs_rt_log("not started: no room for a jump within reach of f_%llx (%s)", (unsigned long long)h->guest, h->sites); return 0; }
    return 1;
}

/* (every check passed for every hook before this runs; a write that fails puts the earlier ones back) */
static int patch_calls(const HhsRtHook *h, const CallPatch *cp) {
    int32_t was[16];
    for (int i = 0; i < cp->n; i++) {
        uint8_t *p = cp->at[i];
        const int32_t rel = (int32_t)(cp->jump - (p + 5));
        DWORD old;
        memcpy(&was[i], p + 1, 4);
        if (!VirtualProtect(p, 5, PAGE_EXECUTE_READWRITE, &old)) {
            for (int k = 0; k < i; k++) {
                DWORD o2;
                if (VirtualProtect(cp->at[k], 5, PAGE_EXECUTE_READWRITE, &o2)) { memcpy(cp->at[k] + 1, &was[k], 4); VirtualProtect(cp->at[k], 5, o2, &o2); }
            }
            hhs_rt_log("not started: could not write the call at %p (%s)", (void *)p, h->sites);
            return 0;
        }
        memcpy(p + 1, &rel, 4);
        VirtualProtect(p, 5, old, &old);
        FlushInstructionCache(GetCurrentProcess(), p, 5);
    }
    return 1;
}
#endif   /* (HHS_RT_CALLSITES is not ported to Linux: HsmlInit refuses it) */

/* ---- start ---------------------------------------------------------------------------------------------------------- */
static uint64_t need(const char *name, int *missing) {
    const uint64_t a = api->HostSym(name);
    if (!a) { hhs_rt_log("not started: this game has no %s (a port the runtime was not built for)", name); (*missing)++; }
    return a;
}

HHS_EXPORT int HsmlInit(const HsmlApi *a, const char *dir) {
    if (!a || a->version < 1 || a->size < offsetof(HsmlApi, HookHost) + sizeof(void *)) return 0;
    api = a;
    const HhsRtMod *m = &hhs_rt_mod;
    if (a->memBase != A64_HOST_BASE || a->mainBase != 0x80020000ULL) {
        hhs_rt_log("not started: guest memory at %llx, main at %llx (built for 100000000000 / 80020000)",
                   (unsigned long long)a->memBase, (unsigned long long)a->mainBase);
        return 0;
    }
    snprintf(game_dir, sizeof game_dir, "%s", a->gameDir ? a->gameDir : "");
    snprintf(mod_dir, sizeof mod_dir, "%s", dir ? dir : "");
    int missing = 0;
    port_lookup = (A64Fn(*)(uint64_t))need("a64_lookup", &missing);
    port_sys_alloc = (uint64_t(*)(uint64_t, uint64_t))need("hos_sys_alloc", &missing);
    port_log = (void (*)(const char *, ...))need("hos_log", &missing);
    port_now_ns = (int64_t(*)(void))need("hos_now_ns", &missing);
    port_mark_written = (void (*)(const void *, size_t))need("hos_mark_written", &missing);
    hhs_rt_present_count_ptr = (volatile LONG64 *)need("hos_present_count", &missing);
    for (const char *const *s = m->host_symbols; s && *s; s++) need(*s, &missing);
    if (missing) return 0;
#ifndef _WIN32
    for (int i = 0; i < m->nhooks; i++)   /* (before anything is shared or written) */
        if (m->hooks[i].kind == HHS_RT_CALLSITES) {
            hhs_rt_log("not started: f_%llx (%s) needs call-site patching, which is not supported on Linux yet",
                       (unsigned long long)m->hooks[i].guest, m->hooks[i].sites);
            return 0;
        }
#endif
    ui_ex = (volatile float *)a->HostSym("ui_ex");
    ui_ey = (volatile float *)a->HostSym("ui_ey");
    if (!ui_ex) wide_hud_out = (float (*)(void))a->HostSym("hos_wide_hud_out");
    open_shared();
    for (int i = 0; i < m->nhooks; i++)
        if (!a->HostOf(m->hooks[i].guest) || (m->hooks[i].kind == HHS_RT_CALLSITES && !a->HostOf(m->hooks[i].callee))) {
            hhs_rt_log("not started: f_%llx (%s) is not in this build of the game", (unsigned long long)m->hooks[i].guest,
                       m->hooks[i].sites);
            return 0;
        }
#ifdef _WIN32
    static CallPatch cps[16];
    for (int i = 0; i < m->nhooks; i++)   /* (every call-site check before anything is written) */
        if (m->hooks[i].kind == HHS_RT_CALLSITES && (i >= 16 || !find_calls(&m->hooks[i], &cps[i]))) return 0;
#endif
    if (m->prepare && !m->prepare()) return 0;
    for (int i = 0; i < m->nhooks; i++) {
#ifdef _WIN32
        if (m->hooks[i].kind == HHS_RT_CALLSITES) {
            *m->hooks[i].orig = (A64Fn)a->HostOf(m->hooks[i].callee);
            if (!patch_calls(&m->hooks[i], &cps[i])) return 0;
            continue;
        }
#endif
        void *go = a->Hook(m->name, m->hooks[i].guest, m->hooks[i].detour);
        if (!go) {   /* (HSML logged why; the hooks already in place pass everything on from now on) */
            hhs_rt_log("not started: HSML could not hook f_%llx (%s); the mod stays off",
                       (unsigned long long)m->hooks[i].guest, m->hooks[i].sites);
            return 0;
        }
        *m->hooks[i].orig = (A64Fn)go;
    }
    InterlockedExchange(&hhs_rt_active, 1);
    hhs_rt_log("%s %s (%s) running: %d hook(s); HUD offset from %s", m->name, m->version, m->variant, m->nhooks,
               ui_ex ? "ui_ex/ui_ey" : wide_hud_out ? "hos_wide_hud_out" : "nothing (the HUD stays 16:9)");
    if (!ui_ex && !wide_hud_out) hos_log("[hhs] %s: this port has no HUD planner offsets; positions assume 16:9", m->name);
    return 1;
}
