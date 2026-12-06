/* HOS_FIX_C8=1 (default off): both callees below dereference a child pointer whose owner the caller checked
   but whose own value it did not; skipping the call mirrors the NULL->0 checks the guest makes one screen above. */
#include <stdlib.h>
#include "hos.h"

static int on = -1;
static unsigned hit_a, hit_b;

static int fix_on(void) {
    if (on < 0) {
        const char *e = getenv("HOS_FIX_C8");
        on = (e && *e && *e != '0') ? 1 : 0;
        if (on) hos_log("[C8 fix] HOS_FIX_C8=1: a NULL child on f_840f37bc / f_84164300 skips that call");
    }
    return on;
}

/* x1 = unchecked vtable-slot-232 result on [arg3+136] / [arg3+144] (lr 0x841cc404 / 0x841cc42c, GXWorker 0x84369ad4 /
   0x84369afc); f_840f37bc reads [x1+16]. The user crash: play_crash1.log fatal at NULL+0x10, thread GXWorker:1. */
ENTRY_HOOK(0x840f37bc) {
    if (!fix_on() || c->x[1]) return 0;
    const unsigned n = __atomic_add_fetch(&hit_a, 1, __ATOMIC_RELAXED);
    if (n <= 20)
        hos_log("[C8 fix #%u] skip f_840f37bc: x1=0 (NULL+0x10), x0=%#llx lr=%#llx",
                n, (unsigned long long)c->x[0], (unsigned long long)c->x[30]);
    return 1;
}

/* x3 = [entry+72], the per-view child a view never attached (code_050.c:292165, lr 0x841ccb24); reads [x3+8]. */
ENTRY_HOOK(0x84164300) {
    if (!fix_on() || c->x[3]) return 0;
    const unsigned n = __atomic_add_fetch(&hit_b, 1, __ATOMIC_RELAXED);
    if (n <= 20)
        hos_log("[C8 fixB #%u] skip f_84164300: x3=0 (NULL+0x8), x0=%#llx lr=%#llx",
                n, (unsigned long long)c->x[0], (unsigned long long)c->x[30]);
    return 1;
}
