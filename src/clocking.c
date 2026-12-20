#include "clocking.h"

#include <stdio.h>
#include <stdlib.h>
#include <limits.h>
#include "pico.h"
#include "pico/stdio.h"
#include "hardware/clocks.h"
#include "hardware/pll.h"
#include "hardware/structs/ioqspi.h"
#include "hardware/structs/qmi.h"
#include "hardware/timer.h"
#include "hardware/sync.h"
#include "hardware/vreg.h"

// Flash (QMI M0) timing once the system clock is up: 96MHz SCK at 288MHz
// (stays inside W25Q128JV's 133MHz rating with wide margin), 132MHz at 264MHz.
// Override with -DFLASH_CLKDIV / -DFLASH_RXDELAY.
#ifndef FLASH_CLKDIV
#if MAC030_288MHZ
#define FLASH_CLKDIV 3
#else
#define FLASH_CLKDIV 2
#endif
#endif

#ifndef FLASH_RXDELAY
#if MAC030_288MHZ
#define FLASH_RXDELAY 3
#else
#define FLASH_RXDELAY 2
#endif
#endif

static void __no_inline_not_in_flash_func(set_qmi_timing)() {
    // Make sure flash is deselected - QMI doesn't appear to have a busy flag(!)
    while ((ioqspi_hw->io[1].status & IO_QSPI_GPIO_QSPI_SS_STATUS_OUTTOPAD_BITS) != IO_QSPI_GPIO_QSPI_SS_STATUS_OUTTOPAD_BITS)
        ;

    qmi_hw->m[0].timing = 1 << QMI_M0_TIMING_COOLDOWN_LSB |
                          FLASH_RXDELAY << QMI_M0_TIMING_RXDELAY_LSB |
                          FLASH_CLKDIV << QMI_M0_TIMING_CLKDIV_LSB;
    // Force a read through XIP to ensure the timing is applied
    volatile uint32_t* ptr = (volatile uint32_t*)0x14000000;
    (void) *ptr;
}

#ifndef RP2350_PSRAM_MAX_SELECT_FS64
/* 7.0 us (in units of 64 cycles) leaves margin for an in-flight cache-line
 * transfer to finish before APS6404L's 8 us tCEM limit. */
#define RP2350_PSRAM_MAX_SELECT_FS64 (109375000)
#endif

#ifndef RP2350_PSRAM_MIN_DESELECT_FS
#define RP2350_PSRAM_MIN_DESELECT_FS (50000000)
#endif

#ifndef RP2350_PSRAM_RX_DELAY_FS
#define RP2350_PSRAM_RX_DELAY_FS (3333333*2)
#endif

#define SEC_TO_FS 1000000000000000ll

static uint8_t psram_clock_divider, psram_rx_delay;

// Program the PSRAM timing.  maxSelect and minDeselect follow the system
// clock; the clock divider and RX delay are what Phase 1 experiments vary.
void __no_inline_not_in_flash_func(psram_set_timing)(uint8_t clockDivider, uint8_t rxDelay) {
    // Get secs / cycle for the system clock - get before disabling interrupts.
    uint32_t sysHz = (uint32_t)clock_get_hz(clk_sys);

    uint32_t intr_stash = save_and_disable_interrupts();

    // Get the clock femto seconds per cycle.

    uint32_t fsPerCycle = SEC_TO_FS / sysHz;

    // the maxSelect value is defined in units of 64 clock cycles
    // So maxFS / (64 * fsPerCycle) = maxSelect = RP2350_PSRAM_MAX_SELECT_FS64/fsPerCycle
    uint8_t maxSelect = RP2350_PSRAM_MAX_SELECT_FS64 / fsPerCycle;

    //  minDeselect time - in system clock cycle
    // Must be higher than 50ns (min deselect time for PSRAM) so add a fsPerCycle - 1 to round up
    // So minFS/fsPerCycle = minDeselect = RP2350_PSRAM_MIN_DESELECT_FS/fsPerCycle

    uint8_t minDeselect = (RP2350_PSRAM_MIN_DESELECT_FS + fsPerCycle - 1) / fsPerCycle;

    qmi_hw->m[1].timing = QMI_M1_TIMING_PAGEBREAK_VALUE_1024 << QMI_M1_TIMING_PAGEBREAK_LSB | // Break between pages.
                          3 << QMI_M1_TIMING_SELECT_HOLD_LSB | // Delay releasing CS for 3 extra system cycles.
                          rxDelay << QMI_M1_TIMING_RXDELAY_LSB | // Delay between SCK and RX sampling
                          1 << QMI_M1_TIMING_COOLDOWN_LSB |
                          maxSelect << QMI_M1_TIMING_MAX_SELECT_LSB | minDeselect << QMI_M1_TIMING_MIN_DESELECT_LSB |
                          clockDivider << QMI_M1_TIMING_CLKDIV_LSB;

    restore_interrupts(intr_stash);
}

void psram_get_timing(uint8_t *clockDivider, uint8_t *rxDelay) {
    *clockDivider = psram_clock_divider;
    *rxDelay = psram_rx_delay;
}

