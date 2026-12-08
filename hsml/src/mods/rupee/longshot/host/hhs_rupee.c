/* (hhs) Hyrule HUD Suite on Longshot: the Always-On Rupee Counter (variant: host/hhs_rupee_config.h).

   The Lichii module's logic (Hyrule HUD Suite src/rupee/rupee.s, v0.9: the gate / ownership / hand-off state machine) with
   v1.0's wallet-tier icon (Obj_Rupee_Green / Blue / Red from the RupeeTotal getter, refreshed through the native close cycle),
   written in C. Two places in the lifted game call in here (nx2/hhs_patches.py):

   H1 hhs_sched_hook: the UI manager update's call of the NumDisplay scheduler, main+0x340a4c0 (bl main+0x33983c0). It takes the
      scheduler's state before the native call (a game request queued this frame is delivered inside it and would look like
      ours after), makes the native call, then runs the counter. As the Lichii bridge did.
   H2 hhs_rupee_defer_close: in f_833e3b10, before the native settled close's call of main+0x2cdef0 (the instruction the Lichii
      hook replaced, mov x0, x19 at main+0x33c3b80). 1: skip it, to main+0x33c3ba4 (the Lichii hook's jump), for our own Rupee
      part only while the gameplay HUD shows.

   Differences from Lichii, for this platform:
   - Frame counts are times: the 20-frame debounce is 333 ms, the cooldowns 2 s and 30 s (the UI runs at up to the frame cap).
   - X follows Longshot's HUD planner (host/hos_wide_ui.c): the hearts move out by its side shift and NumDisplay is not moved,
     so X = -2782 - shift (Lichii: -2782 - 2 * Edge-to-Edge's shift, Edge moved NumDisplay's root too).
   - The names handed to the game live in guest memory (hos_sys_alloc).
   - One lock for H1 and H2 (the hooks run on several ModuleSystemWorker threads); H2 on the thread that holds it skips it.

   Back in place after a menu or loading screen (v1.4): when the HUD gate falls with our delivered counter, the counter is not closed
   (the Out animation, then a new request after the debounce and the part's In slide): its pane is hidden and shown again the frame
   the gate rises, as HUD of Time's clock does. A loading screen can take the NumDisplay screen with it: that is a quiet reset, not
   a loss, and the counter is requested again at once on the gate's rise (no debounce: the logs show no gate flicker), its In slide
   running behind the hidden pane until the part reaches Loop. The debounce stays for a first appearance, and a request after a
   yield or a real loss. The game's own requests, events and the wallet-tier cycle are as before.

   HOS_HHS_RUPEE=0 (environment or longshot_env.txt) leaves the game as it is. Log: "[hhs:rupee] <event> <value>", the Lichii
   module's event names, and about once a second an "s" line. */
#include "hhs.h"
#include "hhs_rupee_config.h"   /* HHS_RUPEE_SHOW_MAX, HHS_RUPEE_VARIANT */
#include "hhs_rupee_logic.h"    /* the kept-through-a-menu decisions */
#include <stdio.h>
#include <string.h>

void f_833b83c0(Ctx *c);                 /* the lifted NumDisplay scheduler (main+0x33983c0) */
float hos_wide_ui_side_shift(void);      /* host/hos_wide_ui.c */

enum {
    FIND_NUMDISPLAY = 0xFEDDE0,   /* FindScreen<NumDisplay>(screen manager, hash) */
    OPEN_SCREEN = 0x3BC7230,      /* (UI system, hash) */
    REQUEST = 0x340C510,          /* (1 Rupees, 1 ordinary, &icon name, show max, 0 not an event) */
    PART_CLOSE = 0x2CDEF0,        /* (part, 0): the Out animation */
    SET_VISIBLE = 0x20AEA0,       /* (pane, visible) */
    SHOW_MAX = HHS_RUPEE_SHOW_MAX,   /* 0 Current Only, 1 Current & Max */
};
#define HASH_NUMDISPLAY 0x3E737418ULL   /* Murmur3("NumDisplay_00") */
#define DEBOUNCE_NS 333000000LL         /* 20 frames at 60 fps */
#define IN_BOUND_NS 1500000000LL         /* a return part still not in Loop this long after delivery is shown as it is */
#define RETRY_NS 2000000000LL           /* 120 frames */
#define BACKOFF_NS 30000000000LL        /* 1800 frames, after 5 losses */
#define TARGET_X (-2782.0f)
#define TARGET_Y (-1714.0f)
#define SCALE_BITS 0x3f59999au          /* 0.85f */
#define ONE_BITS 0x3f800000u            /* 1.0f */

