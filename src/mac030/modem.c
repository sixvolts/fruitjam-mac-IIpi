/* Portable Hayes-compatible virtual modem implementation (see modem.h). */
#include "modem.h"

#include <ctype.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

enum {
	RES_OK = 0,
	RES_CONNECT = 1,
	RES_RING = 2,
	RES_NO_CARRIER = 3,
	RES_ERROR = 4,
	RES_NO_DIALTONE = 6,
	RES_BUSY = 7,
};

#define RX_MASK (MODEM_RX_BUF_SIZE - 1u)
#define RING_INTERVAL_US 2000000ull
#define DIAL_TIMEOUT_US 15000000ull

static size_t rx_count(const mac030_modem_t *m)
{
	return (size_t)((m->rx_head - m->rx_tail) & RX_MASK);
}

static size_t rx_space(const mac030_modem_t *m)
{
	return (size_t)(MODEM_RX_BUF_SIZE - 1u) - rx_count(m);
}

static void rx_push_byte(mac030_modem_t *m, uint8_t b)
{
	if (rx_space(m) == 0)
		return;
	m->rx_buf[m->rx_head & RX_MASK] = b;
	m->rx_head = (uint16_t)((m->rx_head + 1u) & RX_MASK);
}

static void rx_push(mac030_modem_t *m, const void *data, size_t len)
{
	const uint8_t *p = (const uint8_t *)data;
	for (size_t i = 0; i < len; i++)
		rx_push_byte(m, p[i]);
}

static void rx_push_str(mac030_modem_t *m, const char *s)
{
	rx_push(m, s, strlen(s));
}

static void send_result(mac030_modem_t *m, int code)
{
	if (m->quiet)
		return;
	if (!m->verbose) {
		char buf[8];
		snprintf(buf, sizeof buf, "%d\r", code);
		rx_push_str(m, buf);
		return;
	}
	char buf[40];
	switch (code) {
	case RES_OK:          rx_push_str(m, "\r\nOK\r\n"); break;
	case RES_CONNECT:
		snprintf(buf, sizeof buf, "\r\nCONNECT %u\r\n", (unsigned)m->connect_speed);
		rx_push_str(m, buf);
		break;
	case RES_RING:        rx_push_str(m, "\r\nRING\r\n"); break;
	case RES_NO_CARRIER:  rx_push_str(m, "\r\nNO CARRIER\r\n"); break;
	case RES_ERROR:       rx_push_str(m, "\r\nERROR\r\n"); break;
	case RES_NO_DIALTONE: rx_push_str(m, "\r\nNO DIALTONE\r\n"); break;
	case RES_BUSY:        rx_push_str(m, "\r\nBUSY\r\n"); break;
	default:              rx_push_str(m, "\r\nERROR\r\n"); break;
	}
}

static void load_defaults(mac030_modem_t *m)
{
	m->echo = true;
	m->verbose = true;
	m->quiet = false;
	m->dcd_mode = 1;
	m->dtr_mode = 2;
	m->s0_rings = 0;
	m->s2_escape = '+';
	m->s12_guard = 50;	/* 50 * 20ms = 1000ms */
	m->binary_mode = false;
	m->connect_speed = 57600;
}

static void hangup(mac030_modem_t *m, bool emit_no_carrier)
{
	bool was_active = (m->state == MODEM_STATE_ONLINE ||
			   m->state == MODEM_STATE_ONLINE_CMD ||
			   m->state == MODEM_STATE_DIALING ||
			   m->state == MODEM_STATE_RINGING);
	if (m->tr && m->tr->close)
		m->tr->close(m->tr_ctx);
	m->state = MODEM_STATE_CMD;
	m->ring_count = 0;
	m->esc_count = 0;
	m->binary_mode = false;
	if (was_active && emit_no_carrier)
		send_result(m, RES_NO_CARRIER);
}

void mac030_modem_init(mac030_modem_t *m, const modem_transport_t *tr, void *tr_ctx)
{
	memset(m, 0, sizeof *m);
	m->tr = tr;
	m->tr_ctx = tr_ctx;
	m->dtr = true;
	m->default_port = MODEM_DEFAULT_PORT;
	load_defaults(m);
}

