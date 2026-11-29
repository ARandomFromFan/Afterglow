#!/usr/bin/env python3
"""Afterglow sigil: draws afterglow-sigil.svg through VectorCraft's control port.

Eight weapons hung inside an iron seal ring, points turned in, bleeding into a
rotten blood moon; character sigils on the ring. Fixed seeds, same SVG every run.

    nix-shell -p vectorcraft --run "vectorcraft --control 7979" &
    python3 generate_sigil.py [out_dir]
"""
import json, math, os, random, socket, sys

HOST, PORT = "127.0.0.1", int(os.environ.get("VCPORT", "7979"))
OUT = sys.argv[1] if len(sys.argv) > 1 else os.path.dirname(os.path.abspath(__file__))

# --------------------------------------------------------------------- palette
FIELD    = "#060608"
IRON     = "#14161b"
IRON_HI  = "#242833"
STEEL    = "#8e939b"
STEEL_D  = "#5d626b"
STEEL_HI = "#d3d7dd"
ENGRAVE  = "#6a707a"
ENGRAVE_D= "#3a3f48"
BLOOD    = "#5f0b0a"
BLOOD_HI = "#7c1a14"
BLOOD_D  = "#2e0403"
BLOOD_IN = "#380605"
MOON     = "#260608"
MOON_RIM = "#6a1712"
MOON_ENG = "#45100c"
BLOOD_BLACK = "#1c0202"
BLOOD_CRUST = "#230a07"
BLOOD_ART   = "#9a2117"
BLOOD_GLINT = "#c84638"
GOLD        = "#c29b38"
GOLD_D      = "#7d601e"
RUBY        = "#a61c24"
WOOD        = "#3b2416"
WOOD_D      = "#24140b"

CX = CY = 512.0
R_FIELD   = 360.0
R_BAND    = 404.0
R_GUARD   = 318.0
BLADE_L   = 192.0
BLADE_W   = 13.0
MOON_R    = 186.0
N         = 8

# ----------------------------------------------------------------- transport
def send(obj):
    s = socket.create_connection((HOST, PORT), timeout=180)
    f = s.makefile("rwb")
    f.write((json.dumps(obj) + "\n").encode()); f.flush()
    line = f.readline(); s.close()
    return json.loads(line)

def cmd(command, **params):
    return send({"method": "command", "params": {"command": command, "params": params}})

def ok(res):
    if not res.get("ok"):
        raise RuntimeError(res.get("error", res))
    return res["result"]

def oid(res):
    return ok(res)["id"]

# ------------------------------------------------------------------ painting
def poly(pts):
    d = "M " + " L ".join("%.2f %.2f" % (x, y) for x, y in pts) + " Z"
    return oid(cmd("path.create", d=d))

def shape(pts, fill=None, stroke=None, w=2.0, cap="round"):
    i = poly(pts)
    ok(cmd("paint.setFill", ids=[i], color=fill) if fill else cmd("paint.setFill", ids=[i], none=True))
    if stroke:
        ok(cmd("paint.setStroke", ids=[i], color=stroke))
        ok(cmd("stroke.set", ids=[i], weight=w, cap=cap, join="round"))
    else:
        ok(cmd("paint.setStroke", ids=[i], none=True))
    return i

def stroke_path(pts, c, w, cap="round"):
    """Open stroke, no fill."""
    d = "M " + " L ".join("%.2f %.2f" % (x, y) for x, y in pts)
    i = oid(cmd("path.create", d=d))
    ok(cmd("paint.setFill", ids=[i], none=True))
    ok(cmd("paint.setStroke", ids=[i], color=c))
    ok(cmd("stroke.set", ids=[i], weight=w, cap=cap, join="round"))
    return i

def disc(cx, cy, r, c):
    return shape_ellipse(cx, cy, r, r, c)

def shape_ellipse(cx, cy, rx, ry, c):
    i = oid(cmd("shape.ellipse", x=cx - rx, y=cy - ry, width=2 * rx, height=2 * ry))
    if c:
        ok(cmd("paint.setFill", ids=[i], color=c))
    else:
        ok(cmd("paint.setFill", ids=[i], none=True))
    ok(cmd("paint.setStroke", ids=[i], none=True))
    return i

def blur(i, r):
    ok(cmd("effect.apply", ids=[i], effect="blur.gaussian", params={"radius": r})); return i

# ----------------------------------------------------------------- randomness
import random
rnd = random.Random(4021)
RS = random.Random(31)

def jit(v, d):
    return v + rnd.uniform(-d, d)

def arc(r, a0, a1, n=64):
    return [(CX + r * math.cos(math.radians(a0 + (a1 - a0) * k / n)),
             CY + r * math.sin(math.radians(a0 + (a1 - a0) * k / n))) for k in range(n + 1)]

# ---------------------------------------------------------------- primitives
def smooth(pts, steps=18):
    """Catmull-Rom through the control points: a clean centreline for ribbons."""
    P = [pts[0]] + list(pts) + [pts[-1]]
    out = []
    for i in range(len(P) - 3):
        p0, p1, p2, p3 = P[i], P[i + 1], P[i + 2], P[i + 3]
        for k in range(steps):
            t = k / steps
            t2, t3 = t * t, t * t * t
            x = 0.5 * (2 * p1[0] + (-p0[0] + p2[0]) * t +
                       (2 * p0[0] - 5 * p1[0] + 4 * p2[0] - p3[0]) * t2 +
                       (-p0[0] + 3 * p1[0] - 3 * p2[0] + p3[0]) * t3)
            y = 0.5 * (2 * p1[1] + (-p0[1] + p2[1]) * t +
                       (2 * p0[1] - 5 * p1[1] + 4 * p2[1] - p3[1]) * t2 +
                       (-p0[1] + 3 * p1[1] - 3 * p2[1] + p3[1]) * t3)
            out.append((x, y))
    out.append(pts[-1])
    return out

def ribbon(pts, half, taper=None, c=None, stroke=None, sw=1.4):
    """Turn a centreline into a closed tapered band (ink stroke that varies)."""
    left, right = [], []
    n = len(pts)
    for i, (x, y) in enumerate(pts):
        x0, y0 = pts[max(0, i - 1)]; x1, y1 = pts[min(n - 1, i + 1)]
        dx, dy = x1 - x0, y1 - y0
        L = math.hypot(dx, dy) or 1.0
        ux, uy = -dy / L, dx / L
        t = i / max(1, n - 1)
        w = half * (taper(t) if taper else 1.0)
        left.append((x + ux * w, y + uy * w))
        right.append((x - ux * w, y - uy * w))
    return shape(left + right[::-1], fill=c, stroke=stroke, w=sw)

def drip(x, y, length, w0, c=BLOOD, c2=None, seed=None):
    """A hanging bead of blood: rounded head, tapering tail."""
    pts = [(x, y)]
    n = 10
    for k in range(1, n + 1):
        t = k / n
        pts.append((x + math.sin(t * 3.1 + (seed or 0)) * 1.6, y - length * t))
    ribbon(pts, w0, taper=lambda t: (1 - t) ** 0.85 + 0.06, c=c)
    disc(x, y, w0 * 1.05, c)
    if c2:
        disc(x - w0 * 0.3, y - w0 * 0.25, w0 * 0.42, c2)

def fleck(x, y, r, c=BLOOD_D):
    m = rnd.randint(4, 7)
    pts = []
    for k in range(m):
        a = 2 * math.pi * k / m + jit(0, 0.4)
        rr = r * jit(1.0, 0.45)
        pts.append((x + rr * math.cos(a), y + rr * math.sin(a)))
    shape(pts, fill=c)

def splatter(x, y, spread, n, rmax):
    for _ in range(n):
        a = rnd.uniform(0, 2 * math.pi)
        d = spread * rnd.uniform(0.25, 1.0) ** 0.6
        fleck(x + d * math.cos(a), y + d * math.sin(a) * 0.9, rmax * rnd.uniform(0.25, 1.0))

# ---------------------------------------------------------------------- drawing
class Path:
    """Bezier path builder: every point goes through a transform first."""
    def __init__(self, T):
        self.T = T
        self.segs = []

    def _p(self, x, y):
        X, Y = self.T(x, y)
        return "%.2f %.2f" % (X, Y)

    def M(self, x, y):
        self.segs.append("M " + self._p(x, y)); return self

    def L(self, x, y):
        self.segs.append("L " + self._p(x, y)); return self

    def Q(self, x1, y1, x2, y2):
        self.segs.append("Q " + self._p(x1, y1) + " " + self._p(x2, y2))
        return self

    def C(self, x1, y1, x2, y2, x3, y3):
        self.segs.append("C " + self._p(x1, y1) + " " + self._p(x2, y2) + " " + self._p(x3, y3))
        return self

    def Z(self):
        self.segs.append("Z"); return self

    def d(self):
        return " ".join(self.segs)

def draw(d, fill=None, stroke=None, w=1.0, join="miter", cap="butt"):
    i = oid(cmd("path.create", d=d))
    ok(cmd("paint.setFill", ids=[i], color=fill) if fill else cmd("paint.setFill", ids=[i], none=True))
    if stroke:
        ok(cmd("paint.setStroke", ids=[i], color=stroke))
        ok(cmd("stroke.set", ids=[i], weight=w, cap=cap, join=join))
    else:
        ok(cmd("paint.setStroke", ids=[i], none=True))
    return i

def ell(cx, cy, r, fill=None, stroke=None, w=1.0, ry=None):
    res = ok(cmd("shape.ellipse", x=cx - r, y=cy - (ry or r), width=2 * r, height=2 * (ry or r)))
    i = res["id"]
    ok(cmd("paint.setFill", ids=[i], color=fill) if fill else cmd("paint.setFill", ids=[i], none=True))
    if stroke:
        ok(cmd("paint.setStroke", ids=[i], color=stroke))
        ok(cmd("stroke.set", ids=[i], weight=w, cap="round", join="round"))
    else:
        ok(cmd("paint.setStroke", ids=[i], none=True))
    return i

def arc_pts(cx, cy, r, a0, a1, n=96):
    return [(cx + r * math.cos(math.radians(a0 + (a1 - a0) * k / n)),
             cy + r * math.sin(math.radians(a0 + (a1 - a0) * k / n))) for k in range(n + 1)]

def arc_d(cx, cy, r, a0, a1):
    """A circular arc as a chain of quarter-ish cubics (max 20 degrees each)."""
    P = Path(lambda x, y: (x, y))
    steps = max(1, int(abs(a1 - a0) / 20.0) + 1)
    da = (a1 - a0) / steps
    k = 4.0 / 3.0 * math.tan(math.radians(da) / 4.0)
    a = a0
    P.M(cx + r * math.cos(math.radians(a)), cy + r * math.sin(math.radians(a)))
    for _ in range(steps):
        b = a + da
        x0, y0 = cx + r * math.cos(math.radians(a)), cy + r * math.sin(math.radians(a))
        x1, y1 = cx + r * math.cos(math.radians(b)), cy + r * math.sin(math.radians(b))
        P.C(x0 - k * r * math.sin(math.radians(a)), y0 + k * r * math.cos(math.radians(a)),
            x1 + k * r * math.sin(math.radians(b)), y1 - k * r * math.cos(math.radians(b)),
            x1, y1)
        a = b
    return P.d()

def circle_d(cx, cy, r):
    return arc_d(cx, cy, r, 0, 360) + " Z"
# ----------------------------------------------------------------------- parts
def field():
    """Transparent ground: nothing is painted behind the mark."""