/* guest names (hhs_guest_copy, made once) */
static uint64_t g_first_pane, g_scale_l, g_icon[3], g_icon_slot;

static struct {
    int owned, req, moved, gate, closing, defer_logged;
    int gate_logged;                     /* -1: none logged yet */
    int64_t stable_since, cooldown_until;
    uint32_t lost;
    uint64_t part;                       /* our delivered part controller */
    int tier;                            /* icon tier requested: 0 green, 1 blue, 2 red */
    uint32_t wallet_raw;
    int hidden;                          /* our first pane is hidden (kept through a menu, or a return's In running) */
    int back;                            /* the counter was ours before the gate fell and the screen went: the next request is a return */
    int64_t in_since;                    /* delivery time of a return part (the bound on its hidden In) */
    int in_hidden;                       /* the delivered part is a return's: its pane stays hidden until Loop */
    int applied;                         /* our pane offset is on, at applied_x */
    uint32_t applied_x;
    int64_t sample_ns;
} st = {.gate_logged = -1};
static SRWLOCK lock = SRWLOCK_INIT;
static __thread int in_tick;            /* this thread holds the lock (H1): H2 reached from H1's calls does not take it */
static int on = -1;

static void ev(const char *what, uint64_t v) { hos_log("[hhs:rupee] %s%08llx", what, (unsigned long long)(v & 0xffffffffULL)); }

static int rupee_on(void) {
    if (on < 0) {
        on = hhs_env_on("HOS_HHS_RUPEE");
        if (on) InterlockedExchange(&hhs_rupee_present, 1);   /* (HUD of Time stacks its clock above the counter) */
        hos_log("[hhs:rupee] Always-On Rupee Counter (%s) %s (HOS_HHS_RUPEE)", HHS_RUPEE_VARIANT, on ? "on" : "off");
    }
    return on;
}

static void names(void) {
    if (g_icon_slot) return;
    g_first_pane = hhs_guest_copy("N_NumDisplayFirst_00");
    g_scale_l = hhs_guest_copy("N_ScaleL_00");
    g_icon[0] = hhs_guest_copy("Obj_Rupee_Green");
    g_icon[1] = hhs_guest_copy("Obj_Rupee_Blue");
    g_icon[2] = hhs_guest_copy("Obj_Rupee_Red");
    g_icon_slot = hos_sys_alloc(16, 16);   /* (the request's x2: a pointer to the name; the request copies the name) */
    hos_log("[hhs:rupee] guest names at %#llx..%#llx", (unsigned long long)g_first_pane, (unsigned long long)g_icon_slot);
}

/* the game owns the scheduler: a pending request we did not issue, a delayed event request, or a stocked request */
static int game_owns(uint64_t sched) {
    return (hhs_u8(sched + 8) == 1 && !st.req) || hhs_u8(sched + 0x6e) == 1 || hhs_u8(sched + 0x6c) == 1;
}

/* wallet tier: 0 green (200 / unknown), 1 blue (500), 2 red (1000); *raw the getter's value */
static int wallet_tier(Ctx *c, uint32_t *raw) {
    *raw = (uint32_t)hhs_call(c, HHS_WALLET_MAX, 0, 0);
    return *raw == 500 ? 1 : *raw == 1000 ? 2 : 0;
}

static float side_shift(void) {
    const float s = hos_wide_ui_side_shift();
    return s == s ? s : 0.0f;   /* (NaN guard) */
}

static uint64_t first_pane(Ctx *c, uint64_t nd) {
    const uint64_t root = nd ? hhs_u64(nd + 0x28) : 0;
    return root ? hhs_call(c, HHS_FIND_PANE, root, g_first_pane) : 0;
}

/* set_pane (rupee.s): apply = move N_NumDisplayFirst_00 to the target at scale 0.85 unless it is there; restore = back to
   (0, 0) at scale 1 only if it is at our target (the current one or the last we applied). 1 when the pane was changed. */
