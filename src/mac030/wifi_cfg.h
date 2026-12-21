/* Parser for mac030/wifi.txt on the SD card (Wi-Fi, Tailscale, and modem
 * phonebook settings).  Pure C, host-testable. */
#ifndef MAC030_WIFI_CFG_H
#define MAC030_WIFI_CFG_H

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>
#include "modem.h"

#ifdef __cplusplus
extern "C" {
#endif

typedef struct {
	char ssid[64];
	char pass[64];
	char tailscale_key[96];
	char hostname[32];
	char default_peer_host[64];
	uint16_t default_peer_port;
	uint16_t listen_port;
	modem_phonebook_entry_t phonebook[MODEM_PHONEBOOK_MAX];
	size_t phonebook_count;
	bool has_wifi;
	bool has_tailscale;
} mac030_wifi_cfg_t;

/* Parse key=value lines from text buffer into cfg. */
void mac030_wifi_cfg_parse(mac030_wifi_cfg_t *cfg, const char *text, size_t len);

/* Load mac030/wifi.txt via files.h (mf_open/mf_read).  Returns true if found. */
bool mac030_wifi_cfg_load(mac030_wifi_cfg_t *cfg, const char *path);

/* Apply default peer, phonebook, and listen port from cfg to a virtual modem. */
void mac030_wifi_cfg_apply_modem(const mac030_wifi_cfg_t *cfg, mac030_modem_t *m);

#ifdef __cplusplus
}
#endif

#endif
