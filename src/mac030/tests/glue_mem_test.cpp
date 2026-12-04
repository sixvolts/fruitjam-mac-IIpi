// SPDX-License-Identifier: GPL-2.0-or-later
/* Basilisk glue integration test: exercises bii_read/write (FB fast path,
 * scratch, ROM write-protection, unmapped), Execute68k/Execute68kTrap, and
 * the Egret A092 stub through the real basilisk_glue.cpp + libbasilisk.a. */
#include "sysdeps.h"
#include "cpu_emulation.h"
#include "memmap.h"
#include "main.h"
#include "prefs.h"
#include "clock.h"
#include "Musashi/m68k.h"
#include "check.h"
#include <stdlib.h>
#include <string.h>

extern "C" {
unsigned int bii_read8(unsigned int addr);
unsigned int bii_read16(unsigned int addr);
unsigned int bii_read32(unsigned int addr);
void bii_write8(unsigned int addr, unsigned int v);
void bii_write16(unsigned int addr, unsigned int v);
void bii_write32(unsigned int addr, unsigned int v);
void (**m68ki_instruction_jump_table)(void);
/* Hooks basilisk_glue.cpp calls during Execute68k slices */
uint64_t mac030_now_us(void) { static uint64_t t = 1000; return t += 100; }
void mac030_on_60hz(void) {}
void mac030_on_1hz(void) {}
void mac030_quit(int why) { (void)why; }
}

extern uint8 *ScratchMem;

static void wr16(uint8 *b, uint32 o, uint16 v) { b[o] = (uint8)(v >> 8); b[o + 1] = (uint8)v; }
static void wr32(uint8 *b, uint32 o, uint32 v)
{
	b[o] = (uint8)(v >> 24); b[o + 1] = (uint8)(v >> 16);
	b[o + 2] = (uint8)(v >> 8); b[o + 3] = (uint8)v;
}

