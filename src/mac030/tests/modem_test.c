/* Unit tests for the portable Hayes virtual modem (modem.c) and POSIX TCP
 * loopback backend (modem_tcp.c). */
#include <assert.h>
#include <stdio.h>
#include <string.h>
#include <time.h>
#include <unistd.h>

#include "modem.h"
#include "modem_tcp.h"

static size_t drain_str(mac030_modem_t *m, char *buf, size_t cap)
{
	size_t n = mac030_modem_rx_read(m, (uint8_t *)buf, cap - 1);
	buf[n] = '\0';
	return n;
}

static void send_cmd(mac030_modem_t *m, const char *s, uint64_t now_us)
{
	size_t n = mac030_modem_tx(m, (const uint8_t *)s, strlen(s), now_us);
	assert(n == strlen(s));
}

/* ---- In-memory bidirectional loopback transport for deterministic tests ---- */
typedef struct {
	uint8_t buf[4096];
	size_t head, tail;
} pipe_q_t;

static size_t pq_avail(const pipe_q_t *q) { return (q->head - q->tail) & 4095u; }
static void pq_put(pipe_q_t *q, const uint8_t *d, size_t n)
{
	for (size_t i = 0; i < n; i++) {
		q->buf[q->head & 4095u] = d[i];
		q->head = (q->head + 1u) & 4095u;
	}
}
static size_t pq_get(pipe_q_t *q, uint8_t *d, size_t max_n)
{
	size_t n = pq_avail(q);
	if (n > max_n) n = max_n;
	for (size_t i = 0; i < n; i++) {
		d[i] = q->buf[q->tail & 4095u];
		q->tail = (q->tail + 1u) & 4095u;
	}
	return n;
}

typedef struct {
	pipe_q_t a_to_b;
	pipe_q_t b_to_a;
	bool listening;
	uint16_t listen_port;
	bool pending_accept;
	bool connected;
	char last_host[64];
	uint16_t last_port;
} loop_link_t;

typedef struct {
	loop_link_t *link;
	int side;	/* 0 = A (dialer), 1 = B (listener) */
} loop_end_t;

static int loop_connect(void *ctx, const char *host, uint16_t port)
{
	loop_end_t *e = (loop_end_t *)ctx;
	snprintf(e->link->last_host, sizeof e->link->last_host, "%s", host);
	e->link->last_port = port;
	if (!e->link->listening || port != e->link->listen_port)
		return -1;
	e->link->pending_accept = true;
	e->link->connected = true;
	return 0;
}
static int loop_listen(void *ctx, uint16_t port)
{
	loop_end_t *e = (loop_end_t *)ctx;
	e->link->listening = true;
	e->link->listen_port = port;
	return 0;
}
static int loop_accept(void *ctx)
{
	loop_end_t *e = (loop_end_t *)ctx;
	if (e->link->pending_accept) {
		e->link->pending_accept = false;
		return 1;
	}
	return 0;
}
static void loop_close(void *ctx)
{
	loop_end_t *e = (loop_end_t *)ctx;
	e->link->connected = false;
}
static void loop_close_listen(void *ctx)
{
	loop_end_t *e = (loop_end_t *)ctx;
	e->link->listening = false;
}
static int loop_poll_state(void *ctx)
{
	loop_end_t *e = (loop_end_t *)ctx;
	return e->link->connected ? MODEM_TSTATE_CONNECTED : MODEM_TSTATE_CLOSED;
}
static int loop_read(void *ctx, uint8_t *buf, size_t max_len)
{
	loop_end_t *e = (loop_end_t *)ctx;
	pipe_q_t *q = e->side == 0 ? &e->link->b_to_a : &e->link->a_to_b;
	size_t n = pq_get(q, buf, max_len);
	if (n > 0) return (int)n;
	return e->link->connected ? 0 : -1;
}
static int loop_write(void *ctx, const uint8_t *buf, size_t len)
{
	loop_end_t *e = (loop_end_t *)ctx;
	if (!e->link->connected) return -1;
	pipe_q_t *q = e->side == 0 ? &e->link->a_to_b : &e->link->b_to_a;
	pq_put(q, buf, len);
	return (int)len;
}

