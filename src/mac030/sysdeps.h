/* Basilisk II system dependencies for the 030 machine: types and byte order.
 * Replaces Basilisk's Unix/sysdeps.h.  No threads, no OS headers beyond libc. */
#ifndef SYSDEPS_H
#define SYSDEPS_H

#ifndef __cplusplus
#error "Basilisk II sources are C++"
#endif

#include "config.h"

#include <stdint.h>
#include <stddef.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <time.h>

typedef uint8_t  uint8;
typedef int8_t   int8;
typedef uint16_t uint16;
typedef int16_t  int16;
typedef uint32_t uint32;
typedef int32_t  int32;
typedef uint64_t uint64;
typedef int64_t  int64;
typedef uintptr_t uintptr;
typedef intptr_t  intptr;
typedef uint32_t memptr;
typedef int64_t  loff_t_mac030;
#define loff_t loff_t_mac030
#define VAL64(a) (a ## LL)
#define UVAL64(a) (a ## ULL)

/* Microseconds since boot (see clock.h). */
typedef uint64_t tm_time_t;

/* Network byte order helpers, without <netinet/in.h> (hosts and RP2350 are little-endian). */
static inline uint16 mac030_bswap16(uint16 x) { return (uint16)((x >> 8) | (x << 8)); }
static inline uint32 mac030_bswap32(uint32 x) { return __builtin_bswap32(x); }
#undef htons
#undef ntohs
#undef htonl
#undef ntohl
#define htons(x) mac030_bswap16(x)
#define ntohs(x) mac030_bswap16(x)
#define htonl(x) mac030_bswap32(x)
#define ntohl(x) mac030_bswap32(x)

#endif
