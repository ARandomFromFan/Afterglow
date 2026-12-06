/* (E23) HOS_RENDER_PCT / ini render_pct: render at a percentage of the size the game asks for.
 *
 * The game computes its render size in two places but pushes it to the renderer through one function,
 * f_841552c0(obj, width, height) (guest 0x841552c0, code_050.c:152441; its only callers are code_016.c:49456 and
 * code_016.c:49671). An ENTRY_HOOK there scales the two arguments and lets the guest function run as usual, so
 * every path that resizes the picture goes through it and nothing else changes.
 *
 * Boot: the value is read from the environment (HOS_RENDER_PCT) or the ini on the first call, so a plain start
 * already renders at the percentage. Live: hos_render_pct_poll() re-reads the ini and, on a change, queues the
 * game's graphics-scale-changed notification (id 300); the game re-reads the scale, sees a different value and
 * pushes a new size (see nn_applet.c). 0 or 100 = off, the guest is untouched.
 */
#include "hos.h"
#include "hos_paths.h"
#include <stdlib.h>

#define RENDER_PCT_MIN 1
#define RENDER_PCT_MAX 400
#define RENDER_W_MIN 64
#define RENDER_H_MIN 36

void hos_oe_post_notification(int id);

volatile int hos_render_pct = -1;      /* -1: not read yet; 0: off */
volatile int hos_oe_scale_enum = 0;    /* the enum GetCurrentGraphicsScale returned last (the factor the guest applied) */
static volatile int scale_pending;     /* a live change is waiting for the next GetCurrentGraphicsScale */
static volatile int last_enum;         /* (E23b-5) the enum the guest was given last while the knob is on: 0 or 1 */

/* (E23b) the percentage the step timer has reached; -1 until the first step, and 0 keeps the ini path in charge */
static volatile int test_step_pct = -1;

extern float hos_aspect_ratio;

static int ultrawide_mode(void) {
    static int v = -1;
    if (v < 0) {
        const char *e = getenv("HOS_ULTRAWIDE");
        if (e) v = atoi(e);
        else v = hos_ini_option("ultrawide", 0);
        if (v == 1) v = 2;   /* (T86) mode 1 waits: a stored 1 runs as 2, the ini keeps it */
        if (v < 0 || v > 2) v = 0;
    }
    return v;
}

static int ultrawide_width(void) {
    static int w = -1;
    if (w < 0) {
        const int m = ultrawide_mode();
        if (m && hos_aspect_ratio > (16.0f / 9.0f) * 1.01f) {
            uint64_t cw = ((uint64_t)(1080.0 * (double)hos_aspect_ratio + 0.5) + 4u) & ~7ull;
            if (cw > 8192) cw = 8192;
            w = (int)cw;
        } else { w = 0; }
        hos_log("ultrawide: mode=%d aspect=%.4f -> width=%d", m, (double)hos_aspect_ratio, w);
    }
    return w;
}

/* (U2) HOS_PICTURE_W=<w>: width of a 1080-high picture (Hor+). 0/unset = off. */
static int picture_w_value(void) {
    static int v = -1;
    if (v < 0) {
        const char *e = getenv("HOS_PICTURE_W");
        v = e ? atoi(e) : (ultrawide_mode() >= 1 ? ultrawide_width() : 0);
        if (v < 64 || v > 8192) v = 0;
    }
    return v;
}

static int pct_read(void) {
    if (test_step_pct >= 0) return test_step_pct;
    const char *e = getenv("HOS_RENDER_PCT");
    int v = e ? atoi(e) : hos_ini_option("render_pct", 0);
    if (v < RENDER_PCT_MIN || v > RENDER_PCT_MAX) v = 0;
    return v;
}

int hos_render_pct_value(void) {
    int v = hos_render_pct;
    if (v < 0) { v = pct_read(); hos_render_pct = v; }
    return v;
}

