/* (hhs) Always-On Rupee Counter: the pure decisions of the "back in place after a menu or loading screen" rules (no guest memory,
   no game). hhs_rupee.c includes this; tests/rupee_logic_test.c tests it on the host. */
#ifndef HHS_RUPEE_LOGIC_H
#define HHS_RUPEE_LOGIC_H
#include <stdint.h>

/* the part layout state (byte at [[part+0x20]+0x3a]) as hhs_rupee.c reads it: 0 closed, 1 In (the slide), 2 Loop (shown), 3 Out;
   0xff: no part */
enum { RUPEE_LS_IN = 1, RUPEE_LS_LOOP = 2 };

/* What the owned counter does with the HUD gate this frame. */
enum {
    RUPEE_GATE_NONE = 0,     /* nothing to change */
    RUPEE_GATE_HIDE = 1,     /* the gate fell with our delivered counter: keep it, hide its pane at once (no Out animation) */
    RUPEE_GATE_SHOW = 2,     /* the gate rose with our counter kept and in its steady state: show its pane at once */
    RUPEE_GATE_DROP = 3,     /* the gate fell before our request was delivered: let the request go */
    RUPEE_GATE_RETURN = 4,   /* the gate rose, but the kept part is no longer open (closed or closing): give it up, return fresh */
};

/* req_pending: our request is still queued; gate: the HUD shows; hidden: our pane is hidden by us; ls: the part layout state */
static inline int rupee_gate_act(int req_pending, int gate, int hidden, uint32_t ls) {
    if (req_pending) return gate ? RUPEE_GATE_NONE : RUPEE_GATE_DROP;
    if (!gate) return hidden ? RUPEE_GATE_NONE : RUPEE_GATE_HIDE;
    if (!hidden) return RUPEE_GATE_NONE;
    if (ls == RUPEE_LS_LOOP) return RUPEE_GATE_SHOW;
    if (ls == RUPEE_LS_IN) return RUPEE_GATE_NONE;   /* a return's In is still running behind the hidden pane: wait for Loop */
    return RUPEE_GATE_RETURN;
}

/* The game's settled close of a Rupee part (H2): skip it for our own delivered part while the HUD shows or the counter is kept hidden. */
static inline int rupee_defer_close(int part_is_rupee, int owned, int req, int closing, int gate, int hidden, int mine) {
    return part_is_rupee && owned && !req && !closing && (gate || hidden) && mine;
}

/* The NumDisplay screen (or its part) is gone while we own the counter. 1: a quiet reset (a loading screen took it while our counter
   was kept: the gate is down or the pane hidden); 0: a real loss (lost(): counted, cooldown, back-off). */
static inline int rupee_gone_quiet(int owned, int req, int closing, int gate, int hidden) {
    return owned && !req && !closing && (hidden || !gate);
}

/* How long the gate must have been up before a fresh request: the debounce, but not on a return (the counter was ours before the
   gate fell, and no gate flicker is seen around menus or loading screens in the logs). */
static inline int64_t rupee_wait_ns(int back, int64_t debounce_ns) { return back ? 0 : debounce_ns; }

/* A delivered part of a return: 1 = keep its pane hidden until it reaches Loop (the In slide runs unseen); 0 = as the game does it. */
static inline int rupee_hide_in(int back) { return back != 0; }

/* OPEN_SCREEN failed on a return that skipped the debounce: 1 = wait the debounce and try again (not a loss), 0 = a loss as before. */
static inline int rupee_open_retry(int back) { return back != 0; }

/* A wallet-tier close (the Out animation) starts: 1 = show the pane so the animation shows (the gate is up); 0 = the menu is up,
   close it hidden (shown again once the part is closed). */
static inline int rupee_close_shows_pane(int gate) { return gate != 0; }

/* We hold a pane hidden but no longer own the counter: 1 = show it now. Not while the game's own part is still going Out (ls 3) with
   no game request: it would slide out in view; it is shown once the part is closed. */
static inline int rupee_unhide_now(uint32_t ls, int game) { return game || ls != 3; }

/* A return part whose pane we hide until Loop: if it has not reached Loop (ls 2) within bound_ns of its delivery and the HUD is up,
   show the pane as it is (never worse than the old build). since_ns 0 = no stamp. */
static inline int rupee_in_hidden_expired(int in_hidden, int gate, int64_t since_ns, int64_t now_ns, uint32_t ls, int64_t bound_ns) {
    return in_hidden && gate && since_ns && ls != RUPEE_LS_LOOP && now_ns - since_ns >= bound_ns;
}

#endif
