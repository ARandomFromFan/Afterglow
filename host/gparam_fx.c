/* gparam_fx.c: patch the drawparam gparams and re-wrap them as KRAK, with no encoder.

   A gparam is "filt" + u32 6 (UTF-16LE) and three tables of byte offsets, then the values:

     0x00  "filt" UTF-16LE, 0x08 u32 version (6)
     0x10  i32 ngroups, _, hdr (0x54), GH, PHO, PH, VAL, VID   -- the last five are file offsets
     hdr   i32[ngroups] group offsets into GH; a group is i32 nparams, i32 paramoffset, u16 name, u16 name2
     PHO   i32[nparams] param offsets into PH; a param is i32 valoff, i32 idoff, i16 count, u8 type,
           u8 0, u16 name, u16 name2 -- then values at VAL + valoff, count of them, `type` wide
     type  1 u8, 2 i16, 3 i32, 5 bool(u8), 7 i32, 9 f32, 11 bool(u8), 12/13/14 float2/3/4, 15 u8[4]

   A .gparambnd is a BND4 that holds several gparams back to back, each with that magic, so the patch
   is the same: find the magics and patch inside each blob. Values are written in place, so the size
   never changes and a BND4's own offsets stay valid.

   Re-wrapping writes a Kraken stream with one stored quantum -- 8c <type> <3-byte BE n-1> <n bytes> --
   inside the file's unchanged DCX header (O9-3: the game's decoder and ooz both accept this). One
   stored quantum cannot express more than 0x3FFFF bytes, and the game's DCX reader only takes KRAK for
   these files (a DFLT re-wrap hangs the drawparam loader), so gparam_fx_rewrap refuses both cases. */

#include <stdlib.h>
#include <string.h>
#include "gparam_fx.h"

#define MAX_BLOBS 64

static unsigned char MAGIC[12] = {'f', 0, 'i', 0, 'l', 0, 't', 0, 6, 0, 0, 0};

typedef struct { const char *group; const char *name; unsigned key; } FxField;

/* The four fields, by their shipped names: the DoF row really has two spaces before "Enable", and the CA and DoF rows'
   types differ between files, so the width comes from the row's type, not from this table. */
static const FxField FIELDS[] = {
    {"Tone Map[Yebis]",         "GS Presents - Vignetting Power",          GPARAM_FX_VIGNETTE},
    {"Tone Map[Yebis]",         "GS Presents - Chromatic Aberration Enable", GPARAM_FX_CA},
    {"[GS]Lens Simulation",     "[GS]Lens Simulation Param  Enable",        GPARAM_FX_DOF},
    {"MotionBlur-Editor[Yebis]", "GSPresents-MotionBlur-Enable",            GPARAM_FX_MOTION_BLUR},
};
#define NFIELDS ((int)(sizeof FIELDS / sizeof FIELDS[0]))

static int le32s(const unsigned char *p) { int v; memcpy(&v, p, 4); return v; }
static int le16s(const unsigned char *p) { short v; memcpy(&v, p, 2); return v; }
static unsigned be32(const unsigned char *p) { return (unsigned)p[0] << 24 | (unsigned)p[1] << 16 | (unsigned)p[2] << 8 | p[3]; }
static void put_be32(unsigned char *p, unsigned v) { p[0] = (unsigned char)(v >> 24); p[1] = (unsigned char)(v >> 16); p[2] = (unsigned char)(v >> 8); p[3] = (unsigned char)v; }

static int in(size_t off, size_t n, size_t len) { return off <= len && n <= len - off; }

/* a UTF-16LE string in the file against an ASCII name (avail bounds the read) */
static int u16_is(const unsigned char *b, size_t avail, const char *ascii) {
    size_t i;
    for (i = 0; ascii[i]; i++) {
        if (2 * i + 1 >= avail) return 0;
        if (b[2 * i] != (unsigned char)ascii[i] || b[2 * i + 1] != 0) return 0;
    }
    /* the whole string: "GSPresents-MotionBlur-Enable" is a prefix of two other rows in the same group */
    return 2 * i + 1 < avail && b[2 * i] == 0 && b[2 * i + 1] == 0;
}

static int type_width(int ty) {
    switch (ty) {
    case 1: case 5: case 11: return 1;
    case 2: return 2;
    case 3: case 7: case 9: return 4;
    case 12: return 8;
    case 13: return 12;
    case 14: return 16;
    case 15: return 4;
    default: return 0;
    }
}

