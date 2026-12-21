/* Network & Tailscale (TailTiny) bridge manager for the Fruit Jam ESP32-C6. */
#pragma once

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

void net_bridge_init(void);

void net_bridge_set_wifi(const char *ssid, const char *pass);
void net_bridge_set_tailscale(const char *auth_key, const char *hostname);

void net_bridge_connect(const char *host, uint16_t port);
void net_bridge_listen(uint16_t port);
void net_bridge_accept(void);
void net_bridge_close(void);
void net_bridge_close_listen(void);

/* Status bits matching ESP_STAT_* in esp_proto.h */
uint8_t net_bridge_flags(void);

/* Human-readable status summary for AT+STATUS */
size_t net_bridge_format_status(char *buf, size_t cap);

/* Non-blocking ring buffer access for spi_bridge */
size_t net_bridge_tx_push(const uint8_t *data, size_t len);
size_t net_bridge_rx_pop(uint8_t *dst, size_t max_len);