// Choose the PSRAM timing for the current system clock, unless
// -DPSRAM_CLKDIV / -DPSRAM_RXDELAY override it, and apply it.
static void set_psram_timing(void) {
    uint32_t sysHz = (uint32_t)clock_get_hz(clk_sys);

    // Calculate the clock divider - goal to get clock used for PSRAM <= what
    // the PSRAM IC can handle - which is defined in RP2350_PSRAM_MAX_SCK_HZ
    uint8_t clockDivider = (sysHz + RP2350_PSRAM_MAX_SCK_HZ - 1) / RP2350_PSRAM_MAX_SCK_HZ;

    // RX delay (RP2350 datasheet 12.14.3.1) delay between between rising edge of SCK and
    // the start of RX sampling. Expressed in 0.5 system clock cycles. Smallest value
    // >= 6.67ns.
    uint32_t fsPerHalfCycle = SEC_TO_FS / sysHz / 2;
    uint8_t rxDelay = (RP2350_PSRAM_RX_DELAY_FS + fsPerHalfCycle - 1) / fsPerHalfCycle;

#ifdef PSRAM_CLKDIV
    clockDivider = PSRAM_CLKDIV;
#elif MAC030_288MHZ
    // 144MHz PSRAM (/2 at 288MHz) with auto RXDELAY=4; override with -DPSRAM_CLKDIV=3 for in-spec 96MHz
    clockDivider = 2;
#endif
#ifdef PSRAM_RXDELAY
    rxDelay = PSRAM_RXDELAY;
#endif

    psram_clock_divider = clockDivider;
    psram_rx_delay = rxDelay;
    psram_set_timing(clockDivider, rxDelay);

    printf("syshz=%u\n", sysHz);
    printf("PSRAM timing 0x%08x: RX delay: %d, clock divider: %d\n", (unsigned)qmi_hw->m[1].timing, rxDelay, clockDivider);
    printf("PSRAM clock rate %.1fMHz\n", (float)sysHz / clockDivider / 1e6);
}


static void __no_inline_not_in_flash_func(clock_init)(int sys_clk_div) {
    uint32_t intr_stash = save_and_disable_interrupts();

    // Before messing with clock speeds ensure both Flash (M0) and PSRAM (M1) are slow
    hw_write_masked(&qmi_hw->m[0].timing, 6, QMI_M0_TIMING_CLKDIV_BITS);
    hw_write_masked(&qmi_hw->m[1].timing, 6, QMI_M1_TIMING_CLKDIV_BITS);

    // We're going to go fast, boost the voltage a little and let DVDD settle
    // (stay in SRAM via timer_hw while QMI is reconfiguring).
    bool boosted = false;
#ifdef VREG_VOLTAGE_OVERRIDE
    vreg_set_voltage(VREG_VOLTAGE_OVERRIDE);
    boosted = true;
#else
    if (sys_clk_div == CLK_SYS_288MHZ) {
        vreg_set_voltage(VREG_VOLTAGE_1_25);
        boosted = true;
    } else if (sys_clk_div != CLK_SYS_132MHZ) {
        vreg_set_voltage(VREG_VOLTAGE_1_20);
        boosted = true;
    }
#endif
    if (boosted) {
        uint32_t t0 = timer_hw->timerawl;
        while ((uint32_t)(timer_hw->timerawl - t0) < 1000u)
            tight_loop_contents();
    }

    // Force a read through XIP to ensure the timing is applied before raising the clock rate
    volatile uint32_t* ptr = (volatile uint32_t*)0x14000000;
    (void) *ptr;

    // Before we touch PLLs, switch sys and ref cleanly away from their aux sources.
    hw_clear_bits(&clocks_hw->clk[clk_sys].ctrl, CLOCKS_CLK_SYS_CTRL_SRC_BITS);
    while (clocks_hw->clk[clk_sys].selected != 0x1)
        tight_loop_contents();
    hw_write_masked(&clocks_hw->clk[clk_ref].ctrl, CLOCKS_CLK_REF_CTRL_SRC_VALUE_XOSC_CLKSRC, CLOCKS_CLK_REF_CTRL_SRC_BITS);
    while (clocks_hw->clk[clk_ref].selected != 0x4)
        tight_loop_contents();

    // Stop the other clocks so we don't worry about overspeed
    clock_stop(clk_usb);
    clock_stop(clk_adc);
    clock_stop(clk_peri);
    clock_stop(clk_hstx);

    uint32_t usb_pll_freq;
    int div;
    if (sys_clk_div == CLK_SYS_288MHZ) {
        // Set USB PLL to 576MHz (1152MHz VCO / 2) -> sys 288MHz (/2), peri 144MHz (/4), usb/adc 48MHz (/12)
        pll_init(pll_usb, PLL_USB_REFDIV, 1152 * MHZ, 2, 1);
        usb_pll_freq = 576 * MHZ;
        div = 2;
    } else {
        // Set USB PLL to 528MHz
        pll_init(pll_usb, PLL_USB_REFDIV, 1584 * MHZ, 3, 1);
        usb_pll_freq = 528 * MHZ;
        div = sys_clk_div;
    }

    // CLK SYS = PLL USB / div = 288MHz, 264MHz, 176MHz, or 132MHz
    clock_configure(clk_sys,
                    CLOCKS_CLK_SYS_CTRL_SRC_VALUE_CLKSRC_CLK_SYS_AUX,
                    CLOCKS_CLK_SYS_CTRL_AUXSRC_VALUE_CLKSRC_PLL_USB,
                    usb_pll_freq, usb_pll_freq / div);

    // CLK PERI = PLL USB 528MHz / 4 = 132MHz
    clock_configure(clk_peri,
                    0, // Only AUX mux on ADC
                    CLOCKS_CLK_PERI_CTRL_AUXSRC_VALUE_CLKSRC_PLL_USB,
                    usb_pll_freq, usb_pll_freq / 4);

    // CLK USB = PLL USB 528MHz / 11 = 48MHz
    clock_configure(clk_usb,
                    0, // No GLMUX
                    CLOCKS_CLK_USB_CTRL_AUXSRC_VALUE_CLKSRC_PLL_USB,
                    usb_pll_freq,
                    USB_CLK_KHZ * KHZ);

    // CLK ADC = PLL USB 528MHz / 11 = 48MHz
    clock_configure(clk_adc,
                    0, // No GLMUX
                    CLOCKS_CLK_ADC_CTRL_AUXSRC_VALUE_CLKSRC_PLL_USB,
                    usb_pll_freq,
                    USB_CLK_KHZ * KHZ);

    // Now we are running fast set fast QSPI clock and read delay
    set_qmi_timing();

    restore_interrupts(intr_stash);
}