void mac030_modem_reset(mac030_modem_t *m)
{
	hangup(m, false);
	load_defaults(m);
	m->cmd_len = 0;
	m->seen_a = false;
	m->esc_count = 0;
}

void mac030_modem_set_transport(mac030_modem_t *m, const modem_transport_t *tr, void *tr_ctx)
{
	if (m->tr && m->tr->close)
		m->tr->close(m->tr_ctx);
	if (m->tr && m->tr->close_listen && m->listening)
		m->tr->close_listen(m->tr_ctx);
	m->tr = tr;
	m->tr_ctx = tr_ctx;
	m->listening = false;
	m->state = MODEM_STATE_CMD;
	if (m->listen_port && m->tr && m->tr->listen) {
		if (m->tr->listen(m->tr_ctx, m->listen_port) == 0)
			m->listening = true;
	}
}

void mac030_modem_set_default_peer(mac030_modem_t *m, const char *host, uint16_t port)
{
	if (!host || !*host) {
		m->default_host[0] = '\0';
		return;
	}
	snprintf(m->default_host, sizeof m->default_host, "%s", host);
	m->default_port = port ? port : MODEM_DEFAULT_PORT;
}

static void normalize_number(const char *src, char *dst, size_t dst_size)
{
	size_t n = 0;
	for (; *src && n + 1 < dst_size; src++) {
		unsigned char c = (unsigned char)*src;
		if (c == '-' || c == ' ' || c == '(' || c == ')' || c == ',')
			continue;
		dst[n++] = (char)tolower(c);
	}
	dst[n] = '\0';
}

bool mac030_modem_add_phonebook(mac030_modem_t *m, const char *number, const char *host, uint16_t port)
{
	if (!number || !*number || !host || !*host || m->phonebook_count >= MODEM_PHONEBOOK_MAX)
		return false;
	modem_phonebook_entry_t *e = &m->phonebook[m->phonebook_count++];
	normalize_number(number, e->number, sizeof e->number);
	snprintf(e->host, sizeof e->host, "%s", host);
	e->port = port ? port : MODEM_DEFAULT_PORT;
	return true;
}

int mac030_modem_listen(mac030_modem_t *m, uint16_t port)
{
	if (m->tr && m->tr->close_listen && m->listening) {
		m->tr->close_listen(m->tr_ctx);
		m->listening = false;
	}
	m->listen_port = port;
	if (port == 0)
		return 0;
	if (!m->tr || !m->tr->listen)
		return -1;
	int r = m->tr->listen(m->tr_ctx, port);
	if (r == 0)
		m->listening = true;
	return r;
}

void mac030_modem_set_log(mac030_modem_t *m, bool enabled)
{
	m->log_enabled = enabled;
}

/* Parse a dial string into (host, port).
 * Accepts:
 *   - phonebook matches (ignoring '-', ' ', '(', ')', ',')
 *   - host:port  (e.g. 100.64.0.2:2323, mybox.ts.net:22)
 *   - star-delimited IP/port (e.g. 100*64*0*2*2323 for apps that strip '.' and ':')
 *   - bare phone number (digits/dashes) -> default_host:default_port if configured */
