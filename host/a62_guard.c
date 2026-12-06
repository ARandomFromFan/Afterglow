/* CRASH72/CRASH75 HOS_FIX_A62=5 (default off) for the view submission path.
 *
 * Two guards, each at the instruction that would fault, each taking a path the game itself takes:
 *
 *  1) sub   - inside f_84452280, at L_8445385c (:270568), before
 *                  x8 = *(sp + 0xa8)      (:270569)
 *                  x20 = *(x8 + 320)      (:270570)   <- stock NULL+320 fault
 *             The pointer was selected at 0x844524e8..0x8445251c and spilled to [sp+0xa8]:
 *                  state = *(u32 *)(inner + 0xf80 + id*0x1a0 + 0x90)   (id = low 32 bits of x26)
 *                  slot  = state == 2 ? inner + 0x1a0 : inner + (x26 << 3) + 0x180
 *             with inner = arg5 + 0x3f60. If *(sp+0xa8) is 0, take L_8445388c: the game's own
 *             empty-device path (x1 = 0), the same one it takes at :270572 when *(x20+104) == 0.
 *
 *  2) vcall - in f_84568500, before :226807
 *                  c->x[2] = *(arg5 + 0x57d0)      <- NULL+0 fault after fix2 moved it
 *             If the field is 0, skip the slot+8 call (goto L_845686c8, the loop continue).
 *             Static analysis only: 0x57d0 was non-NULL all along the chapel corridor route, so it has never fired.
 *
 * Call-site skip at the submission (fix3/fix4) is gone: the +320 slot is NULL in normal runs
 * (5800 hits on one object/element) and stock submits anyway, so only the dereference is guarded.
 *
 * Register facts:
 *   sub   : x19 = arg1 = arg5 + 0x3f60 (set at :269016), x26 = the entry (callee-saved, never
 *           written by f_84452280), sp+0xa8 = the selected pointer, x30 = the return address.
 *   vcall : x20 = arg5 (reloaded at 0x8456882c), x26 = the entry, x25 = the loop index.
 *
 * Log-only when HOS_FIX_A62 != 5. Every hit is counted; the first and every 200th are logged.
 */
#include <stdlib.h>
#include <string.h>
#include "hos.h"

static int mode5 = -1;
static unsigned hit_sub, hit_vcall;

static int a62_mode5(void) {
    if (mode5 < 0) {
        const char *e = getenv("HOS_FIX_A62");
        mode5 = (e && strcmp(e, "5") == 0) ? 1 : 0;   /* exact: atoi("5abc") is 5 too */
        if (mode5)
            hos_log("[A62FIX5] HOS_FIX_A62=5: NULL +320 pointer takes L_8445388c (empty device),"
                    " NULL ^(arg5+0x57d0) skips the slot+8 call");
    }
    return mode5;
}

/* 0 = run on into the +320 deref, 1 = take the game's empty-device path at L_8445388c */
int hos_a62_fix5_sub(Ctx *c) {
    if (!a62_mode5()) return 0;
    uint64_t ptr = recomp_load64(c, c->x[31] + 168);   /* sp+0xa8, selected at 0x8445251c */
    if (ptr != 0) return 0;
    unsigned n = __atomic_add_fetch(&hit_sub, 1, __ATOMIC_RELAXED);
    if (n == 1 || (n % 200) == 0) {
        uint64_t inner = c->x[19];                     /* arg1 = arg5 + 0x3f60 */
        uint64_t obj = inner >= 0x3f60 ? inner - 0x3f60 : 0;   /* a short inner would wrap: read nothing */
        uint64_t entry = c->x[26];
        uint64_t id = entry & 0xffffffffULL;
        uint32_t state = 0;
        uint64_t v4100 = 0, v40e0 = 0, f57d0 = 0;
        if (obj) {
            state = (uint32_t)recomp_load32(c, obj + 0x4f70 + id * 0x1a0);
            v4100 = recomp_load64(c, obj + 0x4100);
            v40e0 = (entry >> 32) == 0 ? recomp_load64(c, obj + 0x40e0 + (entry << 3)) : 0;
            f57d0 = recomp_load64(c, obj + 0x57d0);
        }
        const char *t = hos_thread_name(hos_self());
        hos_log("[A62FIX5 hit #%u] site=sub inner=%#llx arg5=%#llx entry=%#llx id=%#llx state=%u"
                " slot4100=%#llx slot40e0=%#llx f57d0=%#llx lr=%#llx thr=%s ns=%lld", n,
                (unsigned long long)inner, (unsigned long long)obj, (unsigned long long)entry,
                (unsigned long long)id, state,
                (unsigned long long)v4100, (unsigned long long)v40e0,
                (unsigned long long)f57d0, (unsigned long long)c->x[30], t ? t : "?",
                (long long)hos_now_ns());
    }
    return 1;
}

/* 0 = make the slot+8 call, 1 = skip it (its x2 would be NULL) */
int hos_a62_fix5_vcall(Ctx *c) {
    if (!a62_mode5()) return 0;
    uint64_t obj = c->x[20];                           /* arg5, reloaded at 0x8456882c */
    uint64_t field = obj ? recomp_load64(c, obj + 0x57d0) : 0;   /* arg5 NULL: the stock load reads 0x57d0 */
    if (field != 0) return 0;
    unsigned n = __atomic_add_fetch(&hit_vcall, 1, __ATOMIC_RELAXED);
    if (n == 1 || (n % 200) == 0) {
        const char *t = hos_thread_name(hos_self());
        hos_log("[A62FIX5 hit #%u] site=vcall i=%llu arg5=%#llx entry=%#llx f57d0=%#llx lr=%#llx"
                " thr=%s ns=%lld", n, (unsigned long long)c->x[25], (unsigned long long)obj,
                (unsigned long long)c->x[26], (unsigned long long)field,
                (unsigned long long)c->x[30], t ? t : "?", (long long)hos_now_ns());
    }
    return 1;
}
