/* RP2350 SPI1 master transport for the Fruit Jam ESP32-C6 Tailscale bridge.
 *
 * Fruit Jam wiring (verified against Adafruit Fruit Jam Eagle schematic):
 *   RP2350 GPIO 28 (SPI1_RX / MISO)  <- IC1 buffer <- ESP32-C6 IO6
 *   RP2350 GPIO 30 (SPI1_SCK)        -> ESP32-C6 IO22
 *   RP2350 GPIO 31 (SPI1_TX / MOSI)  -> ESP32-C6 IO21
 *   RP2350 GPIO 46 (ESP_CS)          -> ESP32-C6 IO7 & IC1 !OE
 *   RP2350 GPIO 3  (ESP_BUSY/READY)  <- ESP32-C6 IO18 (HIGH = slave DMA ready)
 */
#include "esp_spi.h"
#include "esp_proto.h"

#include <stdio.h>
#include <string.h>
#include "pico/stdlib.h"
#include "hardware/gpio.h"
#include "hardware/spi.h"
#include "hardware/timer.h"

#ifdef ADAFRUIT_FRUIT_JAM_WIFI_CS_PIN

#define ESP_SPI_INST    spi1
#define ESP_SPI_BAUD    8000000u	/* 8 MHz -> 160 us per 160-byte frame */
#define ESP_RX_Q_SIZE   512u		/* power of two */
#define ESP_RX_Q_MASK   (ESP_RX_Q_SIZE - 1u)

static esp_frame_t tx_frame;
static esp_frame_t rx_frame;
static uint8_t rx_q[ESP_RX_Q_SIZE];
static uint16_t rx_q_head;
static uint16_t rx_q_tail;

static bool bridge_present;
static uint8_t seq_num;
static uint8_t last_flags;
static char last_status_str[ESP_MAX_PAYLOAD + 1];

static size_t q_count(void) { return (size_t)((rx_q_head - rx_q_tail) & ESP_RX_Q_MASK); }
static size_t q_space(void) { return (size_t)(ESP_RX_Q_SIZE - 1u) - q_count(); }

static void q_push(const uint8_t *data, size_t len)
{
	for (size_t i = 0; i < len && q_space() > 0; i++) {
		rx_q[rx_q_head & ESP_RX_Q_MASK] = data[i];
		rx_q_head = (uint16_t)((rx_q_head + 1u) & ESP_RX_Q_MASK);
	}
}

static size_t q_pop(uint8_t *dst, size_t max_len)
{
	size_t n = q_count();
	if (n > max_len)
		n = max_len;
	for (size_t i = 0; i < n; i++) {
		dst[i] = rx_q[rx_q_tail & ESP_RX_Q_MASK];
		rx_q_tail = (uint16_t)((rx_q_tail + 1u) & ESP_RX_Q_MASK);
	}
	return n;
}

static bool wait_ready(uint32_t timeout_us)
{
	if (gpio_get(ADAFRUIT_FRUIT_JAM_WIFI_ACK_PIN))
		return true;
	if (timeout_us == 0)
		return false;
	uint32_t t0 = time_us_32();
	while ((uint32_t)(time_us_32() - t0) < timeout_us) {
		if (gpio_get(ADAFRUIT_FRUIT_JAM_WIFI_ACK_PIN))
			return true;
	}
	return false;
}

static bool xfer_frame(uint8_t cmd, uint16_t arg, const void *payload, uint16_t len, uint32_t wait_us)
{
	if (!wait_ready(wait_us))
		return false;

	memset(&tx_frame, 0, sizeof tx_frame);
	if (len > ESP_MAX_PAYLOAD)
		len = ESP_MAX_PAYLOAD;
	if (payload && len > 0)
		memcpy(tx_frame.payload, payload, len);
	esp_frame_seal(&tx_frame, ESP_MAGIC_M2S, ++seq_num, cmd, 0, arg, len);

	gpio_put(ADAFRUIT_FRUIT_JAM_WIFI_CS_PIN, false);
	busy_wait_us_32(2);
	spi_write_read_blocking(ESP_SPI_INST, (const uint8_t *)&tx_frame, (uint8_t *)&rx_frame, ESP_FRAME_SIZE);
	busy_wait_us_32(2);
	gpio_put(ADAFRUIT_FRUIT_JAM_WIFI_CS_PIN, true);

	if (!esp_frame_valid(&rx_frame, ESP_MAGIC_S2M))
		return false;

	last_flags = rx_frame.flags;
	if (rx_frame.cmd == ESP_CMD_STATUS && rx_frame.len > 0) {
		size_t n = rx_frame.len < ESP_MAX_PAYLOAD ? rx_frame.len : ESP_MAX_PAYLOAD;
		memcpy(last_status_str, rx_frame.payload, n);
		last_status_str[n] = '\0';
	} else if (rx_frame.cmd == ESP_CMD_DATA && rx_frame.len > 0) {
		q_push(rx_frame.payload, rx_frame.len);
	}
	return true;
}