/* The enum the game gets from GetCurrentGraphicsScale: with the percentage knob on, every read returns 0 or 1 and a live
 * change flips it (the game recomputes only on a difference), and the last value is kept while nothing is pending. */
extern volatile int hos_oe_scale_flip;   /* (M4b) nn_applet.c: the Handheld profile row has just changed */
int hos_render_pct_enum(int rs) {
    if (hos_render_pct_value() == 0) {
        /* knob off: the guest's own enum, untouched -- unless the Handheld profile row has just changed: that needs the
           same flip to make the game recompute its render size for the new mode (nn_applet.c handheld_poll). */
        if (!hos_oe_scale_flip) return rs;
        hos_oe_scale_flip = 0;
        last_enum = rs == 0 ? 1 : 0;
        return last_enum;
    }
    if (scale_pending || hos_oe_scale_flip) {
        scale_pending = 0;
        hos_oe_scale_flip = 0;                     /* (M4b) one flip serves both: the guest only needs a different enum */
        last_enum ^= 1;
    }
    return last_enum;
}

/* (E23b) HOS_TEST_PCT_STEPS="t:p,...": at t seconds after <cwd>/corridor_marker appears, make the percentage p (the
 * runner writes that marker at corridor control). Test only. */
#define TEST_STEPS_MAX 8
static void test_steps_poll(void) {
    static int nsteps = -1;
    static double t[TEST_STEPS_MAX];
    static int p[TEST_STEPS_MAX];
    static int idx;
    static uint64_t t0;
    if (nsteps < 0) {
        nsteps = 0;
        const char *e = getenv("HOS_TEST_PCT_STEPS");
        while (e && *e && nsteps < TEST_STEPS_MAX) {
            char *end;
            const double sec = strtod(e, &end);
            if (*end != ':' || sec < 0) break;
            e = end + 1;
            const long pct = strtol(e, &end, 10);
            if (pct < RENDER_PCT_MIN || pct > RENDER_PCT_MAX) break;
            t[nsteps] = sec, p[nsteps] = (int)pct, nsteps++;
            if (*end != ',') break;
            e = end + 1;
        }
        if (nsteps) hos_log("render: %d test steps, timed from corridor_marker", nsteps);
    }
    if (!nsteps || idx >= nsteps) return;
    const uint64_t now = GetTickCount64();
    if (!t0) {
        if (access("corridor_marker", F_OK) != 0) return;
        t0 = now;
    }
    while (idx < nsteps && (now - t0) >= (uint64_t)(t[idx] * 1000.0)) {
        test_step_pct = p[idx];
        hos_log("pct step %d at %.0f s", p[idx], (double)(now - t0) / 1000.0);
        idx++;
    }
}

/* 250 ms is far below a menu step and keeps the ini out of the per-frame path. */
void hos_render_pct_poll(void) {
    static uint64_t last_ms;
    test_steps_poll();
    const uint64_t now = GetTickCount64();
    if (now - last_ms < 250) return;
    last_ms = now;
    const int v = pct_read();
    if (v == hos_render_pct_value()) return;
    hos_render_pct = v;
    scale_pending = 1;
    hos_oe_post_notification(300);
    hos_log("render: percentage %d%% (live)", v);
}