/* one gparam blob: patch the requested fields, return the number of values written */
static int patch_blob(unsigned char *b, size_t len, unsigned keys) {
    int ngroups, hdr, GH, PHO, PH, VAL, g, p, hits = 0;
    if (len < 0x54 || memcmp(b, MAGIC, 12) != 0) return 0;
    ngroups = le32s(b + 0x10);
    hdr = le32s(b + 0x18);
    GH = le32s(b + 0x1C);
    PHO = le32s(b + 0x20);
    PH = le32s(b + 0x24);
    VAL = le32s(b + 0x28);
    if (hdr != 0x54 || ngroups <= 0 || ngroups > 4096) return 0;
    for (g = 0; g < ngroups; g++) {
        int go, np, pho;
        size_t gname;
        if (!in((size_t)hdr + 4 * g, 4, len)) break;
        go = le32s(b + hdr + 4 * g);
        if (!in((size_t)GH + go, 8, len)) continue;
        np = le32s(b + GH + go);
        pho = le32s(b + GH + go + 4);
        gname = (size_t)GH + go + 8;
        if (np <= 0 || np > 65536 || gname >= len) continue;
        for (p = 0; p < np; p++) {
            int ph, vo, cnt, ty, w, f, k;
            size_t name;
            if (!in((size_t)PHO + pho + 4 * p, 4, len)) break;
            ph = le32s(b + PHO + pho + 4 * p);
            if (!in((size_t)PH + ph, 12, len)) continue;
            vo = le32s(b + PH + ph);
            cnt = le16s(b + PH + ph + 8);
            ty = b[PH + ph + 10];   /* i32 valoff, i32 idoff, i16 count, u8 type, u8 0 */
            name = (size_t)PH + ph + 12;
            if (name >= len) continue;
            for (f = 0; f < NFIELDS; f++) {
                if (!(keys & FIELDS[f].key)) continue;
                if (!u16_is(b + gname, len - gname, FIELDS[f].group)) continue;
                if (!u16_is(b + name, len - name, FIELDS[f].name)) continue;
                w = type_width(ty);
                if (!w || cnt <= 0) break;
                for (k = 0; k < cnt; k++) {
                    size_t o = (size_t)VAL + (unsigned)vo + (size_t)k * w;
                    if (!in(o, w, len)) break;
                    memset(b + o, 0, w);   /* every key means "off", and off is 0 in all four fields */
                    hits++;
                }
                break;
            }
        }
    }
    return hits;
}

int gparam_fx_apply(unsigned char *raw, size_t len, unsigned keys) {
    size_t starts[MAX_BLOBS];
    int n = 0, i, hits = 0;
    size_t o;
    if (!keys) return 0;
    for (o = 0; o + 12 <= len && n < MAX_BLOBS; o++)
        if (memcmp(raw + o, MAGIC, 12) == 0) {
            starts[n++] = o;
            o += 11;
        }
    for (i = 0; i < n; i++)
        hits += patch_blob(raw + starts[i], (i + 1 < n ? starts[i + 1] : len) - starts[i], keys);
    return hits;
}

size_t gparam_fx_rewrap(const unsigned char *dcx, size_t dcx_len, const unsigned char *raw, size_t raw_len,
                        unsigned char *out, size_t out_cap) {
    unsigned dcs, dcp, data, type, n;
    size_t need;
    if (dcx_len < 0x4C || memcmp(dcx, "DCX\0", 4) != 0) return 0;
    dcs = be32(dcx + 0x08);
    dcp = be32(dcx + 0x0C);
    data = be32(dcx + 0x14);
    if (dcs + 12 > dcx_len || dcp + 8 > dcx_len || data < 0x4C || data > dcx_len) return 0;
    if (memcmp(dcx + dcp + 4, "KRAK", 4) != 0) return 0;          /* the drawparam files are all KRAK */
    if (raw_len == 0 || raw_len > 0x3FFFF) return 0;             /* one stored quantum, n <= 0x3FFFF */
    need = (size_t)data + 5 + raw_len;
    if (need > out_cap) return 0;
    memcpy(out, dcx, data);
    put_be32(out + 0x04, 0x00011000u);                           /* the version the KRAK files carry */
    put_be32(out + dcs + 4, (unsigned)raw_len);                  /* uncompressed size */
    put_be32(out + dcs + 8, (unsigned)(5 + raw_len));            /* compressed size */
    memcpy(out + dcp + 4, "KRAK", 4);
    type = dcx[data + 1] & 0x7F;                                 /* the file's own decoder type (6) */
    out[data + 0] = 0x8C;                                        /* restart, not uncompressed, type 6 */
    out[data + 1] = (unsigned char)type;
    n = (unsigned)raw_len - 1;
    out[data + 2] = (unsigned char)(n >> 16);
    out[data + 3] = (unsigned char)(n >> 8);
    out[data + 4] = (unsigned char)n;
    memcpy(out + data + 5, raw, raw_len);
    return need;
}

/* A DCX file's header (big-endian sizes at 0x1C/0x20, but read the offsets the file gives), then the vendored decoder.
   Only KRAK is taken: every drawparam file is KRAK, and the game's loader hangs on a DFLT re-wrap (O9-2). */
int gparam_fx_decode(const unsigned char *dcx, size_t dcx_len, unsigned char **raw, size_t *raw_len) {
    unsigned dcs, dcp, data, unc, comp;
    unsigned char *out;
    if (dcx_len < 0x4C || memcmp(dcx, "DCX\0", 4) != 0) return 0;
    dcs = be32(dcx + 0x08);
    dcp = be32(dcx + 0x0C);
    data = be32(dcx + 0x14);
    if (dcs + 12 > dcx_len || dcp + 8 > dcx_len || data > dcx_len) return 0;
    if (memcmp(dcx + dcp + 4, "KRAK", 4) != 0) return 0;
    unc = be32(dcx + dcs + 4);
    comp = be32(dcx + dcs + 8);
    if (comp > dcx_len - data || unc == 0 || unc > (64u << 20)) return 0;
    out = (unsigned char *)malloc(unc);
    if (!out) return 0;
    if (gparam_fx_ooz_decode(dcx + data, comp, out, unc) != 0) { free(out); return 0; }
    *raw = out;
    *raw_len = unc;
    return 1;
}