bool esp_spi_init(void)
{
	bridge_present = false;
	rx_q_head = rx_q_tail = 0;
	last_flags = 0;
	last_status_str[0] = '\0';

	/* Configure SPI1 pins (GPIO 22 PERIPH_RESET was already released by DAC init) */
	spi_init(ESP_SPI_INST, ESP_SPI_BAUD);
	spi_set_format(ESP_SPI_INST, 8, SPI_CPOL_0, SPI_CPHA_0, SPI_MSB_FIRST);
	gpio_set_function(ADAFRUIT_FRUIT_JAM_WIFI_SCK_PIN, GPIO_FUNC_SPI);
	gpio_set_function(ADAFRUIT_FRUIT_JAM_WIFI_MOSI_PIN, GPIO_FUNC_SPI);
	gpio_set_function(ADAFRUIT_FRUIT_JAM_WIFI_MISO_PIN, GPIO_FUNC_SPI);

	gpio_init(ADAFRUIT_FRUIT_JAM_WIFI_CS_PIN);
	gpio_set_dir(ADAFRUIT_FRUIT_JAM_WIFI_CS_PIN, GPIO_OUT);
	gpio_put(ADAFRUIT_FRUIT_JAM_WIFI_CS_PIN, true);

	gpio_init(ADAFRUIT_FRUIT_JAM_WIFI_ACK_PIN);
	gpio_set_dir(ADAFRUIT_FRUIT_JAM_WIFI_ACK_PIN, GPIO_IN);
	gpio_pull_down(ADAFRUIT_FRUIT_JAM_WIFI_ACK_PIN);

	/* Give ESP32-C6 a moment to finish ROM boot if we just powered on, then PING */
	for (int attempt = 0; attempt < 5; attempt++) {
		if (xfer_frame(ESP_CMD_PING, 0, NULL, 0, 50000u)) {
			bridge_present = true;
			printf("mac030: ESP32-C6 Tailscale bridge detected (flags=0x%02x)\n", last_flags);
			return true;
		}
		sleep_ms(20);
	}
	printf("mac030: ESP32-C6 Tailscale bridge not detected (stock firmware or absent)\n");
	return false;
}

bool esp_spi_configure(const mac030_wifi_cfg_t *cfg)
{
	if (!bridge_present || !cfg)
		return false;

	if (cfg->has_wifi) {
		uint8_t buf[ESP_MAX_PAYLOAD];
		size_t slen = strlen(cfg->ssid);
		size_t plen = strlen(cfg->pass);
		if (slen + 1 + plen + 1 <= sizeof buf) {
			memcpy(buf, cfg->ssid, slen + 1);
			memcpy(buf + slen + 1, cfg->pass, plen + 1);
			(void)xfer_frame(ESP_CMD_CONFIG_WIFI, 0, buf, (uint16_t)(slen + 1 + plen + 1), 20000u);
		}
	}
	if (cfg->has_tailscale) {
		uint8_t buf[ESP_MAX_PAYLOAD];
		size_t klen = strlen(cfg->tailscale_key);
		size_t hlen = strlen(cfg->hostname);
		if (klen + 1 + hlen + 1 <= sizeof buf) {
			memcpy(buf, cfg->tailscale_key, klen + 1);
			memcpy(buf + klen + 1, cfg->hostname, hlen + 1);
			(void)xfer_frame(ESP_CMD_CONFIG_TS, 0, buf, (uint16_t)(klen + 1 + hlen + 1), 20000u);
		}
	}
	return true;
}

bool esp_spi_get_status(char *buf, size_t cap)
{
	if (!bridge_present || !buf || cap == 0)
		return false;
	(void)xfer_frame(ESP_CMD_STATUS, 0, NULL, 0, 5000u);
	(void)xfer_frame(ESP_CMD_NOP, 0, NULL, 0, 5000u);
	if (last_status_str[0] == '\0')
		return false;
	snprintf(buf, cap, "%s", last_status_str);
	return true;
}

