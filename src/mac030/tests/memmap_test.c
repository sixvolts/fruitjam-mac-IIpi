/* Mac<->host address regions (plan Task 2). */
#include <stdlib.h>
#include "memmap.h"
#include "check.h"

int main(void)
{
	const uint32_t ram_size = 8u << 20, rom_size = 512u << 10;
	uint8_t *ram = malloc(ram_size), *rom = malloc(rom_size);
	uint8_t *scratch = malloc(MEMMAP_SCRATCH_SIZE), *fb = malloc(MEMMAP_FB_SIZE);
	memmap_t m = { ram, rom, scratch, fb, ram_size, rom_size };
	uint8_t local = 0;
	memmap_init(&m);

	CHECK(memmap_mac2host(0, 1) == ram);
	CHECK(memmap_mac2host(ram_size - 4, 4) == ram + ram_size - 4);
	CHECK(memmap_mac2host(ram_size - 2, 4) == NULL);	/* crosses the end of RAM */
	CHECK(memmap_mac2host(ram_size, 1) == rom);
	CHECK(memmap_mac2host(ram_size + rom_size - 1, 1) == rom + rom_size - 1);
	CHECK(memmap_mac2host(ram_size + rom_size, 1) == NULL);	/* window past the ROM */
	/* Only the middle 16KB of the 64KB scratch window is backed */
	CHECK(MEMMAP_SCRATCH_SIZE == 0x4000u && MEMMAP_SCRATCH_WINDOW == 0x10000u);
	CHECK(memmap_mac2host(ram_size + MEMMAP_ROM_WINDOW + 0x6000, 1) == scratch);
	CHECK(memmap_mac2host(ram_size + MEMMAP_ROM_WINDOW + 0x9FFF, 1) == scratch + 0x3FFF);
	CHECK(memmap_mac2host(ram_size + MEMMAP_ROM_WINDOW + 0x5FFF, 1) == NULL);
	CHECK(memmap_mac2host(ram_size + MEMMAP_ROM_WINDOW + 0x9FFF, 2) == NULL);
	CHECK(memmap_mac2host(ram_size + MEMMAP_ROM_WINDOW, 1) == NULL);
	CHECK(memmap_mac2host(MEMMAP_FB_MAC, 1) == fb);
	CHECK(memmap_mac2host(MEMMAP_FB_MAC + MEMMAP_FB_SIZE - 1, 1) == fb + MEMMAP_FB_SIZE - 1);
	CHECK(memmap_mac2host(MEMMAP_FB_MAC + MEMMAP_FB_SIZE, 1) == NULL);
	CHECK(MEMMAP_FB_SIZE == 307200u);
	/* The frame buffer's fast check: wholly inside, or NULL */
	CHECK(memmap_fb_ptr(MEMMAP_FB_MAC, 4) == fb);
	CHECK(memmap_fb_ptr(MEMMAP_FB_MAC + MEMMAP_FB_SIZE - 4, 4) == fb + MEMMAP_FB_SIZE - 4);
	CHECK(memmap_fb_ptr(MEMMAP_FB_MAC + MEMMAP_FB_SIZE - 3, 4) == NULL);	/* straddles the end */
	CHECK(memmap_fb_ptr(MEMMAP_FB_MAC + MEMMAP_FB_SIZE, 1) == NULL);	/* QuickDraw's one-past */
	CHECK(memmap_fb_ptr(MEMMAP_FB_MAC - 1, 1) == NULL);
	CHECK(memmap_fb_ptr(MEMMAP_FB_MAC - 2, 4) == NULL);
	CHECK(memmap_fb_ptr(0x10, 4) == NULL);	/* RAM */
	CHECK(memmap_fb_ptr(0xFFFFFFFEu, 4) == NULL);
	CHECK(memmap_mac2host(0xFFFFFFF0u, 32) == NULL);	/* wraps around */

	CHECK(memmap_host2mac(ram + 0x1234) == 0x1234);
	CHECK(memmap_host2mac(rom) == ram_size);
	/* ScratchMem (the backing's center) keeps the Mac address PatchROM baked in */
	CHECK(memmap_host2mac(scratch + MEMMAP_SCRATCH_SIZE / 2) == ram_size + 0x108000);
	CHECK(memmap_host2mac(scratch) == ram_size + 0x106000);
	CHECK(memmap_host2mac(fb) == 0xA0000000u);
	CHECK(memmap_host2mac(&local) == 0xFFFFFFFFu);

	/* Writable ranges, for host code that fills Mac memory (disk reads):
	 * RAM, scratch and the screen, never the ROM, never past a region */
	CHECK(memmap_mac2host_writable(0, 512) == ram);
	CHECK(memmap_mac2host_writable(ram_size - 512, 512) == ram + ram_size - 512);
	CHECK(memmap_mac2host_writable(ram_size - 512, 1024) == NULL);
	CHECK(memmap_mac2host_writable(ram_size, 512) == NULL);	/* ROM */
	CHECK(memmap_mac2host_writable(0xA0000000u, 512) == fb);
	CHECK(memmap_mac2host_writable(0x50000000u, 512) == NULL);
	CHECK(memmap_mac2host_writable(0xFFFFFE00u, 1024) == NULL);	/* wraps */
	return CHECK_DONE("memmap_test");
}
