/* (linux) The bit of GDI the Insert menu and the FPS counter draw with (gpu/vk/vk_menu.cpp): a 32-bit DIB section,
   solid rectangles and lines of text, the text rasterised by stb_truetype (third_party/stb) from the system's sans
   font (fontconfig's choice: fc-match; else a few usual paths). Built into afterglow_vk.so.
   (M1d) The menu's serif is EB Garamond, embedded (menu_font_serif.h): no font has to be installed for the panel to
   look the same on every machine, and a codepoint the subset lacks falls back to the system sans, not to a box. */
#define _GNU_SOURCE
#include <windows.h>

#include <math.h>
#include <pthread.h>
#include <string.h>
#define STB_TRUETYPE_IMPLEMENTATION
#define STBTT_STATIC
#include "stb_truetype.h"
#include "menu_font_serif.h"   /* (M1d) EB Garamond, the menu's serif, as bytes: no file beside the game, no install */

enum { G_DC = 0x47444301, G_BITMAP, G_FONT, G_BRUSH };
typedef struct { int type; } GObj;
typedef struct { GObj o; int w, h; uint32_t *bits; } GBitmap;
typedef struct { GObj o; int px, bold, aa, serif; } GFont;
typedef struct { GObj o; COLORREF c; } GBrush;
typedef struct { GObj o; GBitmap *bmp; GFont *font; COLORREF text; UINT align; int bk; int extra; } GDc;

/* ---- the fonts, loaded once: the system's sans (regular and bold) and the embedded serif (regular and bold) ---- */
typedef struct { unsigned char *data; stbtt_fontinfo info; int ok; } Face;
enum { F_SANS = 0, F_SANS_BOLD, F_SERIF, F_SERIF_BOLD, F_COUNT };
static Face faces[F_COUNT];
static pthread_once_t faces_once = PTHREAD_ONCE_INIT;

