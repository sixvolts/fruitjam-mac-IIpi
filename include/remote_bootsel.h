/* Development aid: reboot into the USB bootloader (BOOTSEL) when
 * "!BOOTSEL!" arrives on the debug UART, so new firmware can be flashed
 * without pressing buttons.  Built only with -DREMOTE_BOOTSEL=1.
 */

#ifndef REMOTE_BOOTSEL_H
#define REMOTE_BOOTSEL_H

#define REMOTE_BOOTSEL_COMMAND "!BOOTSEL!"

/* Matcher state: how many characters of the command have been seen. */
typedef struct {
        unsigned int matched;
} remote_bootsel_matcher_t;

/* Feed one received character; returns 1 when the whole command has
 * just been received. */
int     remote_bootsel_feed(remote_bootsel_matcher_t *m, char c);

#include <stdbool.h>

/* Read any pending UART input and request a safe reboot into BOOTSEL if the
 * command arrived.  Call often from a loop on core 0. */
void    remote_bootsel_poll(void);
/* True once core 0 saw the command; core 1 flushes XPRAM/RTC and calls reboot_now. */
bool    remote_bootsel_pending(void);
void    remote_bootsel_reboot_now(void);

#endif
