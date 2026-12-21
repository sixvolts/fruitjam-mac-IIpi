/* Wi-Fi + TailTiny (Tailscale) + TCP socket bridge for Fruit Jam ESP32-C6. */
#include "net_bridge.h"
#include "esp_proto.h"

#include <errno.h>
#include <fcntl.h>
#include <stdio.h>
#include <string.h>

#include "freertos/FreeRTOS.h"
#include "freertos/semphr.h"
#include "freertos/task.h"

#include "esp_event.h"
#include "esp_log.h"
#include "esp_netif.h"
#include "esp_wifi.h"
#include "nvs.h"
#include "nvs_flash.h"

#include "lwip/netdb.h"
#include "lwip/sockets.h"
#include "tailtiny.h"

static const char *TAG = "net_bridge";

#define RING_SIZE 2048u
#define RING_MASK (RING_SIZE - 1u)

typedef struct {
	uint8_t buf[RING_SIZE];
	uint16_t head;
	uint16_t tail;
} ring_t;

static size_t ring_count(const ring_t *r) { return (size_t)((r->head - r->tail) & RING_MASK); }
static size_t ring_space(const ring_t *r) { return (size_t)(RING_SIZE - 1u) - ring_count(r); }

static size_t ring_push(ring_t *r, const uint8_t *d, size_t n)
{
	size_t sp = ring_space(r);
	if (n > sp) n = sp;
	for (size_t i = 0; i < n; i++) {
		r->buf[r->head & RING_MASK] = d[i];
		r->head = (uint16_t)((r->head + 1u) & RING_MASK);
	}
	return n;
}

static size_t ring_pop(ring_t *r, uint8_t *d, size_t max_n)
{
	size_t n = ring_count(r);
	if (n > max_n) n = max_n;
	for (size_t i = 0; i < n; i++) {
		d[i] = r->buf[r->tail & RING_MASK];
		r->tail = (uint16_t)((r->tail + 1u) & RING_MASK);
	}
	return n;
}

static SemaphoreHandle_t lock;
static ring_t rx_ring;
static ring_t tx_ring;

/* Persisted config */
static char cfg_ssid[64];
static char cfg_pass[64];
static char cfg_ts_key[96];
static char cfg_hostname[32] = "mac-iipi";

/* Network state */
static volatile bool wifi_up;
static char lan_ip_str[20] = "0.0.0.0";
static tailtiny_t *ts_handle;
static volatile bool ts_started;
static volatile bool ts_connected;
static volatile bool want_ts_restart;

/* Socket state */
static int listen_fd = -1;
static int pending_fd = -1;
static int raw_fd = -1;
static tailtiny_tcp_socket_t *ts_sock = NULL;
static volatile bool connecting;
static volatile bool connected;
static volatile bool want_connect;
static volatile bool want_close;
static char req_host[64];
static uint16_t req_port;
static uint16_t listen_port;

static void set_fd_opts(int fd)
{
	int fl = fcntl(fd, F_GETFL, 0);
	if (fl >= 0)
		fcntl(fd, F_SETFL, fl | O_NONBLOCK);
	int one = 1;
	setsockopt(fd, IPPROTO_TCP, TCP_NODELAY, &one, sizeof one);
}

static void save_nvs_str(const char *key, const char *val)
{
	nvs_handle_t h;
	if (nvs_open("maciipi", NVS_READWRITE, &h) == ESP_OK) {
		nvs_set_str(h, key, val);
		nvs_commit(h);
		nvs_close(h);
	}
}

static void load_nvs_cfg(void)
{
	nvs_handle_t h;
	if (nvs_open("maciipi", NVS_READONLY, &h) != ESP_OK)
		return;
	size_t l;
	l = sizeof cfg_ssid;     (void)nvs_get_str(h, "ssid", cfg_ssid, &l);
	l = sizeof cfg_pass;     (void)nvs_get_str(h, "pass", cfg_pass, &l);
	l = sizeof cfg_ts_key;   (void)nvs_get_str(h, "ts_key", cfg_ts_key, &l);
	l = sizeof cfg_hostname; (void)nvs_get_str(h, "host", cfg_hostname, &l);
	nvs_close(h);
}

