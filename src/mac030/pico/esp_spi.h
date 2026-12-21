/* RP2350 SPI1 master transport talking to the Fruit Jam's ESP32-C6 Tailscale
 * bridge firmware (esp32/).  Runs strictly on Core 1 so Core 0's HSTX video
 * and PIO-USB timings are unaffected. */
#ifndef MAC030_ESP_SPI_H
#define MAC030_ESP_SPI_H

#include <stdbool.h>
#include "modem.h"
#include "wifi_cfg.h"

#ifdef __cplusplus
extern "C" {
#endif

/* Initialize SPI1 and probe the ESP32-C6 bridge firmware.  Safe to call after
 * fruitjam_dac_init() (never toggles shared PERIPH_RESET GPIO 22).
 * Returns true if the Tailscale bridge firmware responded to PING. */
bool esp_spi_init(void);

/* Push Wi-Fi & Tailscale credentials from mac030/wifi.txt to the ESP32-C6. */
bool esp_spi_configure(const mac030_wifi_cfg_t *cfg);

/* Returns the modem_transport_t vtable (attach via mac030_modem_set_transport). */
const modem_transport_t *esp_spi_transport(void);

/* Query human-readable status string (Wi-Fi/Tailscale IP) into buf. */
bool esp_spi_get_status(char *buf, size_t cap);

#ifdef __cplusplus
}
#endif

#endif