static const modem_transport_t loop_tr = {
	loop_connect, loop_listen, loop_accept, loop_close,
	loop_close_listen, loop_poll_state, loop_read, loop_write,
};

static void test_at_basics(void)
{
	mac030_modem_t m;
	mac030_modem_init(&m, NULL, NULL);
	char out[256];

	/* Basic AT with echo on */
	send_cmd(&m, "AT\r", 1000);
	drain_str(&m, out, sizeof out);
	assert(strcmp(out, "AT\r\r\nOK\r\n") == 0);

	/* Warcraft II / CTB style compound init string */
	send_cmd(&m, "AT&F&C1&D2E0V1Q0X4M0L0\\N3%C0S0=1\r", 2000);
	drain_str(&m, out, sizeof out);
	assert(strstr(out, "\r\nOK\r\n") != NULL);
	assert(!m.echo);
	assert(m.s0_rings == 1);
	assert(m.dcd_mode == 1);
	assert(m.dtr_mode == 2);

	/* Echo is now off; query S0 */
	send_cmd(&m, "ATS0?\r", 3000);
	drain_str(&m, out, sizeof out);
	assert(strcmp(out, "\r\n001\r\n\r\nOK\r\n") == 0);

	/* Numeric result codes (V0) */
	send_cmd(&m, "ATV0\r", 4000);
	drain_str(&m, out, sizeof out);
	assert(strcmp(out, "0\r") == 0);

	/* Backspace editing + ATZ reset */
	send_cmd(&m, "ATXX\b\bZ\r", 5000);
	drain_str(&m, out, sizeof out);
	assert(strstr(out, "OK") != NULL);
	assert(m.echo && m.verbose && m.s0_rings == 0);

	/* Offline dial returns NO DIALTONE */
	send_cmd(&m, "ATE0\r", 6000);
	drain_str(&m, out, sizeof out);
	send_cmd(&m, "ATDT 555-1234\r", 7000);
	drain_str(&m, out, sizeof out);
	assert(strcmp(out, "\r\nNO DIALTONE\r\n") == 0);
}

