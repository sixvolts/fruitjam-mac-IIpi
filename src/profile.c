/* Sampling PC profiler; see include/profile.h. */

#include <stdio.h>
#include "pico/stdlib.h"
#include "hardware/exception.h"
#include "hardware/structs/systick.h"
#include "profile.h"

/* Not a multiple of the 1kHz/60Hz emulator events, to avoid aliasing */
#define PROFILE_PERIOD_CYCLES 125003

static uint32_t samples[PROFILE_SAMPLES];
static volatile uint32_t nsamples;

void __not_in_flash_func(profile_record)(const uint32_t *frame)
{
        uint32_t n = nsamples;
        if (n < PROFILE_SAMPLES) {
                samples[n] = frame[6];          /* stacked PC */
                nsamples = n + 1;
        } else {
                systick_hw->csr = 0;
        }
}

/* Pass the exception frame (MSP or PSP, per EXC_RETURN) to profile_record */
static void __attribute__((naked)) __not_in_flash_func(profile_isr)(void)
{
        __asm volatile(
                "tst lr, #4\n"
                "ite eq\n"
                "mrseq r0, msp\n"
                "mrsne r0, psp\n"
                "b profile_record\n");
}

void    profile_start(void)
{
        exception_set_exclusive_handler(SYSTICK_EXCEPTION, profile_isr);
        systick_hw->rvr = PROFILE_PERIOD_CYCLES - 1;
        systick_hw->cvr = 0;
        systick_hw->csr = 0x7;          /* processor clock, interrupt, enable */
        printf("profile: sampling %d PCs\n", PROFILE_SAMPLES);
}

void    profile_poll(void)
{
        static bool done;

        if (done || nsamples < PROFILE_SAMPLES)
                return;
        done = true;
        for (int i = 0; i < PROFILE_SAMPLES; i += 8) {
                printf("prof");
                for (int j = 0; j < 8; j++)
                        printf(" %08lx", (unsigned long)samples[i + j]);
                printf("\n");
        }
        printf("profile: done\n");
}