static bool resolve_dial_target(const mac030_modem_t *m, const char *dial,
				char *host_out, size_t host_size, uint16_t *port_out)
{
	while (*dial == ' ' || *dial == '\t' || *dial == ',')
		dial++;
	if (!*dial)
		return false;

	/* 1. Phonebook lookup */
	char norm[24];
	normalize_number(dial, norm, sizeof norm);
	for (size_t i = 0; i < m->phonebook_count; i++) {
		if (strcmp(norm, m->phonebook[i].number) == 0) {
			snprintf(host_out, host_size, "%s", m->phonebook[i].host);
			*port_out = m->phonebook[i].port;
			return true;
		}
	}

	/* 2. Star-delimited IPv4[*port]: e.g. 127*0*0*1*2323 */
	if (strchr(dial, '*') != NULL) {
		unsigned a, b, c, d, p = m->default_port ? m->default_port : MODEM_DEFAULT_PORT;
		int matched = sscanf(dial, "%u*%u*%u*%u*%u", &a, &b, &c, &d, &p);
		if (matched >= 4 && a <= 255 && b <= 255 && c <= 255 && d <= 255 && p > 0 && p <= 65535) {
			snprintf(host_out, host_size, "%u.%u.%u.%u", a, b, c, d);
			*port_out = (uint16_t)p;
			return true;
		}
	}

	/* 3. host:port or hostname (contains '.' or ':' or alpha) */
	const char *colon = strrchr(dial, ':');
	bool has_dot_or_alpha = false;
	for (const char *s = dial; *s; s++) {
		if (*s == '.' || *s == ':' || isalpha((unsigned char)*s)) {
			has_dot_or_alpha = true;
			break;
		}
	}
	if (has_dot_or_alpha) {
		size_t hlen = colon ? (size_t)(colon - dial) : strlen(dial);
		if (hlen == 0 || hlen >= host_size)
			return false;
		memcpy(host_out, dial, hlen);
		host_out[hlen] = '\0';
		/* trim trailing spaces */
		while (hlen > 0 && (host_out[hlen - 1] == ' ' || host_out[hlen - 1] == '\t'))
			host_out[--hlen] = '\0';
		uint16_t port = m->default_port ? m->default_port : MODEM_DEFAULT_PORT;
		if (colon) {
			unsigned long pv = strtoul(colon + 1, NULL, 10);
			if (pv == 0 || pv > 65535)
				return false;
			port = (uint16_t)pv;
		}
		*port_out = port;
		return hlen > 0;
	}

	/* 4. Plain phone number -> default peer */
	if (m->default_host[0] != '\0') {
		snprintf(host_out, host_size, "%s", m->default_host);
		*port_out = m->default_port ? m->default_port : MODEM_DEFAULT_PORT;
		return true;
	}
	return false;
}

static unsigned parse_uint(const char **pp, unsigned def_val)
{
	const char *p = *pp;
	if (!isdigit((unsigned char)*p))
		return def_val;
	unsigned v = 0;
	while (isdigit((unsigned char)*p)) {
		v = v * 10u + (unsigned)(*p - '0');
		p++;
	}
	*pp = p;
	return v;
}

static void start_dial(mac030_modem_t *m, const char *arg, uint64_t now_us)
{
	bool force_binary = false;
	while (*arg == ' ' || *arg == '\t')
		arg++;
	if (*arg == 'T' || *arg == 't' || *arg == 'P' || *arg == 'p')
		arg++;
	while (*arg == ' ' || *arg == '\t')
		arg++;
	if (*arg == '!') {
		force_binary = true;
		arg++;
	}

	char host[64];
	uint16_t port = 0;
	if (!resolve_dial_target(m, arg, host, sizeof host, &port)) {
		if (m->log_enabled)
			fprintf(stderr, "modem: dial '%s' -> NO DIALTONE\n", arg);
		send_result(m, RES_NO_DIALTONE);
		return;
	}
	if (!m->tr || !m->tr->connect) {
		if (m->log_enabled)
			fprintf(stderr, "modem: dial %s:%u -> no transport\n", host, port);
		send_result(m, RES_NO_DIALTONE);
		return;
	}

	if (m->log_enabled)
		fprintf(stderr, "modem: dialing %s:%u%s\n", host, port, force_binary ? " (binary)" : "");

	int rc = m->tr->connect(m->tr_ctx, host, port);
	if (rc < 0) {
		send_result(m, RES_NO_CARRIER);
		return;
	}
	if (force_binary)
		m->binary_mode = true;
	if (rc == 0) {
		m->state = MODEM_STATE_ONLINE;
		m->esc_count = 0;
		m->last_tx_us = now_us;
		send_result(m, RES_CONNECT);
	} else {
		m->state = MODEM_STATE_DIALING;
		m->dial_start_us = now_us;
	}
}

