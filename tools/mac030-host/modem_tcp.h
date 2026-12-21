/* Non-blocking POSIX TCP transport for mac030-host's virtual Hayes modem. */
#ifndef MAC030_MODEM_TCP_H
#define MAC030_MODEM_TCP_H

#include <stdbool.h>
#include <stdint.h>
#include "modem.h"

#ifdef __cplusplus
extern "C" {
#endif

typedef struct {
	int listen_fd;
	int conn_fd;
	bool connecting;
	bool connected;
} modem_tcp_t;

void modem_tcp_init(modem_tcp_t *t);
void modem_tcp_shutdown(modem_tcp_t *t);
const modem_transport_t *modem_tcp_transport(void);

#ifdef __cplusplus
}
#endif

#endif
