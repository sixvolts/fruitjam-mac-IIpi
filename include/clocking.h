#pragma once

#include <stdint.h>

#ifndef RP2350_PSRAM_MAX_SCK_HZ
#define RP2350_PSRAM_MAX_SCK_HZ (133000000)
#endif

enum clk_sys_speed {
    CLK_SYS_288MHZ = 1,
    CLK_SYS_264MHZ = 2,
    CLK_SYS_176MHZ = 3,
    CLK_SYS_132MHZ = 4,
};

extern void overclock(enum clk_sys_speed clk_sys_div);
void hstx_clock_hz(uint32_t bit_clk_hz);

// PSRAM (QMI M1) timing.  overclock() picks the configured values; the
// memtest uses these to sweep and then restore them.
void psram_set_timing(uint8_t clockDivider, uint8_t rxDelay);
void psram_get_timing(uint8_t *clockDivider, uint8_t *rxDelay);