static unsigned char *read_all(const char *path) {
    FILE *f = fopen(path, "rb");
    if (!f) return NULL;
    fseek(f, 0, SEEK_END);
    const long n = ftell(f);
    fseek(f, 0, SEEK_SET);
    unsigned char *d = n > 0 ? (unsigned char *)malloc((size_t)n) : NULL;
    if (d && fread(d, 1, (size_t)n, f) != (size_t)n) free(d), d = NULL;
    fclose(f);
    return d;
}
static int face_load(Face *face, const char *path) {
    unsigned char *d = read_all(path);
    if (!d) return 0;
    const int off = stbtt_GetFontOffsetForIndex(d, 0);
    if (off < 0 || !stbtt_InitFont(&face->info, d, off)) { free(d); return 0; }
    face->data = d, face->ok = 1;
    return 1;
}
/* (M1d) a face straight from memory: the bytes are a static array in the .so, so they are never freed */
static int face_load_mem(Face *face, const unsigned char *d) {
    const int off = stbtt_GetFontOffsetForIndex(d, 0);
    if (off < 0 || !stbtt_InitFont(&face->info, d, off)) return 0;
    face->data = (unsigned char *)d, face->ok = 1;
    return 1;
}
static int fc_match(const char *pattern, char *out, size_t cap) {
    char cmd[256];
    snprintf(cmd, sizeof cmd, "fc-match -f '%%{file}' '%s' 2>/dev/null", pattern);
    FILE *p = popen(cmd, "r");
    if (!p) return 0;
    const size_t n = fread(out, 1, cap - 1, p);
    pclose(p);
    out[n] = 0;
    return n > 0;
}
static void faces_load(void) {
    static const char *regular[] = {"/usr/share/fonts/TTF/DejaVuSans.ttf", "/usr/share/fonts/truetype/dejavu/DejaVuSans.ttf",
                                    "/usr/share/fonts/dejavu/DejaVuSans.ttf", "/usr/share/fonts/noto/NotoSans-Regular.ttf",
                                    "/usr/share/fonts/truetype/noto/NotoSans-Regular.ttf",
                                    "/usr/share/fonts/liberation/LiberationSans-Regular.ttf",
                                    "/usr/share/fonts/truetype/liberation/LiberationSans-Regular.ttf"};
    static const char *bold[] = {"/usr/share/fonts/TTF/DejaVuSans-Bold.ttf", "/usr/share/fonts/truetype/dejavu/DejaVuSans-Bold.ttf",
                                 "/usr/share/fonts/dejavu/DejaVuSans-Bold.ttf", "/usr/share/fonts/noto/NotoSans-Bold.ttf",
                                 "/usr/share/fonts/truetype/noto/NotoSans-Bold.ttf",
                                 "/usr/share/fonts/liberation/LiberationSans-Bold.ttf",
                                 "/usr/share/fonts/truetype/liberation/LiberationSans-Bold.ttf"};
    char path[4096];
    /* (M1d) the serif first: it is in the .so, so it cannot be missing */
    face_load_mem(&faces[F_SERIF], kSerifRegular);
    face_load_mem(&faces[F_SERIF_BOLD], kSerifBold);
    if (!faces[F_SERIF_BOLD].ok) faces[F_SERIF_BOLD] = faces[F_SERIF];
    /* (a font beside the game first: fonts/regular.ttf, fonts/bold.ttf) */
    GetModuleFileNameA(NULL, path, sizeof path);
    char *slash = strrchr(path, '/');
    if (slash) {
        snprintf(slash + 1, sizeof path - (size_t)(slash + 1 - path), "fonts/regular.ttf");
        face_load(&faces[F_SANS], path);
        snprintf(slash + 1, sizeof path - (size_t)(slash + 1 - path), "fonts/bold.ttf");
        face_load(&faces[F_SANS_BOLD], path);
    }
    if (!faces[F_SANS].ok && fc_match("sans-serif", path, sizeof path)) face_load(&faces[F_SANS], path);
    if (!faces[F_SANS_BOLD].ok && fc_match("sans-serif:bold", path, sizeof path)) face_load(&faces[F_SANS_BOLD], path);
    for (size_t i = 0; !faces[F_SANS].ok && i < sizeof regular / sizeof *regular; i++) face_load(&faces[F_SANS], regular[i]);
    for (size_t i = 0; !faces[F_SANS_BOLD].ok && i < sizeof bold / sizeof *bold; i++) face_load(&faces[F_SANS_BOLD], bold[i]);
    const int sans_disk = faces[F_SANS].ok;
    if (!faces[F_SANS_BOLD].ok && faces[F_SANS].ok) faces[F_SANS_BOLD] = faces[F_SANS];
    if (!faces[F_SANS].ok && faces[F_SANS_BOLD].ok) faces[F_SANS] = faces[F_SANS_BOLD];
    if (!faces[F_SANS].ok) faces[F_SANS] = faces[F_SERIF], faces[F_SANS_BOLD] = faces[F_SERIF_BOLD];
    if (faces[F_SERIF].ok)
        fprintf(stderr, "[vk] menu fonts: serif EB Garamond embedded (%u + %u bytes of font); sans %s\n",
                (unsigned)sizeof kSerifRegular, (unsigned)sizeof kSerifBold,
                sans_disk ? "from the system" : "missing, the serif stands in");
    else
        fprintf(stderr, "[vk] no font found (fontconfig's sans-serif): the Insert menu has no text\n");
}
/* (M1d) the face a run of text is measured with: the serif for serif text, the sans otherwise */
static Face *face_of(const GFont *f) {
    pthread_once(&faces_once, faces_load);
    const int i = f && f->serif ? (f->bold ? F_SERIF_BOLD : F_SERIF) : (f && f->bold ? F_SANS_BOLD : F_SANS);
    if (faces[i].ok) return &faces[i];
    const int alt = f && f->bold ? F_SANS_BOLD : F_SANS;
    return faces[alt].ok ? &faces[alt] : NULL;
}
/* (M1d) the face one codepoint is drawn with: the requested one when it has the glyph, else the system sans. The embedded
   subset is ASCII, Latin-1 and a few marks; CJK, Greek and Cyrillic come from the sans, or a box if the system has none. */
static Face *face_for(const GFont *f, int cp) {
    pthread_once(&faces_once, faces_load);
    const int bold = f && f->bold;
    const int pri = f && f->serif ? (bold ? F_SERIF_BOLD : F_SERIF) : (bold ? F_SANS_BOLD : F_SANS);
    const int alt = bold ? F_SANS_BOLD : F_SANS;
    if (faces[pri].ok && stbtt_FindGlyphIndex(&faces[pri].info, cp)) return &faces[pri];
    if (faces[alt].ok && stbtt_FindGlyphIndex(&faces[alt].info, cp)) return &faces[alt];
    return faces[pri].ok ? &faces[pri] : (faces[alt].ok ? &faces[alt] : NULL);
}