static void apply_wifi(void)
{
	if (cfg_ssid[0] == '\0')
		return;
	wifi_config_t wc;
	memset(&wc, 0, sizeof wc);
	snprintf((char *)wc.sta.ssid, sizeof wc.sta.ssid, "%.31s", cfg_ssid);
	snprintf((char *)wc.sta.password, sizeof wc.sta.password, "%.63s", cfg_pass);
	wc.sta.threshold.authmode = cfg_pass[0] ? WIFI_AUTH_WPA2_PSK : WIFI_AUTH_OPEN;
	ESP_LOGI(TAG, "Connecting to Wi-Fi SSID '%s'", cfg_ssid);
	esp_wifi_disconnect();
	esp_wifi_set_config(WIFI_IF_STA, &wc);
	esp_wifi_connect();
}

static void ts_state_cb(tailtiny_t *ml, tailtiny_state_t st, void *ud)
{
	(void)ud;
	ts_connected = (st == ML_STATE_CONNECTED);
	if (ts_connected) {
		char ip[20];
		tailtiny_ip_to_str(tailtiny_get_vpn_ip(ml), ip);
		ESP_LOGI(TAG, "Tailscale connected! VPN IP=%s peers=%d", ip, tailtiny_get_peer_count(ml));
	} else {
		ESP_LOGI(TAG, "Tailscale state=%d", (int)st);
	}
}

static void wifi_event_handler(void *arg, esp_event_base_t base, int32_t id, void *data)
{
	(void)arg;
	if (base == WIFI_EVENT && id == WIFI_EVENT_STA_START) {
		if (cfg_ssid[0])
			esp_wifi_connect();
	} else if (base == WIFI_EVENT && id == WIFI_EVENT_STA_DISCONNECTED) {
		wifi_up = false;
		snprintf(lan_ip_str, sizeof lan_ip_str, "0.0.0.0");
		ESP_LOGW(TAG, "Wi-Fi disconnected; retrying...");
		if (cfg_ssid[0])
			esp_wifi_connect();
	} else if (base == IP_EVENT && id == IP_EVENT_STA_GOT_IP) {
		ip_event_got_ip_t *ev = (ip_event_got_ip_t *)data;
		snprintf(lan_ip_str, sizeof lan_ip_str, IPSTR, IP2STR(&ev->ip_info.ip));
		wifi_up = true;
		ESP_LOGI(TAG, "Wi-Fi got IP %s", lan_ip_str);
		if (cfg_ts_key[0] && !ts_started)
			want_ts_restart = true;
	}
}

static void close_active_unlocked(void)
{
	if (ts_sock) {
		tailtiny_tcp_close(ts_sock);
		ts_sock = NULL;
	}
	if (raw_fd >= 0) {
		close(raw_fd);
		raw_fd = -1;
	}
	connected = false;
	connecting = false;
	rx_ring.head = rx_ring.tail = 0;
	tx_ring.head = tx_ring.tail = 0;
}

static bool is_tailscale_ip(uint32_t ip_host_order)
{
	return (ip_host_order & 0xFFC00000u) == 0x64400000u;	/* 100.64.0.0/10 */
}

