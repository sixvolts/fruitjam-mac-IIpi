// SPDX-License-Identifier: GPL-2.0-or-later
/* Basilisk II's timer host functions for the 030 machine: tm_time_t is
 * microseconds since boot (sysdeps.h).  Replaces Unix/timer_unix.cpp. */
#include "sysdeps.h"
#include "timer.h"
#include "clock.h"

void timer_current_time(tm_time_t &t) { t = mac030_now_us(); }
void timer_add_time(tm_time_t &res, tm_time_t a, tm_time_t b) { res = a + b; }
void timer_sub_time(tm_time_t &res, tm_time_t a, tm_time_t b) { res = a - b; }
int timer_cmp_time(tm_time_t a, tm_time_t b) { return a < b ? -1 : a > b ? 1 : 0; }

/* Mac times: positive = milliseconds, negative = -microseconds */
void timer_mac2host_time(tm_time_t &res, int32 mactime)
{
	res = mactime > 0 ? (tm_time_t)mactime * 1000 : (tm_time_t)(-(int64)mactime);
}

int32 timer_host2mac_time(tm_time_t hosttime)
{
	// A negative difference (an overdue task's remaining time, computed in
	// unsigned microseconds) is 0, as on the desktop (timer_unix.cpp)
	if ((int64)hosttime < 0)
		return 0;
	if (hosttime > 0x7fffffffu)
		return (int32)(hosttime / 1000);	// milliseconds
	return -(int32)hosttime;			// microseconds
}

void Microseconds(uint32 &hi, uint32 &lo)
{
	uint64 t = mac030_now_us();
	hi = (uint32)(t >> 32);
	lo = (uint32)t;
}

// TimerDateTime is in rtc_board.cpp, with the saved clock
