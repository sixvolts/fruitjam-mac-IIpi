/* Basilisk II configuration for the 030 machine (pico-mac milestone 2).
 * One configuration for the firmware, prep030 and mac030-host. */
#ifndef MAC030_CONFIG_H
#define MAC030_CONFIG_H

#define MAC030 1
#ifndef PICO_ON_DEVICE
#define PICO_ON_DEVICE 0	/* host builds (the pico-sdk defines it on the board) */
#endif
#define EMULATED_68K 1
#define DIRECT_ADDRESSING 1
#define REAL_ADDRESSING 0
#define UPDATE_UAE 1
#define ROM_IS_WRITE_PROTECTED 0
#define USE_SCRATCHMEM_SUBTERFUGE 1
#define SUPPORTS_EXTFS 0
/* Hot code runs from SRAM on the board (.time_critical is copied there at boot) */
#if PICO_ON_DEVICE
#define MAC030_FAST(x) __attribute__((section(".time_critical." #x))) x
#else
#define MAC030_FAST(x) x
#endif

/* Time Manager deadlines polled from the CPU loop: no timer thread */
#define PRECISE_TIMING 1
#define PRECISE_TIMING_POLL 1

#endif