static void do_outbound_connect(const char *host, uint16_t port)
{
	uint32_t ts_ip = tailtiny_parse_ip(host);
	bool use_ts = false;
	if (ts_ip != 0 && is_tailscale_ip(ts_ip)) {
		use_ts = true;
	} else if (ts_handle && ts_connected) {
		uint32_t resolved = tailtiny_resolve(ts_handle, host);
		if (resolved != 0) {
			ts_ip = resolved;
			use_ts = true;
		}
	}

	if (use_ts) {
		if (!ts_handle || !ts_connected) {
			ESP_LOGW(TAG, "Tailscale not connected; cannot dial %s:%u", host, port);
			connecting = false;
			return;
		}
		tailtiny_tcp_socket_t *s = tailtiny_tcp_connect(ts_handle, ts_ip, port, 15000);
		xSemaphoreTake(lock, portMAX_DELAY);
		if (s && !want_close) {
			ts_sock = s;
			connected = true;
			connecting = false;
		} else {
			if (s) tailtiny_tcp_close(s);
			connecting = false;
		}
		xSemaphoreGive(lock);
		return;
	}

	/* Standard LAN / Internet TCP connect */
	char pstr[16];
	snprintf(pstr, sizeof pstr, "%u", (unsigned)port);
	struct addrinfo hints, *res = NULL;
	memset(&hints, 0, sizeof hints);
	hints.ai_family = AF_INET;
	hints.ai_socktype = SOCK_STREAM;
	if (getaddrinfo(host, pstr, &hints, &res) != 0 || !res) {
		connecting = false;
		return;
	}
	int fd = socket(res->ai_family, res->ai_socktype, res->ai_protocol);
	if (fd < 0) {
		freeaddrinfo(res);
		connecting = false;
		return;
	}
	int rc = connect(fd, res->ai_addr, res->ai_addrlen);
	freeaddrinfo(res);
	if (rc != 0) {
		close(fd);
		connecting = false;
		return;
	}
	set_fd_opts(fd);
	xSemaphoreTake(lock, portMAX_DELAY);
	if (!want_close) {
		raw_fd = fd;
		connected = true;
		connecting = false;
	} else {
		close(fd);
		connecting = false;
	}
	xSemaphoreGive(lock);
}

static void net_worker_task(void *arg)
{
	(void)arg;
	uint8_t tmp[256];

	for (;;) {
		/* 1. Start or restart TailTiny once Wi-Fi is up */
		if (want_ts_restart && wifi_up && cfg_ts_key[0]) {
			want_ts_restart = false;
			if (ts_handle) {
				tailtiny_destroy(ts_handle);
				ts_handle = NULL;
				ts_started = false;
				ts_connected = false;
			}
			tailtiny_config_t tc;
			memset(&tc, 0, sizeof tc);
			tc.auth_key = cfg_ts_key;
			tc.device_name = cfg_hostname[0] ? cfg_hostname : "mac-iipi";
			tc.enable_derp = true;
			tc.enable_stun = true;
			tc.enable_disco = true;
			tc.max_peers = 12;
			ts_handle = tailtiny_init(&tc);
			if (ts_handle) {
				tailtiny_set_state_callback(ts_handle, ts_state_cb, NULL);
				if (tailtiny_start(ts_handle) == ESP_OK) {
					ts_started = true;
					ESP_LOGI(TAG, "TailTiny started as '%s'", tc.device_name);
				}
			}
		}

		/* 2. Pending close request */
		if (want_close) {
			xSemaphoreTake(lock, portMAX_DELAY);
			want_close = false;
			close_active_unlocked();
			xSemaphoreGive(lock);
		}

		/* 3. Pending outbound connect request */
		if (want_connect) {
			char h[64];
			uint16_t p;
			xSemaphoreTake(lock, portMAX_DELAY);
			want_connect = false;
			close_active_unlocked();
			snprintf(h, sizeof h, "%s", req_host);
			p = req_port;
			connecting = true;
			xSemaphoreGive(lock);
			do_outbound_connect(h, p);
		}

		/* 4. Poll inbound listener for incoming calls */
		if (listen_fd >= 0 && pending_fd < 0 && !connected && !connecting) {
			int cfd = accept(listen_fd, NULL, NULL);
			if (cfd >= 0) {
				set_fd_opts(cfd);
				xSemaphoreTake(lock, portMAX_DELAY);
				pending_fd = cfd;
				xSemaphoreGive(lock);
				ESP_LOGI(TAG, "Incoming TCP call on port %u", (unsigned)listen_port);
			}
		}

		/* 5. Pump active socket TX & RX */
		bool did_io = false;
		if (connected) {
			/* Drain TX ring -> socket */
			xSemaphoreTake(lock, portMAX_DELAY);
			size_t tx_n = ring_pop(&tx_ring, tmp, sizeof tmp);
			tailtiny_tcp_socket_t *ts = ts_sock;
			int fd = raw_fd;
			xSemaphoreGive(lock);

			if (tx_n > 0) {
				did_io = true;
				bool err = false;
				if (ts) {
					err = (tailtiny_tcp_send(ts, tmp, tx_n) != ESP_OK);
				} else if (fd >= 0) {
					size_t off = 0;
					while (off < tx_n) {
						ssize_t w = send(fd, tmp + off, tx_n - off, 0);
						if (w > 0) {
							off += (size_t)w;
						} else if (w < 0 && (errno == EAGAIN || errno == EWOULDBLOCK)) {
							vTaskDelay(1);
						} else {
							err = true;
							break;
						}
					}
				}
				if (err) {
					xSemaphoreTake(lock, portMAX_DELAY);
					close_active_unlocked();
					xSemaphoreGive(lock);
					continue;
				}
			}

			/* Pull socket -> RX ring */
			xSemaphoreTake(lock, portMAX_DELAY);
			size_t sp = ring_space(&rx_ring);
			ts = ts_sock;
			fd = raw_fd;
			xSemaphoreGive(lock);

			if (sp > 0) {
				size_t want = sp < sizeof tmp ? sp : sizeof tmp;
				int got = 0;
				if (ts) {
					got = tailtiny_tcp_recv(ts, tmp, want, 2);
				} else if (fd >= 0) {
					ssize_t r = recv(fd, tmp, want, 0);
					if (r > 0) got = (int)r;
					else if (r == 0) got = -1;
					else if (errno != EAGAIN && errno != EWOULDBLOCK) got = -1;
				}
				if (got > 0) {
					did_io = true;
					xSemaphoreTake(lock, portMAX_DELAY);
					ring_push(&rx_ring, tmp, (size_t)got);
					xSemaphoreGive(lock);
				} else if (got < 0) {
					ESP_LOGI(TAG, "TCP peer disconnected");
					xSemaphoreTake(lock, portMAX_DELAY);
					close_active_unlocked();
					xSemaphoreGive(lock);
				}
			}
		}

		vTaskDelay(pdMS_TO_TICKS(did_io ? 1 : 5));
	}
}