void overclock(enum clk_sys_speed clk_sys_div) {
    clock_init(clk_sys_div);
    stdio_init_all();
    set_psram_timing();
#define SHOW_CLK(i) printf("clk_get_hz(%s) -> %u\n", #i, clock_get_hz(i));
    uint f_pll_usb = frequency_count_khz(CLOCKS_FC0_SRC_VALUE_PLL_USB_CLKSRC_PRIMARY);
    printf("f_pll_usb = %d\n", f_pll_usb);
    SHOW_CLK(clk_ref);
    SHOW_CLK(clk_sys);
    SHOW_CLK(clk_peri);
    SHOW_CLK(clk_hstx);
    SHOW_CLK(clk_usb);
    SHOW_CLK(clk_adc);
}

static int best_sys_clock_hz(uint32_t freq_hz, uint *vco_out, uint *postdiv1_out, uint *postdiv2_out) {
    uint reference_freq_hz = XOSC_HZ / PLL_SYS_REFDIV;
    int best = INT_MAX;
    int bestfreq = 0;
    for (uint fbdiv = 320; fbdiv >= 16; fbdiv--) {
        uint vco_hz = fbdiv * reference_freq_hz;
        if (vco_hz < PICO_PLL_VCO_MIN_FREQ_HZ || vco_hz > PICO_PLL_VCO_MAX_FREQ_HZ) continue;
        for (uint postdiv1 = 7; postdiv1 >= 1; postdiv1--) {
            for (uint postdiv2 = postdiv1; postdiv2 >= 1; postdiv2--) {
                uint out = vco_hz / (postdiv1 * postdiv2);
                int diff = (int)freq_hz - (int)out;
                int absdiff = abs(diff);
                if (absdiff < best && !(vco_hz % (postdiv1 * postdiv2))) {
                    printf("out=%d diff=%d absdiff=%d\n", out, diff, absdiff);
                    best = absdiff;
                    bestfreq = out;
                    *vco_out = vco_hz;
                    *postdiv1_out = postdiv1;
                    *postdiv2_out = postdiv2;
                }
            }
        }
    }
    return bestfreq;
}
void hstx_clock_hz(uint32_t bit_clk_hz) {
    const uint32_t dvi_clock_hz = bit_clk_hz >> 1;
    printf("bit_clk_hz = %u dvi_clock_hz = %u\n", bit_clk_hz, dvi_clock_hz);
    uint vco_freq, post_div1, post_div2;
    int freq = best_sys_clock_hz(dvi_clock_hz, &vco_freq, &post_div1, &post_div2);
    printf("dvi_clk_hz=%d freq=%d vco_freq=%d/(%d*%d)\n", dvi_clock_hz, freq, vco_freq, post_div1, post_div2);
    printf("frequency difference of %dHz\n", dvi_clock_hz - freq);

    // Set the sys PLL to the requested freq
    pll_init(pll_sys, PLL_SYS_REFDIV, vco_freq, post_div1, post_div2);

    // CLK HSTX = Requested freq
    clock_configure(clk_hstx,
                    0,
                    CLOCKS_CLK_HSTX_CTRL_AUXSRC_VALUE_CLKSRC_PLL_SYS,
                    freq, freq);
    uint f_pll_sys = frequency_count_khz(CLOCKS_FC0_SRC_VALUE_PLL_SYS_CLKSRC_PRIMARY);
    printf("f_pll_sys = %d\n", f_pll_sys);
    SHOW_CLK(clk_hstx);
}
