// SPDX-License-Identifier: GPL-2.0-or-later
/* The 640x480 monitor (1-bit and 8-bit), and ROM writes that must not touch a
 * read-only ROM (plan Task 6; Review Focus 1). */
#include "sysdeps.h"
#include "cpu_emulation.h"
#include "video.h"
#include "memmap.h"
#include "scan.h"
#include <sys/mman.h>
#include <unistd.h>
extern "C" {
#include "check.h"
}
extern bool mac030_rom_write(uint32 offset, const uint8 *src, uint32 n);
extern bool mac030_rom_writable;

/* Linked from Basilisk's video.cpp; not reached here */
uint8 *ROMBaseHost; uint32 ROMBaseMac, ROMSize;
uint8 *MacFrameBaseHost; uint32 MacFrameSize; int MacFrameLayout;	/* the glue defines these */
extern "C" void Execute68kTrap(uint16, M68kRegisters *) {}
extern "C" void Execute68k(uint32, M68kRegisters *) {}
void ChecksumSlotROM(void) {}
void ADBSetRelMouseMode(bool) {}

int main(void)
{
	CHECK(VideoInit(false));
	CHECK(VideoMonitors.size() == 1);
	const monitor_desc *m = VideoMonitors[0];
	const video_mode &mode = m->get_current_mode();
	CHECK(mode.x == 640 && mode.y == 480);
	CHECK(mode.depth == VDEPTH_8BIT);
	CHECK(mode.bytes_per_row == 640);
	CHECK(m->get_mac_frame_base() == 0xA0000000u);
	/* Three modes: 1-bit, 16 colours and 256 (the mode list is private; ask by depth) */
	CHECK(m->has_depth(VDEPTH_1BIT) && m->has_depth(VDEPTH_4BIT) && m->has_depth(VDEPTH_8BIT));
	CHECK(!m->has_depth(VDEPTH_2BIT) && !m->has_depth(VDEPTH_16BIT));
	/* Deepest first: the ROM boots in mode 0x80, so that is 8-bit */
	CHECK(m->depth_to_apple_mode(VDEPTH_8BIT) == 0x80);
	CHECK(m->depth_to_apple_mode(VDEPTH_4BIT) == 0x81);
	CHECK(m->depth_to_apple_mode(VDEPTH_1BIT) == 0x82);
	CHECK(m->get_bytes_per_row(VDEPTH_4BIT, 0x80) == 320);
	CHECK(m->get_apple_mode() == 0x80);

	/* The scan-out's view of the mode and palette */
	CHECK(mac030_scan.depth == 8 && mac030_scan.row_bytes == 640);
	CHECK(mac030_scan.lut[0] == 0xFFFF && mac030_scan.lut[255] == 0x0000);
	uint8 pal[256 * 3] = {255, 0, 0};
	VideoMonitors[0]->set_palette(pal, 256);
	CHECK(mac030_scan.lut[0] == 0xF800);

	/* The ROM's boot NewGDevice treats mode 0x80 as 1-bit and asks for grays;
	 * the driver ignores that first request, then honours the System's */
	{
		static uint8 ram[0x10000], scratch[MEMMAP_SCRATCH_SIZE], fakerom[0x1000];
		memmap_t mm = { ram, fakerom, scratch, NULL, sizeof ram, sizeof fakerom };
		memmap_init(&mm);
		monitor_desc *dm = VideoMonitors[0];
		const uint32 pb = 0x1000;	/* csMode is the first byte */
		dm->driver_open();
		WriteMacInt8(pb, 1);
		CHECK(dm->driver_control(6, pb, 0) == 0);	/* cscSetGray on, from the ROM */
		CHECK(dm->driver_status(6, pb) == 0 && ReadMacInt8(pb) == 0);	/* cscGetGray: still colour */
		/* ... and once the ROM has made MainDevice, it is marked colour (gdDevType) */
		WriteMacInt32(0x8a4, 0x2000); WriteMacInt32(0x2000, 0x2100); WriteMacInt16(0x2100 + 20, 0xb800);
		CHECK(dm->driver_status(6, pb) == 0 && ReadMacInt16(0x2100 + 20) == 0xb801);
		WriteMacInt16(0x2100 + 20, 0xb800);
		CHECK(dm->driver_status(6, pb) == 0 && ReadMacInt16(0x2100 + 20) == 0xb800);	/* only once */
		WriteMacInt8(pb, 1);
		CHECK(dm->driver_control(6, pb, 0) == 0);	/* the System (or Monitors) asks again */
		CHECK(dm->driver_status(6, pb) == 0 && ReadMacInt8(pb) == 1);
		WriteMacInt8(pb, 0);
		CHECK(dm->driver_control(6, pb, 0) == 0);
		CHECK(dm->driver_status(6, pb) == 0 && ReadMacInt8(pb) == 0);
	}

	/* A read-only ROM, like flash on the board */
	long page = sysconf(_SC_PAGESIZE);
	uint8 *rom = (uint8 *)mmap(NULL, page, PROT_READ | PROT_WRITE, MAP_ANON | MAP_PRIVATE, -1, 0);
	memset(rom, 0x11, page);
	ROMBaseHost = rom;
	ROMSize = (uint32)page;
	mprotect(rom, page, PROT_READ);
	mac030_rom_writable = false;
	uint8 same[4] = {0x11, 0x11, 0x11, 0x11}, other[4] = {1, 2, 3, 4};
	CHECK(!mac030_rom_write(16, same, 4));		/* unchanged: no write */
	CHECK(!mac030_rom_write(16, other, 4));		/* changed but read-only: refused */
	CHECK(rom[16] == 0x11);

	/* A writable ROM (prep030) takes the change, but rejects out-of-range offsets */
	mprotect(rom, page, PROT_READ | PROT_WRITE);
	mac030_rom_writable = true;
	CHECK(!mac030_rom_write((uint32)page, other, 4));
	CHECK(!mac030_rom_write(0xfffffff0u, other, 4));
	CHECK(mac030_rom_write(16, other, 4));
	CHECK(rom[16] == 1 && rom[19] == 4);
	return CHECK_DONE("video_test");
}