static void handle_answer(mac030_modem_t *m, uint64_t now_us)
{
	if (m->state == MODEM_STATE_RINGING) {
		m->state = MODEM_STATE_ONLINE;
		m->ring_count = 0;
		m->esc_count = 0;
		m->last_tx_us = now_us;
		if (m->log_enabled)
			fprintf(stderr, "modem: answered incoming call\n");
		send_result(m, RES_CONNECT);
		return;
	}
	/* If a listener already has a connection queued, accept immediately */
	if (m->state == MODEM_STATE_CMD && m->listening && m->tr && m->tr->accept &&
	    m->tr->accept(m->tr_ctx) > 0) {
		m->state = MODEM_STATE_ONLINE;
		m->ring_count = 0;
		m->esc_count = 0;
		m->last_tx_us = now_us;
		if (m->log_enabled)
			fprintf(stderr, "modem: ATA accepted incoming call\n");
		send_result(m, RES_CONNECT);
		return;
	}
	send_result(m, RES_NO_CARRIER);
}

/* Optional platform status hook (overridden by esp_spi.c on Pico). */
__attribute__((weak)) bool mac030_modem_status_str(char *buf, size_t cap)
{
	(void)buf;
	(void)cap;
	return false;
}

static void exec_at_line(mac030_modem_t *m, const char *line, uint64_t now_us)
{
	if (m->log_enabled)
		fprintf(stderr, "modem: cmd '%s'\n", line);

	const char *p = line;
	while (*p == ' ' || *p == '\t')
		p++;
	if (*p == '\0')
		return;
	if (!((p[0] == 'A' || p[0] == 'a') && (p[1] == 'T' || p[1] == 't'))) {
		send_result(m, RES_ERROR);
		return;
	}
	p += 2;

	/* Bare "AT" */
	while (*p == ' ' || *p == '\t')
		p++;
	if (*p == '\0') {
		send_result(m, RES_OK);
		return;
	}

	while (*p) {
		while (*p == ' ' || *p == '\t')
			p++;
		if (!*p)
			break;
		char c = (char)toupper((unsigned char)*p++);
		switch (c) {
		case 'Z':
			(void)parse_uint(&p, 0);
			hangup(m, false);
			load_defaults(m);
			break;
		case 'E':
			m->echo = parse_uint(&p, 0) != 0;
			break;
		case 'V':
			m->verbose = parse_uint(&p, 0) != 0;
			break;
		case 'Q':
			m->quiet = parse_uint(&p, 0) != 0;
			break;
		case 'H':
			if (parse_uint(&p, 0) == 0)
				hangup(m, false);
			break;
		case 'O':
			(void)parse_uint(&p, 0);
			if (m->state == MODEM_STATE_ONLINE_CMD) {
				m->state = MODEM_STATE_ONLINE;
				m->esc_count = 0;
				m->last_tx_us = now_us;
				send_result(m, RES_CONNECT);
				return;
			}
			send_result(m, RES_NO_CARRIER);
			return;
		case 'A':
			handle_answer(m, now_us);
			return;
		case 'D':
			start_dial(m, p, now_us);
			return;
		case 'I': {
			unsigned n = parse_uint(&p, 0);
			if (n == 0)
				rx_push_str(m, "\r\nMac IIpi Virtual Modem 57600\r\n");
			else
				rx_push_str(m, "\r\nMac IIpi Hayes/TCP\r\n");
			break;
		}
		case 'S': {
			unsigned reg = parse_uint(&p, 0);
			if (*p == '=') {
				p++;
				unsigned val = parse_uint(&p, 0);
				if (reg == 0)
					m->s0_rings = (uint8_t)val;
				else if (reg == 2)
					m->s2_escape = (uint8_t)val;
				else if (reg == 12)
					m->s12_guard = (uint8_t)val;
			} else if (*p == '?') {
				p++;
				unsigned val = 0;
				if (reg == 0) val = m->s0_rings;
				else if (reg == 2) val = m->s2_escape;
				else if (reg == 12) val = m->s12_guard;
				char buf[16];
				snprintf(buf, sizeof buf, "\r\n%03u\r\n", val);
				rx_push_str(m, buf);
			}
			break;
		}
		case '&': {
			if (!*p) {
				send_result(m, RES_ERROR);
				return;
			}
			char sub = (char)toupper((unsigned char)*p++);
			unsigned val = parse_uint(&p, 0);
			if (sub == 'F') {
				load_defaults(m);
			} else if (sub == 'C') {
				m->dcd_mode = (uint8_t)(val ? 1 : 0);
			} else if (sub == 'D') {
				m->dtr_mode = (uint8_t)(val <= 3 ? val : 2);
			} else if (sub == 'B') {
				m->binary_mode = (val != 0);
			} else {
				/* Accept &K3, &W0, &Q5, &S0, &R0 etc. silently */
			}
			break;
		}
		case '\\':
		case '%':
		case '-':
		case '*':
			/* Accept extended Hayes qualifiers (\N3, %C0, etc.) cleanly */
			if (*p)
				p++;
			(void)parse_uint(&p, 0);
			break;
		case '+':
			/* Extended AT+ commands */
			if (strncasecmp(p, "LISTEN=", 7) == 0) {
				p += 7;
				unsigned port = parse_uint(&p, 0);
				if (port <= 65535 && mac030_modem_listen(m, (uint16_t)port) == 0)
					send_result(m, RES_OK);
				else
					send_result(m, RES_ERROR);
				return;
			}
			if (strncasecmp(p, "STATUS", 6) == 0) {
				char sbuf[160];
				if (mac030_modem_status_str(sbuf, sizeof sbuf)) {
					rx_push_str(m, "\r\n");
					rx_push_str(m, sbuf);
					rx_push_str(m, "\r\n");
				} else {
					rx_push_str(m, "\r\nbridge=offline\r\n");
				}
				send_result(m, RES_OK);
				return;
			}
			send_result(m, RES_ERROR);
			return;
		case 'M':
		case 'L':
		case 'X':
		case 'B':
		case 'N':
		case 'W':
		case 'F':
		case 'P':
		case 'T':
			/* Standard Hayes speaker/progress/mode flags: accept & ignore */
			(void)parse_uint(&p, 0);
			break;
		default:
			send_result(m, RES_ERROR);
			return;
		}
	}
	send_result(m, RES_OK);
}