/* The enum factor is already in w/h (code_016.c:49385-49417): undo it, so the size is the full one. */
static void enum_undo(uint64_t *w, uint64_t *h, int en) {
    if (en == 1) { *w = *w * 5 / 4; *h = *h * 5 / 4; }
    else if (en == 2) { *w = *w * 3 / 2; *h = *h * 3 / 2; }
}
ENTRY_HOOK(0x841552c0) {
    static uint32_t applied_w, applied_h, applied_f;
    static int applied_pct;
    const int pct = hos_render_pct_value();
    uint64_t w = (uint32_t)c->x[1], h = (uint32_t)c->x[2];
    {   /* (M4b) the size the game asks for, logged whenever it changes: the Handheld row's live switch shows here (the
           percentage's own line below only says what it made of it) */
        static uint32_t seen_w, seen_h;
        if (w && h && (w != seen_w || h != seen_h)) {
            seen_w = (uint32_t)w, seen_h = (uint32_t)h;
            hos_log("render: guest asked %ux%u (scale enum %d)", (unsigned)w, (unsigned)h, hos_oe_scale_enum);
        }
    }
    const int pw = picture_w_value();
    const int en = hos_oe_scale_enum;
    if (!pct && !pw) {                            /* off: the guest runs untouched */
        applied_pct = 0, applied_w = applied_h = applied_f = 0;
        /* (M4b) but for the enum: the Handheld profile row's change flips it, and the size the game then asks for has
           that factor in it. Give the renderer the full size, exactly as the percentage path below does. */
        if (w && h && en) { enum_undo(&w, &h, en); c->x[1] = w, c->x[2] = h; }
        return 0;
    }
    if (!w || !h) return 0;                       /* (a 0 size is the guest's own problem, not ours) */
    /* The enum factor is already in w/h (code_016.c:49385-49417): undo it, so the percentage is of the full size. */
    enum_undo(&w, &h, en);
    uint64_t nw = w, nh = h;
    if (pct) {
        nw = w * (uint64_t)pct / 100u, nh = h * (uint64_t)pct / 100u;
        nw &= ~1ull, nh &= ~1ull;
        if (nw < RENDER_W_MIN) nw = RENDER_W_MIN;
        if (nh < RENDER_H_MIN) nh = RENDER_H_MIN;
    }
    if (pw) {
        uint64_t wide = (nh * (uint64_t)pw + 540u) / 1080u;
        wide = (wide + 4u) & ~7ull;
        if (wide > 8192) wide = 8192;
        nw = wide;
    }
    uint32_t f;                                   /* the float the guest passes in s0 (stored at renderer+3900) */
    memcpy(&f, &c->vreg[0][0], 4);
    if (pct == applied_pct && (uint32_t)nw == applied_w && (uint32_t)nh == applied_h && f == applied_f)
        return 1;                                 /* already applied: skip the function (its target walk is not free) */
    applied_pct = pct, applied_w = (uint32_t)nw, applied_h = (uint32_t)nh, applied_f = f;
    c->x[1] = nw, c->x[2] = nh;
    hos_log("render: asked %ux%u, applying %llux%llu (%d%%)", (unsigned)(uint32_t)w, (unsigned)(uint32_t)h,
            (unsigned long long)nw, (unsigned long long)nh, pct);
    if (pw) hos_log("picture: %ux%u asked, %llux%llu applied (HOS_PICTURE_W=%d)", (unsigned)(uint32_t)w,
                    (unsigned)(uint32_t)h, (unsigned long long)nw, (unsigned long long)nh, pw);
    return 0;                                     /* run f_841552c0 with the scaled size */
}

/* (U3b) HOS_PICTURE_W widens the window target descriptor at f_848fe074. */
ENTRY_HOOK(0x848fe074) {
    static uint32_t asked_w, asked_h;
    const int pw = picture_w_value();
    if (!pw || !c->x[1]) return 0;
    const uint64_t desc = c->x[1];
    const uint32_t w = G32(desc), h = G32(desc + 4);
    if (!w || !h) return 0;
    uint64_t nh = h;
    int pct = hos_render_pct_value();
    if (pct && pct < 100) pct = 100;
    if (pct) { nh = (h * (uint64_t)pct / 100u) & ~1ull; if (nh < RENDER_H_MIN) nh = RENDER_H_MIN; }
    uint64_t nw = ((nh * (uint64_t)pw + 540u) / 1080u + 4u) & ~7ull;
    if (nw > 8192) nw = 8192;
    G32(desc) = (uint32_t)nw, G32(desc + 4) = (uint32_t)nh;
    if (w != asked_w || h != asked_h) {
        asked_w = w, asked_h = h;
        hos_log("window: target %ux%u -> %llux%llu (HOS_PICTURE_W=%d)", (unsigned)w, (unsigned)h,
                (unsigned long long)nw, (unsigned long long)nh, pw);
    }
    return 0;
}

