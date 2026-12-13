/* Reboot into BOOTSEL on "!BOOTSEL!" from the debug UART; see
 * include/remote_bootsel.h.  The matcher is portable for the host tests.
 */

#include "remote_bootsel.h"

int     remote_bootsel_feed(remote_bootsel_matcher_t *m, char c)
{
        static const char cmd[] = REMOTE_BOOTSEL_COMMAND;

        if (c == cmd[m->matched]) {
                if (++m->matched == sizeof(cmd) - 1) {
                        m->matched = 0;
                        return 1;
                }
                return 0;
        }
        /* The command's only '!' are its first and last characters, so a
         * mismatch can only restart a match at a '!'. */
        m->matched = (c == cmd[0]) ? 1 : 0;
        return 0;
}

#if PICO_ON_DEVICE
#include <stdio.h>
#include "pico/stdlib.h"
#include "pico/bootrom.h"
#include "hardware/sync.h"

static volatile bool bootsel_requested;
static uint64_t bootsel_deadline_us;

bool    remote_bootsel_pending(void)
{
        return bootsel_requested;
}

void    remote_bootsel_reboot_now(void)
{
        printf("remote_bootsel: rebooting into BOOTSEL\n");
        sleep_ms(20);           /* let the UART drain */
        reset_usb_boot(0, 0);
}

void    remote_bootsel_poll(void)
{
        static remote_bootsel_matcher_t m;
        int c;

        if (bootsel_requested) {
                /* Fallback if core 1 is halted/hung and never drains the flag */
                if (time_us_64() >= bootsel_deadline_us)
                        remote_bootsel_reboot_now();
                return;
        }
        while ((c = getchar_timeout_us(0)) != PICO_ERROR_TIMEOUT) {
                if (remote_bootsel_feed(&m, (char)c)) {
                        bootsel_deadline_us = time_us_64() + 2000000u;
                        __dmb();
                        bootsel_requested = true;
                        break;
                }
        }
}
#endif