static int set_pane(Ctx *c, uint64_t nd, int apply) {
    const uint64_t pane = first_pane(c, nd);
    if (!pane) return 0;
    const float x = TARGET_X - side_shift();
    const uint32_t xb = hhs_f32_bits(x), yb = hhs_f32_bits(TARGET_Y);
    const uint32_t tx = hhs_u32(pane + 0x6c), ty = hhs_u32(pane + 0x70);
    const int at_target = tx == xb && ty == yb;
    if (apply) {
        if (at_target && hhs_u32(pane + 0x60) == SCALE_BITS) return 0;
        hhs_store32(pane + 0x60, SCALE_BITS);   /* pane scale X/Y (read by GetScale 0x20a390) */
        hhs_store32(pane + 0x64, SCALE_BITS);
        hhs_call_xy(c, HHS_SET_TRANSLATE, pane, x, TARGET_Y);   /* (a translate change marks the pane dirty) */
        st.applied = 1, st.applied_x = xb;
        return 1;
    }
    if (!at_target && !(st.applied && tx == st.applied_x && ty == yb)) return 0;
    hhs_store32(pane + 0x60, ONE_BITS);
    hhs_store32(pane + 0x64, ONE_BITS);
    hhs_call_xy(c, HHS_SET_TRANSLATE, pane, 0.0f, 0.0f);
    st.applied = 0;
    return 1;
}

static uint32_t pane_y(Ctx *c, uint64_t nd) {
    const uint64_t pane = first_pane(c, nd);
    return pane ? hhs_u32(pane + 0x70) : 0xffffffffu;
}

/* show our first pane again if we hid it (nd may be 0: the screen is gone with its panes) */
static void unhide(Ctx *c, uint64_t nd) {
    if (!st.hidden) return;
    const uint64_t pane = nd ? first_pane(c, nd) : 0;
    if (pane) hhs_call(c, SET_VISIBLE, pane, 1);
    st.hidden = 0;
}

/* hide our first pane (the part keeps running); 1 when it is hidden */
static int hide_pane(Ctx *c, uint64_t nd) {
    if (st.hidden) return 1;
    const uint64_t pane = nd ? first_pane(c, nd) : 0;
    if (!pane) return 0;
    hhs_call(c, SET_VISIBLE, pane, 0);
    st.hidden = 1;
    return 1;
}

static void clear_owned(void) {
    st.owned = st.req = st.moved = st.closing = st.defer_logged = st.in_hidden = 0;
    st.stable_since = 0;
    st.part = 0;
}

static void lost(Ctx *c, uint64_t nd, int64_t now) {
    unhide(c, nd);
    clear_owned();
    st.back = 0;
    st.lost++;
    st.cooldown_until = now + (st.lost >= 5 ? BACKOFF_NS : RETRY_NS);   /* retry after ~2 s, back off after 5 losses */
    ev("lost n=", st.lost);
}

/* the screen or part went while our counter was kept (a loading screen): not a loss; the next request is a return */
static void quiet_reset(Ctx *c, uint64_t nd, uint32_t ls) {
    unhide(c, nd);
    clear_owned();
    st.back = 1;
    ev("reset ls=", ls);
}

static void yield(Ctx *c, uint64_t nd, int game) {
    unhide(c, nd);
    set_pane(c, nd, 0);
    clear_owned();
    st.back = 0;
    ev("yield game=", (uint64_t)game);
}

/* The drawn X of PlayerStatus_00's N_ScaleL_00 (its final transform's translation, +0x4c), for the sample line: the hearts'
   group as Longshot's planner left it. NaN when not found. */
static float hearts_x(Ctx *c, uint64_t screens) {
    const uint64_t ps = screens ? hhs_call(c, HHS_FIND_PLAYER_STATUS, screens, HHS_PLAYER_STATUS_HASH) : 0;
    const uint64_t root = ps ? hhs_u64(ps + 0x28) : 0;
    const uint64_t pane = root ? hhs_call(c, HHS_FIND_PANE, root, g_scale_l) : 0;
    return pane ? hhs_bits_f32(hhs_u32(pane + 0x4c)) : 0.0f / 0.0f;
}

static void sample(Ctx *c, uint64_t sched, uint64_t screens, uint64_t nd, uint64_t part, uint32_t ls, int64_t now) {
    const uint64_t pane = first_pane(c, nd);
    hos_log("[hhs:rupee] s st=%d%d%d%d hd=%d cl=%d cd=%lld nd=%#llx ty=%x ls=%02x ss=%02x%02x q=%02x%02x%02x tier=%d wallet=%u "
            "pane=(%.0f,%.0f) shift=%.0f hearts_x=%.0f",
            st.owned, st.req, st.moved, st.gate, st.hidden, st.closing,
            (long long)(st.cooldown_until > now ? (st.cooldown_until - now) / 1000000 : 0), (unsigned long long)nd,
            part ? hhs_u32(part + 0xd0) : 0xffu, ls, nd ? hhs_u8(nd + 0x1a6) : 0, nd ? hhs_u8(nd + 0x1a5) : 0,
            hhs_u8(sched + 0x6e), hhs_u8(sched + 0x6c), hhs_u8(sched + 8), st.tier, st.wallet_raw,
            pane ? (double)hhs_bits_f32(hhs_u32(pane + 0x6c)) : 0.0, pane ? (double)hhs_bits_f32(hhs_u32(pane + 0x70)) : 0.0,
            (double)side_shift(), (double)hearts_x(c, screens));
}

