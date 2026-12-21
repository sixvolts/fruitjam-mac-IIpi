/* Portable Hayes-compatible virtual modem for the Mac IIpi (.AIn/.AOut).
 *
 * Pure C, zero dynamic allocation, ~2 KB static state so it fits cleanly
 * on RP2350 Core 1 (SPI1/ESP32-C6 transport) as well as mac030-host
 * (POSIX TCP transport) and host unit tests (in-memory loopback transport). */
#ifndef MAC030_MODEM_H
#define MAC030_MODEM_H

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

enum {
	MODEM_RX_BUF_SIZE = 1024,	/* power of two; modem -> Mac */
	MODEM_CMD_MAX = 128,
	MODEM_PHONEBOOK_MAX = 8,
	MODEM_DEFAULT_PORT = 2323,
};

typedef enum {
	MODEM_STATE_CMD = 0,		/* command mode, no active call */
	MODEM_STATE_DIALING,		/* outbound connect in progress */
	MODEM_STATE_RINGING,		/* incoming connection waiting for ATA/S0 */
	MODEM_STATE_ONLINE,		/* transparent data mode */
	MODEM_STATE_ONLINE_CMD,		/* escaped via +++, call still connected */
} modem_state_t;

typedef enum {
	MODEM_TSTATE_IDLE = 0,
	MODEM_TSTATE_CONNECTING = 1,
	MODEM_TSTATE_CONNECTED = 2,
	MODEM_TSTATE_CLOSED = -1,
} modem_tstate_t;

/* Pluggable stream transport (POSIX TCP on host, ESP32-C6 SPI1 on Pico).
 * Every callback must be non-blocking. */
typedef struct {
	int (*connect)(void *ctx, const char *host, uint16_t port);
	int (*listen)(void *ctx, uint16_t port);
	int (*accept)(void *ctx);
	void (*close)(void *ctx);
	void (*close_listen)(void *ctx);
	int (*poll_state)(void *ctx);
	int (*read)(void *ctx, uint8_t *buf, size_t max_len);
	int (*write)(void *ctx, const uint8_t *buf, size_t len);
} modem_transport_t;

typedef struct {
	char number[24];
	char host[64];
	uint16_t port;
} modem_phonebook_entry_t;

typedef struct {
	const modem_transport_t *tr;
	void *tr_ctx;

	modem_state_t state;
	bool dtr;
	bool binary_mode;	/* &B1 or ATDT!...: disable +++ escape */
	bool log_enabled;

	/* Hayes configuration registers */
	bool echo;		/* ATE0/E1 (default 1) */
	bool verbose;		/* ATV0/V1 (default 1) */
	bool quiet;		/* ATQ0/Q1 (default 0) */
	uint8_t dcd_mode;	/* AT&C0 (always high) / AT&C1 (follows carrier, default 1) */
	uint8_t dtr_mode;	/* AT&D0 (ignore) / &D1 (cmd) / &D2 (hangup, default 2) */
	uint8_t s0_rings;	/* ATS0: auto-answer ring count (0 = manual) */
	uint8_t s2_escape;	/* ATS2: escape char (default '+') */
	uint8_t s12_guard;	/* ATS12: guard time in 20ms units (default 50 = 1000ms) */
	uint32_t connect_speed;	/* reported in CONNECT <speed> (default 57600) */

	/* Ring / dial timers */
	uint8_t ring_count;
	uint64_t next_ring_us;
	uint64_t dial_start_us;

	/* Command line accumulator */
	char cmd_buf[MODEM_CMD_MAX];
	char last_cmd[MODEM_CMD_MAX];
	size_t cmd_len;
	bool seen_a;		/* for A/ repeat command */

	/* +++ escape guard-time tracker */
	uint64_t last_tx_us;
	uint8_t esc_count;	/* 0..3 consecutive escape chars seen after guard silence */
	uint64_t esc_last_us;

	/* RX ring buffer (modem -> Mac) */
	uint8_t rx_buf[MODEM_RX_BUF_SIZE];
	uint16_t rx_head;
	uint16_t rx_tail;

	/* Optional default target (used when dialing a plain number not in phonebook) */
	char default_host[64];
	uint16_t default_port;
	uint16_t listen_port;
	bool listening;

	/* Phonebook */
	modem_phonebook_entry_t phonebook[MODEM_PHONEBOOK_MAX];
	size_t phonebook_count;
} mac030_modem_t;

void mac030_modem_init(mac030_modem_t *m, const modem_transport_t *tr, void *tr_ctx);
void mac030_modem_reset(mac030_modem_t *m);
void mac030_modem_set_transport(mac030_modem_t *m, const modem_transport_t *tr, void *tr_ctx);
void mac030_modem_set_default_peer(mac030_modem_t *m, const char *host, uint16_t port);
bool mac030_modem_add_phonebook(mac030_modem_t *m, const char *number, const char *host, uint16_t port);
int  mac030_modem_listen(mac030_modem_t *m, uint16_t port);
void mac030_modem_set_log(mac030_modem_t *m, bool enabled);

/* Feed bytes from Mac (.AOut) into the modem; returns bytes accepted. */
size_t mac030_modem_tx(mac030_modem_t *m, const uint8_t *data, size_t len, uint64_t now_us);

/* Poll transport & timers (call from 60Hz tick / serial driver).
 * Returns true if new RX bytes are available or modem status changed. */
bool mac030_modem_poll(mac030_modem_t *m, uint64_t now_us);

/* Read bytes from modem -> Mac (.AIn). */
size_t mac030_modem_rx_avail(const mac030_modem_t *m);
size_t mac030_modem_rx_read(mac030_modem_t *m, uint8_t *dst, size_t max_len);
void   mac030_modem_rx_clear(mac030_modem_t *m);

/* Modem control/status lines. */
void mac030_modem_set_dtr(mac030_modem_t *m, bool asserted, uint64_t now_us);
bool mac030_modem_get_dcd(const mac030_modem_t *m);
bool mac030_modem_get_ri(const mac030_modem_t *m);
bool mac030_modem_get_cts(const mac030_modem_t *m);
bool mac030_modem_get_dsr(const mac030_modem_t *m);

#ifdef __cplusplus
}
#endif

#endif
