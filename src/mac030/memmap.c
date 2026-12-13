/* Mac <-> host address map; see memmap.h. */
#include <string.h>
#include "config.h"	/* MAC030_FAST */
#include "memmap.h"

memmap_t memmap;

/* Where the backed scratch area starts inside its window */
#define SCRATCH_OFFSET ((MEMMAP_SCRATCH_WINDOW - MEMMAP_SCRATCH_SIZE) / 2)

void memmap_init(const memmap_t *m)
{
	memmap = *m;
}

/* True if [a, a+len) lies inside [base, base+size); written to avoid overflow. */
static inline int in_range(uint32_t a, uint32_t len, uint32_t base, uint32_t size)
{
	return a >= base && len <= size && a - base <= size - len;
}

uint8_t *MAC030_FAST(memmap_mac2host)(uint32_t mac, uint32_t len)
{
	const uint32_t rom_base = memmap.ram_size;
	const uint32_t scratch_base = rom_base + MEMMAP_ROM_WINDOW + SCRATCH_OFFSET;

	if (in_range(mac, len, 0, memmap.ram_size))
		return memmap.ram + mac;
	if (in_range(mac, len, rom_base, memmap.rom_size))
		return memmap.rom + (mac - rom_base);
	if (in_range(mac, len, scratch_base, MEMMAP_SCRATCH_SIZE))
		return memmap.scratch + (mac - scratch_base);
	if (in_range(mac, len, MEMMAP_FB_MAC, MEMMAP_FB_SIZE))
		return memmap.fb + (mac - MEMMAP_FB_MAC);
	return NULL;
}

uint8_t *memmap_mac2host_writable(uint32_t mac, uint32_t len)
{
	if (in_range(mac, len, memmap.ram_size, memmap.rom_size))
		return NULL;
	return memmap_mac2host(mac, len);
}

static inline int host_in(const uint8_t *p, const uint8_t *base, uint32_t size)
{
	return base && (uintptr_t)p - (uintptr_t)base < size;
}

uint32_t memmap_host2mac(const uint8_t *host)
{
	if (host_in(host, memmap.ram, memmap.ram_size))
		return (uint32_t)(host - memmap.ram);
	if (host_in(host, memmap.rom, memmap.rom_size))
		return memmap.ram_size + (uint32_t)(host - memmap.rom);
	if (host_in(host, memmap.scratch, MEMMAP_SCRATCH_SIZE))
		return memmap.ram_size + MEMMAP_ROM_WINDOW + SCRATCH_OFFSET + (uint32_t)(host - memmap.scratch);
	if (host_in(host, memmap.fb, MEMMAP_FB_SIZE))
		return MEMMAP_FB_MAC + (uint32_t)(host - memmap.fb);
	return MEMMAP_NONE;
}

/* Native _BlockMove in SRAM (avoids calling flash memmove and handles
 * overlapping copies cleanly with 32-bit word transfers). */
int MAC030_FAST(mac030_blockmove)(uint32_t src, uint32_t dst, int32_t count)
{
	if (count <= 0)
		return 1;
	uint32_t n = (uint32_t)count;
	const uint8_t *s;
	uint8_t *d;
	const uint32_t ram_sz = memmap.ram_size;
	if (__builtin_expect(src < ram_sz && n <= ram_sz - src &&
			     dst < ram_sz && n <= ram_sz - dst, 1)) {
		s = memmap.ram + src;
		d = memmap.ram + dst;
	} else {
		s = memmap_mac2host(src, n);
		d = memmap_mac2host_writable(dst, n);
		if (!s || !d)
			return 0;
	}
	if (d == s)
		return 1;
	if ((uintptr_t)d < (uintptr_t)s || (uintptr_t)d - (uintptr_t)s >= n) {
		while (n >= 16) {
			uint32_t w0, w1, w2, w3;
			memcpy(&w0, s, 4); memcpy(&w1, s + 4, 4);
			memcpy(&w2, s + 8, 4); memcpy(&w3, s + 12, 4);
			memcpy(d, &w0, 4); memcpy(d + 4, &w1, 4);
			memcpy(d + 8, &w2, 4); memcpy(d + 12, &w3, 4);
			s += 16; d += 16; n -= 16;
		}
		while (n >= 4) {
			uint32_t w;
			memcpy(&w, s, 4);
			memcpy(d, &w, 4);
			s += 4; d += 4; n -= 4;
		}
		while (n--)
			*d++ = *s++;
	} else {
		s += n;
		d += n;
		while (n >= 4) {
			uint32_t w;
			s -= 4; d -= 4;
			memcpy(&w, s, 4);
			memcpy(d, &w, 4);
			n -= 4;
		}
		while (n--)
			*--d = *--s;
	}
	return 1;
}