/* v5_hook1 (rupee.s) after the native scheduler call; pre_game: game_owns before it */
static void rupee_tick(Ctx *c, uint64_t sched, int pre_game) {
    const int64_t now = hos_now_ns();
    const uint64_t screens = hhs_screens();
    const int gate = hhs_hud_visible(c, screens);
    st.gate = gate;
    if (gate != st.gate_logged) st.gate_logged = gate, ev("gate ", (uint64_t)gate);

    uint64_t nd = 0, part = 0;   /* NumDisplay_00 screen; its first part controller (Pa_Parts_00) */
    if (screens) {
        nd = hhs_call(c, FIND_NUMDISPLAY, screens, HASH_NUMDISPLAY);
        if (nd && hhs_u32(nd + 0x2c8)) {
            const uint64_t parts = hhs_u64(nd + 0x2d0);
            if (parts) part = hhs_u64(parts);
        }
    }
    uint32_t ls = 0xff;   /* part layout state, 0xff = no part */
    if (part) {
        const uint64_t l = hhs_u64(part + 0x20);
        if (l) ls = hhs_u8(l + 0x3a);
    }
    const int game = game_owns(sched) | pre_game;   /* before or after the native call */
    uint32_t raw;

    if (st.owned) {
        if (game) { yield(c, nd, game); goto done; }
        if (st.closing) {
            if (nd && ls != 0 && ls != 0xff) goto done;   /* Out animation still running */
            set_pane(c, nd, 0);   /* back to (0,0) if we moved it */
            unhide(c, nd);        /* (a wallet close with the gate down ran hidden) */
            clear_owned();
            ev("closed ls=", ls);
            goto done;
        }
        if (!nd) {
            if (rupee_gone_quiet(st.owned, st.req, st.closing, gate, st.hidden)) quiet_reset(c, nd, ls);
            else lost(c, nd, now);
            goto done;
        }
        if (st.req) {
            if (hhs_u8(sched + 8)) goto owned_gate;   /* our request still queued */
            st.req = 0;
            st.part = part;
            ev("deliv y=", pane_y(c, nd));   /* where a fresh counter starts */
            if (st.in_hidden && !hide_pane(c, nd)) st.in_hidden = 0;   /* a return's In slide runs unseen */
            st.in_since = now;
        }
        if (!part) {
            if (rupee_gone_quiet(st.owned, st.req, st.closing, gate, st.hidden)) quiet_reset(c, nd, ls);
            else lost(c, nd, now);
            goto done;
        }
        if (st.part != part || hhs_u32(part + 0xd0) != 1) { yield(c, nd, game); goto done; }   /* slot shows another type */
        /* v1.0: a wallet upgrade needs the game's close / out cycle before a request with the new icon */
        if (wallet_tier(c, &raw) != st.tier) {
            st.wallet_raw = raw;
            ev("wallet max=", raw);
            goto hide;
        }
    owned_gate:
        if (rupee_in_hidden_expired(st.in_hidden && !st.req, gate, st.in_since, now, ls, IN_BOUND_NS)) {
            unhide(c, nd);   /* stuck: show it as it is, like a counter delivered the old way */
            ev("in-timeout ls=", ls);
            st.in_hidden = 0;
        }
        switch (rupee_gate_act(st.req, gate, st.hidden, (st.in_hidden && ls == 0) ? RUPEE_LS_IN : ls)) {   /* (a just-delivered return may still read 0) */
        case RUPEE_GATE_DROP:   /* request not delivered yet: let it go (a return stays a return) */
            st.back = st.in_hidden;
            clear_owned(); ev("drop ls=", ls); goto done;
        case RUPEE_GATE_HIDE:   /* keep the delivered counter, hidden, until the HUD is back */
            ev("keep ls=", ls);
            if (hide_pane(c, nd)) goto done;
            goto hide;   /* (no pane to hide: close it as before) */
        case RUPEE_GATE_SHOW: {
            unhide(c, nd);
            ev("show ls=", ls);
            st.in_hidden = 0;
            break;
        }
        case RUPEE_GATE_RETURN:   /* the kept part is not open any more: give it up (the pane stays hidden until it is closed) */
            clear_owned();
            st.back = 1;
            ev("return ls=", ls);
            goto done;
        default: break;
        }
        if (st.req) goto done;   /* waiting for delivery before moving */
        if (set_pane(c, nd, 1)) {   /* no-op unless the pane is off target */
            st.moved = 1, ev("moved ls=", ls);
        }
        goto done;
    hide:
        if (rupee_close_shows_pane(gate)) unhide(c, nd);   /* the wallet cycle's Out animation shows as before */
        else hide_pane(c, nd);                              /* the menu is up: close it unseen, shown again once closed */
        if (st.req) { clear_owned(); ev("drop ls=", ls); goto done; }   /* request not delivered yet: let it go */
        hhs_call(c, PART_CLOSE, part, 0);   /* native part close (Out animation) */
        hhs_store8(part + 0x160, 0);        /* as the native settled close does */
        hhs_store8(part + 0x161, 0);
        st.closing = 1;
        ev("hide ls=", ls);
        goto done;
    }

    /* not owned: open when gameplay has been stable */
    if (rupee_unhide_now(ls, game)) unhide(c, nd);   /* (safety: a pane we hid is never left hidden once we do not own the counter) */
    if (nd && set_pane(c, nd, 0)) ev("native ls=", ls);   /* anything we do not own shows natively */
    if (!gate) { st.stable_since = 0; goto done; }
    if (!st.stable_since) st.stable_since = now;
    if (now - st.stable_since < rupee_wait_ns(st.back, DEBOUNCE_NS)) goto done;
    if (now < st.cooldown_until || game || hhs_u8(sched + 8)) goto done;
    if (ls != 0 && ls != 0xff) goto done;   /* slot busy with something else */
    if (!nd) {
        const uint64_t ui = hhs_u64(hhs_u64(HHS_M(HHS_UI_SYSTEM_CELL)));
        if (!ui) goto done;
        const uint64_t r = hhs_call(c, OPEN_SCREEN, ui, HASH_NUMDISPLAY);
        ev("open ", r);
        if (!r) {
            if (rupee_open_retry(st.back)) { st.back = 0; goto done; }   /* a return too early: the debounce, then again */
            st.owned = 1; lost(c, nd, now); goto done;   /* counted like a lost counter */
        }
    }
    st.tier = wallet_tier(c, &raw);
    st.wallet_raw = raw;
    hhs_store64(g_icon_slot, g_icon[st.tier]);
    hhs_call5(c, REQUEST, 1, 1, g_icon_slot, SHOW_MAX, 0);
    st.owned = st.req = 1;
    st.moved = st.closing = st.defer_logged = 0;
    st.in_hidden = rupee_hide_in(st.back);   /* a return: its In slide runs behind the hidden pane */
    st.back = 0;
    ev("request ", nd);
    ev("wallet max=", raw);

done:
    hhs_notify_tick(c, screens);   /* (v0.7+: Auto-Save / Current Location placement, the suite's shared routine) */
    hhs_layout_tick(c, screens);
    if (now >= st.sample_ns) {
        st.sample_ns = now + 1000000000LL;
        sample(c, sched, screens, nd, part, ls, now);
    }
}