void net_bridge_init(void)
{
	lock = xSemaphoreCreateMutex();
	load_nvs_cfg();

	esp_netif_create_default_wifi_sta();
	wifi_init_config_t cfg = WIFI_INIT_CONFIG_DEFAULT();
	ESP_ERROR_CHECK(esp_wifi_init(&cfg));
	ESP_ERROR_CHECK(esp_event_handler_register(WIFI_EVENT, ESP_EVENT_ANY_ID, &wifi_event_handler, NULL));
	ESP_ERROR_CHECK(esp_event_handler_register(IP_EVENT, IP_EVENT_STA_GOT_IP, &wifi_event_handler, NULL));
	ESP_ERROR_CHECK(esp_wifi_set_mode(WIFI_MODE_STA));
	ESP_ERROR_CHECK(esp_wifi_start());
	if (cfg_ssid[0])
		apply_wifi();

	xTaskCreate(net_worker_task, "net_bridge", 6144, NULL, 5, NULL);
}

void net_bridge_set_wifi(const char *ssid, const char *pass)
{
	if (!ssid || !*ssid)
		return;
	bool changed = strcmp(cfg_ssid, ssid) != 0 || strcmp(cfg_pass, pass ? pass : "") != 0;
	snprintf(cfg_ssid, sizeof cfg_ssid, "%s", ssid);
	snprintf(cfg_pass, sizeof cfg_pass, "%s", pass ? pass : "");
	if (changed) {
		save_nvs_str("ssid", cfg_ssid);
		save_nvs_str("pass", cfg_pass);
		apply_wifi();
	}
}

void net_bridge_set_tailscale(const char *auth_key, const char *hostname)
{
	if (!auth_key || !*auth_key)
		return;
	const char *h = (hostname && *hostname) ? hostname : "mac-iipi";
	bool changed = strcmp(cfg_ts_key, auth_key) != 0 || strcmp(cfg_hostname, h) != 0;
	snprintf(cfg_ts_key, sizeof cfg_ts_key, "%s", auth_key);
	snprintf(cfg_hostname, sizeof cfg_hostname, "%s", h);
	if (changed) {
		save_nvs_str("ts_key", cfg_ts_key);
		save_nvs_str("host", cfg_hostname);
		want_ts_restart = true;
	} else if (wifi_up && !ts_started) {
		want_ts_restart = true;
	}
}

