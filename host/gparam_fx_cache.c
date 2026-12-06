/* gparam_fx_cache.c: the host half of HOS_GPARAM_FX.

   At startup, when any fx key is off, this decodes each of the game's drawparam gparams (the vendored
   Kraken decoder), forces the keyed fields to 0 (gparam_fx.c), re-wraps the payload as KRAK and writes
   it to <user>/gparam_fx/<path inside the RomFS>. nn_fs.c OpenFile then serves those files through the
   same branch HOS_FS_OVERLAY uses, so the game reads them as its own; there are no memory-backed
   handles and nothing to race.

   The cache is rebuilt only when the keys or a source file's size or write time changed: a .stamp file
   holds both, and a matching stamp skips the work entirely. The folder is ours, so a rebuild deletes
   the .dcx files it finds there first.

   Knobs (afterglow_options.ini beside the game): fx_vignette, fx_ca, fx_dof, fx_motion_blur, each
   1 = the game's own value (the default) and 0 = off. HOS_GPARAM_FX=1 turns the feature on. */
#include "hos.h"
#include "hos_paths.h"
#include "gparam_fx.h"
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#define WIN32_LEAN_AND_MEAN
#include <windows.h>

extern const char *hos_romfs_dir, *hos_user_dir;

#define FX_DIR "gparam_fx"
#define FX_SUB "param/drawparam"   /* the same relative path the guest asks for (gparam_fx_override) */
#define MAX_SRC 256

static unsigned fx_keys(void) {
    static unsigned keys;
    static int done;
    if (done) return keys;
    done = 1;
    if (!getenv("HOS_GPARAM_FX") || atoi(getenv("HOS_GPARAM_FX")) == 0) return 0;   /* (T86) 0 or empty: off */
    if (!hos_ini_option("fx_vignette", 1)) keys |= GPARAM_FX_VIGNETTE;
    if (!hos_ini_option("fx_ca", 1)) keys |= GPARAM_FX_CA;
    if (!hos_ini_option("fx_dof", 1)) keys |= GPARAM_FX_DOF;
    if (!hos_ini_option("fx_motion_blur", 1)) keys |= GPARAM_FX_MOTION_BLUR;
    hos_log("gparam_fx: HOS_GPARAM_FX=1: vignette %s, ca %s, dof %s, motion blur %s",
            keys & GPARAM_FX_VIGNETTE ? "off" : "game", keys & GPARAM_FX_CA ? "off" : "game",
            keys & GPARAM_FX_DOF ? "off" : "game", keys & GPARAM_FX_MOTION_BLUR ? "off" : "game");
    return keys;
}

unsigned gparam_fx_keys(void) { return fx_keys(); }

static void make_dirs(const char *path) {
    char buf[MAX_PATH];
    size_t i;
    snprintf(buf, sizeof buf, "%s", path);
    for (i = 1; buf[i]; i++)
        if (buf[i] == '/' || buf[i] == '\\') {
            const char c = buf[i];
            buf[i] = 0;
            CreateDirectoryA(buf, NULL);
            buf[i] = c;
        }
    CreateDirectoryA(buf, NULL);
}

/* delete the .dcx files this cache wrote into `where` (a rebuild starts from nothing) */
static void drop_dcx(const char *where) {
    char pat[MAX_PATH];
    WIN32_FIND_DATAA fd;
    HANDLE h;
    snprintf(pat, sizeof pat, "%s/*.dcx", where);
    h = FindFirstFileA(pat, &fd);
    if (h == INVALID_HANDLE_VALUE) return;
    do { char victim[MAX_PATH]; snprintf(victim, sizeof victim, "%s/%s", where, fd.cFileName); DeleteFileA(victim); }
    while (FindNextFileA(h, &fd));
    FindClose(h);
}

static int read_file(const char *path, unsigned char **out, size_t *len) {
    FILE *f = fopen(path, "rb");
    long n;
    unsigned char *b;
    if (!f) return 0;
    if (fseek(f, 0, SEEK_END) != 0 || (n = ftell(f)) <= 0 || fseek(f, 0, SEEK_SET) != 0) { fclose(f); return 0; }
    b = (unsigned char *)malloc((size_t)n);
    if (!b || fread(b, 1, (size_t)n, f) != (size_t)n) { free(b); fclose(f); return 0; }
    fclose(f);
    *out = b;
    *len = (size_t)n;
    return 1;
}

static size_t read_into(const char *path, char *buf, size_t cap) {
    FILE *f = fopen(path, "rb");
    size_t n;
    if (!f) return 0;
    n = fread(buf, 1, cap, f);
    fclose(f);
    return n;
}

static int by_name(const void *a, const void *b) { return strcmp((const char *)a, (const char *)b); }

/* the stamp: the keys and every source's name, size and write time */
static void stamp_of(char *buf, size_t cap, const char *src_dir, const char names[][96], int n, unsigned keys) {
    size_t sp = 0;
    int i;
    sp += (size_t)snprintf(buf + sp, cap - sp, "gparam_fx 2 keys=%u\n", keys);
    for (i = 0; i < n && sp + 160 < cap; i++) {
        char path[MAX_PATH];
        WIN32_FIND_DATAA fd;
        HANDLE h;
        snprintf(path, sizeof path, "%s/%s", src_dir, names[i]);
        h = FindFirstFileA(path, &fd);
        if (h == INVALID_HANDLE_VALUE) continue;
        FindClose(h);
        sp += (size_t)snprintf(buf + sp, cap - sp, "%s %llu %llu\n", names[i],
                               (unsigned long long)(((uint64_t)fd.nFileSizeHigh << 32) | fd.nFileSizeLow),
                               (unsigned long long)(((uint64_t)fd.ftLastWriteTime.dwHighDateTime << 32) | fd.ftLastWriteTime.dwLowDateTime));
    }
}