/* ---- objects ---- */
HDC CreateCompatibleDC(HDC dc) {
    (void)dc;
    GDc *d = (GDc *)calloc(1, sizeof *d);
    d->o.type = G_DC, d->bk = OPAQUE;
    return d;
}
BOOL DeleteDC(HDC dc) { free(dc); return TRUE; }
HBITMAP CreateDIBSection(HDC dc, const BITMAPINFO *bi, UINT usage, void **bits, HANDLE section, DWORD offset) {
    (void)dc, (void)usage, (void)section, (void)offset;
    const int w = bi->bmiHeader.biWidth, h = bi->bmiHeader.biHeight < 0 ? -bi->bmiHeader.biHeight : bi->bmiHeader.biHeight;
    if (bi->bmiHeader.biBitCount != 32 || w <= 0 || h <= 0) return NULL;
    GBitmap *b = (GBitmap *)calloc(1, sizeof *b);
    b->o.type = G_BITMAP, b->w = w, b->h = h;
    b->bits = (uint32_t *)calloc((size_t)w * h, 4);   /* (top-down: the menu asks for a negative height) */
    *bits = b->bits;
    return b;
}
HGDIOBJ SelectObject(HDC hdc, HGDIOBJ obj) {
    GDc *d = (GDc *)hdc;
    if (!d || !obj) return NULL;
    void *old = NULL;
    switch (((GObj *)obj)->type) {
    case G_BITMAP: old = d->bmp, d->bmp = (GBitmap *)obj; break;
    case G_FONT: old = d->font, d->font = (GFont *)obj; break;
    }
    return old;
}
BOOL DeleteObject(HGDIOBJ obj) {
    if (!obj) return FALSE;
    if (((GObj *)obj)->type == G_BITMAP) free(((GBitmap *)obj)->bits);
    free(obj);
    return TRUE;
}
BOOL GdiFlush(void) { return TRUE; }
HFONT CreateFontA(int height, int width, int escapement, int orientation, int weight, DWORD italic, DWORD underline,
                  DWORD strikeout, DWORD charset, DWORD out_precision, DWORD clip_precision, DWORD quality, DWORD pitch,
                  LPCSTR face) {
    (void)width, (void)escapement, (void)orientation, (void)italic, (void)underline, (void)strikeout, (void)charset;
    (void)out_precision, (void)clip_precision, (void)pitch;
    GFont *f = (GFont *)calloc(1, sizeof *f);
    f->o.type = G_FONT;
    f->px = height < 0 ? -height : height;   /* (negative: the character height; positive: the cell's, taken the same) */
    f->bold = weight >= FW_SEMIBOLD;
    f->serif = face && strstr(face, "Garamond") != NULL;   /* (M1d: "EB Garamond" asks for the embedded serif) */
    f->aa = quality != NONANTIALIASED_QUALITY;
    return f;
}
HBRUSH CreateSolidBrush(COLORREF c) {
    GBrush *b = (GBrush *)calloc(1, sizeof *b);
    b->o.type = G_BRUSH, b->c = c;
    return b;
}
static uint32_t bgrx(COLORREF c) { return (uint32_t)(c & 0xFF) << 16 | (c & 0xFF00) | (c >> 16 & 0xFF); }
int FillRect(HDC hdc, const RECT *r, HBRUSH hb) {
    GDc *d = (GDc *)hdc;
    if (!d || !d->bmp || !hb) return 0;
    const uint32_t px = bgrx(((GBrush *)hb)->c);
    const int x0 = r->left < 0 ? 0 : r->left, y0 = r->top < 0 ? 0 : r->top;
    const int x1 = r->right > d->bmp->w ? d->bmp->w : r->right, y1 = r->bottom > d->bmp->h ? d->bmp->h : r->bottom;
    for (int y = y0; y < y1; y++)
        for (int x = x0; x < x1; x++) d->bmp->bits[(size_t)y * d->bmp->w + x] = px;
    return 1;
}
int SetBkMode(HDC hdc, int mode) {
    GDc *d = (GDc *)hdc;
    const int old = d->bk;
    d->bk = mode;
    return old;
}
COLORREF SetTextColor(HDC hdc, COLORREF c) {
    GDc *d = (GDc *)hdc;
    const COLORREF old = d->text;
    d->text = c;
    return old;
}
UINT SetTextAlign(HDC hdc, UINT align) {
    GDc *d = (GDc *)hdc;
    const UINT old = d->align;
    d->align = align;
    return old;
}
int SetTextCharacterExtra(HDC hdc, int extra) {
    GDc *d = (GDc *)hdc;
    const int old = d->extra;
    d->extra = extra;
    return old;
}

