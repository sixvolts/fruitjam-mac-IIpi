// SPDX-License-Identifier: GPL-2.0-or-later
/* The 030 machine's start-up on the board (core 1): memory map, Basilisk's
 * InitAll with the ROM in flash, and the paged opcode table in SRAM. */
#include "sysdeps.h"
#include "cpu_emulation.h"
#include "main.h"
#include "prefs.h"
#include "memmap.h"
#include "rom030.h"
#include "optable.h"
#include "boot030.h"

extern uint8 *ScratchMem;
extern bool mac030_rom_writable;
extern const rom_patch_state_t *mac030_rom_state;
extern "C" uint8 *mac030_video_fb(void);
extern bool InitAll(const char *vmdir);
extern "C" void (**m68ki_instruction_jump_table)(void);

optable_t mac030_optable;
// 56KB of SRAM; 437 of 448 blocks used.  A fixed global, so dispatch indexes a
// constant address instead of reloading optable.blocks every instruction
extern "C" { m68k_handler_t mac030_opblocks[OPTABLE_MAX_BLOCKS * 32]; }
static uint8 scratch[MEMMAP_SCRATCH_SIZE];

bool mac030_boot(uint8_t *ram, uint32_t ram_size, const rom030_header_t *hdr, const uint8_t *rom)
{
	// The CPU's inline accessors use the board's map as constants (m68kconf.h)
	if (ram != (uint8_t *)0x11000000u || ram_size != ((uint32_t)MAC030_RAM_MB << 20) ||
	    rom != (const uint8_t *)ROM030_ROM_XIP) {
		printf("mac030: memory map differs from the accessors' constants (m68kconf.h)\n");
		return false;
	}
	// Clear Mac low memory (including WarmStart 'WLSC' at 0x0CFC) so a
	// warm watchdog_reboot never triggers premature interrupts during boot
	memset(ram, 0, 0x10000);
	memmap_t m = { ram, (uint8_t *)rom, scratch, mac030_video_fb(), ram_size, ROM030_ROM_SIZE };
	memmap_init(&m);
	RAMBaseHost = ram;
	RAMSize = ram_size;
	ROMBaseHost = (uint8 *)rom;
	ROMSize = ROM030_ROM_SIZE;
	ScratchMem = scratch + MEMMAP_SCRATCH_SIZE / 2;
	mac030_rom_writable = false;	// flash
	mac030_rom_state = &hdr->state;

	// Musashi builds its flat table in the top 256KB of Mac RAM, unused until the Mac starts
	m68k_handler_t *flat = (m68k_handler_t *)(ram + ram_size - 0x10000 * sizeof(m68k_handler_t));
	m68ki_instruction_jump_table = flat;

	int argc = 1;
	char arg0[] = "mac030", *argv0[] = {arg0, NULL};
	char **argv = argv0;
	PrefsInit(NULL, argc, argv);
	if (!InitAll(NULL))
		return false;

	uint32_t n = optable_pack(&mac030_optable, flat, mac030_opblocks, OPTABLE_MAX_BLOCKS);
	memset(flat, 0, 0x10000 * sizeof(m68k_handler_t));
	if (!n) {
		printf("mac030: opcode table does not fit in %u blocks\n", OPTABLE_MAX_BLOCKS);
		return false;
	}
	printf("mac030: opcode table packed into %u blocks (%u bytes of SRAM)\n", (unsigned)n,
	       (unsigned)(n * 32 * sizeof(m68k_handler_t) + sizeof mac030_optable.map));
	return true;
}

void mac030_run(void)
{
	Start680x0();	// doesn't return
}
