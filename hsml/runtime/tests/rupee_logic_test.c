/* Host logic test for the Rupee Counter's kept-through-a-menu rules (hhs_rupee_logic.h). No guest memory, no game. Exits non-zero on any failure. */
#include <stdio.h>
#include "hhs_rupee_logic.h"

static int bad, total;
#define CHECK(name, got, want) do { total++; long g_ = (long)(got), w_ = (long)(want); \
    if (g_ != w_) { bad++; printf("FAIL rupee-logic: %s: got %ld, want %ld\n", name, g_, w_); } \
    else printf("PASS rupee-logic: %s\n", name); } while (0)

int main(void) {
    /* rupee_gate_act(req_pending, gate, hidden, ls) */
    CHECK("menu opens, delivered counter: keep it hidden", rupee_gate_act(0, 0, 0, 2), RUPEE_GATE_HIDE);
    CHECK("menu stays open: nothing", rupee_gate_act(0, 0, 1, 2), RUPEE_GATE_NONE);
    CHECK("menu closes, kept counter in Loop: show at once", rupee_gate_act(0, 1, 1, 2), RUPEE_GATE_SHOW);
    CHECK("HUD shows, counter shown: nothing", rupee_gate_act(0, 1, 0, 2), RUPEE_GATE_NONE);
    CHECK("request queued, HUD shows: wait", rupee_gate_act(1, 1, 0, 0xff), RUPEE_GATE_NONE);
    CHECK("request queued, menu opens: drop it", rupee_gate_act(1, 0, 0, 0xff), RUPEE_GATE_DROP);
    CHECK("show only in Loop: In still running, wait", rupee_gate_act(0, 1, 1, 1), RUPEE_GATE_NONE);
    CHECK("show only in Loop: Out running, fresh return", rupee_gate_act(0, 1, 1, 3), RUPEE_GATE_RETURN);
    CHECK("show only in Loop: closed, fresh return", rupee_gate_act(0, 1, 1, 0), RUPEE_GATE_RETURN);
    CHECK("show only in Loop: no part, fresh return", rupee_gate_act(0, 1, 1, 0xff), RUPEE_GATE_RETURN);
    CHECK("gate down: ls does not matter", rupee_gate_act(0, 0, 0, 3), RUPEE_GATE_HIDE);

    /* rupee_gone_quiet(owned, req, closing, gate, hidden): a loading screen took the screen */
    CHECK("screen gone, kept hidden: quiet reset", rupee_gone_quiet(1, 0, 0, 1, 1), 1);
    CHECK("screen gone, gate down: quiet reset", rupee_gone_quiet(1, 0, 0, 0, 0), 1);
    CHECK("screen gone, shown with HUD up: a real loss", rupee_gone_quiet(1, 0, 0, 1, 0), 0);
    CHECK("screen gone, request queued, HUD up: a real loss", rupee_gone_quiet(1, 1, 0, 1, 0), 0);
    CHECK("screen gone, request queued, gate down: not quiet", rupee_gone_quiet(1, 1, 0, 0, 0), 0);
    CHECK("screen gone while closing: not quiet", rupee_gone_quiet(1, 0, 1, 0, 0), 0);
    CHECK("screen gone, not owned: not quiet", rupee_gone_quiet(0, 0, 0, 0, 0), 0);

    /* the return request */
    CHECK("return: no debounce", rupee_wait_ns(1, 333000000), 0);
    CHECK("first appearance: debounce", rupee_wait_ns(0, 333000000), 333000000);
    CHECK("return: In slide runs hidden", rupee_hide_in(1), 1);
    CHECK("first appearance: In as the game does it", rupee_hide_in(0), 0);
    CHECK("return, open failed: retry, not a loss", rupee_open_retry(1), 1);
    CHECK("first appearance, open failed: a loss", rupee_open_retry(0), 0);

    /* the wallet-tier close */
    CHECK("wallet close, HUD up: pane shown for the Out animation", rupee_close_shows_pane(1), 1);
    CHECK("wallet close, menu up: closed unseen", rupee_close_shows_pane(0), 0);
    CHECK("unhide when closed", rupee_unhide_now(0, 0), 1);
    CHECK("unhide when the game's part is still Out: wait", rupee_unhide_now(3, 0), 0);
    CHECK("unhide on a game request: at once", rupee_unhide_now(3, 1), 1);

    /* rupee_defer_close(part_is_rupee, owned, req, closing, gate, hidden, mine) */
    CHECK("defer: HUD shows", rupee_defer_close(1, 1, 0, 0, 1, 0, 1), 1);
    CHECK("defer: kept hidden through a menu", rupee_defer_close(1, 1, 0, 0, 0, 1, 1), 1);
    CHECK("no defer: not kept, gate low", rupee_defer_close(1, 1, 0, 0, 0, 0, 1), 0);
    CHECK("no defer: not a rupee part", rupee_defer_close(0, 1, 0, 0, 1, 1, 1), 0);
    CHECK("no defer: not owned", rupee_defer_close(1, 0, 0, 0, 1, 1, 1), 0);
    CHECK("no defer: request queued", rupee_defer_close(1, 1, 1, 0, 1, 1, 1), 0);
    CHECK("no defer: we are closing it (wallet cycle)", rupee_defer_close(1, 1, 0, 1, 1, 1, 1), 0);
    CHECK("no defer: someone else's part", rupee_defer_close(1, 1, 0, 0, 1, 1, 0), 0);

    /* rupee_in_hidden_expired(in_hidden, gate, since_ns, now_ns, ls, bound_ns) */
    CHECK("in-hidden: stuck in In past the bound, HUD up: show as is", rupee_in_hidden_expired(1, 1, 1000, 1000 + 1500000000LL, 1, 1500000000LL), 1);
    CHECK("in-hidden: stuck closed past the bound: show as is", rupee_in_hidden_expired(1, 1, 1000, 1000 + 2000000000LL, 0, 1500000000LL), 1);
    CHECK("in-hidden: inside the bound: wait", rupee_in_hidden_expired(1, 1, 1000, 1000 + 1499000000LL, 1, 1500000000LL), 0);
    CHECK("in-hidden: Loop reached: the normal show", rupee_in_hidden_expired(1, 1, 1000, 1000 + 2000000000LL, 2, 1500000000LL), 0);
    CHECK("in-hidden: menu up: stays hidden", rupee_in_hidden_expired(1, 0, 1000, 1000 + 2000000000LL, 1, 1500000000LL), 0);
    CHECK("in-hidden: not a return part", rupee_in_hidden_expired(0, 1, 1000, 1000 + 2000000000LL, 1, 1500000000LL), 0);
    CHECK("in-hidden: no delivery stamp", rupee_in_hidden_expired(1, 1, 0, 2000000000LL, 1, 1500000000LL), 0);

    printf("rupee-logic: %d checks, %d failed\n", total, bad);
    return bad ? 1 : 0;
}