bool mac030_modem_status_str(char *buf, size_t cap)
{
	return esp_spi_get_status(buf, cap);
}

/* ---- modem_transport_t callbacks ---- */

static int esp_tr_connect(void *ctx, const char *host, uint16_t port)
{
	(void)ctx;
	if (!bridge_present || !host)
		return -1;
	rx_q_head = rx_q_tail = 0;
	size_t hlen = strlen(host);
	if (hlen + 1 > ESP_MAX_PAYLOAD)
		return -1;
	if (!xfer_frame(ESP_CMD_CONNECT, port, host, (uint16_t)(hlen + 1), 10000u))
		return -1;
	return 1;	/* async connect in progress */
}

static int esp_tr_listen(void *ctx, uint16_t port)
{
	(void)ctx;
	if (!bridge_present)
		return -1;
	return xfer_frame(ESP_CMD_LISTEN, port, NULL, 0, 10000u) ? 0 : -1;
}

static int esp_tr_accept(void *ctx)
{
	(void)ctx;
	if (!bridge_present)
		return 0;
	(void)xfer_frame(ESP_CMD_NOP, 0, NULL, 0, 0);
	if (!(last_flags & ESP_STAT_INCOMING))
		return 0;
	rx_q_head = rx_q_tail = 0;
	return xfer_frame(ESP_CMD_ACCEPT, 0, NULL, 0, 10000u) ? 1 : 0;
}

static void esp_tr_close(void *ctx)
{
	(void)ctx;
	if (!bridge_present)
		return;
	rx_q_head = rx_q_tail = 0;
	(void)xfer_frame(ESP_CMD_CLOSE, 0, NULL, 0, 10000u);
}

static void esp_tr_close_listen(void *ctx)
{
	(void)ctx;
	if (!bridge_present)
		return;
	(void)xfer_frame(ESP_CMD_CLOSE_LISTEN, 0, NULL, 0, 10000u);
}

static int esp_tr_poll_state(void *ctx)
{
	(void)ctx;
	if (!bridge_present)
		return MODEM_TSTATE_CLOSED;
	(void)xfer_frame(ESP_CMD_NOP, 0, NULL, 0, 0);
	if (last_flags & ESP_STAT_CONNECTED)
		return MODEM_TSTATE_CONNECTED;
	if (last_flags & ESP_STAT_CONNECTING)
		return MODEM_TSTATE_CONNECTING;
	return MODEM_TSTATE_CLOSED;
}

static int esp_tr_read(void *ctx, uint8_t *buf, size_t max_len)
{
	(void)ctx;
	if (!bridge_present)
		return -1;
	if (q_count() == 0 && q_space() >= ESP_MAX_PAYLOAD)
		(void)xfer_frame(ESP_CMD_NOP, 0, NULL, 0, 0);
	size_t n = q_pop(buf, max_len);
	if (n > 0)
		return (int)n;
	if (!(last_flags & ESP_STAT_CONNECTED))
		return -1;
	return 0;
}

static int esp_tr_write(void *ctx, const uint8_t *buf, size_t len)
{
	(void)ctx;
	if (!bridge_present)
		return -1;
	if (last_flags & ESP_STAT_TX_FULL) {
		(void)xfer_frame(ESP_CMD_NOP, 0, NULL, 0, 0);
		if (last_flags & ESP_STAT_TX_FULL)
			return 0;
	}
	size_t chunk = len > ESP_MAX_PAYLOAD ? ESP_MAX_PAYLOAD : len;
	if (!xfer_frame(ESP_CMD_DATA, 0, buf, (uint16_t)chunk, 5000u))
		return 0;	/* retry next poll */
	if (!(last_flags & ESP_STAT_CONNECTED))
		return -1;
	return (int)chunk;
}

static const modem_transport_t esp_tr = {
	esp_tr_connect,
	esp_tr_listen,
	esp_tr_accept,
	esp_tr_close,
	esp_tr_close_listen,
	esp_tr_poll_state,
	esp_tr_read,
	esp_tr_write,
};

const modem_transport_t *esp_spi_transport(void)
{
	return &esp_tr;
}

#else

bool esp_spi_init(void) { return false; }
bool esp_spi_configure(const mac030_wifi_cfg_t *cfg) { (void)cfg; return false; }
const modem_transport_t *esp_spi_transport(void) { return NULL; }
bool esp_spi_get_status(char *buf, size_t cap) { (void)buf; (void)cap; return false; }

#endif
