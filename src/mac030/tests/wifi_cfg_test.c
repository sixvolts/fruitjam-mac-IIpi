/* Unit tests for esp_proto.h framing/CRC16 and wifi_cfg.c parser. */
#include <assert.h>
#include <stdio.h>
#include <string.h>

#include "esp_proto.h"
#include "wifi_cfg.h"
#include "files.h"

/* Stub files.h for standalone test */
void *mf_open(const char *p, bool w, bool *ro) { (void)p; (void)w; (void)ro; return NULL; }
void mf_close(void *f) { (void)f; }
uint64_t mf_size(void *f) { (void)f; return 0; }
size_t mf_read(void *f, void *b, uint64_t o, size_t n) { (void)f; (void)b; (void)o; (void)n; return 0; }
size_t mf_write(void *f, const void *b, uint64_t o, size_t n) { (void)f; (void)b; (void)o; (void)n; return 0; }
bool mf_list(const char *d, void (*cb)(const char *, void *), void *c) { (void)d; (void)cb; (void)c; return false; }

static void test_proto(void)
{
	esp_frame_t f;
	memset(&f, 0, sizeof f);
	memcpy(f.payload, "100.64.0.2", 11);
	esp_frame_seal(&f, ESP_MAGIC_M2S, 7, ESP_CMD_CONNECT, 0, 2323, 11);
	assert(esp_frame_valid(&f, ESP_MAGIC_M2S));
	assert(!esp_frame_valid(&f, ESP_MAGIC_S2M));

	/* Flip 1 bit in payload -> CRC must reject */
	f.payload[3] ^= 0x01;
	assert(!esp_frame_valid(&f, ESP_MAGIC_M2S));
}

static void test_wifi_cfg(void)
{
	const char *txt =
		"# Fruit Jam Wi-Fi & Tailscale config\n"
		"ssid = HomeNet\r\n"
		"pass = secret123\r\n"
		"tailscale_key = tskey-auth-k12345\n"
		"hostname = mac-iipi-desk\n"
		"listen = 2323\n"
		"peer = 100.64.0.2:2323\n"
		"book = 555-1234 = 100.64.0.2:2323\n"
		"book = 555-0022 = 100.64.0.5:22\n";

	mac030_wifi_cfg_t cfg;
	mac030_wifi_cfg_parse(&cfg, txt, strlen(txt));
	assert(cfg.has_wifi && strcmp(cfg.ssid, "HomeNet") == 0);
	assert(strcmp(cfg.pass, "secret123") == 0);
	assert(cfg.has_tailscale && strcmp(cfg.tailscale_key, "tskey-auth-k12345") == 0);
	assert(strcmp(cfg.hostname, "mac-iipi-desk") == 0);
	assert(cfg.listen_port == 2323);
	assert(strcmp(cfg.default_peer_host, "100.64.0.2") == 0 && cfg.default_peer_port == 2323);
	assert(cfg.phonebook_count == 2);
	assert(strcmp(cfg.phonebook[0].host, "100.64.0.2") == 0 && cfg.phonebook[0].port == 2323);
	assert(strcmp(cfg.phonebook[1].host, "100.64.0.5") == 0 && cfg.phonebook[1].port == 22);

	mac030_modem_t m;
	mac030_modem_init(&m, NULL, NULL);
	mac030_wifi_cfg_apply_modem(&cfg, &m);
	assert(m.phonebook_count == 2);
	assert(strcmp(m.default_host, "100.64.0.2") == 0);
	assert(m.listen_port == 2323);
}

int main(void)
{
	test_proto();
	test_wifi_cfg();
	printf("wifi_cfg_test: ok\n");
	return 0;
}
