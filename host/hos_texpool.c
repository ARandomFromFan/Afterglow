/* nvn pool-size knobs, off unless HOS_TEXPOOL_EXTRA_MB / HOS_GFPOOL_EXTRA_MB is set, in MiB.
   Splices the mode record's size words at sp+480 (texture) and sp+492 (Gameface); both grow into one 0x25080000 B arena tail. */
#include <stdlib.h>
#include "hos.h"

#define TEXPOOL_TAIL 0x25080000u            /* arena tail behind the last pool, identical on both heaps */
#define TEXPOOL_MAX_MB 592                  /* the tail is 592.5 MiB: 592 is the most that fits */
#define TEXPOOL_RUN_LO 468u                 /* the descriptor run f_81c11d30 fills, 4-byte stride */
#define TEXPOOL_RUN_HI 528u

#define TEX_AT 480u                         /* the texture pool's size word, and the two words around it */
#define TEX_OLD 0x82f30000u
#define TEX_PREV1_AT 472u
#define TEX_PREV1 0x3aed0000u
#define TEX_PREV2_AT 476u
#define TEX_PREV2 0x07800000u
#define GF_AT 492u                          /* the Gameface pool's size word, flags 0x64 */
#define GF_OLD 0x16a00000u
#define GF_PREV1_AT 488u
#define GF_PREV1 0x00000000u
#define GF_PREV2_AT 496u
#define GF_PREV2 0x00040000u

static void texpool_dump(Ctx *c, uint64_t base) {
    static int dumped;
    if (dumped) return;
    dumped = 1;
    for (unsigned off = TEXPOOL_RUN_LO; off <= TEXPOOL_RUN_HI; off += 4)
        hos_log("nvn: texpool slot %u sp+%u = 0x%08x", (off - TEXPOOL_RUN_LO) / 4, off,
                (unsigned)recomp_load32(c, base + off));
}

/* one knob's MiB, 0 when unset or refused; refused before any shift, so a 32-bit delta cannot wrap */
static int knob_mb(const char *name) {
    const char *e = getenv(name);
    const long v = e ? strtol(e, NULL, 0) : 0;
    int mb = (v > 0 && v <= 16384) ? (int)v : 0;
    if (e && (v <= 0 || v > 16384))
        hos_log("nvn: %s=%s: not a MiB count between 1 and 16384, knob off", name, e);
    if (mb > TEXPOOL_MAX_MB) {
        hos_log("nvn: %s=%d MiB: refused, over the %d MiB the %#x B arena tail can take, knob off", name, mb,
                TEXPOOL_MAX_MB, TEXPOOL_TAIL);
        mb = 0;
    }
    return mb;
}

/* move one size word up by delta, only where it and its neighbours are the record's known words */
static void pool_extra_one(Ctx *c, uint64_t base, const char *what, unsigned at, uint32_t old, unsigned prev1_at,
                           uint32_t prev1, unsigned prev2_at, uint32_t prev2, int mb, uint32_t delta) {
    const uint32_t here = recomp_load32(c, base + at);
    const uint32_t p1 = recomp_load32(c, base + prev1_at);
    const uint32_t p2 = recomp_load32(c, base + prev2_at);
    if (here != old || p1 != prev1 || p2 != prev2) {
        hos_log("nvn: %s +%d MiB: sp+%u is 0x%08x (sp+%u 0x%08x, sp+%u 0x%08x), not 0x%08x between 0x%08x and "
                "0x%08x, unchanged", what, mb, at, here, prev1_at, p1, prev2_at, p2, old, prev1, prev2);
        return;
    }
    const uint32_t now = old + delta;
    recomp_store32_sp(c, base + at, now);
    hos_log("nvn: %s +%d MiB: slot %u (sp+%u) 0x%08x -> 0x%08x", what, mb, (at - TEXPOOL_RUN_LO) / 4, at, old, now);
}

void hos_texpool_extra_splice(Ctx *c) {
    static int tex_mb = -1, gf_mb;
    if (tex_mb < 0) {
        tex_mb = knob_mb("HOS_TEXPOOL_EXTRA_MB");
        gf_mb = knob_mb("HOS_GFPOOL_EXTRA_MB");
    }
    if (!tex_mb && !gf_mb) return;
    const uint32_t tex_delta = (uint32_t)tex_mb << 20;
    const uint32_t gf_delta = (uint32_t)gf_mb << 20;
    const uint64_t base = c->x[31];                     /* the layout frame */
    if (getenv("HOS_TEXPOOL_DUMP")) texpool_dump(c, base);
    if ((uint64_t)tex_delta + (uint64_t)gf_delta > TEXPOOL_TAIL) {  /* both knobs grow into that one tail */
        hos_log("nvn: pools +%d tex +%d gf MiB: refused, %#llx B together over the %#x B arena tail, unchanged",
                tex_mb, gf_mb, (unsigned long long)((uint64_t)tex_delta + gf_delta), TEXPOOL_TAIL);
        return;
    }
    if (tex_mb) pool_extra_one(c, base, "texpool", TEX_AT, TEX_OLD, TEX_PREV1_AT, TEX_PREV1, TEX_PREV2_AT, TEX_PREV2,
                               tex_mb, tex_delta);
    if (gf_mb) pool_extra_one(c, base, "gfpool", GF_AT, GF_OLD, GF_PREV1_AT, GF_PREV1, GF_PREV2_AT, GF_PREV2, gf_mb,
                              gf_delta);
}