# Character sigils engraved into the band flanking each spoke's rivet (mirrored pair per weapon, ~1.3x scale)
def sigil_strokes(w_idx, q):
    strokes = []
    def s_path(pts, col=ENGRAVE, w=1.6, closed=False):
        P = Path(lambda x, y: (x, y))
        P.M(*q(*pts[0]))
        for u, s in pts[1:]:
            P.L(*q(u, s))
        if closed:
            P.Z()
        strokes.append((pts, col, w, closed, P.d()))

    def s_bez(p0, p1, p2, p3, col=ENGRAVE, w=1.6, n=14):
        s_path(bez_pts(p0, p1, p2, p3, n), col=col, w=w)

    if w_idx == 0:
        # Trang Lanh (Moon Blade): tall flame/plume spike with curling base flicks
        s_bez((-10.5, 0.0), (-5.0, -4.5), (4.0, 3.2), (12.8, 0.0), w=1.7)
        s_bez((-8.0, 0.0), (-1.2, 4.8), (5.8, -3.2), (12.8, 0.0), w=1.4)
        for sgn in (-1.0, 1.0):
            s_bez((-9.2, 1.6 * sgn), (-12.0, 7.0 * sgn), (-7.5, 10.5 * sgn), (-4.2, 6.8 * sgn), col=ENGRAVE_D, w=1.35)
            s_path([(-11.4, 0.0), (-12.5, 3.2 * sgn)], col=ENGRAVE_D, w=1.2)
    elif w_idx == 1:
        # Albert (Saber): clean symmetric arched crown/scroll over a small central ring
        for sgn in (-1.0, 1.0):
            s_bez((-5.5, 11.5 * sgn), (3.5, 10.0 * sgn), (8.5, 3.8 * sgn), (12.2, 0.0), w=1.65)
            s_bez((-5.5, 11.5 * sgn), (-9.2, 11.0 * sgn), (-8.5, 6.2 * sgn), (-5.2, 6.8 * sgn), col=ENGRAVE_D, w=1.35)
            s_path([(3.2, 6.8 * sgn), (9.2, 7.5 * sgn)], col=ENGRAVE_D, w=1.25)
        ring_pts = [(-3.0 + 3.4 * math.cos(2 * math.pi * i / 18), 3.4 * math.sin(2 * math.pi * i / 18)) for i in range(18)]
        s_path(ring_pts, w=1.45, closed=True)
    elif w_idx == 2:
        # Bloodhand Jan (Axe): vertical serpentine figure-8 knot with small crest
        s_bez((-10.8, 0.0), (-10.8, -8.2), (-2.5, -8.2), (0.0, 0.0), w=1.65)
        s_bez((0.0, 0.0), (2.5, 7.8), (9.6, 7.2), (9.6, 0.0), w=1.65)
        s_bez((9.6, 0.0), (9.6, -7.2), (2.5, -7.8), (0.0, 0.0), w=1.45)
        s_bez((0.0, 0.0), (-2.5, 8.2), (-10.8, 8.2), (-10.8, 0.0), w=1.45)
        s_path([(9.2, -4.5), (12.8, 0.0), (9.2, 4.5)], col=ENGRAVE_D, w=1.3)
        s_path([(9.6, 0.0), (13.4, 0.0)], col=ENGRAVE_D, w=1.3)
    elif w_idx == 3:
        # Sniper Layla (Katars): clean symmetric wings with horns and central drop
        for sgn in (-1.0, 1.0):
            s_bez((1.5, 2.8 * sgn), (8.5, 8.0 * sgn), (7.5, 13.5 * sgn), (-2.5, 12.2 * sgn), w=1.65)
            s_bez((-2.5, 12.2 * sgn), (-5.5, 8.5 * sgn), (-3.5, 5.5 * sgn), (-5.8, 3.0 * sgn), col=ENGRAVE_D, w=1.35)
            s_path([(3.0, 2.0 * sgn), (12.2, 4.2 * sgn)], w=1.5)
        s_bez((-10.8, 0.0), (-8.2, -4.2), (-3.0, -3.2), (1.0, 0.0), w=1.55)
        s_bez((-10.8, 0.0), (-8.2, 4.2), (-3.0, 3.2), (1.0, 0.0), w=1.55)
    elif w_idx == 4:
        # Zork (Speargun/Harpoon): ringed emblem with crescent horns and tall finial
        ring_pts = [(-3.2 + 5.0 * math.cos(2 * math.pi * i / 20), 5.0 * math.sin(2 * math.pi * i / 20)) for i in range(20)]
        s_path(ring_pts, w=1.6, closed=True)
        s_bez((7.2, -10.6), (-2.5, -9.2), (-2.5, 9.2), (7.2, 10.6), w=1.65)
        s_path([(1.8, 0.0), (13.4, 0.0)], w=1.65)
        s_path([(8.6, -4.2), (8.6, 4.2)], col=ENGRAVE_D, w=1.35)
    elif w_idx == 5:
        # Senator Samir Patres (Rapier): eight-pointed interlaced star
        for rot in (0.0, math.pi / 4.0):
            pts = []
            for j in range(8):
                a_s = rot + j * math.pi / 4.0
                rr = 12.4 if j % 2 == 0 else 5.0
                pts.append((rr * math.cos(a_s), rr * math.sin(a_s)))
            s_path(pts, w=1.45, closed=True)
        ring_pts = [(3.0 * math.cos(2 * math.pi * i / 16), 3.0 * math.sin(2 * math.pi * i / 16)) for i in range(16)]
        s_path(ring_pts, col=ENGRAVE_D, w=1.2, closed=True)
    elif w_idx == 6:
        # Scythe of Nikke: broken hourglass
        s_path([(11.6, -8.2), (11.6, 8.2), (2.2, 2.0), (2.2, -2.0)], w=1.6, closed=True)
        s_path([(-11.6, -8.2), (-11.6, 8.2), (-2.2, 2.0), (-2.2, -2.0)], w=1.6, closed=True)
        s_path([(-1.2, -7.0), (1.0, -2.0), (-1.0, 2.2), (1.4, 7.0)], col=ENGRAVE_D, w=1.35)
    else:
        # Goldblood Stake: a drop inside a crown
        s_path([(-8.2, -9.6), (7.0, -10.8), (2.0, -5.0), (10.8, 0.0), (2.0, 5.0), (7.0, 10.8), (-8.2, 9.6)], w=1.6, closed=True)
        s_bez((-5.8, 0.0), (-3.8, -4.0), (0.6, -3.0), (3.8, 0.0), col=ENGRAVE_D, w=1.4)
        s_bez((-5.8, 0.0), (-3.8, 4.0), (0.6, 3.0), (3.8, 0.0), col=ENGRAVE_D, w=1.4)
    return strokes


