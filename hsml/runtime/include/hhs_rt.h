/* (hhs runtime) The HSML attachment of a Hyrule HUD Suite mod: its site table (generated from the same
   nx2/hhs_sites JSON files as the native build, by runtime/tools/gen_sites.py) and the runtime's services. */
#ifndef HHS_RT_H
#define HHS_RT_H
#include "hos.h"

enum { HHS_RT_ENTRY = 1, HHS_RT_ENTRY_REPLACE = 2, HHS_RT_CALLEE = 3, HHS_RT_CALLSITES = 4 };

/* One hooked guest function. ENTRY: the mod's code at the function's start, then the function. ENTRY_REPLACE: the mod's
   code first; nonzero skips the function. CALLEE: the function a native call site calls; the mod's code runs only
   for the call whose return address (x30) is the site's, every other call goes straight on. CALLSITES: for a callee
   HSML cannot hook (its prologue): the runtime itself redirects exactly `count` direct calls (E8 rel32) to `callee` in
   the code of `guest` (its .pdata extent) through a jump next to the exe; *orig is the callee itself. Any other count
   and the mod does not start. */
typedef struct HhsRtHook {
    uint64_t guest;     /* the hooked function's guest address */
    int kind;
    void *detour;       /* generated, one per hooked function */
    A64Fn *orig;        /* where the runtime puts what HSML returns (the function to go on with) */
    const char *sites;  /* the native site ids it carries, for the log */
    uint64_t callee;    /* CALLSITES: the called function's guest address */
    int count;          /* CALLSITES: how many direct calls to it the function's code must have */
} HhsRtHook;

typedef struct HhsRtMod {
    const char *name;            /* "HUD of Time" */
    const char *version;         /* "1.4" */
    const char *variant;         /* "12 Hour" */
    const HhsRtHook *hooks;
    int nhooks;
    const char *const *host_symbols;   /* port symbols this mod needs beyond the runtime's own (NULL-terminated, may be NULL) */
    int (*prepare)(void);        /* before the hooks: 0 keeps the mod off (with its own log line), NULL: nothing */
} HhsRtMod;

extern const HhsRtMod hhs_rt_mod;      /* each mod defines exactly one (its generated site file) */
extern volatile LONG hhs_rt_active;    /* 0: every detour goes straight on (not started, or a hook failed) */

void hhs_rt_log(const char *fmt, ...);            /* HSML's hsml.log, under the mod's name */
const char *hhs_rt_game_dir(void);                /* <game>: the folder with romfs\ and mods\ */
const char *hhs_rt_mod_dir(void);                 /* <game>\mods\<folder>\hsml */
uint64_t hhs_rt_host_sym(const char *name);       /* 0 when the exe has no such symbol */

/* The facts the suite's mods share in one game process (hhs_rt.c: a named mapping on Windows, POSIX shared memory
   HyruleHUDSuite-runtime-<pid> on Linux). Defined here so the Linux load test reads the block with the runtime's own layout. */
typedef struct HhsRtShared {
    LONG magic;
    LONG rupee_present;
#ifndef _WIN32
    uint64_t start;   /* (the creating process's start time, see open_shared) */
#endif
} HhsRtShared;

#ifdef HHS_RT_DIAG   /* (diagnostic builds only: rt_diag.c) */
void hhs_rt_diag_site(Ctx *c, const char *id);
void hhs_rt_diag_lookup(uint64_t addr, A64Fn got, uint64_t hsml_host);
#define HHS_RT_DIAG_SITE(c, id) hhs_rt_diag_site((c), (id))
#else
#define HHS_RT_DIAG_SITE(c, id) ((void)0)
#endif
#endif