static void flush_escape_pending(mac030_modem_t *m)
{
	if (m->esc_count == 0)
		return;
	if (m->tr && m->tr->write) {
		uint8_t tmp[3] = { m->s2_escape, m->s2_escape, m->s2_escape };
		m->tr->write(m->tr_ctx, tmp, m->esc_count);
	}
	m->esc_count = 0;
}

static uint64_t guard_us(const mac030_modem_t *m)
{
	/* S12 is in 1/50th sec (20ms) units; allow 90% tolerance for jitter */
	uint64_t g = (uint64_t)m->s12_guard * 20000ull;
	return g > 0 ? (g * 9ull) / 10ull : 0;
}

size_t mac030_modem_tx(mac030_modem_t *m, const uint8_t *data, size_t len, uint64_t now_us)
{
	if (!data || len == 0)
		return 0;

	/* While dialing, any key aborts dialing (classic Hayes behavior) */
	if (m->state == MODEM_STATE_DIALING) {
		hangup(m, true);
		return len;
	}

	if (m->state == MODEM_STATE_ONLINE) {
		uint64_t g = guard_us(m);
		/* Fast path: binary mode, or escape disabled (S2 >= 128), or active stream */
		if (m->binary_mode || m->s2_escape >= 128u) {
			m->last_tx_us = now_us;
			if (m->tr && m->tr->write) {
				int w = m->tr->write(m->tr_ctx, data, len);
				if (w < 0) {
					hangup(m, true);
					return len;
				}
				return (size_t)w;
			}
			return len;
		}

		/* Check if this write could be part of a guarded +++ sequence */
		bool can_start = (m->esc_count == 0 && (now_us - m->last_tx_us) >= g);
		bool in_seq = (m->esc_count > 0 && (now_us - m->esc_last_us) < (g ? g : 1000000ull));
		if ((can_start || in_seq) && len <= (size_t)(3u - m->esc_count)) {
			bool all_esc = true;
			for (size_t i = 0; i < len; i++) {
				if (data[i] != m->s2_escape) {
					all_esc = false;
					break;
				}
			}
			if (all_esc) {
				m->esc_count = (uint8_t)(m->esc_count + len);
				m->esc_last_us = now_us;
				return len;
			}
		}

		/* Not a valid escape sequence: flush any held '+' bytes then send payload */
		flush_escape_pending(m);
		m->last_tx_us = now_us;
		if (m->tr && m->tr->write) {
			int w = m->tr->write(m->tr_ctx, data, len);
			if (w < 0) {
				hangup(m, true);
				return len;
			}
			return (size_t)w;
		}
		return len;
	}

	/* Command mode (MODEM_STATE_CMD, MODEM_STATE_RINGING, MODEM_STATE_ONLINE_CMD) */
	for (size_t i = 0; i < len; i++) {
		uint8_t c = data[i];
		/* Handle A/ repeat immediately */
		if (m->cmd_len == 1 && m->seen_a && c == '/') {
			if (m->echo) {
				rx_push_byte(m, c);
				rx_push_byte(m, '\r');
			}
			m->cmd_len = 0;
			m->seen_a = false;
			if (m->last_cmd[0])
				exec_at_line(m, m->last_cmd, now_us);
			else
				send_result(m, RES_OK);
			continue;
		}
		if (c == '\r') {
			if (m->echo)
				rx_push_byte(m, '\r');
			m->cmd_buf[m->cmd_len] = '\0';
			if (m->cmd_len > 0) {
				memcpy(m->last_cmd, m->cmd_buf, m->cmd_len + 1);
				char line[MODEM_CMD_MAX];
				memcpy(line, m->cmd_buf, m->cmd_len + 1);
				m->cmd_len = 0;
				m->seen_a = false;
				exec_at_line(m, line, now_us);
				/* If command switched us to ONLINE, forward remaining bytes */
				if (m->state == MODEM_STATE_ONLINE && i + 1 < len) {
					mac030_modem_tx(m, data + i + 1, len - (i + 1), now_us);
					break;
				}
			}
			m->cmd_len = 0;
			m->seen_a = false;
			continue;
		}
		if (c == '\n')
			continue;
		if (c == '\b' || c == 0x7fu) {
			if (m->cmd_len > 0) {
				m->cmd_len--;
				if (m->echo) {
					rx_push_byte(m, '\b');
					rx_push_byte(m, ' ');
					rx_push_byte(m, '\b');
				}
			}
			m->seen_a = (m->cmd_len == 1 && (m->cmd_buf[0] == 'A' || m->cmd_buf[0] == 'a'));
			continue;
		}
		if (m->echo)
			rx_push_byte(m, c);
		if (m->cmd_len + 1 < MODEM_CMD_MAX) {
			m->cmd_buf[m->cmd_len++] = (char)c;
			m->seen_a = (m->cmd_len == 1 && (c == 'A' || c == 'a'));
		}
	}
	return len;
}