static void test_loopback_call_and_escape(void)
{
	loop_link_t link;
	memset(&link, 0, sizeof link);
	loop_end_t ea = { &link, 0 }, eb = { &link, 1 };

	mac030_modem_t ma, mb;
	mac030_modem_init(&ma, &loop_tr, &ea);
	mac030_modem_init(&mb, &loop_tr, &eb);

	assert(mac030_modem_listen(&mb, 2323) == 0);
	assert(mac030_modem_add_phonebook(&ma, "555-1234", "100.64.0.2", 2323));

	char out[256];
	send_cmd(&ma, "ATE0\r", 0); drain_str(&ma, out, sizeof out);
	send_cmd(&mb, "ATE0S0=1\r", 0); drain_str(&mb, out, sizeof out);

	/* Before call: DCD low on both */
	assert(!mac030_modem_get_dcd(&ma));
	assert(!mac030_modem_get_dcd(&mb));

	/* A dials phonebook number (dashes normalized) */
	send_cmd(&ma, "ATDT 555-1234\r", 100000);
	drain_str(&ma, out, sizeof out);
	assert(strstr(out, "CONNECT 57600") != NULL);
	assert(strcmp(link.last_host, "100.64.0.2") == 0);
	assert(link.last_port == 2323);
	assert(mac030_modem_get_dcd(&ma));

	/* B polls -> sees RING and auto-answers (S0=1) -> CONNECT */
	assert(mac030_modem_poll(&mb, 100000));
	drain_str(&mb, out, sizeof out);
	assert(strstr(out, "RING") != NULL);
	assert(strstr(out, "CONNECT 57600") != NULL);
	assert(mac030_modem_get_dcd(&mb));

	/* Binary payload containing +++ WITHOUT guard silence must pass untouched! */
	const uint8_t pkt[] = { 0x01, 0x02, '+', '+', '+', 0xfe, 0xff };
	mac030_modem_tx(&ma, pkt, sizeof pkt, 150000);	/* only 50ms since connect */
	mac030_modem_poll(&mb, 150000);
	uint8_t got[32];
	size_t gn = mac030_modem_rx_read(&mb, got, sizeof got);
	assert(gn == sizeof pkt && memcmp(got, pkt, sizeof pkt) == 0);
	assert(ma.state == MODEM_STATE_ONLINE);

	/* Even standalone "+++" sent without 1s prior silence must pass through */
	mac030_modem_tx(&ma, (const uint8_t *)"+++", 3, 200000);
	mac030_modem_poll(&mb, 200000);
	gn = mac030_modem_rx_read(&mb, got, sizeof got);
	assert(gn == 3 && memcmp(got, "+++", 3) == 0);
	assert(ma.state == MODEM_STATE_ONLINE);

	/* Genuine guarded +++ (1.1s silence before, 1.1s silence after) escapes to CMD */
	uint64_t t = 200000 + 1100000;
	mac030_modem_tx(&ma, (const uint8_t *)"+++", 3, t);
	assert(ma.state == MODEM_STATE_ONLINE);
	/* Peer should NOT see those held '+' bytes */
	mac030_modem_poll(&mb, t);
	assert(mac030_modem_rx_avail(&mb) == 0);
	/* After 1.1s silence, modem enters ONLINE_CMD and emits OK */
	assert(mac030_modem_poll(&ma, t + 1100000));
	assert(ma.state == MODEM_STATE_ONLINE_CMD);
	drain_str(&ma, out, sizeof out);
	assert(strstr(out, "OK") != NULL);

	/* ATO resumes ONLINE without dropping connection */
	send_cmd(&ma, "ATO\r", t + 1200000);
	assert(ma.state == MODEM_STATE_ONLINE);
	drain_str(&ma, out, sizeof out);
	assert(strstr(out, "CONNECT") != NULL);

	/* DTR drop hangs up (&D2 default) and B sees NO CARRIER */
	mac030_modem_set_dtr(&ma, false, t + 1300000);
	assert(ma.state == MODEM_STATE_CMD);
	assert(!mac030_modem_get_dcd(&ma));
	drain_str(&ma, out, sizeof out);
	assert(strstr(out, "NO CARRIER") != NULL);

	mac030_modem_poll(&mb, t + 1300000);
	assert(mb.state == MODEM_STATE_CMD);
	assert(!mac030_modem_get_dcd(&mb));
	drain_str(&mb, out, sizeof out);
	assert(strstr(out, "NO CARRIER") != NULL);
}

static void test_binary_mode_and_star_ip(void)
{
	loop_link_t link;
	memset(&link, 0, sizeof link);
	loop_end_t ea = { &link, 0 }, eb = { &link, 1 };

	mac030_modem_t ma, mb;
	mac030_modem_init(&ma, &loop_tr, &ea);
	mac030_modem_init(&mb, &loop_tr, &eb);
	assert(mac030_modem_listen(&mb, 2222) == 0);

	char out[128];
	send_cmd(&ma, "ATE0\r", 0); drain_str(&ma, out, sizeof out);
	send_cmd(&mb, "ATE0S0=1\r", 0); drain_str(&mb, out, sizeof out);

	/* Dial with '!' (binary-clean mode) and star-delimited IP*port */
	send_cmd(&ma, "ATDT!127*0*0*1*2222\r", 0);
	drain_str(&ma, out, sizeof out);
	assert(strstr(out, "CONNECT") != NULL);
	assert(strcmp(link.last_host, "127.0.0.1") == 0);
	assert(link.last_port == 2222);
	assert(ma.binary_mode);

	mac030_modem_poll(&mb, 0);
	drain_str(&mb, out, sizeof out);

	/* Even with 5s silence before and after, +++ does NOT escape in binary mode */
	mac030_modem_tx(&ma, (const uint8_t *)"+++", 3, 5000000);
	mac030_modem_poll(&ma, 10000000);
	assert(ma.state == MODEM_STATE_ONLINE);
	mac030_modem_poll(&mb, 10000000);
	uint8_t got[8];
	assert(mac030_modem_rx_read(&mb, got, sizeof got) == 3);
	assert(memcmp(got, "+++", 3) == 0);
}

