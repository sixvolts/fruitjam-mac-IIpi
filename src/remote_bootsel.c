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

void    remote_bootsel_poll(void)
{
        static remote_bootsel_matcher_t m;
        int c;

        while ((c = getchar_timeout_us(0)) != PICO_ERROR_TIMEOUT) {
                if (remote_bootsel_feed(&m, (char)c)) {
                        printf("remote_bootsel: rebooting into BOOTSEL\n");
                        sleep_ms(20);           /* let the UART drain */
                        reset_usb_boot(0, 0);
                }
        }
}
#endif
