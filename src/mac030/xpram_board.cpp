// SPDX-License-Identifier: GPL-2.0-or-later
/* XPRAM in mac030/xpram.bin on the SD card, written back only when it
 * changes (mac030_xpram_poll runs at 1Hz).  A failed save (card full or
 * pulled, file read-only) is retried after XPRAM_RETRY_POLLS, not every
 * second.  Replaces SDL/xpram_sdl.cpp. */
#include "sysdeps.h"
#include "xpram.h"
#include "files.h"
#include "disk.h"

static const char XPRAM_PATH[] = "mac030/xpram.bin";
static uint8 last_saved[XPRAM_SIZE];
enum { XPRAM_RETRY_POLLS = 600 };	/* 10 minutes */
static int retry_wait;	/* polls left before retrying a failed save */

void LoadXPRAM(const char *)
{
	memset(XPRAM, 0, XPRAM_SIZE);
	bool ro;
	void *f = mf_open(XPRAM_PATH, false, &ro);
	if (f) {
		mf_read(f, XPRAM, 0, XPRAM_SIZE);
		mf_close(f);
	}
	memcpy(last_saved, XPRAM, XPRAM_SIZE);
}

void SaveXPRAM(void)
{
	if (mf_save(XPRAM_PATH, XPRAM, XPRAM_SIZE)) {
		memcpy(last_saved, XPRAM, XPRAM_SIZE);
		retry_wait = 0;
	} else {
		if (!retry_wait)
			printf("mac030: can't save %s; retrying in 10 minutes\n", XPRAM_PATH);
		retry_wait = XPRAM_RETRY_POLLS;
	}
}

void ZapPRAM(void)
{
	memset(XPRAM, 0, XPRAM_SIZE);
	SaveXPRAM();
}

extern "C" void mac030_xpram_poll(void)
{
	if (retry_wait && --retry_wait)
		return;
	if (memcmp(XPRAM, last_saved, XPRAM_SIZE) != 0) {
		/* The Startup Disk control panel's choice: drive number and
		 * driver refnum (disk.cpp writes startup.txt) */
		if (memcmp(XPRAM + 0x78, last_saved + 0x78, 4) != 0)
			DiskStartupChanged();
		SaveXPRAM();
	}
}
