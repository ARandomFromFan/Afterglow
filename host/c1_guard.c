/* HOS_FIX_C1=1 (default off): slots 8/9/10 of the refcounted wrapper read *(this+64) then *(payload+96)
   with no NULL check; a NULL payload returns what a zero-size payload yields (slot 8: 0, slots 9/10: 1). */
#include <stdlib.h>
#include "hos.h"

static int on = -1;
static unsigned hits;

static int fix_on(void) {
    if (on < 0) {
        const char *e = getenv("HOS_FIX_C1");
        on = (e && *e && *e != '0') ? 1 : 0;
        if (on) hos_log("[C1 guard] HOS_FIX_C1=1: a NULL payload on slots 8/9/10 returns the empty value");
    }
    return on;
}

static int guard(Ctx *c, unsigned slot, uint64_t empty) {
    if (!fix_on() || !c->x[0]) return 0;
    const uint64_t self = c->x[0];
    if (G64(self + 64)) return 0;
    const unsigned n = __atomic_add_fetch(&hits, 1, __ATOMIC_RELAXED);
    if (n <= 20)
        hos_log("[C1 guard #%u] slot%u payload=0 obj=%#llx vt=%#llx lr=%#llx -> %#llx",
                n, slot, (unsigned long long)self, (unsigned long long)G64(self),
                (unsigned long long)c->x[30], (unsigned long long)empty);
    c->x[0] = empty;
    return 1;   /* handled: the slot returns at once with x0 = empty */
}

/* slot 8 f_8415f500 (code_050.c:164165): same unchecked read, returns the size -> 0; caller stores it at this+72 */
ENTRY_HOOK(0x8415f500) { return guard(c, 8, 0); }

/* slot 9 f_8415f57c (code_050.c:164199): max(1, size >> (x1 & 31)) -> 1 (code_050.c:164227), lr 0x81244664 */
ENTRY_HOOK(0x8415f57c) { return guard(c, 9, 1); }

/* slot 10 f_8415f60c (code_050.c:164237): the same clamp -> 1, caller stores it at this+76, lr 0x8124467c */
ENTRY_HOOK(0x8415f60c) { return guard(c, 10, 1); }
