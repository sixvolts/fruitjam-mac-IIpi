/* Mac <-> host address map for the 030 machine (spec amendment 3).
 *
 *   RAM          [0, ram_size)                          -> ram
 *   ROM window   [ram_size, ram_size + 1MB)             -> rom (first rom_size bytes; rest unmapped)
 *   scratch      [ram_size + 1MB, ram_size + 1MB + 64KB): the middle 16KB
 *                [+24KB, +40KB) -> scratch; the rest of the window is unmapped
 *   frame buffer [0xA0000000, 0xA0000000 + 307200)       -> fb
 *
 * The same map is used by prep030, mac030-host and the firmware, because
 * PatchROM bakes ROM and scratch addresses into the patched ROM.  ScratchMem
 * (the backing's center, window + 32KB) is the baked address, so the backing's
 * size can change without re-running prep030.  The scratch area only stands
 * in for hardware the board doesn't have: booting to the Finder touches it
 * once, within 1KB of the center. */
#ifndef MAC030_MEMMAP_H
#define MAC030_MEMMAP_H

#include <stdint.h>
#include <stddef.h>

#ifdef __cplusplus
extern "C" {
#endif

#define MEMMAP_ROM_WINDOW   0x100000u
#define MEMMAP_SCRATCH_WINDOW 0x10000u	/* Mac addresses reserved */
#define MEMMAP_SCRATCH_SIZE   0x1000u	/* backed (4KB), centered in the window */
#define MEMMAP_FB_MAC       0xA0000000u
#define MEMMAP_FB_SIZE 307200u
#define MEMMAP_NONE         0xFFFFFFFFu

typedef struct {
	uint8_t *ram, *rom, *scratch, *fb;
	uint32_t ram_size, rom_size;
} memmap_t;

extern memmap_t memmap;	/* the current map; read-only outside memmap.c */

void     memmap_init(const memmap_t *m);
/* Host pointer for [mac, mac+len), or NULL unless the range lies in one region. */
uint8_t *memmap_mac2host(uint32_t mac, uint32_t len);
/* As memmap_mac2host, but NULL for the ROM: for host code that writes into
 * Mac memory on the Mac's behalf (disk reads into ioBuffer). */
uint8_t *memmap_mac2host_writable(uint32_t mac, uint32_t len);
/* Mac address of a host pointer inside a region, or MEMMAP_NONE. */
uint32_t memmap_host2mac(const uint8_t *host);
/* Native _BlockMove (memmove in SRAM): returns 1 if handled, 0 to fall back. */
int      mac030_blockmove(uint32_t src, uint32_t dst, int32_t count);
/* Host pointer for [mac, mac+len) if it lies wholly in the frame buffer,
 * else NULL: the CPU glue's first test, since screen drawing is the hot
 * case that misses the inline RAM and ROM paths. */
static inline uint8_t *memmap_fb_ptr(uint32_t mac, uint32_t len)
{
	uint32_t off = mac - MEMMAP_FB_MAC;
	return len <= MEMMAP_FB_SIZE && off <= MEMMAP_FB_SIZE - len ? memmap.fb + off : NULL;
}

#ifdef __cplusplus
}
#endif

#endif
