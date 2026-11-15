/* 60Hz/1Hz tick scheduling (plan Task 3). */
#include "clock.h"
#include "check.h"

#define F60 1u	/* INTFLAG_60HZ */
#define F1  2u	/* INTFLAG_1HZ */

int main(void)
{
	mac030_clock_t c;
	mac030_clock_init(&c, 0);
	CHECK(mac030_clock_poll(&c, 16624, false) == 0);
	CHECK(mac030_clock_poll(&c, 16625, false) == F60);
	CHECK(mac030_clock_poll(&c, 16625, false) == 0);

	/* 59 more ticks on time; the 60th tick is also the 1Hz one */
	uint64_t t = 16625;
	for (int i = 2; i <= 59; i++) {
		t = (uint64_t)i * MAC030_TICK_US;
		CHECK(mac030_clock_poll(&c, t, false) == F60);
	}
	CHECK(mac030_clock_poll(&c, 1000000, false) == (F60 | F1));

	/* 10 s late: one tick, no burst of catch-up ticks */
	uint64_t late = 11000000;
	uint32_t f = mac030_clock_poll(&c, late, false);
	CHECK(f & F60);
	CHECK(mac030_clock_poll(&c, late + 1, false) == 0);
	CHECK(mac030_clock_poll(&c, late + MAC030_TICK_US - 1, false) == 0);
	CHECK(mac030_clock_poll(&c, late + MAC030_TICK_US, false) == F60);

	/* tick_inhibit: never the 60Hz flag */
	mac030_clock_init(&c, 0);
	for (uint64_t u = 0; u <= 2000000; u += 1000)
		CHECK((mac030_clock_poll(&c, u, true) & F60) == 0);

	/* The real-time clock: counts seconds from the time it was given */
	mac030_rtc_t r;
	mac030_rtc_init(&r, 3850070400u, 5000000);
	CHECK(mac030_rtc_now(&r, 5000000) == 3850070400u);
	CHECK(mac030_rtc_now(&r, 5999999) == 3850070400u);
	CHECK(mac030_rtc_now(&r, 6000000) == 3850070401u);
	CHECK(!mac030_rtc_save_due(&r, 6000000));

	/* The Mac sets it a byte at a time (ClkNoMem registers 0-3, low byte
	 * first); each byte replaces only itself, in the time as it is now */
	mac030_rtc_write_byte(&r, 0, 0x78, 10000000);
	CHECK(mac030_rtc_now(&r, 10000000) == ((3850070405u & ~0xffu) | 0x78));
	mac030_rtc_write_byte(&r, 1, 0x56, 10000000);
	mac030_rtc_write_byte(&r, 2, 0x34, 10000000);
	mac030_rtc_write_byte(&r, 3, 0xd2, 10000000);
	CHECK(mac030_rtc_now(&r, 10000000) == 0xd2345678u);
	CHECK(mac030_rtc_now(&r, 13500000) == 0xd2345678u + 3);

	/* Saved at once after a set, then every 10 minutes */
	CHECK(mac030_rtc_save_due(&r, 10000000));
	mac030_rtc_saved(&r, 10000000);
	CHECK(!mac030_rtc_save_due(&r, 70000000));
	CHECK(!mac030_rtc_save_due(&r, 609999999));
	CHECK(mac030_rtc_save_due(&r, 610000000));
	return CHECK_DONE("clock_test");
}
