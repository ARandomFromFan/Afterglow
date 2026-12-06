/* (afterglow) A stand-in for ooz's Windows stdafx.h so kraken.cpp builds with clang on Linux.
   Upstream ooz is written against MSVC's <windows.h> types; these are the same types, spelled out.
   powzix/ooz (c) 2016, GPLv3 - see third_party/ooz/kraken.cpp and THIRD_PARTY_NOTICES.md. */
#pragma once
#define _CRT_SECURE_NO_WARNINGS 1
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <assert.h>
#include <stdint.h>
#include <stddef.h>
#include <time.h>
#include <sys/stat.h>   /* the CLI half of kraken.cpp stats its --verify files */
#ifdef _WIN32
/* (W7) on Windows the real headers: the types, the _rotl/_BitScan* intrinsics (intrin.h) and the API are all there */
#include <windows.h>
#include <intrin.h>
#else
#include <emmintrin.h>   /* SSE2: the _mm_* intrinsics kraken.cpp uses (MSVC's stdafx.h brings these in) */
#define __forceinline inline __attribute__((always_inline))
#define __declspec(x)
typedef long long __int64;
typedef unsigned long DWORD; typedef void* HMODULE; typedef void* FARPROC;
#endif
/* the fixed-width names kraken.cpp uses (MSVC has them through <windows.h>/<stdint.h> shims) */
typedef unsigned char byte;
typedef unsigned char uint8;
typedef signed char int8;
typedef unsigned short uint16;
typedef signed short int16;
typedef unsigned int uint32;
typedef signed int int32;
typedef unsigned long long uint64;
typedef signed long long int64;
typedef unsigned int uint;
#ifndef _WIN32
static inline HMODULE LoadLibraryA(const char* s){(void)s;return 0;}
static inline FARPROC GetProcAddress(HMODULE m,const char* s){(void)m;(void)s;return 0;}
static inline unsigned char _BitScanReverse(unsigned long* i, unsigned long m){ if(!m) return 0; *i=31u-__builtin_clz(m); return 1; }
static inline unsigned char _BitScanForward(unsigned long* i, unsigned long m){ if(!m) return 0; *i=__builtin_ctz(m); return 1; }

/* the MSVC intrinsics kraken.cpp calls (gcc/clang spell them differently) */
static inline uint32 _rotl(uint32 v, int n) { n &= 31; return n ? (v << n) | (v >> (32 - n)) : v; }
static inline uint32 _byteswap_ulong(uint32 v) { return __builtin_bswap32(v); }
static inline uint16 _byteswap_ushort(uint16 v) { return __builtin_bswap16(v); }
static inline uint64 _byteswap_uint64(uint64 v) { return __builtin_bswap64(v); }
/* the rest of the Windows API the file's CLI half mentions; the game never calls it */
#define WINAPI
typedef void *HINSTANCE;
typedef long long LARGE_INTEGER;
static inline int QueryPerformanceCounter(LARGE_INTEGER *p) { struct timespec ts; clock_gettime(CLOCK_MONOTONIC, &ts); *p = (long long)ts.tv_sec * 1000000000LL + ts.tv_nsec; return 1; }
static inline int QueryPerformanceFrequency(LARGE_INTEGER *p) { *p = 1000000000LL; return 1; }
#endif
