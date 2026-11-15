/* The 030 machine's clock: the 60Hz and 1Hz ticks, polled from the CPU loop
 * (no threads).  Time Manager deadlines are polled with TimerPollDue() in
 * Basilisk's timer.cpp; this file only schedules the ticks. */
#ifndef MAC030_CLOCK_H
#define MAC030_CLOCK_H

#include <stdbool.h>
#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

#define MAC030_TICK_US 16625u	/* Basilisk's 60.15Hz tick */
#define MAC030_SECOND_US 1000000u

/* Mac time (seconds since 1904) at boot when no time was saved.  Default:
 * 2026-01-01 00:00. */
#ifndef MAC030_EPOCH
#define MAC030_EPOCH 3850070400u
#endif

typedef struct { uint64_t next_60hz_us, next_1hz_us; } mac030_clock_t;

void     mac030_clock_init(mac030_clock_t *c, uint64_t now_us);
/* INTFLAG_60HZ (1) and/or INTFLAG_1HZ (2) now due.  A late poll gets one
 * tick, never a burst; tick_inhibit suppresses the 60Hz tick. */
uint32_t mac030_clock_poll(mac030_clock_t *c, uint64_t now_us, bool tick_inhibit);

/* The Mac's real-time clock (seconds since 1904).  The board has no
 * battery-backed clock: it counts from the time saved on the SD card,
 * which is saved when the Mac sets it and every 10 minutes. */
#define MAC030_RTC_SAVE_US (600ull * MAC030_SECOND_US)
typedef struct {
	uint32_t base;		/* the time at base_us */
	uint64_t base_us;
	uint64_t saved_us;	/* when last saved */
	bool set;		/* set by the Mac since then */
} mac030_rtc_t;

void     mac030_rtc_init(mac030_rtc_t *r, uint32_t mac_time, uint64_t now_us);
uint32_t mac030_rtc_now(const mac030_rtc_t *r, uint64_t now_us);
/* Byte i (0 = lowest) of the time becomes b, the rest as it is now */
void     mac030_rtc_write_byte(mac030_rtc_t *r, int i, uint8_t b, uint64_t now_us);
bool     mac030_rtc_save_due(const mac030_rtc_t *r, uint64_t now_us);
void     mac030_rtc_saved(mac030_rtc_t *r, uint64_t now_us);

/* rtc_board.cpp's saved clock: once a second (saves when due), and before
 * stopping or restarting */
void     mac030_rtc_poll(void);
void     mac030_rtc_flush(void);

/* Microseconds since boot; one definition per build. */
uint64_t mac030_now_us(void);

#ifdef __cplusplus
}
#endif

#endif