def band():
    # the band is an annulus: outer circle minus the inner one (opposite winding)
    ring_d = circle_d(CX, CY, R_BAND) + " " + arc_d(CX, CY, R_FIELD, 360, 0) + " Z"
    ri = oid(cmd("path.create", d=ring_d))
    ok(cmd("paint.setFill", ids=[ri], color=IRON))
    ok(cmd("paint.setStroke", ids=[ri], none=True))
    # fine radial hatching: band edge to outer outline, one weight, one step, half a step
    # off the sword axes; it sits under the ring lines and the chevrons
    for k in range(96):
        a = math.radians(1.875 + 3.75 * k)
        P = Path(lambda x, y: (x, y))
        P.M(CX + R_FIELD * math.cos(a), CY + R_FIELD * math.sin(a)).L(CX + 399 * math.cos(a), CY + 399 * math.sin(a))
        draw(P.d(), stroke=IRON_HI, w=0.8, cap="butt")
    for k in range(24):
        if k % 3 == 1:
            continue
        a = math.radians(15.0 * k + 7.5)
        ux, uy = math.cos(a), math.sin(a)
        rx, ry = -uy, ux
        side = -1.0 if (k % 3 == 2) else 1.0
        w_idx = (((k + 1) // 3) + 2) % 8
        def q(u, s, ux=ux, uy=uy, rx=rx, ry=ry, side=side):
            r = 382.0 + u * 0.88
            return (CX + ux * r + rx * (s * side), CY + uy * r + ry * (s * side))
        for _, col, w, _, d_str in sigil_strokes(w_idx, q):
            draw(d_str, stroke=col, w=w, join="round", cap="round")
    for r, w in ((399.0, 1.5), (365.0, 1.5)):
        draw(circle_d(CX, CY, r), stroke=ENGRAVE, w=w)
    sigil_gaps = [(15.0 * ks + 7.5 - 2.6, 15.0 * ks + 7.5 + 2.6) for ks in range(24) if ks % 3 != 1]
    for r_thin in (376.333, 387.667):
        for gi in range(len(sigil_gaps)):
            a_start = sigil_gaps[gi][1]
            a_end = sigil_gaps[(gi + 1) % len(sigil_gaps)][0]
            if a_end <= a_start:
                a_end += 360.0
            draw(arc_d(CX, CY, r_thin, a_start, a_end), stroke=ENGRAVE, w=0.85, cap="butt")
    R_pit = random.Random(4021)
    pits_dark, pits_hi = [], []
    for _ in range(220):
        ang = math.radians(R_pit.uniform(0, 360))
        rr = R_pit.uniform(361.5, 402.0)
        sz = R_pit.uniform(0.6, 1.6)
        (pits_dark if R_pit.random() < 0.72 else pits_hi).append((CX + rr * math.cos(ang), CY + rr * math.sin(ang), sz, sz * 0.8))
    blobpath(pits_dark, FIELD)
    blobpath(pits_hi, IRON_HI)
    stip_dark, stip_mid, stip_hi = [], [], []
    for _ in range(900):
        ang = math.radians(R_pit.uniform(0, 360))
        rr = R_pit.uniform(361.0, 402.5)
        sz = R_pit.uniform(0.35, 0.80)
        p = R_pit.random()
        (stip_dark if p < 0.45 else (stip_mid if p < 0.80 else stip_hi)).append(
            (CX + rr * math.cos(ang), CY + rr * math.sin(ang), sz, sz * 0.78))
    blobpath(stip_dark, FIELD)
    blobpath(stip_mid, ENGRAVE_D)
    blobpath(stip_hi, IRON_HI)
    # Full 360-deg concentric inner grooves only (no partial arcs)

    # studs between the swords (top-left lit highlight)
    for k in range(N):
        a = math.radians(-90 + 45 * k + 22.5)
        x, y = CX + 382.5 * math.cos(a), CY + 382.5 * math.sin(a)
        ell(x, y, 6.4, fill=ENGRAVE, stroke=IRON, w=1.2)
        ell(x - 1.2, y - 1.2, 2.4, fill=STEEL_HI)
        ell(x, y, 2.4, fill=IRON)

def jit_arc(r):
    return 40 + (r * 7) % 53

def hexc(c):
    return (int(c[1:3], 16), int(c[3:5], 16), int(c[5:7], 16))

def mix(c1, c2, t):
    a, b = hexc(c1), hexc(c2)
    return "#%02x%02x%02x" % tuple(int(round(a[k] + (b[k] - a[k]) * t)) for k in range(3))

def moon():
    """A lit sphere with a pitted face - limb light on one side, no rings."""
    RM = random.Random(90210)

    # fake sphere: stacked discs, each smaller and darker, nudged toward the shadow
    N_LAY = 18
    for i in range(N_LAY):
        f = i / (N_LAY - 1)
        r = MOON_R * (1.0 - 0.985 * f)
        dx, dy = -7.0 * f, -5.0 * f
        col = mix("#4a0f0c", "#160304", f ** 0.85)
        ell(CX + dx, CY + dy, r, fill=col)
    # rim stroke: one unbroken circle; the runs are drawn over it, so it cannot show through
    stroke_path(arc(MOON_R - 1, 0.0, 360.0, 360), "#6a1712", 2.0, cap="butt")

    def clamp_in(pt, rmax):
        dx, dy = pt[0] - CX, pt[1] - CY
        d = math.hypot(dx, dy)
        if d > rmax:
            k = rmax / d
            return (CX + dx * k, CY + dy * k)
        return pt

    # maria: broad, barely darker, soft-edged
    for _ in range(6):
        a = RM.uniform(0, 2 * math.pi)
        d = MOON_R * RM.uniform(0.12, 0.70)
        mx, my = CX + d * math.cos(a), CY + d * math.sin(a)
        rad = MOON_R * RM.uniform(0.16, 0.34)
        pts = []
        n = 20
        for k in range(n):
            th = 2 * math.pi * k / n
            rr = rad * (1 + 0.22 * math.sin(3 * th + RM.uniform(0, 6)) +
                        0.10 * math.sin(5 * th + RM.uniform(0, 6)))
            pts.append(clamp_in((mx + rr * math.cos(th), my + rr * math.sin(th) * 0.9), MOON_R - 4))
        shape(pts, fill="#210506")

    # craters: flat, low contrast, a lit crescent on one side only
    for _ in range(16):
        a = RM.uniform(0, 2 * math.pi)
        d = MOON_R * RM.uniform(0.08, 0.82)
        x, y = CX + d * math.cos(a), CY + d * math.sin(a)
        r = RM.uniform(4.0, 15.0) * (1.0 - 0.4 * d / MOON_R)
        ell(x, y, r, ry=r * 0.95, fill="#1b0405")
        draw(arc_d(x, y, r * 0.86, 195, 340), stroke="#571710", w=max(0.8, r * 0.10))
        draw(arc_d(x, y, r * 0.86, 15, 160), stroke="#140203", w=max(0.7, r * 0.08))

    # a couple of long rilles
    for _ in range(3):
        a = RM.uniform(0, 2 * math.pi)
        r = MOON_R * RM.uniform(0.2, 0.45)
        pts = []
        while r < MOON_R * 0.93:
            pts.append((CX + r * math.cos(a), CY + r * math.sin(a)))
            a += RM.uniform(-0.2, 0.2)
            r += RM.uniform(10, 18)
        stroke_path(pts, "#150304", RM.uniform(0.9, 1.5), cap="round")

    # dust
    parts = []
    for _ in range(200):
        a = RM.uniform(0, 2 * math.pi)
        d = (MOON_R - 4) * math.sqrt(RM.uniform(0, 1))
        x, y = CX + d * math.cos(a), CY + d * math.sin(a)
        r = RM.uniform(0.5, 1.6)
        parts.append("M %.2f %.2f L %.2f %.2f L %.2f %.2f L %.2f %.2f Z" % (
            x - r, y, x, y - r, x + r, y, x, y + r))
    i = oid(cmd("path.create", d=" ".join(parts)))
    ok(cmd("paint.setFill", ids=[i], color="#3a0d09"))
    ok(cmd("paint.setStroke", ids=[i], none=True))

    # Fine stipple grain across the moon face (shadow-biased dark vs lit-biased highlight)
    m_dark, m_mid, m_hi = [], [], []
    for _ in range(750):
        a = RM.uniform(0, 2 * math.pi)
        d = (MOON_R - 3.5) * math.sqrt(RM.uniform(0, 1))
        x, y = CX + d * math.cos(a), CY + d * math.sin(a)
        sz = RM.uniform(0.45, 1.00)
        lit = (-math.cos(a) - math.sin(a)) * 0.5
        if RM.random() < 0.42 - 0.18 * lit:
            m_dark.append((x, y, sz, sz * 0.85))
        elif RM.random() < 0.72:
            m_mid.append((x, y, sz * 0.9, sz * 0.78))
        else:
            m_hi.append((x, y, sz * 0.8, sz * 0.72))
    blobpath(m_dark, "#180405")
    blobpath(m_mid, "#2e0908")
    blobpath(m_hi, "#571710")

def wound():
    """A sword-cut across the moon: a long parted gash, not a hole."""
    RW = random.Random(4711)
    ax, ay = 0.30, 0.954          # direction of the cut (down and slightly right)
    nx, ny = -ay, ax              # normal across it
    L = 92.0
    N = 34

    def edge(t, side, widen=1.0):
        w = 23.0 * (1.0 - abs(t) ** 1.7) ** 0.62 * (0.78 + 0.42 * math.sin(3.1 * t + 0.6)) * widen
        w += RW.uniform(-2.2, 2.2) if abs(t) < 0.94 else 0.0
        w = max(0.6, w)
        cx_ = CX + ax * L * t
        cy_ = CY + ay * L * t
        return (cx_ + nx * w * side, cy_ + ny * w * side)

    ts = [-1 + 2 * i / N for i in range(N + 1)]
    upper = [edge(t, 1) for t in ts]
    lower = [edge(t, -1) for t in ts]

    # the skin splits: a thin torn halo just outside the cut
    halo_u = [edge(t, 1, 1.30) for t in ts]
    halo_l = [edge(t, -1, 1.30) for t in ts]
    shape(halo_u + halo_l[::-1], fill="#3a0c08")

    # the parted gash itself
    shape(upper + lower[::-1], fill="#1a0303")
    # deeper still in the middle
    mid_u = [edge(t * 0.82, 1, 0.55) for t in ts]
    mid_l = [edge(t * 0.82, -1, 0.55) for t in ts]
    shape(mid_u + mid_l[::-1], fill="#0c0202")

    # a few torn strands, unevenly placed - not a ladder
    for t, off in ((-0.34, 3.0), (0.08, -4.0)):
        a_ = edge(t, 1, 0.9)
        b_ = edge(t + RW.uniform(-0.10, 0.10), -1, 0.9)
        m_ = ((a_[0] + b_[0]) / 2 + RW.uniform(-6, 6), (a_[1] + b_[1]) / 2 + RW.uniform(-6, 6))
        stroke_path([a_, m_, b_], "#5e241a", RW.uniform(0.9, 1.4), cap="round")
    for k in range(5):   # short nicks of tissue instead of full bridges
        t = RW.uniform(-0.7, 0.7)
        side = RW.choice((1, -1))
        p0 = edge(t, side, 0.55)
        p1 = edge(t + RW.uniform(0.03, 0.10), side, 0.95)
        stroke_path([p0, p1], "#4a1a13", RW.uniform(0.8, 1.3), cap="round")

    # torn flaps of skin along the edges
    for k in range(8):
        t = RW.uniform(-0.85, 0.85)
        side = RW.choice((1, -1))
        p0 = edge(t, side, 0.95)
        p1 = edge(t, side, 1.35)
        p2 = edge(t + RW.uniform(0.04, 0.12), side, 1.05)
        shape([p0, p1, p2], fill="#4c110c")

    # a wet lip: bright on the light side, dark on the other
    stroke_path(upper, "#8a2f20", 1.3, cap="round")
    stroke_path(lower, "#2a0706", 2.0, cap="round")

    # inner wall catching a little light, so the gash has depth
    stroke_path([edge(t, 1, 0.62) for t in ts[6:-6]], "#3a0d09", 1.2, cap="round")
    stroke_path([edge(t, -1, 0.58) for t in ts[8:-8]], "#2a0706", 1.0, cap="round")

    # blood standing in the lower part of the cut: a simple body with a wet surface
    k0, k1 = 12, N - 2
    surf, low = [], []
    for i in range(k0, k1 + 1):
        f = 0.26 + 0.10 * math.sin(i * 0.7 + 1.0)
        u, l = upper[i], lower[i]
        surf.append((l[0] + (u[0] - l[0]) * f, l[1] + (u[1] - l[1]) * f))
        low.append(l)
    # a liquid surface is level: interpolate across the cut instead of following the lips
    y0, y1 = surf[0][1], surf[-1][1]
    surf_s = [(x, y0 + (y1 - y0) * (i / (len(surf) - 1)))
              for i, (x, y) in enumerate(surf)]
    shape(smooth(low, 6) + surf_s[::-1], fill="#260404")
    # the moon's rim caught in the standing blood: a muted band under the surface
    refl = [(x, y + 4.0) for x, y in surf_s]
    shape(surf_s + refl[::-1], fill="#4a1411")
    # sharp specular along the liquid surface
    stroke_path(surf_s[8:-8], "#a2443a", 0.9, cap="butt")
    # it runs out of the bottom of the cut
    bx, by = low[-1]
    shape([(bx - 3.0, by - 6), (bx + 3.0, by - 6), (bx + 2.2, by + 7), (bx - 2.2, by + 7)],
          fill="#260404")

def frame(a_deg):
    """Local -> world for one sword: guard sits at R_GUARD, blade runs inward."""
    a = math.radians(a_deg)
    ux, uy = math.cos(a), math.sin(a)
    rx, ry = -uy, ux
    def T(x, y):
        return (CX + ux * (R_GUARD + y) + rx * x, CY + uy * (R_GUARD + y) + ry * x)
    return T

def bez_pts(p0, p1, p2, p3, n=18):
    out = []
    for i in range(n + 1):
        u = i / n
        a, b, c, d = (1 - u) ** 3, 3 * (1 - u) ** 2 * u, 3 * (1 - u) * u * u, u ** 3
        out.append((a * p0[0] + b * p1[0] + c * p2[0] + d * p3[0],
                    a * p0[1] + b * p1[1] + c * p2[1] + d * p3[1]))
    return out


def persp(x, y):
    """Slight perspective taper: wider at viewer/ring end (y>=0), narrower at moon entry (y=-L)."""
    s = 1.10 - 0.18 * max(0.0, min(1.0, -y / BLADE_L))
    return (x * s, y)


def weapon_outline(k):
    """Exact perspective-tapered (left_pts, right_pts) from base to tip for weapon k."""
    w, L = BLADE_W, BLADE_L
    if k == 0:
        lp = [(-w * 0.95, 0.0), (-w * 0.95, -L * 0.28)] + bez_pts(
            (-w * 0.95, -L * 0.28), (-w * 2.5, -L * 0.44), (-w * 2.3, -L * 0.72), (0.0, -L), 24)[1:]
        rp = [(w * 0.95, 0.0), (w * 0.95, -L * 0.28)] + bez_pts(
            (w * 0.95, -L * 0.28), (w * 1.5, -L * 0.44), (w * 1.4, -L * 0.72), (0.0, -L), 24)[1:]
    elif k == 1:
        lp = bez_pts((-w * 0.9, 0.0), (-w * 0.7, -L * 0.35), (-w * 1.55, -L * 0.68), (-w * 0.30, -L), 28)
        rp = bez_pts((w * 0.9, 0.0), (w * 1.15, -L * 0.38), (w * 0.95, -L * 0.72), (-w * 0.30, -L), 28)
    elif k == 2:
        lp = [(-7.6, -L * 0.66), (0.0, -L)]
        rp = [(8.0, -L * 0.68), (0.0, -L)]
    elif k == 3:
        lp = [(-24.0, -32.0), (-16.0, -L * 0.50)] + bez_pts(
            (-16.0, -L * 0.50), (-11.0, -L * 0.74), (-5.0, -L * 0.90), (0.0, -L), 18)[1:]
        rp = [(24.0, -32.0), (16.0, -L * 0.50)] + bez_pts(
            (16.0, -L * 0.50), (11.0, -L * 0.74), (5.0, -L * 0.90), (0.0, -L), 18)[1:]
    elif k == 4:
        lp = [(-9.0, -L * 0.66), (0.0, -L)]
        rp = [(9.0, -L * 0.66), (0.0, -L)]
    elif k == 5:
        lp = [(-10.5, 0.0), (-8.0, -L * 0.56), (0.0, -L)]
        rp = [(10.5, 0.0), (8.0, -L * 0.56), (0.0, -L)]
    elif k == 6:
        # Scythe snath point entering moon (r=126); sweeping reaper blade is drawn in white gap
        lp = [(-7.2, -L * 0.66), (0.0, -L)]
        rp = [(7.2, -L * 0.66), (0.0, -L)]
    else:
        lp = [(-10.5, -L * 0.66), (-6.5, -L * 0.80), (-3.5, -L * 0.88), (0.0, -L)]
        rp = [(10.5, -L * 0.66), (7.0, -L * 0.78), (3.0, -L * 0.90), (0.0, -L)]
    return [persp(x, y) for x, y in lp], [persp(x, y) for x, y in rp]


def scythe_blade_outline():
    """Long curved scythe blade fixed at collar (y=-126) sweeping down/out into white gap (>=60% gap), point outermost."""
    # In frame(180), -x is DOWN in world space, +y is OUTWARD toward ring.
    # Outer spine (lp_b): from collar (-6, -130) sweeping down-out to outermost point (-66, -18)
    # Inner cutting edge (rp_b): from collar (-6, -110) sweeping concave to outermost point (-66, -18)
    lp_b = bez_pts((-6.0, -132.0), (-36.0, -128.0), (-62.0, -82.0), (-66.0, -16.0), 24)
    rp_b = bez_pts((-6.0, -112.0), (-28.0, -104.0), (-48.0, -68.0), (-66.0, -16.0), 24)
    return [persp(x, y) for x, y in lp_b], [persp(x, y) for x, y in rp_b]


def weapon_shadow(a_deg, k):
    """Removed hard-edged cast shadow parallelograms on moon and ring band."""
    return

def weapon_puncture(a_deg, k):
    """Ragged dark cross-section slit where each tip disappears into the moon, with blood welling at the edges."""
    T = frame(a_deg)
    lp, rp = weapon_outline(k)
    # Cross-section width at the tip entry (~4 units back from tip)
    tx_l, ty_l = lp[-2] if len(lp) >= 2 else (-5.0, -BLADE_L + 6.0)
    tx_r, ty_r = rp[-2] if len(rp) >= 2 else (5.0, -BLADE_L + 6.0)
    hw = max(5.5, min(10.0, abs(tx_r - tx_l) * 0.85 + 3.0))
    yt = -BLADE_L + 1.0
    # Ragged slit mouth shaped like the blade cross-section (nothing round, nothing past the tip)
    slit = [
        T(-hw, yt + 1.2), T(-hw * 0.55, yt - 0.6), T(0.0, yt - 1.0),
        T(hw * 0.55, yt - 0.5), T(hw, yt + 1.2),
        T(hw * 0.60, yt + 3.4), T(0.0, yt + 4.2), T(-hw * 0.60, yt + 3.4),
    ]
    well = [
        T(-hw - 1.6, yt + 1.8), T(-hw * 0.55, yt - 0.8), T(0.0, yt - 1.2),
        T(hw * 0.55, yt - 0.8), T(hw + 1.6, yt + 1.8),
        T(hw * 0.70, yt + 5.2), T(0.0, yt + 6.0), T(-hw * 0.70, yt + 5.2),
    ]
    shape(well, fill=BLOOD_D)
    shape(slit, fill=BLOOD_BLACK)


def weapon_haft(a_deg, k):
    """Grip/haft and rim rivet with recessed grime and top-left highlight."""
    T = frame(a_deg)
    is_wood = k in (2, 4, 6, 7)
    fill_g = WOOD if is_wood else IRON_HI
    wrap_c = GOLD_D if k == 7 else (GOLD if k == 1 else ENGRAVE)
    P = Path(T)
    if k == 3:
        for sx in (-20.0, 20.0):
            draw(Path(T).M(*persp(sx - 4.0, -32)).L(*persp(sx + 4.0, -32)).L(*persp(sx + 3.8, 46)).L(*persp(sx - 3.8, 46)).Z().d(),
                 fill=STEEL_D, stroke=IRON, w=1.3, join="round")
        for ry in (6.0, 26.0):
            draw(Path(T).M(*persp(-16.5, ry)).L(*persp(16.5, ry)).d(), stroke=IRON, w=6.8, cap="butt")
            draw(Path(T).M(*persp(-16.5, ry)).L(*persp(16.5, ry)).d(), stroke=STEEL, w=4.0, cap="butt")
        for sx in (-20.0, 20.0):
            draw(Path(T).M(*persp(sx, 44)).C(*persp(sx * 0.9, 56), *persp(sx * 0.35, 62), 0, 64.5).d(), stroke=IRON, w=6.4, cap="round")
            draw(Path(T).M(*persp(sx, 44)).C(*persp(sx * 0.9, 56), *persp(sx * 0.35, 62), 0, 64.5).d(), stroke=IRON_HI, w=4.0, cap="round")
    elif k == 7:
        P.M(*persp(-12.5, 0)).L(-9.0, 64.5).L(9.0, 64.5).L(*persp(12.5, 0)).Z()
        draw(P.d(), fill=WOOD, stroke=IRON, w=1.3, join="round")
        draw(Path(T).M(0, 0).L(0, 64.5).L(9.0, 64.5).L(*persp(12.5, 0)).Z().d(), fill=WOOD_D)
        for gx in (-5.0, 4.5):
            tapered_band([T(*persp(gx, 4)), T(*persp(gx * 0.8, 56))], 0.55, 0.35, WOOD_D)
        for gy in (16, 40):
            draw(Path(T).M(*persp(-11.5, gy - 2)).L(*persp(11.5, gy + 2)).d(), stroke=GOLD, w=3.8, cap="butt")
            draw(Path(T).M(*persp(-11.5, gy + 1)).L(*persp(11.5, gy + 5)).d(), stroke=GOLD_D, w=1.2, cap="butt")
    else:
        w0 = 8.4 if is_wood else 9.0
        P.M(*persp(-w0, 0)).L(-7.6, 36).L(-7.6, 64.5).L(7.6, 64.5).L(7.6, 36).L(*persp(w0, 0)).Z()
        draw(P.d(), fill=fill_g, stroke=IRON, w=1.2, join="round")
        for j in range(7):
            y = 7 + 8 * j
            hw = w0 - (w0 - 7.6) * min(y, 36.0) / 36.0
            draw(Path(T).M(*persp(-hw + 0.9, y)).L(*persp(hw - 0.9, y - 4.6)).d(), stroke=wrap_c, w=1.2)

    px, py = T(0, 64.5)
    riv_c = GOLD if k in (1, 7) else STEEL
    ell(px, py, 8.6, fill=FIELD)  # recessed grime halo around rivet
    ell(px, py, 7.6, fill=riv_c, stroke=IRON, w=1.3)
    ell(px - 1.2, py - 1.2, 2.6, fill=STEEL_HI if k not in (1, 7) else GOLD)
    ell(px, py, 2.8, fill=RUBY if k == 1 else IRON_HI)


def weapon_head(a_deg, k):
    """Etched/painted FromSoftware steel: strong value contrast, hatching on shaded side, edge nicks."""
    T = frame(a_deg)
    a_rad = math.radians(a_deg)
    rx, ry = -math.sin(a_rad), math.cos(a_rad)
    lit_left = (rx * (-0.707) + ry * (-0.707)) >= 0.0
    w, L = BLADE_W, BLADE_L
    lp, rp = weapon_outline(k)

    def blade_etched(l_pts, r_pts, nicks=True, skip_runes=False):
        """High-contrast value gradient + shaded bevel + low-contrast longitudinal hatching on shaded half only."""
        n = min(len(l_pts), len(r_pts))
        cols = [mix(STEEL, STEEL_HI, 0.25), STEEL, mix(STEEL, STEEL_D, 0.55), mix(STEEL_D, IRON, 0.35)]
        for b in range(4):
            i0 = int(b * (n - 1) / 4)
            i1 = int((b + 1) * (n - 1) / 4)
            seg_l, seg_r = l_pts[i0:i1 + 1], r_pts[i0:i1 + 1]
            if len(seg_l) >= 2 and len(seg_r) >= 2:
                shape([T(*p) for p in (seg_l + seg_r[::-1])], fill=cols[b])
        dark_side = r_pts if lit_left else l_pts
        lit_side = l_pts if lit_left else r_pts
        mid = [((l_pts[i][0] + r_pts[i][0]) * 0.5, (l_pts[i][1] + r_pts[i][1]) * 0.5) for i in range(n)]
        # Darkest near-black shaded bevel
        shape([T(*p) for p in (dark_side + mid[::-1])], fill=mix(STEEL_D, IRON, 0.72))
        # Low-contrast longitudinal hatching on shaded half only, fading toward mid/lit edge (no grid ticks, no rune overlap)
        bl_len = sum(math.hypot(mid[i][0] - mid[i - 1][0], mid[i][1] - mid[i - 1][1]) for i in range(1, n))
        nh = max(32, int(bl_len / 1.8))
        d_res = resample(dark_side, nh)
        m_res = resample(mid, nh)
        long_dark, long_mid, long_soft = [], [], []
        for frac, bucket in ((0.86, long_dark), (0.72, long_dark), (0.58, long_mid),
                             (0.44, long_mid), (0.30, long_soft), (0.16, long_soft)):
            if skip_runes and frac < 0.48:
                continue
            P_h = Path(T)
            pts_f = [(m_res[i][0] * (1.0 - frac) + d_res[i][0] * frac,
                      m_res[i][1] * (1.0 - frac) + d_res[i][1] * frac) for i in range(1, nh - 1)]
            P_h.M(*pts_f[0])
            for pt in pts_f[1:]:
                P_h.L(*pt)
            bucket.append(P_h.d())
        draw(" ".join(long_dark), stroke=mix(STEEL_D, IRON, 0.48), w=0.52, cap="butt")
        draw(" ".join(long_mid), stroke=ENGRAVE_D, w=0.42, cap="butt")
        if long_soft:
            draw(" ".join(long_soft), stroke=STEEL_D, w=0.32, cap="butt")
        # Thin bright specular + crisp rim light along the lit edge
        spec_in = [(lit_side[i][0] * 0.86 + mid[i][0] * 0.14, lit_side[i][1] * 0.86 + mid[i][1] * 0.14) for i in range(n)]
        shape([T(*p) for p in (lit_side + spec_in[::-1])], fill=STEEL_HI)
        rim_pts = [(lit_side[i][0] * 0.94 + mid[i][0] * 0.06, lit_side[i][1] * 0.94 + mid[i][1] * 0.06) for i in range(n)]
        draw(Path(T).M(*rim_pts[0]).L(*rim_pts[1]) if n == 2 else "M " + " L ".join("%.2f %.2f" % T(*p) for p in rim_pts),
             stroke=STEEL_HI, w=0.95, cap="round")
        shape([T(*p) for p in (l_pts + r_pts[::-1])], stroke=IRON, w=1.5)
        # Edge nicks + pitting
        R_p = random.Random(31 + k)
        pits = []
        for _ in range(5):
            ii = R_p.randint(2, max(2, n - 4))
            px_l = l_pts[ii][0] * 0.4 + r_pts[ii][0] * 0.6
            rr = R_p.uniform(0.7, 1.4)
            pits.append((*T(px_l, l_pts[ii][1]), rr, rr * 0.8))
        if nicks:
            for ni in (int(n * 0.28), int(n * 0.52)):
                if 1 <= ni < n - 1:
                    ep = lit_side[ni]
                    pits.append((*T(ep[0], ep[1]), 1.3, 0.9))
        blobpath(pits, IRON)

    if k == 0:
        blade_etched(lp, rp)
        ell(*T(*persp(-w * 0.22, -L * 0.48)), 6.2, fill=IRON_HI, stroke=ENGRAVE, w=1.1)
        ell(*T(*persp(w * 0.18, -L * 0.48)), 4.4, fill=STEEL)
        # Deep recess shadow under the guard
        draw(Path(T).M(*persp(-22, -20)).C(*persp(-12, -8), *persp(12, -8), *persp(22, -20)).L(*persp(18, -11)).C(*persp(10, -2), *persp(-10, -2), *persp(-18, -11)).Z().d(),
             fill=FIELD)
        G = Path(T)
        G.M(*persp(-30, -16)).C(*persp(-16, -2), *persp(16, -2), *persp(30, -16)).C(*persp(16, 6), *persp(-16, 6), *persp(-30, -16)).Z()
        draw(G.d(), fill=STEEL_D, stroke=IRON, w=1.5, join="round")

    elif k == 1:
        blade_etched(lp, rp)
        draw(Path(T).M(*persp(-w * 0.25, -L * 0.08)).C(*persp(-w * 0.45, -L * 0.38), *persp(-w * 0.58, -L * 0.62), *persp(-w * 0.22, -L * 0.72)).d(),
             stroke=IRON, w=1.4, cap="round")
        # Deep recess shadow under the saber guard
        draw(Path(T).M(*persp(-20, -19)).C(*persp(-9, -8), *persp(11, -8), *persp(22, -22)).L(*persp(18, -12)).C(*persp(10, -2), *persp(-9, -2), *persp(-17, -11)).Z().d(),
             fill=FIELD)
        G = Path(T)
        G.M(*persp(-28, -14)).C(*persp(-12, -3), *persp(14, -3), *persp(30, -18)).C(*persp(34, -4), *persp(20, 14), *persp(6, 20))
        G.C(*persp(16, 10), *persp(20, -1), 0, 3).C(*persp(-14, 3), *persp(-24, -4), *persp(-28, -14)).Z()
        draw(G.d(), fill=GOLD, stroke=IRON, w=1.4, join="round")
        ell(*T(0, -4), 5.0, fill=FIELD)
        ell(*T(0, -4), 4.2, fill=RUBY, stroke=GOLD_D, w=1.0)

    elif k == 2:
        draw(Path(T).M(*persp(-8.0, 0)).L(*persp(-7.6, -L * 0.76)).L(*persp(7.6, -L * 0.76)).L(*persp(8.0, 0)).Z().d(),
             fill=WOOD, stroke=IRON, w=1.4, join="round")
        # Thin rim light along lit wood shaft edge + recess shadow above collar
        draw(Path(T).M(*persp(-6.8, -14)).L(*persp(-6.6, -L * 0.27)).d(), stroke=mix(WOOD, STEEL_HI, 0.42), w=0.9, cap="round")
        draw(Path(T).M(*persp(-8.4, -14)).L(*persp(8.4, -14)).L(*persp(8.6, -6)).L(*persp(-8.6, -6)).Z().d(), fill=FIELD)
        A = Path(T)
        A.M(*persp(-7.6, -L * 0.28)).L(*persp(-18, -L * 0.42)).L(*persp(-16, -L * 0.60)).L(*persp(-7.6, -L * 0.66))
        A.L(0, -L)
        A.L(*persp(8.0, -L * 0.68)).C(*persp(22, -L * 0.74), *persp(38, -L * 0.78), *persp(44, -L * 0.66))
        A.C(*persp(48, -L * 0.48), *persp(42, -L * 0.28), *persp(30, -L * 0.20))
        A.C(*persp(24, -L * 0.34), *persp(14, -L * 0.36), *persp(7.6, -L * 0.28)).Z()
        draw(A.d(), fill=mix(STEEL_D, IRON, 0.35), stroke=IRON, w=1.5, join="round")
        B = Path(T)
        B.M(*persp(30, -L * 0.20)).C(*persp(42, -L * 0.28), *persp(48, -L * 0.48), *persp(44, -L * 0.66))
        B.C(*persp(39, -L * 0.56), *persp(37, -L * 0.36), *persp(26, -L * 0.26)).Z()
        draw(B.d(), fill=STEEL_HI)
        # Thin rim light along axe bit outer edge
        draw(Path(T).M(*persp(30, -L * 0.21)).C(*persp(41, -L * 0.29), *persp(46.5, -L * 0.48), *persp(43, -L * 0.65)).d(),
             stroke=STEEL_HI, w=0.9, cap="round")
        ell(*T(*persp(14, -L * 0.48)), 5.6, ry=7.2, fill=IRON, stroke=ENGRAVE_D, w=1.1)
        draw(Path(T).M(*persp(-11, -6)).L(*persp(11, -6)).L(*persp(10, 2)).L(*persp(-10, 2)).Z().d(), fill=IRON, stroke=FIELD, w=1.3)

    elif k == 3:
        blade_etched(lp, rp, skip_runes=True)
        ell(*T(*persp(0, -52)), 4.2, ry=3.0, stroke=IRON, w=1.4)
        draw(Path(T).M(*persp(0, -58)).L(*persp(0, -76)).M(*persp(-5, -66)).L(*persp(5, -66)).d(), stroke=IRON, w=1.5, cap="round")
        draw(Path(T).M(*persp(-5, -84)).L(*persp(0, -92)).L(*persp(5, -84)).M(*persp(-4, -100)).L(*persp(4, -100)).d(), stroke=IRON, w=1.4, cap="round")

    elif k == 4:
        draw(Path(T).M(*persp(-7.6, 0)).L(*persp(-7.2, -L * 0.54)).L(*persp(7.2, -L * 0.54)).L(*persp(7.6, 0)).Z().d(),
             fill=WOOD, stroke=IRON, w=1.4)
        # Recess shadow under harpoon collar & barbs
        draw(Path(T).M(*persp(-8.0, -18)).L(*persp(8.0, -18)).L(*persp(8.2, -10)).L(*persp(-8.2, -10)).Z().d(), fill=FIELD)
        H = Path(T)
        H.M(0, -L).L(*persp(-9, -L * 0.66)).L(*persp(-26, -L * 0.40)).L(*persp(-10, -L * 0.48)).L(*persp(-7.6, -L * 0.34))
        H.L(*persp(7.6, -L * 0.34)).L(*persp(10, -L * 0.48)).L(*persp(26, -L * 0.40)).L(*persp(9, -L * 0.66)).Z()
        draw(H.d(), fill=STEEL, stroke=IRON, w=1.5, join="round")
        draw(Path(T).M(0, -L).L(*persp(9, -L * 0.66)).L(*persp(26, -L * 0.40)).L(*persp(10, -L * 0.48)).L(*persp(0, -L * 0.44)).Z().d(),
             fill=mix(STEEL_D, IRON, 0.55))
        # Thin rim light along harpoon lit edge, stopping inside outline where coat starts
        draw(Path(T).M(*persp(-7.2, -L * 0.69)).L(*persp(-8.4, -L * 0.66)).L(*persp(-23.2, -L * 0.43)).d(),
             stroke=STEEL_HI, w=0.85, cap="round")
        draw(Path(T).M(*persp(-13, -10)).L(*persp(13, -10)).L(*persp(11, 2)).L(*persp(-11, 2)).Z().d(), fill=IRON, stroke=FIELD, w=1.3)

    elif k == 5:
        blade_etched(lp, rp)
        ell(*T(*persp(-12, -16)), 10.5, ry=7.5, stroke=IRON, w=8.2)
        ell(*T(*persp(-12, -16)), 10.5, ry=7.5, stroke=STEEL_D, w=4.8)
        ell(*T(*persp(12, -16)), 10.5, ry=7.5, stroke=IRON, w=8.2)
        ell(*T(*persp(12, -16)), 10.5, ry=7.5, stroke=STEEL_D, w=4.8)
        draw(Path(T).M(*persp(-32, -16)).C(*persp(-38, 10), *persp(-20, 30), -7, 40).d(), stroke=IRON, w=8.0, cap="round")
        draw(Path(T).M(*persp(-32, -16)).C(*persp(-38, 10), *persp(-20, 30), -7, 40).d(), stroke=STEEL, w=4.8, cap="round")
        # Deep recess shadow under rapier cup
        draw(Path(T).M(*persp(-18, -22)).C(*persp(-12, -9), *persp(12, -9), *persp(18, -22)).L(*persp(14, -12)).C(*persp(9, -3), *persp(-9, -3), *persp(-14, -12)).Z().d(),
             fill=FIELD)
        C = Path(T)
        C.M(*persp(-20, -18)).C(*persp(-14, -4), *persp(14, -4), *persp(20, -18)).C(*persp(12, 6), *persp(-12, 6), *persp(-20, -18)).Z()
        draw(C.d(), fill=STEEL_D, stroke=IRON, w=1.5, join="round")

    elif k == 6:
        # Real Scythe: wooden snath runs the full spoke to moon puncture (0,-L); iron collar near moon;
        # long curved blade sweeps down & outward into white gap (>=60% gap), point outermost at (-66,-16).
        draw(Path(T).M(*persp(-8.0, 0)).L(*persp(-7.2, -L * 0.66)).L(0, -L).L(*persp(7.2, -L * 0.66)).L(*persp(8.0, 0)).Z().d(),
             fill=WOOD, stroke=IRON, w=1.4, join="round")
        draw(Path(T).M(0, 0).L(0, -L).L(*persp(7.2, -L * 0.66)).L(*persp(8.0, 0)).Z().d(), fill=WOOD_D)
        lp_b, rp_b = scythe_blade_outline()
        blade_etched(lp_b, rp_b)
        # Deep recess shadows under scythe iron collar and base ferrule
        draw(Path(T).M(*persp(-8.0, -142)).L(*persp(8.0, -142)).L(*persp(8.6, -134)).L(*persp(-8.6, -134)).Z().d(), fill=FIELD)
        draw(Path(T).M(*persp(-9.6, -110)).L(*persp(9.6, -110)).L(*persp(9.2, -103)).L(*persp(-9.2, -103)).Z().d(), fill=FIELD)
        draw(Path(T).M(*persp(-8.4, -13)).L(*persp(8.4, -13)).L(*persp(8.8, -6)).L(*persp(-8.8, -6)).Z().d(), fill=FIELD)
        # Iron collar fixing blade to snath near moon rim (y=-134..-110)
        draw(Path(T).M(*persp(-11.0, -134.0)).L(*persp(11.0, -134.0)).L(*persp(10.6, -110.0)).L(*persp(-10.6, -110.0)).Z().d(),
             fill=IRON, stroke=FIELD, w=1.4, join="round")
        draw(Path(T).M(*persp(-10.8, -122.0)).L(*persp(10.8, -122.0)).d(), stroke=STEEL_D, w=2.2)
        draw(Path(T).M(*persp(-11, -6)).L(*persp(11, -6)).L(*persp(10, 2)).L(*persp(-10, 2)).Z().d(), fill=IRON, stroke=FIELD, w=1.3)

    else:
        draw(Path(T).M(*persp(-12.5, 0)).L(*persp(-10.5, -L * 0.66)).L(*persp(10.5, -L * 0.66)).L(*persp(12.5, 0)).Z().d(),
             fill=WOOD, stroke=IRON, w=1.5, join="round")
        draw(Path(T).M(0, 0).L(0, -L * 0.66).L(*persp(10.5, -L * 0.66)).L(*persp(12.5, 0)).Z().d(), fill=WOOD_D)
        shape([T(*p) for p in (lp + rp[::-1])], fill=WOOD, stroke=IRON, w=1.5)
        draw(Path(T).M(0, -L).L(*persp(3.0, -L * 0.90)).L(*persp(7.0, -L * 0.78)).L(*persp(10.5, -L * 0.66)).L(0, -L * 0.66).Z().d(),
             fill=WOOD_D)
        # Thin rim light along lit stake edge, stopping where coat starts (-L * 0.66)
        draw(Path(T).M(*persp(-11.3, -4)).L(*persp(-9.5, -L * 0.66)).d(),
             stroke=mix(WOOD, STEEL_HI, 0.45), w=0.95, cap="round")
        for gx, y0, y1 in ((-4.5, -8, -118), (3.5, -14, -120), (-1.5, -130, -172)):
            tapered_band([T(*persp(gx, y0)), T(*persp(gx * 0.7, y1))], 0.55, 0.35, WOOD_D)
        for sy, hw_s in ((-24, 11.8), (-68, 11.0), (-118, 10.6)):
            # Deep recess shadow under each gold ferrule
            draw(Path(T).M(*persp(-hw_s * 0.96, sy - 6.2)).L(*persp(hw_s * 0.96, sy - 3.2)).L(*persp(hw_s * 0.96, sy + 6.5)).L(*persp(-hw_s * 0.96, sy + 3.5)).Z().d(),
                 fill=FIELD)
            draw(Path(T).M(*persp(-hw_s, sy - 1.5)).L(*persp(hw_s, sy + 1.5)).d(), stroke=GOLD, w=4.2, cap="butt")
            draw(Path(T).M(*persp(-hw_s, sy + 1.2)).L(*persp(hw_s, sy + 4.2)).d(), stroke=GOLD_D, w=1.3, cap="butt")

def resample(pts, n):
    seg = [0.0]
    for k in range(1, len(pts)):
        seg.append(seg[-1] + math.hypot(pts[k][0] - pts[k - 1][0], pts[k][1] - pts[k - 1][1]))
    total = seg[-1] or 1.0
    out, j = [], 0
    for i in range(n):
        target = total * i / (n - 1)
        while j < len(seg) - 2 and seg[j + 1] < target:
            j += 1
        span = (seg[j + 1] - seg[j]) or 1.0
        f = (target - seg[j]) / span
        out.append((pts[j][0] + (pts[j + 1][0] - pts[j][0]) * f,
                    pts[j][1] + (pts[j + 1][1] - pts[j][1]) * f))
    return out

def blobpath(items, colour):
    """Many discs in a single path object - keeps the document light."""
    parts = []
    for x, y, rx, ry in items:
        pts = []
        for k in range(10):
            th = 2 * math.pi * k / 10
            pts.append((x + rx * math.cos(th), y + ry * math.sin(th)))
        parts.append("M " + " L ".join("%.2f %.2f" % q for q in pts) + " Z")
    i = oid(cmd("path.create", d=" ".join(parts)))
    ok(cmd("paint.setFill", ids=[i], color=colour))
    ok(cmd("paint.setStroke", ids=[i], none=True))
    return i

def liquid(pts, r0, r1, n=40, amp=0.22, phase=0.0, tone=None, hi_col=None, hi_w=0.9):
    """Blood as a smooth painted stroke: dark skin, body, a wet sliver."""
    line = resample(smooth(pts, 12), n)
    widths = []
    for i in range(n):
        t = i / (n - 1)
        r = (r0 + (r1 - r0) * t) * (1.0 + amp * math.sin(t * 6.3 + phase))
        widths.append(max(1.0, r))

    def band(scale, colour, grow=0.0):
        left, right = [], []
        for i, (x, y) in enumerate(line):
            x0, y0 = line[max(0, i - 1)]
            x1, y1 = line[min(n - 1, i + 1)]
            dx, dy = x1 - x0, y1 - y0
            L = math.hypot(dx, dy) or 1.0
            ux, uy = -dy / L, dx / L
            w = widths[i] * scale + grow
            left.append((x + ux * w, y + uy * w))
            right.append((x - ux * w, y - uy * w))
        return shape(left + right[::-1], fill=colour)

    band(1.22, BLOOD_D)
    band(0.94, tone or BLOOD)
    # wet sliver: a thin light line riding one side of the run
    hi = []
    for i in range(1, n - 1):
        x0, y0 = line[i - 1]
        x1, y1 = line[i + 1]
        dx, dy = x1 - x0, y1 - y0
        L = math.hypot(dx, dy) or 1.0
        off = widths[i] * 0.42
        hi.append((line[i][0] - dy / L * off, line[i][1] + dx / L * off))
    if len(hi) > 6:
        tapered_band(hi[2:-3], hi_w * 0.55, hi_w * 0.35, hi_col or BLOOD_HI)
    return line, widths

def bead(x, y, r, tone=BLOOD):
    ell(x, y, r * 1.18, ry=r * 1.24, fill=BLOOD_D)
    ell(x, y, r, ry=r * 1.1, fill=tone)
    ell(x - r * 0.34, y - r * 0.24, r * 0.26, ry=r * 0.36, fill=BLOOD_HI)


def unit(a, b):
    dx, dy = b[0] - a[0], b[1] - a[1]
    L = math.hypot(dx, dy) or 1.0
    return (dx / L, dy / L)

def fillet(B, u, v, R, n=18):
    """Corner B replaced by an arc of radius R tangent to the incoming leg `u` and the outgoing leg
    `v` (unit vectors). The arc sits in the small wedge at B, so a convex corner is cut back and a
    concave one filled, with no corner type to name. Returns (T1, T2, arc)."""
    w = math.acos(max(-1.0, min(1.0, -(u[0] * v[0] + u[1] * v[1]))))
    if w < math.radians(12.0) or w > math.radians(168.0):
        return ((B[0], B[1]), (B[0], B[1]), [B])
    t = R / math.tan(w * 0.5)
    d = R / math.sin(w * 0.5)
    bx, by = v[0] - u[0], v[1] - u[1]
    bl = math.hypot(bx, by) or 1.0
    cx, cy = B[0] + d * bx / bl, B[1] + d * by / bl
    T1 = (B[0] - t * u[0], B[1] - t * u[1])
    T2 = (B[0] + t * v[0], B[1] + t * v[1])
    a1 = math.atan2(T1[1] - cy, T1[0] - cx)
    a2 = math.atan2(T2[1] - cy, T2[0] - cx)
    da = (a2 - a1 + math.pi) % (2.0 * math.pi) - math.pi
    return (T1, T2, [(cx + R * math.cos(a1 + da * i / n), cy + R * math.sin(a1 + da * i / n))
                     for i in range(n + 1)])

def l7c_prof(t, ln, w, rb, ph, wide, flare):
    """Drip half-width: concave shoulder flare, narrow thread, tight round bead."""
    d = max(0.0, ln * t)
    t1 = min(0.86, flare / ln)
    if d < flare:
        h = w * (0.72 + (wide - 0.72) * (1.0 - d / flare) ** 2.0)
    elif t < 0.88:
        h = w * (0.72 - 0.22 * (t - t1) / max(1e-6, 0.88 - t1))
    else:
        h = w * 0.50 + (rb - w * 0.50) * ((t - 0.88) / 0.12) ** 2.2
    return h * (1.0 + (0.04 * math.sin(t * 9.0 + ph) if 0.06 < t < 0.86 else 0.0))

def neck_sides(x0, y0, ln, hfun, sway=0.0, t0=0.0, t1=0.82, n=46):
    left, right = [], []
    for i in range(n + 1):
        t = t0 + (t1 - t0) * i / n
        h = hfun(t)
        cx = x0 + sway * t * t
        left.append((cx - h, y0 + ln * t))
        right.append((cx + h, y0 + ln * t))
    return left, right

def bulb_pts(x0, y0, ln, rb, sway=0.0, n=26):
    """Smooth rounded teardrop bulb (no sharp side corners) joining neck at y0 + 0.88*ln."""
    xb = x0 + sway * 0.92
    yc = y0 + ln * 0.96
    return [(xb + rb * math.cos(th), yc + 1.15 * rb * math.sin(th))
            for th in (math.pi * (1.18 - 1.36 * i / n) for i in range(n + 1))]

def run_band(spine, widths, scale, colour, fade=None, fade_to=0.0):
    """Band along a spine; `fade` tapers width to `fade_to` before a rim junction."""
    left, right = [], []
    n = len(spine)
    for i, (x, y) in enumerate(spine):
        x0, y0 = spine[max(0, i - 1)]
        x1, y1 = spine[min(n - 1, i + 1)]
        ux, uy = unit((x0, y0), (x1, y1))
        k = 1.0
        if fade:
            i0, i1 = fade
            if i >= i0:
                k = max(fade_to, 1.0 - (i - i0) / max(1.0, i1 - i0))
        w = widths[i] * scale * k
        left.append((x - uy * w, y + ux * w))
        right.append((x + uy * w, y - ux * w))
    return shape(left + right[::-1], fill=colour)

def tapered_band(pts, hw0, hw1, colour):
    """Filled varying-width band along pts (no SVG stroke), tapering to 0 at both ends."""
    if len(pts) < 2:
        return
    left, right = [], []
    n = len(pts)
    for i, (x, y) in enumerate(pts):
        t = i / (n - 1)
        end_fade = min(1.0, min(t, 1.0 - t) * 4.0) if n >= 3 else 0.6
        hw = (hw0 + (hw1 - hw0) * t) * (0.25 + 0.75 * end_fade)
        ux, uy = unit(pts[max(0, i - 1)], pts[min(n - 1, i + 1)])
        left.append((x - uy * hw, y + ux * hw))
        right.append((x + uy * hw, y - ux * hw))
    shape(left + right[::-1], fill=colour)

def bez3(p0, p1, p2, p3, n=26):
    out = []
    for i in range(n + 1):
        u = i / n
        a, b, c, d = (1 - u) ** 3, 3 * (1 - u) ** 2 * u, 3 * (1 - u) * u * u, u ** 3
        out.append((a * p0[0] + b * p1[0] + c * p2[0] + d * p3[0],
                    a * p0[1] + b * p1[1] + c * p2[1] + d * p3[1]))
    return out

DRIPS = ((119, 74, 2.6, 4.8, 0.4), (61, 52, 2.0, 4.0, 1.9), (134, 30, 1.5, 2.9, 3.0))

def moon_rim(a_deg, r=None):
    """A point on the moon's rim, the anchor every run and drip shares."""
    a = math.radians(a_deg)
    r = (MOON_R - 1) if r is None else r
    return (CX + r * math.cos(a), CY + r * math.sin(a))

def rim_run(pts, a_deg, ln, w, rb, ph, drip_ph, r0, r1, n, amp):
    """Face run joining G1-smoothly at the rim into L7c's straight thread and attached bead."""
    p0 = moon_rim(a_deg)
    line = resample(smooth(pts + [moon_rim(a_deg, 165), p0], 12), n)
    d = unit(line[-2], line[-1])
    sway = math.sin(drip_ph) * 1.8
    d_join = min(14.0, 0.35 * ln)
    t_join = d_join / ln
    # Shift thread x slightly along d[0] so the bend from d to vertical is monotonic (no S-curve)
    x_thr = p0[0] + d[0] * 5.5
    p_join = (x_thr + sway * t_join * t_join, p0[1] + d_join)
    neck_top = bez3(p0, (p0[0] + d[0] * 5.0, p0[1] + d[1] * 5.0),
                    (p_join[0], p_join[1] - 5.0), p_join, n=20)[1:]
    n_thr = 36
    thr_spine = [(x_thr + sway * t * t, p0[1] + ln * t)
                 for t in (t_join + (0.82 - t_join) * i / n_thr for i in range(1, n_thr + 1))]
    spine = line + neck_top + thr_spine
    i_rim = len(line) - 1
    i_join = i_rim + len(neck_top)
    h_top = max(1.0, r1 * (1.0 + amp * math.sin(6.3 + ph)))
    hfun = lambda t: l7c_prof(t, ln, w, rb, drip_ph, 2.2, 13.0)
    h_join = hfun(t_join)
    widths = []
    for i in range(len(spine)):
        if i <= i_rim:
            t = i / max(1, i_rim)
            widths.append(max(1.0, (r0 + (r1 - r0) * t) * (1.0 + amp * math.sin(t * 6.3 + ph))))
        elif i <= i_join:
            u = (i - i_rim) / max(1, i_join - i_rim)
            s = u * u * (3.0 - 2.0 * u)
            widths.append(h_top + (h_join - h_top) * s)
        else:
            t = t_join + (0.82 - t_join) * (i - i_join) / n_thr
            widths.append(hfun(t))
    run_band(line, widths[:i_rim + 1], 1.30, BLOOD_D, fade=(max(0, i_rim - 12), i_rim), fade_to=0.0)
    left, right = [], []
    ns = len(spine)
    for i, (x, y) in enumerate(spine):
        ux, uy = unit(spine[max(0, i - 1)], spine[min(ns - 1, i + 1)])
        hw = widths[i]
        left.append((x - uy * hw, y + ux * hw))
        right.append((x + uy * hw, y - ux * hw))
    bulb = bulb_pts(x_thr, p0[1], ln, rb, sway=sway)
    shape(left + bulb + right[::-1], fill=BLOOD)
    hi = []
    for i in range(2, max(3, i_rim - 6)):
        ux, uy = unit(spine[i - 1], spine[i + 1])
        off = widths[i] * 0.42
        hi.append((spine[i][0] - uy * off, spine[i][1] + ux * off))
    if len(hi) > 6:
        tapered_band(hi, 0.45, 0.35, BLOOD_HI)
    t_s0 = max(0.15, 10.0 / ln)
    ts = [t_s0 + (0.80 - t_s0) * i / 12.0 for i in range(13)]
    tapered_band([(x_thr + sway * t * t - 0.42 * hfun(t), p0[1] + ln * t) for t in ts], 0.45, 0.35, BLOOD_HI)
    ell(x_thr + sway - rb * 0.24, p0[1] + ln + rb * 0.34, rb * 0.24, ry=rb * 0.28, fill=BLOOD_HI)

def occluded_drip(a_deg, ln, w, rb, ph):
    """Restores moon134 under the sword blade with L7c's exact thread and bead."""
    x, y = moon_rim(a_deg)
    sway = math.sin(ph) * 1.8
    hfun = lambda t: l7c_prof(t, ln, w, rb, ph, 2.2, 13.0)
    tl, tr = [], []
    for j in range(7):
        f = j / 6.0
        h = hfun(0.0) * (f ** 1.5)
        yy = y - 9.0 * (1.0 - f)
        tl.append((x - h, yy))
        tr.append((x + h, yy))
    left, right = neck_sides(x, y, ln, hfun, sway=sway, t0=0.0, t1=0.82, n=36)
    bulb = bulb_pts(x, y, ln, rb, sway=sway)
    shape(tl + left + bulb + (tr + right)[::-1], fill=BLOOD)
    t_s0 = max(0.15, 10.0 / ln)
    ts = [t_s0 + (0.80 - t_s0) * i / 10.0 for i in range(11)]
    tapered_band([(x + sway * t * t - 0.42 * hfun(t), y + ln * t) for t in ts], 0.45, 0.35, BLOOD_HI)
    ell(x + sway - rb * 0.24, y + ln + rb * 0.34, rb * 0.24, ry=rb * 0.28, fill=BLOOD_HI)

def wound_blood():
    """Blood seeping out of the star and running down the face of the moon."""

    # the seep: a dark crescent hugging the star, one wet point of light
    P = Path(lambda p, q: (p, q))
    P.M(CX - 13, CY + 44)
    P.C(CX - 15, CY + 54, CX + 13, CY + 56, CX + 12, CY + 44)
    P.C(CX + 8, CY + 50, CX - 8, CY + 49, CX - 13, CY + 44)
    P.Z()
    draw(P.d(), fill=BLOOD_D)
    ell(CX - 1, CY + 48, 6.0, ry=3.4, fill=BLOOD_BLACK)
    ell(CX - 2.5, CY + 47, 2.2, ry=1.2, fill=BLOOD_ART)
    ell(CX - 3.2, CY + 46.6, 0.8, ry=0.5, fill=BLOOD_GLINT)

    # the two runs that reach the rim end as their drip's own neck, coming in along that radius
    for pts, r0, r1, n, amp, ph, drip in (
            ([(CX + 14, 586), (CX - 14, 604), (CX - 40, 620), (CX - 56, 640)],
             1.8, 2.5, 30, 0.36, 0.7, DRIPS[0]),
            ([(CX + 26, 584), (CX + 42, 600), (CX + 56, 618), (CX + 64, 634)],
             1.4, 2.0, 26, 0.36, 2.1, DRIPS[1])):
        a_deg, ln, w, rb, drip_ph = drip
        rim_run(pts, a_deg, ln, w, rb, ph, drip_ph, r0, r1, n, amp)
    # moon134 drip emerging below the sword blade
    occluded_drip(*DRIPS[2])
    # a short seep that dies behind the bottom blade, so it needs no drip
    liquid([(CX + 20, 590), (CX + 18, 606), (CX + 10, 620), (CX + 2, 630)],
           1.0, 1.4, n=16, amp=0.4, phase=4.0)

POOL_A0, POOL_A1 = 46.0, 134.0

def pool_edge_r(a_deg):
    """Radius of the pool's outer edge - its contact shadow - at an angle."""
    f = min(1.0, max(0.0, (a_deg - POOL_A0) / (POOL_A1 - POOL_A0)))
    return 374.0 + (math.sin(math.pi * f) ** 0.62) * 18.0 + 1.0

def deg_hw(r, hw):
    """Half-width `hw` (art units) as an angle at radius r."""
    return math.degrees(hw / max(1.0, r))

def pool():
    """Victorian-gothic ring pool: maroon/arterial body, crusted rim, narrow-neck round-bead drips."""
    a0, a1 = 44.0, 132.0

    def P(a_deg, r):
        a = math.radians(a_deg)
        return (CX + r * math.cos(a), CY + r * math.sin(a))

    def thickness(a_deg):
        f = min(1.0, max(0.0, (a_deg - a0) / (a1 - a0)))
        return (math.sin(math.pi * f) ** 1.35) * 20.5

    def edge(a_deg):
        return 374.0 + thickness(a_deg) - 1.6

    def inner(a_deg):
        th = thickness(a_deg)
        jit = (0.95 * math.sin(a_deg * 0.37)
               + 0.70 * math.cos(a_deg * 0.83 + 1.1)
               + 0.55 * math.sin(a_deg * 1.93 + 2.4))
        return 374.0 - th * 0.78 + jit * min(1.0, th / 8.0)

    def x_at(a_deg):
        return CX + edge(a_deg) * math.cos(math.radians(a_deg))

    def cross(x, lo, hi):
        for _ in range(50):
            mid = 0.5 * (lo + hi)
            if x_at(mid) > x:
                lo = mid
            else:
                hi = mid
        return 0.5 * (lo + hi)

    def span(a_lo, a_hi, step=0.25):
        if a_hi <= a_lo:
            return []
        n = max(2, int(abs(a_hi - a_lo) / step))
        return [P(a_lo + (a_hi - a_lo) * i / n, edge(a_lo + (a_hi - a_lo) * i / n)) for i in range(n + 1)]

    def reach(ad, w):
        return deg_hw(edge(ad), 2.6 * w + 2.0)

    def near(a_deg):
        f = 1.0
        for ad, ln, w, rb, ph in POOL_DRIPS:
            d = abs((a_deg - ad + 180.0) % 360.0 - 180.0) - reach(ad, w)
            f = min(f, max(0.0, d / 2.8))
        return f

    # Blood sitting in the ring's engraved radial ticks near the thick center of the pool
    for k in range(96):
        ad = 1.875 + 3.75 * k
        if 52.0 <= ad <= 126.0:
            th = thickness(ad)
            if th > 4.5:
                a = math.radians(ad)
                r0 = max(R_FIELD, inner(ad) - 3.0 - 0.25 * th)
                r1 = min(399.0, edge(ad) + 2.5 + 0.20 * th)
                tapered_band([(CX + r0 * math.cos(a), CY + r0 * math.sin(a)), (CX + r1 * math.cos(a), CY + r1 * math.sin(a))], 0.50, 0.40, BLOOD_CRUST)

    # Thin matte brown-black crust / drying rim around the pool edges
    cr_out, cr_in = [], []
    n = 360
    for i in range(n + 1):
        a = a0 + (a1 - a0) * i / n
        f = near(a)
        e, inn = edge(a), inner(a)
        cr_out.append(P(a, e + 2.2 * f))
        cr_in.append(P(a, inn - 1.1))
    shape(cr_out + cr_in[::-1], fill=BLOOD_CRUST)

    # Main pool body + 5 G1-filleted drips in rich maroon BLOOD (#5f0b0a)
    body = []
    a_cur = a0
    def tang(a_deg):
        p0, p1 = P(a_deg - 0.05, edge(a_deg - 0.05)), P(a_deg + 0.05, edge(a_deg + 0.05))
        return unit(p0, p1)

    def ray_edge(q, v, lo, hi):
        for _ in range(40):
            mid = 0.5 * (lo + hi)
            pm = P(mid, edge(mid))
            s = (q[1] - pm[1]) / max(1e-6, v[1])
            xr = q[0] - s * v[0]
            if pm[0] > xr:
                lo = mid
            else:
                hi = mid
        return 0.5 * (lo + hi)

    for ad, ln, w, rb, ph in sorted(POOL_DRIPS, key=lambda d: d[0]):
        x0, y0 = P(ad, edge(ad))
        sway = math.sin(ph) * 1.8
        hfun = lambda t, ln=ln, w=w, rb=rb, ph=ph: l7c_prof(t, ln, w, rb, ph, 2.6, 14.0)
        Ls, Rs = neck_sides(x0, y0, ln, hfun, sway=sway, t1=0.88)
        iq = min(len(Rs) - 3, max(4, int(round(6.0 / (ln * 0.88 / 46.0)))))
        qR = Rs[iq]
        vR = unit(Rs[iq - 1], Rs[iq + 1])
        aR = ray_edge(qR, vR, a0, ad)
        pR = P(aR, edge(aR))
        T1R, T2R, arcR = fillet(pR, tang(aR), vR, 3.6)
        a_T1R = cross(T1R[0], a0, ad)
        body += span(a_cur, a_T1R)[:-1]
        body += arcR
        body += [qR] + Rs[iq + 1:]
        body += bulb_pts(x0, y0, ln, rb, sway=sway)[::-1]
        qL = Ls[iq]
        vL = unit(Ls[iq - 1], Ls[iq + 1])
        aL = ray_edge(qL, vL, ad, a1)
        pL = P(aL, edge(aL))
        T1L, T2L, arcL = fillet(pL, (-vL[0], -vL[1]), tang(aL), 3.6)
        a_T2L = cross(T2L[0], ad, a1)
        body += Ls[iq + 1:][::-1] + [qL]
        body += arcL
        a_cur = a_T2L
    body += span(a_cur, a1)[1:]
    body += [P(a1 - (a1 - a0) * i / 180.0, inner(a1 - (a1 - a0) * i / 180.0)) for i in range(181)]
    shape(body, fill=BLOOD)

    # Narrow deepest core (BLOOD_BLACK) only along the thickest bottom center
    core_out, core_in = [], []
    for i in range(n + 1):
        a = a0 + (a1 - a0) * i / n
        th = thickness(a)
        r_mid = 0.5 * (edge(a) + inner(a))
        hw = max(0.0, (th - 11.0) * 0.28)
        core_out.append(P(a, r_mid + hw))
        core_in.append(P(a, r_mid - hw))
    shape(core_out + core_in[::-1], fill=BLOOD_BLACK)

    # Fresh arterial red (BLOOD_ART) highlights so pool reads unmistakably as blood at 1x & 128px
    for lo, hi in ((58.0, 74.5), (81.5, 93.5), (96.5, 118.0)):
        m = max(4, int((hi - lo) / 0.4))
        pts = [P(lo + (hi - lo) * i / m, edge(lo + (hi - lo) * i / m) - 3.6) for i in range(m + 1)]
        tapered_band(pts, 0.65, 0.45, BLOOD_ART)
    for lo, hi in ((64.0, 86.0), (94.0, 112.0)):
        m = max(4, int((hi - lo) / 0.4))
        pts = [P(lo + (hi - lo) * i / m, inner(lo + (hi - lo) * i / m) + 2.6) for i in range(m + 1)]
        tapered_band(pts, 0.50, 0.35, BLOOD_ART)
    for a_g, dr_g in ((82.0, -4.0), (91.5, -5.0)):
        gx, gy = P(a_g, edge(a_g) + dr_g)
        ell(gx, gy, 1.2, ry=0.55, fill=BLOOD_GLINT)

    # Wet arterial highlights & sparse glints on each overflow drip + one detached drop
    for idx_d, (ad, ln, w, rb, ph) in enumerate(POOL_DRIPS):
        x0, y0 = P(ad, edge(ad))
        sway = math.sin(ph) * 1.8
        hfun = lambda t, ln=ln, w=w, rb=rb, ph=ph: l7c_prof(t, ln, w, rb, ph, 2.6, 14.0)
        t_s0 = max(0.15, 10.0 / ln)
        ts = [t_s0 + (0.86 - t_s0) * i / 10.0 for i in range(11)]
        tapered_band([(x0 + sway * t * t - 0.40 * hfun(t), y0 + ln * t) for t in ts], 0.45, 0.35, BLOOD_ART)
        ell(x0 + sway - rb * 0.24, y0 + ln + rb * 0.34, rb * 0.28, ry=rb * 0.32, fill=BLOOD_ART)
        if idx_d in (0, 2):
            ell(x0 + sway - rb * 0.28, y0 + ln + rb * 0.28, rb * 0.11, ry=rb * 0.13, fill=BLOOD_GLINT)
        if idx_d == 0:
            dx, dy = x0 + sway + 0.4, y0 + ln + 13.0
            ell(dx, dy, 1.7, ry=2.4, fill=BLOOD)
            ell(dx - 0.4, dy + 0.5, 0.65, ry=0.85, fill=BLOOD_ART)
            ell(dx - 0.45, dy + 0.35, 0.25, ry=0.3, fill=BLOOD_GLINT)

    # True point-in-polygon against the real pool/crust outline (cr_poly) so blood-filled
    # show-through never recolors bare-ring steel outside the actual blood boundary.
    cr_poly = cr_out + cr_in[::-1]
    def in_blood(x, y):
        inside = False
        n_p = len(cr_poly)
        j = n_p - 1
        for i in range(n_p):
            xi, yi = cr_poly[i]
            xj, yj = cr_poly[j]
            if ((yi > y) != (yj > y)) and (x < (xj - xi) * (y - yi) / ((yj - yi) or 1e-12) + xi):
                inside = not inside
            j = i
        return inside

    for k_s in range(24):
        if k_s % 3 == 1:
            continue
        ad_s = 15.0 * k_s + 7.5
        if ad_s < a0 - 3.5 or ad_s > a1 + 3.5:
            continue
        az = math.radians(ad_s)
        uxz, uyz = math.cos(az), math.sin(az)
        rxz, ryz = -uyz, uxz
        sidez = -1.0 if (k_s % 3 == 2) else 1.0
        w_idx_s = (((k_s + 1) // 3) + 2) % 8
        def qs(u, s, uxz=uxz, uyz=uyz, rxz=rxz, ryz=ryz, sidez=sidez):
            r = 382.0 + u * 0.88
            return (CX + uxz * r + rxz * (s * sidez), CY + uyz * r + ryz * (s * sidez))
        for pts_s, _, w_s, closed_s, _ in sigil_strokes(w_idx_s, qs):
            seq = list(pts_s) + ([pts_s[0]] if closed_s else [])
            sub = []
            for idx_p in range(len(seq) - 1):
                u0, s0 = seq[idx_p]
                u1, s1 = seq[idx_p + 1]
                steps = max(2, int(math.hypot(u1 - u0, s1 - s0) / 0.4))
                for st in range(steps):
                    f = st / steps
                    sub.append((u0 + (u1 - u0) * f, s0 + (s1 - s0) * f))
            sub.append(seq[-1])
            seg = []
            for u, s in sub:
                wx, wy = qs(u, s)
                if in_blood(wx, wy):
                    seg.append((u, s))
                else:
                    if len(seg) >= 3:
                        hw_s = max(0.55, w_s * 0.52)
                        tapered_band([qs(uu + 0.65, ss - 0.55) for uu, ss in seg], hw_s * 0.45, hw_s * 0.35, BLOOD_HI)
                        tapered_band([qs(uu, ss) for uu, ss in seg], hw_s, hw_s * 0.90, BLOOD_BLACK)
                    seg = []
            if len(seg) >= 3:
                hw_s = max(0.55, w_s * 0.52)
                tapered_band([qs(uu + 0.65, ss - 0.55) for uu, ss in seg], hw_s * 0.45, hw_s * 0.35, BLOOD_HI)
                tapered_band([qs(uu, ss) for uu, ss in seg], hw_s, hw_s * 0.90, BLOOD_BLACK)

    # Ring rivets/pins crossed by the blood pool (k=3 -> 67.5 deg, k=4 -> 112.5 deg) clipped to cr_poly
    for k_p in range(N):
        ad_p = (-90.0 + 45.0 * k_p + 22.5) % 360.0
        if ad_p < a0 - 2.0 or ad_p > a1 + 2.0:
            continue
        ap = math.radians(ad_p)
        px_p, py_p = CX + 382.5 * math.cos(ap), CY + 382.5 * math.sin(ap)
        for rp, hwp in ((6.4, 0.75), (2.4, 0.55)):
            pts_p = [(px_p + rp * math.cos(2.0 * math.pi * j / 40.0),
                      py_p + rp * math.sin(2.0 * math.pi * j / 40.0)) for j in range(41)]
            seg_p = []
            for wx, wy in pts_p:
                if in_blood(wx, wy):
                    seg_p.append((wx, wy))
                else:
                    if len(seg_p) >= 3:
                        tapered_band([(x + 0.55, y - 0.55) for x, y in seg_p], hwp * 0.45, hwp * 0.35, BLOOD_HI)
                        tapered_band(seg_p, hwp, hwp * 0.90, BLOOD_BLACK)
                    seg_p = []
            if len(seg_p) >= 3:
                tapered_band([(x + 0.55, y - 0.55) for x, y in seg_p], hwp * 0.45, hwp * 0.35, BLOOD_HI)
                tapered_band(seg_p, hwp, hwp * 0.90, BLOOD_BLACK)

def sword_drip_at(x, y, ln, w, rb, ph, tang_edge=(1.0, 0.0), R_fil=4.2, detached=False):
    """Vertical drip with smooth rounded neck bulging from the coat edge, no flares or spikes."""
    sway = math.sin(ph) * 1.2
    hfun = lambda t: l7c_prof(t, ln, w, rb, ph, 1.55, 6.5)
    # Smooth rounded dome cap inside the coat (no sideways fillet wings)
    r_cap = hfun(0.0)
    cap_l, cap_r = [], []
    for j in range(9):
        th = math.pi * 0.5 * j / 8.0
        dx = r_cap * math.sin(th)
        dy = -r_cap * 0.85 * math.cos(th)
        cap_l.append((x - dx, y + dy))
        cap_r.append((x + dx, y + dy))
    Ls, Rs = neck_sides(x, y, ln, hfun, sway=sway, t0=0.0, t1=0.88, n=36)
    poly = cap_r + Rs[1:] + bulb_pts(x, y, ln, rb, sway=sway)[::-1] + Ls[1:][::-1] + cap_l[::-1]
    shape(poly, fill=BLOOD)
    t_s0 = max(0.18, 9.0 / ln)
    ts = [t_s0 + (0.86 - t_s0) * i / 10.0 for i in range(11)]
    tapered_band([(x + sway * t * t - 0.40 * hfun(t), y + ln * t) for t in ts], 0.42, 0.32, BLOOD_ART)
    ell(x + sway - rb * 0.24, y + ln + rb * 0.34, rb * 0.26, ry=rb * 0.30, fill=BLOOD_ART)
    ell(x + sway - rb * 0.28, y + ln + rb * 0.26, rb * 0.10, ry=rb * 0.12, fill=BLOOD_GLINT)
    if detached:
        dx, dy = x + sway + 0.3, y + ln + 12.5
        ell(dx, dy, 1.5, ry=2.1, fill=BLOOD)
        ell(dx - 0.3, dy + 0.45, 0.55, ry=0.7, fill=BLOOD_ART)
        ell(dx - 0.4, dy + 0.3, 0.2, ry=0.25, fill=BLOOD_GLINT)

def blade_blood():
    """Coats on moon-entering tips + scythe point, wobbling trails, verified drip roots, zero white-gap crossings."""
    R = random.Random(1977)
    L = BLADE_L

    def interp_y(pts, y_target):
        for a, b in zip(pts, pts[1:]):
            if (a[1] >= y_target >= b[1]) or (a[1] <= y_target <= b[1]):
                dy = (b[1] - a[1]) or 1.0
                f = (y_target - a[1]) / dy
                return (a[0] + (b[0] - a[0]) * f, y_target)
        return pts[-1]

    for k in range(N):
        a_deg = -90 + 45 * k
        T = frame(a_deg)
        ph = R.uniform(0.0, 6.0)
        gx_grav = math.cos(math.radians(a_deg))
        lp, rp = weapon_outline(k)
        tip = lp[-1]
        y_cut = -L * R.uniform(0.69, 0.74)

        def y_rag(u):
            if k == 4:
                return -L * (0.71 - 0.03 * abs(u))
            return max(-L * 0.84, min(-L * 0.62, y_cut + L * (0.04 * gx_grav * u + 0.025 * math.sin(u * 9.0 + ph))))

        yL, yR = y_rag(-1.0), y_rag(1.0)
        pL_cut = interp_y(lp, yL)
        pR_cut = interp_y(rp, yR)
        l_sub = [pL_cut] + [p for p in lp if p[1] < yL]
        r_sub = [p for p in rp if p[1] < yR][::-1] + [pR_cut]
        rag = []
        for i in range(13):
            u = 1.0 - 2.0 * i / 12.0
            yr = y_rag(u)
            xl = interp_y(lp, yr)[0]
            xr = interp_y(rp, yr)[0]
            rag.append((xl + (xr - xl) * (0.5 + 0.5 * u), yr))
        coat = l_sub + r_sub + rag[1:-1]
        if k == 7:
            shape([T(*p) for p in coat], fill=BLOOD)
        else:
            shape([T(*p) for p in coat], fill=BLOOD_D)
            cx_c = sum(p[0] for p in coat) / len(coat)
            cy_c = sum(p[1] for p in coat) / len(coat)
            coat_in = [(cx_c + (p[0] - cx_c) * 0.88, cy_c + (p[1] - cy_c) * 0.88) for p in coat]
            shape([T(*p) for p in coat_in], fill=BLOOD)

        y_core = -L * 0.88
        c_l = [interp_y(lp, y_core)] + [p for p in lp if p[1] < y_core]
        c_r = [p for p in rp if p[1] < y_core][::-1] + [interp_y(rp, y_core)]
        shape([T(*p) for p in (c_l + c_r)], fill=BLOOD_BLACK)


    def blood_trail(pts, w0, w1, ph_t, wobble=0.8):
        if len(pts) < 2:
            return
        left, right, art = [], [], []
        n = len(pts)
        for i, (x, y) in enumerate(pts):
            t = i / (n - 1)
            ux, uy = unit(pts[max(0, i - 1)], pts[min(n - 1, i + 1)])
            lat = wobble * math.sin(t * 14.0 + ph_t) * math.sin(math.pi * t)
            px, py = x - uy * lat, y + ux * lat
            hw = (w0 + (w1 - w0) * t) * (1.0 + 0.52 * math.sin(t * 20.0 + ph_t))
            hw = max(0.45, hw)
            left.append((px - uy * hw, py + ux * hw))
            right.append((px + uy * hw, py - ux * hw))
            if i % 3 == 1 and t < 0.90:
                art.append((px - uy * hw * 0.35, py + ux * hw * 0.35))
        shape(left + right[::-1], fill=BLOOD)
        if len(art) >= 3:
            tapered_band(art, 0.38, 0.22, BLOOD_ART)

    # 1) Bloodthirsty Axe (0 deg): coat strictly inside crescent cutting edge (well left of beard notch),
    #    stream starts at the outline's outer side, continuous IRON outline drawn on top.
    def axe_bez(t):
        p0, p1, p2, p3 = persp(30.0, -L * 0.20), persp(42.0, -L * 0.28), persp(48.0, -L * 0.48), persp(44.0, -L * 0.66)
        a, b, c, d = (1 - t) ** 3, 3 * (1 - t) ** 2 * t, 3 * (1 - t) * t * t, t ** 3
        return (a * p0[0] + b * p1[0] + c * p2[0] + d * p3[0],
                a * p0[1] + b * p1[1] + c * p2[1] + d * p3[1])
    ts_bit = [0.14 + 0.78 * i / 16.0 for i in range(17)]
    bit_out = [frame(0)(p[0] - 0.4, p[1]) for p in (axe_bez(t) for t in ts_bit)]
    bit_in = [frame(0)(p[0] - 5.0 - 1.6 * math.sin(i * 1.9), p[1]) for i, p in enumerate(axe_bez(t) for t in reversed(ts_bit))]
    shape(bit_out + bit_in, fill=BLOOD)
    tapered_band([frame(0)(p[0] - 2.0, p[1]) for p in (axe_bez(t) for t in ts_bit[1:-2])], 0.45, 0.32, BLOOD_ART)
    # Start stream cleanly at the cutting edge's outer side (t=0.32, well left of beard notch), no dome above outline
    p_ax_d = axe_bez(0.32)
    x0, y0 = frame(0)(p_ax_d[0] + 0.4, p_ax_d[1])
    # Flat-topped stream starting at (x0, y0) so zero red pokes above the outline
    sway_a = math.sin(0.6) * 1.2
    hfun_a = lambda t: l7c_prof(t, 44.0, 0.85, 2.3, 0.6, 1.15, 5.5)
    Ls_a, Rs_a = neck_sides(x0, y0, 44.0, hfun_a, sway=sway_a, t0=0.0, t1=0.88, n=36)
    shape(Rs_a + bulb_pts(x0, y0, 44.0, 2.3, sway=sway_a)[::-1] + Ls_a[::-1], fill=BLOOD)
    ts_a = [0.22 + (0.86 - 0.22) * i / 10.0 for i in range(11)]
    tapered_band([(x0 + sway_a * t * t - 0.40 * hfun_a(t), y0 + 44.0 * t) for t in ts_a], 0.38, 0.28, BLOOD_ART)
    ell(x0 + sway_a - 2.3 * 0.24, y0 + 44.0 + 2.3 * 0.34, 2.3 * 0.26, ry=2.3 * 0.30, fill=BLOOD_ART)
    dx_a, dy_a = x0 + sway_a + 0.3, y0 + 44.0 + 12.5
    ell(dx_a, dy_a, 1.5, ry=2.1, fill=BLOOD)
    ell(dx_a - 0.3, dy_a + 0.45, 0.55, ry=0.7, fill=BLOOD_ART)
    # Redraw continuous IRON bit outline on top of coat & stream start
    draw(Path(frame(0)).M(*persp(7.6, -L * 0.28)).C(*persp(14, -L * 0.36), *persp(24, -L * 0.34), *persp(30, -L * 0.20)).C(*persp(42, -L * 0.28), *persp(48, -L * 0.48), *persp(44, -L * 0.66)).d(),
         stroke=IRON, w=1.5, join="round", cap="round")

    # 2) Scythe (180 deg): one continuous irregular coat along the point following both edges, drip from inside it
    lp_b, rp_b = scythe_blade_outline()
    rag_sc = []
    for i in range(9):
        u = i / 8.0
        p_l, p_r = lp_b[12], rp_b[12]
        wob = 3.5 * math.sin(u * math.pi * 2.5 + 0.4) * math.sin(u * math.pi)
        rag_sc.append((p_l[0] * (1.0 - u) + p_r[0] * u + wob,
                       p_l[1] * (1.0 - u) + p_r[1] * u - 2.5 * math.sin(u * math.pi)))
    sc_coat = lp_b[12:] + rp_b[13:][::-1] + rag_sc[::-1]
    shape([frame(180)(*p) for p in sc_coat], fill=BLOOD)
    tapered_band([frame(180)(lp_b[i][0] * 0.35 + rp_b[i][0] * 0.65, lp_b[i][1] * 0.35 + rp_b[i][1] * 0.65)
                  for i in range(14, 23)], 0.48, 0.32, BLOOD_ART)
    p_sc_d = (lp_b[19][0] * 0.65 + rp_b[19][0] * 0.35, lp_b[19][1] * 0.65 + rp_b[19][1] * 0.35)
    x180, y180 = frame(180)(*p_sc_d)
    sword_drip_at(x180, y180, 36.0, 1.05, 2.3, 2.2)

    # 3) Katar (45 deg): real coat along lower blade edge down to y=-36, drip starting inside that coat
    lp3, rp3 = weapon_outline(3)
    kat_edge = [interp_y(rp3, -L * 0.74 + (-36.0 + L * 0.74) * i / 14.0) for i in range(15)]
    kat_coat_out = [frame(45)(p[0] - 0.9, p[1]) for p in kat_edge]
    kat_coat_in = [frame(45)(p[0] - 4.4 - 1.2 * math.sin(i * 1.6), p[1]) for i, p in enumerate(reversed(kat_edge))]
    shape(kat_coat_out + kat_coat_in, fill=BLOOD)
    tapered_band([frame(45)(p[0] - 2.0, p[1]) for p in kat_edge[1:-1]], 0.42, 0.30, BLOOD_ART)
    p_kat_end = kat_edge[-1]
    x45, y45 = frame(45)(p_kat_end[0] - 2.2, p_kat_end[1] - 1.0)
    sword_drip_at(x45, y45, 50.0, 1.05, 2.6, 1.4)

POOL_DRIPS = (
    (76, 78, 2.0, 3.8, 0.8),
    (84, 26, 1.3, 2.6, 1.9),
    (95, 62, 1.7, 3.4, 2.7),
    (104, 32, 1.35, 2.7, 3.5),
    (117, 24, 1.2, 2.4, 4.4),
)

def build():
    ok(cmd("file.new"))
    ok(cmd("artboard.setProps", index=0, width=1024, height=1024, name="Sigil"))
    field()
    band()
    moon()
    wound()
    wound_blood()
    pool()
    for k in range(N):
        weapon_shadow(-90 + 45 * k, k)
    for k in range(N):
        weapon_puncture(-90 + 45 * k, k)
    for k in range(N):
        weapon_haft(-90 + 45 * k, k)
        weapon_head(-90 + 45 * k, k)
    blade_blood()

    blade_blood()

    blade_blood()

    blade_blood()

    blade_blood()

def main():
    build()
    name = "afterglow-sigil.svg"
    info = ok(cmd("document.export", path=os.path.join(OUT, name), format="svg", artboard=0, scale=1.0))
    print("%s %d bytes" % (name, info["bytes"]))

if __name__ == "__main__":
    main()
