/* Parser for mac030/wifi.txt (see wifi_cfg.h). */
#include "wifi_cfg.h"
#include "files.h"

#include <ctype.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

static char *trim(char *s)
{
	while (*s && isspace((unsigned char)*s))
		s++;
	size_t n = strlen(s);
	while (n > 0 && isspace((unsigned char)s[n - 1]))
		s[--n] = '\0';
	return s;
}

static bool parse_host_port(const char *s, char *host, size_t host_size, uint16_t *port)
{
	const char *colon = strrchr(s, ':');
	if (!colon || colon == s || (size_t)(colon - s) >= host_size)
		return false;
	memcpy(host, s, (size_t)(colon - s));
	host[colon - s] = '\0';
	unsigned long p = strtoul(colon + 1, NULL, 10);
	if (p == 0 || p > 65535)
		return false;
	*port = (uint16_t)p;
	return true;
}

void mac030_wifi_cfg_parse(mac030_wifi_cfg_t *cfg, const char *text, size_t len)
{
	memset(cfg, 0, sizeof *cfg);
	snprintf(cfg->hostname, sizeof cfg->hostname, "mac-iipi");

	size_t pos = 0;
	while (pos < len) {
		size_t start = pos;
		while (pos < len && text[pos] != '\n' && text[pos] != '\r')
			pos++;
		size_t l = pos - start;
		while (pos < len && (text[pos] == '\n' || text[pos] == '\r'))
			pos++;

		char line[192];
		if (l >= sizeof line)
			l = sizeof line - 1;
		memcpy(line, text + start, l);
		line[l] = '\0';

		char *s = trim(line);
		if (!*s || *s == '#' || *s == ';')
			continue;

		char *eq = strchr(s, '=');
		if (!eq)
			continue;
		*eq = '\0';
		char *key = trim(s);
		char *val = trim(eq + 1);

		if (strcasecmp(key, "ssid") == 0) {
			snprintf(cfg->ssid, sizeof cfg->ssid, "%s", val);
			cfg->has_wifi = cfg->ssid[0] != '\0';
		} else if (strcasecmp(key, "pass") == 0 || strcasecmp(key, "password") == 0) {
			snprintf(cfg->pass, sizeof cfg->pass, "%s", val);
		} else if (strcasecmp(key, "tailscale_key") == 0 || strcasecmp(key, "auth_key") == 0) {
			snprintf(cfg->tailscale_key, sizeof cfg->tailscale_key, "%s", val);
			cfg->has_tailscale = cfg->tailscale_key[0] != '\0';
		} else if (strcasecmp(key, "hostname") == 0) {
			if (*val)
				snprintf(cfg->hostname, sizeof cfg->hostname, "%s", val);
		} else if (strcasecmp(key, "listen") == 0) {
			unsigned long p = strtoul(val, NULL, 10);
			if (p <= 65535)
				cfg->listen_port = (uint16_t)p;
		} else if (strcasecmp(key, "peer") == 0) {
			parse_host_port(val, cfg->default_peer_host, sizeof cfg->default_peer_host,
					&cfg->default_peer_port);
		} else if (strcasecmp(key, "book") == 0) {
			if (cfg->phonebook_count < MODEM_PHONEBOOK_MAX) {
				char *eq2 = strchr(val, '=');
				if (eq2) {
					*eq2 = '\0';
					char *num = trim(val);
					char *target = trim(eq2 + 1);
					modem_phonebook_entry_t *e = &cfg->phonebook[cfg->phonebook_count];
					if (*num && parse_host_port(target, e->host, sizeof e->host, &e->port)) {
						snprintf(e->number, sizeof e->number, "%s", num);
						cfg->phonebook_count++;
					}
				}
			}
		}
	}
}

bool mac030_wifi_cfg_load(mac030_wifi_cfg_t *cfg, const char *path)
{
	memset(cfg, 0, sizeof *cfg);
	snprintf(cfg->hostname, sizeof cfg->hostname, "mac-iipi");
	void *f = mf_open(path, false, NULL);
	if (!f)
		return false;
	/* On the heap: core 1's whole stack is 4KB */
	enum { MAX_TEXT = 1024 };
	char *buf = malloc(MAX_TEXT);
	if (buf) {
		size_t n = mf_read(f, buf, 0, MAX_TEXT - 1);
		buf[n] = '\0';
		mac030_wifi_cfg_parse(cfg, buf, n);
		free(buf);
	}
	mf_close(f);
	return buf != NULL;
}

void mac030_wifi_cfg_apply_modem(const mac030_wifi_cfg_t *cfg, mac030_modem_t *m)
{
	if (cfg->default_peer_host[0])
		mac030_modem_set_default_peer(m, cfg->default_peer_host, cfg->default_peer_port);
	for (size_t i = 0; i < cfg->phonebook_count; i++) {
		mac030_modem_add_phonebook(m, cfg->phonebook[i].number,
					   cfg->phonebook[i].host, cfg->phonebook[i].port);
	}
	if (cfg->listen_port)
		(void)mac030_modem_listen(m, cfg->listen_port);
}