/* (POP19) HOS_UW_KEEP_RSW=1|2: keep the UI band at the game's own width (=1) or widen only the picture band to the scene width (=2). Default off; HOS_RENDER_SIZE_W still wins. */
static int uw_keep_rsw(void) {   /* 0 off; 1 keep the game's width on every band; 2 widen band 0 only (POP18) */
    static int v = -1;
    if (v < 0) {
        const char *e = getenv("HOS_UW_KEEP_RSW");
        v = e ? atoi(e) : 0;
        if (v < 0 || v > 2) v = 0;
    }
    return v;
}

/* (U3b-8) HOS_RENDER_SIZE_W=<w>: widen renderer's computed width (x22+288) before layer descriptors are built. */
static int render_size_w_value(void) {
    static int v = -1;
    if (v < 0) {
        const char *e = getenv("HOS_RENDER_SIZE_W");
        if (e) v = atoi(e);                                                     /* an explicit width always wins */
        else if (ultrawide_mode() >= 1 && uw_keep_rsw()) v = 0;                 /* (POP17) keep the game's own width */
        else v = (ultrawide_mode() >= 1 ? ultrawide_width() : 0);
        if (v < 64 || v > 8192) v = 0;
    }
    return v;
}

ENTRY_HOOK(0x841501e0) {
    if (c->x[30] != 0x8414BB50ull) return 0;
    int sw = render_size_w_value();
    const int mode = uw_keep_rsw();
    /* (POP18) =2: the picture band (index 0) gets the picture width, every other band keeps the game's own. */
    if (!sw && mode == 2 && c->x[22] && G32(c->x[22] + 328) == 0) sw = ultrawide_width();
    if (!sw || !c->x[22]) return 0;
    const uint64_t r = c->x[22];
    const uint32_t w = G32(r + 288), h = G32(r + 292);
    if (!w || !h || w == (uint32_t)sw) return 0;
    G32(r + 288) = (uint32_t)sw;
    static uint32_t last;
    if (last != (uint32_t)sw) {
        last = (uint32_t)sw;
        hos_log("render size: %ux%u -> %d (HOS_%s, band #%u)", w, h, sw,
                mode == 2 ? "UW_KEEP_RSW=2" : "RENDER_SIZE_W", G32(r + 328));
    }
    return 0;
}

/* (U3e-a) HOS_UI_CANVAS_W=<w>: widen the UI layout canvas width at f_8124676c (*(x0+64)+216, 1920->w). */
static int ui_canvas_w_value(void) {
    static int v = -1;
    if (v < 0) {
        const char *e = getenv("HOS_UI_CANVAS_W");
        v = e ? atoi(e) : (ultrawide_mode() == 1 ? ultrawide_width() : 0);
        if (v < 64 || v > 8192) v = 0;
    }
    return v;
}

ENTRY_HOOK(0x8124676c) {
    const int cw = ui_canvas_w_value();
    if (!cw || !c->x[0]) return 0;
    const uint64_t obj = G64(c->x[0] + 64);
    if (!obj) return 0;
    const uint32_t w = G32(obj + 216), h = G32(obj + 220);
    static uint64_t seen[16];
    static int nseen;
    int found = 0;
    for (int i = 0; i < nseen; i++) if (seen[i] == obj) { found = 1; break; }
    if (!found && nseen < 16) {
        seen[nseen++] = obj;
        hos_log("ui canvas: obj=%#llx %ux%u -> %dx%u (lr %#llx)",
                (unsigned long long)obj, w, h, cw, h, (unsigned long long)c->x[30]);
    }
    if (w == 1920 && h == 1080) G32(obj + 216) = (uint32_t)cw;
    return 0;
}
