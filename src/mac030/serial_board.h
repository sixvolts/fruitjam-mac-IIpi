/* Basilisk II serial driver (.AIn/.AOut -> virtual Hayes modem) for mac030. */
#ifndef MAC030_SERIAL_BOARD_H
#define MAC030_SERIAL_BOARD_H

#include <stdbool.h>
#include <stdint.h>
#include "modem.h"

#ifdef __cplusplus
extern "C" {
#endif

/* Singleton virtual modem attached to Modem port A (.AIn/.AOut). */
mac030_modem_t *mac030_serial_modem(void);

/* Called from basilisk_glue.cpp's poll loop; returns true if INTFLAG_SERIAL
 * should be raised to complete a pending async/sync read or write. */
bool mac030_serial_poll(uint64_t now_us);

/* Drop pending Mac OS I/O state on warm Restart (keeps transport/phonebook). */
void mac030_serial_reset(void);

#ifdef __cplusplus
}
#endif

#endif
