/* gparam_fx_ooz.cpp: the C door to the vendored Kraken decoder (third_party/ooz, powzix, GPLv3).

   The decoder is C++ and the host is C, so this file is the whole C++ side: one entry point, and the
   allocation operators the decoder's (unused) command-line half references. Nothing here uses the C++
   runtime otherwise, so the game still links with clang and no libstdc++. */
#include <stdlib.h>
#include <string.h>

int Kraken_Decompress(const unsigned char *src, size_t src_len, unsigned char *dst, size_t dst_len);

/* kraken.cpp: "The decompressor will write outside of the target buffer" -- SAFE_SPACE bytes of it */
#define OOZ_SAFE_SPACE 64

extern "C" int gparam_fx_ooz_decode(const unsigned char *src, size_t src_len, unsigned char *dst, size_t dst_len) {
    unsigned char *buf;
    int n;
    if (!src_len || !dst_len || dst_len > (size_t)-1 - OOZ_SAFE_SPACE) return -1;
    buf = (unsigned char *)malloc(dst_len + OOZ_SAFE_SPACE);
    if (!buf) return -1;
    n = Kraken_Decompress(src, src_len, buf, dst_len);
    if (n == (int)dst_len) memcpy(dst, buf, dst_len);
    free(buf);
    return n == (int)dst_len ? 0 : -1;
}

/* The decoder's command-line half allocates through these (dead code for us), and defining them here
   keeps libstdc++ out of the game's link. */
void *operator new(size_t n) { return malloc(n); }
void *operator new[](size_t n) { return malloc(n); }
void operator delete(void *p) noexcept { free(p); }
void operator delete[](void *p) noexcept { free(p); }
void operator delete(void *p, size_t) noexcept { free(p); }
void operator delete[](void *p, size_t) noexcept { free(p); }