bool mac030_modem_poll(mac030_modem_t *m, uint64_t now_us)
{
	size_t before = rx_count(m);
	modem_state_t prev_state = m->state;

	if (m->state == MODEM_STATE_DIALING) {
		int st = (m->tr && m->tr->poll_state) ? m->tr->poll_state(m->tr_ctx) : MODEM_TSTATE_CLOSED;
		if (st == MODEM_TSTATE_CONNECTED) {
			m->state = MODEM_STATE_ONLINE;
			m->esc_count = 0;
			m->last_tx_us = now_us;
			send_result(m, RES_CONNECT);
		} else if (st < 0 || (now_us - m->dial_start_us) >= DIAL_TIMEOUT_US) {
			hangup(m, true);
		}
	} else if (m->state == MODEM_STATE_ONLINE) {
		/* Check if +++ post-guard silence has elapsed */
		if (m->esc_count == 3 && (now_us - m->esc_last_us) >= guard_us(m)) {
			m->esc_count = 0;
			m->state = MODEM_STATE_ONLINE_CMD;
			m->cmd_len = 0;
			if (m->log_enabled)
				fprintf(stderr, "modem: +++ escape to command mode\n");
			send_result(m, RES_OK);
			return true;
		}
		/* Check if partial + (1 or 2 chars) timed out without becoming +++ */
		if (m->esc_count > 0 && m->esc_count < 3 && (now_us - m->esc_last_us) >= guard_us(m)) {
			flush_escape_pending(m);
			m->last_tx_us = now_us;
		}
		/* Pull bytes from transport into RX ring */
		if (m->tr && m->tr->read) {
			size_t sp = rx_space(m);
			if (sp > 0) {
				uint8_t tmp[256];
				size_t want = sp < sizeof tmp ? sp : sizeof tmp;
				int got = m->tr->read(m->tr_ctx, tmp, want);
				if (got > 0) {
					rx_push(m, tmp, (size_t)got);
				} else if (got < 0) {
					if (m->log_enabled)
						fprintf(stderr, "modem: peer disconnected\n");
					hangup(m, true);
				}
			}
		}
	} else if (m->state == MODEM_STATE_ONLINE_CMD) {
		if (m->tr && m->tr->poll_state && m->tr->poll_state(m->tr_ctx) < 0)
			hangup(m, true);
	} else if (m->state == MODEM_STATE_CMD) {
		/* Poll for incoming calls if listening */
		if (m->listening && m->tr && m->tr->accept && m->tr->accept(m->tr_ctx) > 0) {
			m->state = MODEM_STATE_RINGING;
			m->ring_count = 1;
			m->next_ring_us = now_us + RING_INTERVAL_US;
			if (m->log_enabled)
				fprintf(stderr, "modem: incoming call (RING 1)\n");
			send_result(m, RES_RING);
			if (m->s0_rings > 0 && m->ring_count >= m->s0_rings)
				handle_answer(m, now_us);
		}
	} else if (m->state == MODEM_STATE_RINGING) {
		if (m->tr && m->tr->poll_state && m->tr->poll_state(m->tr_ctx) < 0) {
			hangup(m, false);
		} else if (now_us >= m->next_ring_us) {
			m->ring_count++;
			m->next_ring_us = now_us + RING_INTERVAL_US;
			send_result(m, RES_RING);
			if (m->s0_rings > 0 && m->ring_count >= m->s0_rings)
				handle_answer(m, now_us);
		}
	}

	return rx_count(m) > before || m->state != prev_state;
}

