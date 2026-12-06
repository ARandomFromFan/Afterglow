/* gparam_fx: the drawparam effect toggles behind HOS_GPARAM_FX (see gparam_fx.c for the format).
   gparam_fx.c is the pure half (no host headers, so tests can call it directly), gparam_fx_cache.c the
   host half (the ini keys, the cache folder and the OpenFile redirect), gparam_fx_ooz.cpp the C door
   to the vendored Kraken decoder. */
#ifndef GPARAM_FX_H
#define GPARAM_FX_H
#include <stddef.h>

/* One bit per ini key; a key at 0 means "force the effect off". 1 is the game's own value, so it
   leaves that effect alone. */
enum { GPARAM_FX_VIGNETTE = 1u, GPARAM_FX_CA = 2u, GPARAM_FX_DOF = 4u, GPARAM_FX_MOTION_BLUR = 8u };

/* Patch every gparam blob in a decoded payload in place: every value of every matching field is set to
   0, which is "off" for all four. Returns the number of values written. */
int gparam_fx_apply(unsigned char *raw, size_t len, unsigned keys);

/* Decode a DCX KRAK file into its payload (malloc'd; the caller frees it). 0 when it cannot be decoded. */
int gparam_fx_decode(const unsigned char *dcx, size_t dcx_len, unsigned char **raw, size_t *raw_len);

/* Re-wrap a decoded payload in `dcx`'s own header as a KRAK stream with one stored quantum (no encoder).
   Returns the file size written to `out`, or 0 when the payload cannot be expressed that way. */
size_t gparam_fx_rewrap(const unsigned char *dcx, size_t dcx_len, const unsigned char *raw, size_t raw_len,
                        unsigned char *out, size_t out_cap);

/* gparam_fx_ooz.cpp */
int gparam_fx_ooz_decode(const unsigned char *src, size_t src_len, unsigned char *dst, size_t dst_len);

/* gparam_fx_cache.c */
unsigned gparam_fx_keys(void);                                        /* the ini keys, 0 when the knob is off */
void gparam_fx_prepare(void);                                         /* build/refresh the cache once, at startup */
const char *gparam_fx_override(const char *guest, char *out, size_t cap);  /* cached file for a guest path, or NULL */

#endif
