/* The CPU's inline memory accessors (m68kconf.h): RAM and the ROM are read
 * without calling the glue; anything else, or a read that straddles a
 * region's end, takes the slow path. */
#include <stdlib.h>
#include "m68kconf.h"
#include "check.h"

static int slow_calls;
unsigned int bii_read8(unsigned int a) { (void)a; slow_calls++; return 0xA5; }
unsigned int bii_read16(unsigned int a) { (void)a; slow_calls++; return 0xA5A5; }
unsigned int bii_read32(unsigned int a) { (void)a; slow_calls++; return 0xA5A5A5A5u; }
void bii_write8(unsigned int a, unsigned int v) { (void)a; (void)v; slow_calls++; }
void bii_write16(unsigned int a, unsigned int v) { (void)a; (void)v; slow_calls++; }
void bii_write32(unsigned int a, unsigned int v) { (void)a; (void)v; slow_calls++; }

int main(void)
{
	const uint32_t ram_size = 1u << 20, rom_size = 512u << 10;
	uint8_t *ram = calloc(1, ram_size), *rom = malloc(rom_size);
	static uint8_t scratch[MEMMAP_SCRATCH_SIZE], fb[MEMMAP_FB_SIZE];
	for (uint32_t i = 0; i < rom_size; i++)
		rom[i] = (uint8_t)(i * 7 + 1);
	memmap_t m = { ram, rom, scratch, fb, ram_size, rom_size };
	memmap_init(&m);
	ram[0x10] = 0x12; ram[0x11] = 0x34; ram[0x12] = 0x56; ram[0x13] = 0x78;

	slow_calls = 0;
	CHECK(mac030_rd32(0x10) == 0x12345678u);
	CHECK(mac030_rd16(0x10) == 0x1234);
	CHECK(mac030_rd8(0x13) == 0x78);
	CHECK(slow_calls == 0);

	/* ROM: instruction and data reads come straight from the ROM */
	uint32_t r = ram_size + 0x100;
	CHECK(mac030_rd16(r) == (uint32_t)((rom[0x100] << 8) | rom[0x101]));
	CHECK(mac030_rd32(r) == (uint32_t)((rom[0x100] << 24) | (rom[0x101] << 16) | (rom[0x102] << 8) | rom[0x103]));
	CHECK(mac030_rd8(ram_size + rom_size - 1) == rom[rom_size - 1]);
	CHECK(mac030_rd32(ram_size + rom_size - 4) != 0xA5A5A5A5u);
	CHECK(slow_calls == 0);

	/* Straddling reads and other regions take the slow path */
	CHECK(mac030_rd16(ram_size - 1) == 0xA5A5);		/* RAM end into ROM */
	CHECK(mac030_rd32(ram_size + rom_size - 2) == 0xA5A5A5A5u);	/* past the ROM */
	CHECK(mac030_rd8(ram_size + rom_size) == 0xA5);		/* ROM window past the ROM */
	CHECK(mac030_rd16(ram_size + MEMMAP_ROM_WINDOW) == 0xA5A5);	/* scratch */
	CHECK(mac030_rd16(MEMMAP_FB_MAC) == 0xA5A5);		/* frame buffer */
	CHECK(slow_calls == 5);

	/* Writes to the ROM never touch it */
	slow_calls = 0;
	mac030_wr16(ram_size + 0x100, 0xFFFF);
	CHECK(slow_calls == 1 && rom[0x100] == (uint8_t)(0x100 * 7 + 1));
	return CHECK_DONE("accessor_test");
}