static uint64_t now_us(void)
{
	struct timespec ts;
	clock_gettime(CLOCK_MONOTONIC, &ts);
	return (uint64_t)ts.tv_sec * 1000000ull + (uint64_t)ts.tv_nsec / 1000ull;
}

static void test_posix_tcp_loopback(void)
{
	modem_tcp_t ta, tb;
	modem_tcp_init(&ta);
	modem_tcp_init(&tb);

	mac030_modem_t ma, mb;
	mac030_modem_init(&ma, modem_tcp_transport(), &ta);
	mac030_modem_init(&mb, modem_tcp_transport(), &tb);

	/* Pick a high ephemeral-ish port; try a small range if busy */
	uint16_t port = 0;
	for (uint16_t p = 24321; p < 24340; p++) {
		if (mac030_modem_listen(&mb, p) == 0) {
			port = p;
			break;
		}
	}
	assert(port != 0);

	char out[256];
	send_cmd(&ma, "ATE0\r", now_us()); drain_str(&ma, out, sizeof out);
	send_cmd(&mb, "ATE0S0=1\r", now_us()); drain_str(&mb, out, sizeof out);

	char dial[64];
	snprintf(dial, sizeof dial, "ATDT 127.0.0.1:%u\r", (unsigned)port);
	send_cmd(&ma, dial, now_us());

	/* Pump both modems until both reach ONLINE */
	for (int i = 0; i < 200 && (ma.state != MODEM_STATE_ONLINE || mb.state != MODEM_STATE_ONLINE); i++) {
		mac030_modem_poll(&ma, now_us());
		mac030_modem_poll(&mb, now_us());
		usleep(2000);
	}
	assert(ma.state == MODEM_STATE_ONLINE);
	assert(mb.state == MODEM_STATE_ONLINE);
	drain_str(&ma, out, sizeof out);
	assert(strstr(out, "CONNECT") != NULL);
	drain_str(&mb, out, sizeof out);
	assert(strstr(out, "CONNECT") != NULL);

	/* Exchange 4 KB of binary data A -> B and B -> A */
	uint8_t tx_buf[4096], rx_buf[4096];
	for (size_t i = 0; i < sizeof tx_buf; i++)
		tx_buf[i] = (uint8_t)((i * 37u + 13u) & 0xffu);

	size_t sent = 0, recvd = 0;
	for (int iter = 0; iter < 500 && recvd < sizeof rx_buf; iter++) {
		if (sent < sizeof tx_buf) {
			size_t chunk = sizeof tx_buf - sent;
			if (chunk > 256) chunk = 256;
			sent += mac030_modem_tx(&ma, tx_buf + sent, chunk, now_us());
		}
		mac030_modem_poll(&mb, now_us());
		recvd += mac030_modem_rx_read(&mb, rx_buf + recvd, sizeof rx_buf - recvd);
		usleep(500);
	}
	assert(sent == sizeof tx_buf);
	assert(recvd == sizeof rx_buf);
	assert(memcmp(tx_buf, rx_buf, sizeof tx_buf) == 0);

	/* Hang up A via DTR and confirm B gets NO CARRIER */
	mac030_modem_set_dtr(&ma, false, now_us());
	for (int i = 0; i < 100 && mb.state != MODEM_STATE_CMD; i++) {
		mac030_modem_poll(&mb, now_us());
		usleep(2000);
	}
	assert(mb.state == MODEM_STATE_CMD);
	drain_str(&mb, out, sizeof out);
	assert(strstr(out, "NO CARRIER") != NULL);

	modem_tcp_shutdown(&ta);
	modem_tcp_shutdown(&tb);
}

int main(void)
{
	test_at_basics();
	test_loopback_call_and_escape();
	test_binary_mode_and_star_ip();
	test_posix_tcp_loopback();
	printf("modem_test: ok\n");
	return 0;
}