/* ---- text ---- */
static float scale_of(Face *face, const GFont *f) { return stbtt_ScaleForMappingEmToPixels(&face->info, (float)(f ? f->px : 16)); }
static int text_width(const GFont *f, LPCSTR s, int n, int extra) {
    float w = 0;
    for (int i = 0; i < n; i++) {
        const int cp = (unsigned char)s[i];
        Face *face = face_for(f, cp);
        if (!face) continue;
        const float sc = scale_of(face, f);
        int adv, lsb;
        stbtt_GetCodepointHMetrics(&face->info, cp, &adv, &lsb);
        w += adv * sc + extra;
        if (i + 1 < n) {   /* (kerned only within one face: a serif letter against a fallback glyph is not kerned) */
            const int nx = (unsigned char)s[i + 1];
            if (face_for(f, nx) == face) w += sc * stbtt_GetCodepointKernAdvance(&face->info, cp, nx);
        }
    }
    return (int)ceilf(w);
}
BOOL GetTextExtentPoint32A(HDC hdc, LPCSTR s, int n, SIZE *size) {
    GDc *d = (GDc *)hdc;
    Face *face = face_of(d->font);
    size->cx = size->cy = 0;
    if (!face) return TRUE;
    int asc, desc, gap;
    stbtt_GetFontVMetrics(&face->info, &asc, &desc, &gap);
    size->cx = text_width(d->font, s, n, d->extra);
    size->cy = (LONG)ceilf((asc - desc) * scale_of(face, d->font));
    return TRUE;
}
BOOL TextOutA(HDC hdc, int x, int y, LPCSTR s, int n) {
    GDc *d = (GDc *)hdc;
    Face *face = face_of(d->font);
    if (!d->bmp || !face || n <= 0) return TRUE;
    const float sc = scale_of(face, d->font);
    int asc, desc, gap;
    stbtt_GetFontVMetrics(&face->info, &asc, &desc, &gap);
    if ((d->align & TA_CENTER) == TA_RIGHT) x -= text_width(d->font, s, n, d->extra);
    else if ((d->align & TA_CENTER) == TA_CENTER) x -= text_width(d->font, s, n, d->extra) / 2;
    const int baseline = (d->align & TA_BASELINE) == TA_BASELINE ? y
                       : (d->align & TA_BOTTOM) ? y + (int)lroundf(desc * sc) : y + (int)lroundf(asc * sc);
    const int aa = !d->font || d->font->aa;
    const uint32_t tr = d->text & 0xFF, tg = d->text >> 8 & 0xFF, tb = d->text >> 16 & 0xFF;
    float pen = (float)x;
    for (int i = 0; i < n; i++) {
        const int cp = (unsigned char)s[i];
        Face *fa = face_for(d->font, cp);   /* (M1d: per codepoint: the serif when it has the glyph, else the sans) */
        if (!fa) continue;
        const float sc = scale_of(fa, d->font);
        int adv, lsb, x0, y0, x1, y1;
        stbtt_GetCodepointHMetrics(&fa->info, cp, &adv, &lsb);
        const float sub = pen - floorf(pen);
        stbtt_GetCodepointBitmapBoxSubpixel(&fa->info, cp, sc, sc, sub, 0, &x0, &y0, &x1, &y1);
        const int gw = x1 - x0, gh = y1 - y0;
        if (gw > 0 && gh > 0) {
            unsigned char *g = (unsigned char *)malloc((size_t)gw * gh);
            stbtt_MakeCodepointBitmapSubpixel(&fa->info, g, gw, gh, gw, sc, sc, sub, 0, cp);
            const int ox = (int)floorf(pen) + x0, oy = baseline + y0;
            for (int yy = 0; yy < gh; yy++) {
                const int py = oy + yy;
                if (py < 0 || py >= d->bmp->h) continue;
                for (int xx = 0; xx < gw; xx++) {
                    const int px = ox + xx;
                    if (px < 0 || px >= d->bmp->w) continue;
                    unsigned a = g[yy * gw + xx];
                    if (!aa) a = a >= 128 ? 255 : 0;
                    if (!a) continue;
                    uint32_t *p = &d->bmp->bits[(size_t)py * d->bmp->w + px];
                    const uint32_t ob = *p & 0xFF, og = *p >> 8 & 0xFF, orr = *p >> 16 & 0xFF;
                    *p = ((orr * (255 - a) + tr * a) / 255) << 16 | ((og * (255 - a) + tg * a) / 255) << 8 |
                         ((ob * (255 - a) + tb * a) / 255);
                }
            }
            free(g);
        }
        pen += adv * sc + d->extra;   /* (SetTextCharacterExtra: the extra space after every character, as GDI's) */
        if (i + 1 < n) {
            const int nx = (unsigned char)s[i + 1];
            if (face_for(d->font, nx) == fa) pen += sc * stbtt_GetCodepointKernAdvance(&fa->info, cp, nx);
        }
    }
    return TRUE;
}
