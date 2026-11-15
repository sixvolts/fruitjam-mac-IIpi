/* XPRAM in mac030/xpram.bin on the SD card, written back only when it
 * changes (mac030_xpram_poll runs at 1Hz).  Replaces SDL/xpram_sdl.cpp. */
#include "sysdeps.h"
#include "xpram.h"
#include "files.h"

static const char XPRAM_PATH[] = "mac030/xpram.bin";
static uint8 last_saved[XPRAM_SIZE];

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
	if (mf_save(XPRAM_PATH, XPRAM, XPRAM_SIZE))
		memcpy(last_saved, XPRAM, XPRAM_SIZE);
}

void ZapPRAM(void)
{
	memset(XPRAM, 0, XPRAM_SIZE);
	SaveXPRAM();
}

extern "C" void mac030_xpram_poll(void)
{
	if (memcmp(XPRAM, last_saved, XPRAM_SIZE) != 0)
		SaveXPRAM();
}
