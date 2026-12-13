// SPDX-License-Identifier: GPL-2.0-or-later
/* XPRAM saved to the SD card only when it changes (plan Task 5). */
#include "sysdeps.h"
#include "xpram.h"
#include "files.h"
extern "C" {
#include "check.h"
}
extern "C" void mac030_xpram_poll(void);

static int saves, startup_changes;
void DiskStartupChanged(void) { startup_changes++; }
static bool save_ok = true;
static uint8_t saved[256];
extern "C" {
void *mf_open(const char *, bool, bool *) { return NULL; }	/* no xpram.bin yet */
size_t mf_read(void *, void *, uint64_t, size_t) { return 0; }
size_t mf_write(void *, const void *, uint64_t, size_t) { return 0; }
uint64_t mf_size(void *) { return 0; }
void mf_close(void *) {}
bool mf_save(const char *path, const void *b, size_t n)
{
	CHECK(strcmp(path, "mac030/xpram.bin") == 0);
	CHECK(n == 256);
	saves++;
	if (!save_ok)
		return false;
	memcpy(saved, b, 256);
	return true;
}
}

int main(void)
{
	memset(XPRAM, 0xaa, sizeof XPRAM);
	LoadXPRAM(NULL);
	int zeros = 1;
	for (int i = 0; i < 256; i++)
		zeros &= XPRAM[i] == 0;
	CHECK(zeros);

	mac030_xpram_poll();
	CHECK(saves == 0);
	XPRAM[0x10] = 0x42;
	mac030_xpram_poll();
	mac030_xpram_poll();
	CHECK(saves == 1);
	CHECK(saved[0x10] == 0x42);

	/* A failed save (card full, read-only file) isn't retried every
	 * second: the next try is 10 minutes of polls later */
	save_ok = false;
	XPRAM[0x11] = 0x43;
	mac030_xpram_poll();
	CHECK(saves == 2);
	for (int i = 0; i < 599; i++)
		mac030_xpram_poll();
	CHECK(saves == 2);
	mac030_xpram_poll();
	CHECK(saves == 3);
	/* ...and once it works again, saves resume as normal */
	save_ok = true;
	for (int i = 0; i < 600; i++)
		mac030_xpram_poll();
	CHECK(saves == 4);
	CHECK(saved[0x11] == 0x43);
	/* Shut Down saves at once, whatever the back-off */
	save_ok = false;
	XPRAM[0x12] = 0x44;
	mac030_xpram_poll();
	SaveXPRAM();
	CHECK(saves == 6);

	/* The Startup Disk control panel's bytes (0x78-0x7b) changing tells
	 * the disk driver, once, before the save; other bytes don't */
	save_ok = true;
	SaveXPRAM();
	CHECK(startup_changes == 0);
	XPRAM[0x7b] = 0xc1;
	mac030_xpram_poll();
	CHECK(startup_changes == 1 && saved[0x7b] == 0xc1);
	mac030_xpram_poll();
	XPRAM[0x77] = 1;
	mac030_xpram_poll();
	CHECK(startup_changes == 1);

	/* Direct SaveXPRAM (e.g. Shut Down within <1s of changing Startup Disk)
	 * also notifies the disk driver before saving */
	XPRAM[0x7b] = 0xc2;
	SaveXPRAM();
	CHECK(startup_changes == 2 && saved[0x7b] == 0xc2);
	return CHECK_DONE("xpram_test");
}
