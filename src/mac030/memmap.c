/* Mac <-> host address map; see memmap.h. */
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
	return base && p >= base && (size_t)(p - base) < size;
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