size_t mac030_modem_rx_avail(const mac030_modem_t *m)
{
	return rx_count(m);
}

size_t mac030_modem_rx_read(mac030_modem_t *m, uint8_t *dst, size_t max_len)
{
	size_t n = rx_count(m);
	if (n > max_len)
		n = max_len;
	for (size_t i = 0; i < n; i++) {
		dst[i] = m->rx_buf[m->rx_tail & RX_MASK];
		m->rx_tail = (uint16_t)((m->rx_tail + 1u) & RX_MASK);
	}
	return n;
}

void mac030_modem_rx_clear(mac030_modem_t *m)
{
	m->rx_head = m->rx_tail = 0;
}

void mac030_modem_set_dtr(mac030_modem_t *m, bool asserted, uint64_t now_us)
{
	bool falling = m->dtr && !asserted;
	m->dtr = asserted;
	if (!falling)
		return;
	if (m->state == MODEM_STATE_ONLINE || m->state == MODEM_STATE_ONLINE_CMD ||
	    m->state == MODEM_STATE_DIALING) {
		if (m->dtr_mode == 1 && m->state == MODEM_STATE_ONLINE) {
			m->state = MODEM_STATE_ONLINE_CMD;
			m->esc_count = 0;
			send_result(m, RES_OK);
		} else if (m->dtr_mode == 2 || m->dtr_mode == 3) {
			if (m->log_enabled)
				fprintf(stderr, "modem: DTR drop hangup\n");
			hangup(m, true);
			if (m->dtr_mode == 3)
				load_defaults(m);
		}
	}
	(void)now_us;
}

bool mac030_modem_get_dcd(const mac030_modem_t *m)
{
	if (m->dcd_mode == 0)
		return true;
	return m->state == MODEM_STATE_ONLINE || m->state == MODEM_STATE_ONLINE_CMD;
}

bool mac030_modem_get_ri(const mac030_modem_t *m)
{
	return m->state == MODEM_STATE_RINGING;
}

bool mac030_modem_get_cts(const mac030_modem_t *m)
{
	(void)m;
	return true;
}

bool mac030_modem_get_dsr(const mac030_modem_t *m)
{
	(void)m;
	return true;
}