/* H1: in place of the lifted code's call of f_833b83c0, at main+0x340a4c0 */
void hhs_sched_hook(Ctx *c) {
    const uint64_t sched = c->x[0];
    const int active = rupee_on();
    int pre_game = 0;
    if (active) {
        AcquireSRWLockExclusive(&lock);
        names();   /* (once, under the lock: two worker threads must not both make them) */
        pre_game = game_owns(sched);
        ReleaseSRWLockExclusive(&lock);
    }
    f_833b83c0(c);   /* native scheduler, unchanged (x30 is the lifted code's return address) */
    if (active) {
        AcquireSRWLockExclusive(&lock);
        in_tick = 1;
        rupee_tick(c, sched, pre_game);
        in_tick = 0;
        ReleaseSRWLockExclusive(&lock);
    }
}

/* H2: 1 = defer this settled close (v5_hook2): our own delivered Rupee part, while the gameplay HUD shows */
int hhs_rupee_defer_close(Ctx *c) {
    if (on != 1) return 0;   /* (decided by H1, which runs first) */
    const uint64_t part = c->x[19];
    const int take = !in_tick;
    if (take) AcquireSRWLockExclusive(&lock);
    int defer = 0;
    if (rupee_defer_close(hhs_u32(part + 0xd0) == 1, st.owned, st.req, st.closing, st.gate, st.hidden, st.part == part)) {
        defer = 1;
        if (!st.defer_logged) st.defer_logged = 1, ev(take ? "defer " : "defer (in H1) ", part);
    }
    if (take) ReleaseSRWLockExclusive(&lock);
    return defer;
}
