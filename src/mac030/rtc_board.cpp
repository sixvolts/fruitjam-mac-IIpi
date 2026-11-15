// SPDX-License-Identifier: GPL-2.0-or-later
/* The Mac's clock for the 030 machine: TimerDateTime from clock.h's
 * mac030_rtc_t, kept in mac030/clock.bin on the SD card (the Mac time as 4
 * bytes, big-endian) so a time set in Date & Time survives a restart.
 * Saved when set, every 10 minutes and on Shut Down: each save rewrites the
 * mac030 folder's directory entry, beside hd.img's, so not too often.  With
 * no battery the clock stops while the board is off, so it comes back behind
 * by that long. */
#include "sysdeps.h"
#include "timer.h"
#include "clock.h"
#include "files.h"

static const char CLOCK_PATH[] = "mac030/clock.bin";
static mac030_rtc_t rtc;
static bool loaded;

/* On first use, after the SD card is mounted */
static mac030_rtc_t *the_rtc(void)
{
	if (!loaded) {
		uint32 t = MAC030_EPOCH;
		bool ro;
		uint8 b[4];
		void *f = mf_open(CLOCK_PATH, false, &ro);
		if (f) {
			if (mf_read(f, b, 0, 4) == 4)
				t = (uint32)b[0] << 24 | b[1] << 16 | b[2] << 8 | b[3];
			mf_close(f);
		}
		mac030_rtc_init(&rtc, t, mac030_now_us());
		loaded = true;
	}
	return &rtc;
}

uint32 TimerDateTime(void)
{
	return mac030_rtc_now(the_rtc(), mac030_now_us());
}

/* The Mac set byte i of the clock (ClkNoMem registers 0-3, in emul_op.cpp) */
void mac030_rtc_set_byte(int i, uint8 b)
{
	mac030_rtc_write_byte(the_rtc(), i, b, mac030_now_us());
}

static void save(uint64_t now)
{
	uint32 t = mac030_rtc_now(&rtc, now);
	uint8 b[4] = { (uint8)(t >> 24), (uint8)(t >> 16), (uint8)(t >> 8), (uint8)t };
	if (!mf_save(CLOCK_PATH, b, sizeof b))
		printf("mac030: couldn't save %s\n", CLOCK_PATH);
	mac030_rtc_saved(&rtc, now);	/* after a failure too: try again in 10 minutes, not every second */
}

/* Once a second: save after a set, and every 10 minutes */
extern "C" void mac030_rtc_poll(void)
{
	uint64_t now = mac030_now_us();
	if (mac030_rtc_save_due(the_rtc(), now))
		save(now);
}

/* Before stopping or restarting */
extern "C" void mac030_rtc_flush(void)
{
	if (loaded)
		save(mac030_now_us());
}