void gparam_fx_prepare(void) {
    static int done;
    static char names[MAX_SRC][96];
    static char stamp[64 * 1024], old[64 * 1024];
    char src_dir[MAX_PATH], dir[MAX_PATH], sub[MAX_PATH], path[MAX_PATH], stamp_path[MAX_PATH];
    WIN32_FIND_DATAA fd;
    HANDLE h;
    unsigned keys;
    int n = 0, i, written = 0, skipped = 0, nohits = 0;
    size_t old_len = 0;
    int64_t t0;
    if (done) return;
    done = 1;
    t0 = hos_now_ns();
    keys = fx_keys();
    if (!keys || !hos_romfs_dir || !hos_user_dir) return;
    snprintf(src_dir, sizeof src_dir, "%s/param/drawparam", hos_romfs_dir);
    snprintf(dir, sizeof dir, "%s/%s", hos_user_dir, FX_DIR);
    snprintf(stamp_path, sizeof stamp_path, "%s/.stamp", dir);
    snprintf(path, sizeof path, "%s/*.dcx", src_dir);
    h = FindFirstFileA(path, &fd);
    if (h == INVALID_HANDLE_VALUE) { hos_log("gparam_fx: no drawparam folder at %s", src_dir); return; }
    do {
        const size_t l = strlen(fd.cFileName);
        if (l > 4 && !strcmp(fd.cFileName + l - 4, ".dcx") && n < MAX_SRC)
            snprintf(names[n], sizeof names[0], "%s", fd.cFileName), n++;
    } while (FindNextFileA(h, &fd));
    FindClose(h);
    qsort(names, (size_t)n, sizeof names[0], by_name);
    stamp_of(stamp, sizeof stamp, src_dir, (const char (*)[96])names, n, keys);
    old_len = read_into(stamp_path, old, sizeof old);
    if (old_len == strlen(stamp) && !memcmp(old, stamp, old_len)) {
        hos_log("gparam_fx: cache in %s is current (%d drawparam files, %d ms)", dir, n,
                (int)((hos_now_ns() - t0) / 1000000));
        return;
    }
    snprintf(sub, sizeof sub, "%s/%s", dir, FX_SUB);
    make_dirs(sub);
    drop_dcx(dir);   /* the flat layout of gparam_fx 1 */
    drop_dcx(sub);   /* this cache's own files */
    for (i = 0; i < n; i++) {
        unsigned char *file = NULL, *raw = NULL, *out = NULL;
        size_t file_len = 0, raw_len = 0, out_len = 0, cap;
        int hits;
        snprintf(path, sizeof path, "%s/%s", src_dir, names[i]);
        if (!read_file(path, &file, &file_len)) { skipped++; continue; }
        if (!gparam_fx_decode(file, file_len, &raw, &raw_len)) {
            hos_log("gparam_fx: %s: the decoder cannot read it (left as shipped)", names[i]);
            skipped++;
            free(file);
            continue;
        }
        hits = gparam_fx_apply(raw, raw_len, keys);
        if (!hits) { nohits++; free(raw); free(file); continue; }   /* (no fx key in it: nothing to rewrite) */
        cap = 0x4C + 5 + raw_len + 16;   /* a stored quantum is bigger than the compressed payload */
        out = (unsigned char *)malloc(cap);
        out_len = out ? gparam_fx_rewrap(file, file_len, raw, raw_len, out, cap) : 0;
        if (!out_len) {
            hos_log("gparam_fx: %s: cannot be re-wrapped (%zu B decoded, %d values), left as shipped", names[i], raw_len, hits);
            skipped++;
        } else {
            char dst[MAX_PATH];
            FILE *f;
            snprintf(dst, sizeof dst, "%s/%s", sub, names[i]);
            f = fopen(dst, "wb");
            if (f && fwrite(out, 1, out_len, f) == out_len) {
                written++;
                hos_log("gparam_fx: %s: %d values off, %zu B -> %zu B", names[i], hits, raw_len, out_len);
            } else {
                hos_log("gparam_fx: %s: write failed", names[i]);
                skipped++;
            }
            if (f) fclose(f);
        }
        free(out);
        free(raw);
        free(file);
    }
    {   /* the stamp last: a half-written cache is rebuilt next time */
        FILE *f = fopen(stamp_path, "wb");
        if (f) { fwrite(stamp, 1, strlen(stamp), f); fclose(f); }
    }
    hos_log("gparam_fx: %d of %d drawparam files patched into %s, %d with no fx values, %d left alone, %d ms", written,
            n, sub, nohits, skipped, (int)((hos_now_ns() - t0) / 1000000));
}

const char *gparam_fx_override(const char *guest, char *out, size_t cap) {
    const char *rel;
    if (!fx_keys() || !hos_user_dir) return NULL;
    rel = strstr(guest, ":/");
    if (!rel) return NULL;
    rel += 2;
    while (*rel == '/') rel++;
    if (strncmp(rel, "param/drawparam/", 16) != 0) return NULL;
    snprintf(out, cap, "%s/%s/%s", hos_user_dir, FX_DIR, rel);
    return GetFileAttributesA(out) != INVALID_FILE_ATTRIBUTES ? out : NULL;
}
