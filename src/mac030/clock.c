/* 60Hz and 1Hz tick scheduling; see clock.h. */
#include "config.h"	/* MAC030_FAST */
#include "clock.h"

void mac030_clock_init(mac030_clock_t *c, uint64_t now_us)
{
	c->next_60hz_us = now_us + MAC030_TICK_US;
	c->next_1hz_us = now_us + MAC030_SECOND_US;
}

/* Advance a deadline after it fired: on schedule if we kept up, else from now. */
static uint64_t next_after(uint64_t deadline, uint64_t period, uint64_t now)
{
	deadline += period;
	return deadline > now ? deadline : now + period;
}

uint32_t MAC030_FAST(mac030_clock_poll)(mac030_clock_t *c, uint64_t now_us, bool tick_inhibit)
{
	uint32_t flags = 0;
	if (now_us >= c->next_60hz_us) {
		if (!tick_inhibit)
			flags |= 1;	/* INTFLAG_60HZ */
		c->next_60hz_us = next_after(c->next_60hz_us, MAC030_TICK_US, now_us);
	}
	if (now_us >= c->next_1hz_us) {
		flags |= 2;		/* INTFLAG_1HZ */
		c->next_1hz_us = next_after(c->next_1hz_us, MAC030_SECOND_US, now_us);
	}
	return flags;
}

void mac030_rtc_init(mac030_rtc_t *r, uint32_t mac_time, uint64_t now_us)
{
	r->base = mac_time;
	r->base_us = now_us;
	r->saved_us = now_us;
	r->set = false;
}

uint32_t mac030_rtc_now(const mac030_rtc_t *r, uint64_t now_us)
{
	return r->base + (uint32_t)((now_us - r->base_us) / MAC030_SECOND_US);
}

void mac030_rtc_write_byte(mac030_rtc_t *r, int i, uint8_t b, uint64_t now_us)
{
	uint32_t t = mac030_rtc_now(r, now_us);
	unsigned shift = 8u * (unsigned)(i & 3);
	r->base = (t & ~(0xffu << shift)) | (uint32_t)b << shift;
	r->base_us = now_us;
	r->set = true;
}

bool mac030_rtc_save_due(const mac030_rtc_t *r, uint64_t now_us)
{
	return r->set || now_us - r->saved_us >= MAC030_RTC_SAVE_US;
}

void mac030_rtc_saved(mac030_rtc_t *r, uint64_t now_us)
{
	r->saved_us = now_us;
	r->set = false;
}