void net_bridge_connect(const char *host, uint16_t port)
{
	xSemaphoreTake(lock, portMAX_DELAY);
	snprintf(req_host, sizeof req_host, "%s", host);
	req_port = port;
	want_connect = true;
	connecting = true;
	xSemaphoreGive(lock);
}

void net_bridge_listen(uint16_t port)
{
	xSemaphoreTake(lock, portMAX_DELAY);
	if (listen_fd >= 0) {
		close(listen_fd);
		listen_fd = -1;
	}
	listen_port = port;
	if (port > 0) {
		int fd = socket(AF_INET, SOCK_STREAM, 0);
		if (fd >= 0) {
			int one = 1;
			setsockopt(fd, SOL_SOCKET, SO_REUSEADDR, &one, sizeof one);
			set_fd_opts(fd);
			struct sockaddr_in addr;
			memset(&addr, 0, sizeof addr);
			addr.sin_family = AF_INET;
			addr.sin_addr.s_addr = htonl(INADDR_ANY);
			addr.sin_port = htons(port);
			if (bind(fd, (struct sockaddr *)&addr, sizeof addr) == 0 && listen(fd, 2) == 0) {
				listen_fd = fd;
				ESP_LOGI(TAG, "Listening on TCP port %u", (unsigned)port);
			} else {
				close(fd);
			}
		}
	}
	xSemaphoreGive(lock);
}

void net_bridge_accept(void)
{
	xSemaphoreTake(lock, portMAX_DELAY);
	if (pending_fd >= 0) {
		close_active_unlocked();
		raw_fd = pending_fd;
		pending_fd = -1;
		connected = true;
	}
	xSemaphoreGive(lock);
}

void net_bridge_close(void)
{
	xSemaphoreTake(lock, portMAX_DELAY);
	want_close = true;
	if (pending_fd >= 0) {
		close(pending_fd);
		pending_fd = -1;
	}
	xSemaphoreGive(lock);
}

void net_bridge_close_listen(void)
{
	net_bridge_listen(0);
}

uint8_t net_bridge_flags(void)
{
	uint8_t f = 0;
	if (wifi_up) f |= ESP_STAT_WIFI_UP;
	if (ts_connected) f |= ESP_STAT_TS_UP;
	if (connecting) f |= ESP_STAT_CONNECTING;
	if (connected) f |= ESP_STAT_CONNECTED;
	if (listen_fd >= 0) f |= ESP_STAT_LISTENING;
	if (pending_fd >= 0) f |= ESP_STAT_INCOMING;
	xSemaphoreTake(lock, portMAX_DELAY);
	if (ring_count(&rx_ring) > 0) f |= ESP_STAT_RX_MORE;
	if (ring_space(&tx_ring) < ESP_MAX_PAYLOAD) f |= ESP_STAT_TX_FULL;
	xSemaphoreGive(lock);
	return f;
}

size_t net_bridge_format_status(char *buf, size_t cap)
{
	char ts_ip[20] = "none";
	int peers = 0;
	if (ts_handle && ts_connected) {
		tailtiny_ip_to_str(tailtiny_get_vpn_ip(ts_handle), ts_ip);
		peers = tailtiny_get_peer_count(ts_handle);
	}
	int n = snprintf(buf, cap, "wifi=%s lan=%s ts=%s ip=%s peers=%d",
			 wifi_up ? "up" : "down", lan_ip_str,
			 ts_connected ? "up" : "down", ts_ip, peers);
	return n > 0 ? (size_t)n : 0;
}

size_t net_bridge_tx_push(const uint8_t *data, size_t len)
{
	xSemaphoreTake(lock, portMAX_DELAY);
	size_t n = ring_push(&tx_ring, data, len);
	xSemaphoreGive(lock);
	return n;
}

size_t net_bridge_rx_pop(uint8_t *dst, size_t max_len)
{
	xSemaphoreTake(lock, portMAX_DELAY);
	size_t n = ring_pop(&rx_ring, dst, max_len);
	xSemaphoreGive(lock);
	return n;
}