int main(void)
{
	const uint32 ram_sz = 1u << 20, rom_sz = 512u << 10;
	uint8 *ram = (uint8 *)calloc(1, ram_sz);
	uint8 *rom = (uint8 *)calloc(1, rom_sz);
	static uint8 scratch[MEMMAP_SCRATCH_SIZE];
	static uint8 fb[MEMMAP_FB_SIZE + 16]; /* extra guard bytes after FB */
	memset(fb + MEMMAP_FB_SIZE, 0xcc, 16);
	for (uint32 i = 0; i < 64; i++)
		rom[i] = (uint8)(0xa0 + i);

	memmap_t mm = { ram, rom, scratch, fb, ram_sz, rom_sz };
	memmap_init(&mm);
	RAMBaseHost = ram;
	RAMSize = ram_sz;
	ROMBaseHost = rom;
	ROMSize = rom_sz;
	ScratchMem = scratch + MEMMAP_SCRATCH_SIZE / 2;

	m68ki_instruction_jump_table = (void (**)(void))malloc(0x10000 * sizeof(void (*)(void)));
	int argc = 1;
	char arg0[] = "glue_mem_test", *argv0[] = { arg0, NULL };
	char **argv = argv0;
	PrefsInit(NULL, argc, argv);
	CHECK(Init680x0());

	/* 1. Frame buffer fast path: 8/16/32-bit aligned, unaligned, and end boundary */
	bii_write8(MEMMAP_FB_MAC, 0x5a);
	CHECK(fb[0] == 0x5a && bii_read8(MEMMAP_FB_MAC) == 0x5a);
	bii_write16(MEMMAP_FB_MAC + 1, 0x1234);
	CHECK(fb[1] == 0x12 && fb[2] == 0x34 && bii_read16(MEMMAP_FB_MAC + 1) == 0x1234);
	bii_write32(MEMMAP_FB_MAC + MEMMAP_FB_SIZE - 4, 0xdeadbeefu);
	CHECK(bii_read32(MEMMAP_FB_MAC + MEMMAP_FB_SIZE - 4) == 0xdeadbeefu);

	/* Straddling or past FB end must not touch guard bytes and reads 0 */
	bii_write32(MEMMAP_FB_MAC + MEMMAP_FB_SIZE - 2, 0x11223344u);
	bii_write8(MEMMAP_FB_MAC + MEMMAP_FB_SIZE, 0x99);
	CHECK(fb[MEMMAP_FB_SIZE] == 0xcc && fb[MEMMAP_FB_SIZE + 1] == 0xcc);
	CHECK(bii_read32(MEMMAP_FB_MAC + MEMMAP_FB_SIZE - 2) == 0);
	CHECK(bii_read8(MEMMAP_FB_MAC + MEMMAP_FB_SIZE) == 0);

	/* 2. Scratch backed center vs unbacked edges */
	uint32 scratch_center = ram_sz + MEMMAP_ROM_WINDOW + MEMMAP_SCRATCH_WINDOW / 2;
	bii_write32(scratch_center, 0xcafebabeu);
	CHECK(bii_read32(scratch_center) == 0xcafebabeu);
	CHECK(bii_read32(ram_sz + MEMMAP_ROM_WINDOW) == 0); /* unbacked start of window */

	/* 3. ROM read works; ROM writes are silently ignored */
	CHECK(bii_read32(ram_sz) == 0xa0a1a2a3u);
	bii_write32(ram_sz, 0x00000000u);
	bii_write16(ram_sz + 4, 0x0000u);
	bii_write8(ram_sz + 6, 0x00u);
	CHECK(bii_read32(ram_sz) == 0xa0a1a2a3u);
	CHECK(rom[4] == 0xa4 && rom[6] == 0xa6);

	/* 4. Unmapped address returns 0 and ignores writes */
	bii_write32(0x50000000u, 0x12345678u);
	CHECK(bii_read32(0x50000000u) == 0);

	/* 5. Execute68k() round-trip: routine adds D0 + D1 into D0 and sets A0 = (A1) */
	wr32(ram, 0x5000, 0x42424242u);
	wr16(ram, 0x3000, 0xd081); /* add.l d1, d0 */
	wr16(ram, 0x3002, 0x2051); /* movea.l (a1), a0 */
	wr16(ram, 0x3004, 0x4e75); /* rts */

	wr32(ram, 0, 0x4000);
	wr32(ram, 4, 0x2000);
	m68k_pulse_reset();
	m68k_set_reg(M68K_REG_SR, 0x2000);
	m68k_set_reg(M68K_REG_PC, 0x2000);
	m68k_set_reg(M68K_REG_A7, 0x4000);

	M68kRegisters r;
	memset(&r, 0, sizeof r);
	r.d[0] = 100;
	r.d[1] = 234;
	r.a[1] = 0x5000;
	Execute68k(0x3000, &r);
	CHECK(r.d[0] == 334);
	CHECK(r.a[0] == 0x42424242u);
	CHECK(m68k_get_reg(NULL, M68K_REG_PC) == 0x2000u);
	CHECK(m68k_get_reg(NULL, M68K_REG_A7) == 0x4000u);

	/* 6. Execute68kTrap() with _EgretDispatch (0xA092): stub clears pbResult & D0 */
	wr16(ram, 0x6000 + 14, 0xffff); /* non-zero pbResult before call */
	memset(&r, 0, sizeof r);
	r.a[0] = 0x6000;
	r.d[0] = 0xdeadbeefu;
	Execute68kTrap(0xa092, &r);
	CHECK(r.d[0] == 0);
	CHECK(ReadMacInt16(0x6000 + 14) == 0);
	CHECK(m68k_get_reg(NULL, M68K_REG_PC) == 0x2000u);
	CHECK(m68k_get_reg(NULL, M68K_REG_A7) == 0x4000u);

	return CHECK_DONE("glue_mem_test");
}
