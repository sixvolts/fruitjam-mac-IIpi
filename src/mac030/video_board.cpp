// SPDX-License-Identifier: GPL-2.0-or-later
/* One 640x480 monitor (1-bit or 8-bit) for the 030 machine, with its frame buffer in
 * host memory (SRAM on the board) at Mac address MEMMAP_FB_MAC.  Replaces
 * SDL/video_sdl2.cpp.  Scan-out is the build's job (HSTX on the board). */
#include "sysdeps.h"
#include "cpu_emulation.h"
#include "video.h"
#include "adb.h"
#include "memmap.h"
#include "scan.h"

static uint8 framebuffer[MEMMAP_FB_SIZE] __attribute__((aligned(4)));

extern "C" uint8 *mac030_video_fb(void) { return framebuffer; }

/* ROM writes from the video driver (slot ROM parameters).  The board's ROM
 * is flash and mac030-host's is read-only, so: write only when the bytes
 * change, and only if the ROM is writable (prep030).  Returns true if it
 * wrote. */
bool mac030_rom_writable = true;

bool mac030_rom_write(uint32 offset, const uint8 *src, uint32 n)
{
	if (offset > ROMSize || n > ROMSize - offset)
		return false;
	if (memcmp(ROMBaseHost + offset, src, n) == 0)
		return false;
	if (!mac030_rom_writable) {
		printf("mac030: warning: video driver wanted to change the ROM at %06x; ignored\n", (unsigned)offset);
		return false;
	}
	memcpy(ROMBaseHost + offset, src, n);
	return true;
}

/* Tell the scan-out (and mac030-host's screenshots) the mode's layout */
static void set_scan_mode(const video_mode &mode)
{
	mac030_scan.row_bytes = mode.bytes_per_row;
	mac030_scan.depth = mode.depth == VDEPTH_8BIT ? 8 : mode.depth == VDEPTH_4BIT ? 4 : 1;
}

class mac030_monitor : public monitor_desc {
public:
	mac030_monitor(const vector<video_mode> &modes, video_depth depth) : monitor_desc(modes, depth, 0x80) {}
	virtual void switch_to_current_mode(void)
	{
		set_scan_mode(get_current_mode());
		set_mac_frame_base(MEMMAP_FB_MAC);
	}
	virtual void set_palette(uint8 *pal, int num) { mac030_palette_rgb565(mac030_scan.lut, pal, num); }
	virtual void set_gamma(uint8 *, int) {}
};

bool VideoInit(bool)
{
	/* One resolution in three depths; all share the frame buffer */
	vector<video_mode> modes;
	video_mode mode;
	mode.x = 640;
	mode.y = 480;
	mode.resolution_id = 0x80;
	mode.user_data = 0;
	mode.depth = VDEPTH_1BIT;
	mode.bytes_per_row = 640 / 8;
	modes.push_back(mode);
	mode.depth = VDEPTH_4BIT;	/* 16 colours, for games that want them */
	mode.bytes_per_row = 640 / 2;
	modes.push_back(mode);
	mode.depth = VDEPTH_8BIT;
	mode.bytes_per_row = 640;
	modes.push_back(mode);

	/* White to black until the Mac sets its CLUT (index 0 white, as the
	 * Mac's own 1-bit and 8-bit tables have it) */
	for (int i = 0; i < 256; i++) {
		uint8 g = (uint8)(255 - i), rgb[3] = {g, g, g};
		mac030_palette_rgb565(mac030_scan.lut + i, rgb, 1);
	}

	mac030_monitor *monitor = new mac030_monitor(modes, VDEPTH_8BIT);
	set_scan_mode(monitor->get_current_mode());
	monitor->set_mac_frame_base(MEMMAP_FB_MAC);
	VideoMonitors.push_back(monitor);

	MacFrameBaseHost = framebuffer;
	MacFrameSize = sizeof framebuffer;
	MacFrameLayout = FLAYOUT_DIRECT;
	memset(framebuffer, 0, sizeof framebuffer);

	ADBSetRelMouseMode(true);	// USB mice report movement, not position
	return true;
}

void VideoExit(void) {}
void VideoInterrupt(void) {}
void VideoQuitFullScreen(void) {}
void VideoRefresh(void) {}
