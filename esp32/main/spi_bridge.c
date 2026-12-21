/* SPI2 slave transport on the Adafruit Fruit Jam ESP32-C6 co-processor.
 *
 * Verified Fruit Jam schematic pins (U9 = ESP32-C6-MINI):
 *   SCK   = GPIO 22  (RP2350 GPIO 30)
 *   MOSI  = GPIO 21  (RP2350 GPIO 31)
 *   MISO  = GPIO 6   (RP2350 GPIO 28 via IC1 tri-state buffer)
 *   CS    = GPIO 7   (RP2350 GPIO 46)
 *   READY = GPIO 18  (RP2350 GPIO 3; HIGH when slave DMA is armed)
 */
#include "net_bridge.h"
#include "esp_proto.h"

#include <string.h>
#include "freertos/FreeRTOS.h"
#include "freertos/task.h"
#include "driver/gpio.h"
#include "driver/spi_slave.h"
#include "esp_heap_caps.h"
#include "esp_log.h"

static const char *TAG = "spi_bridge";

#define PIN_SPI_SCK   GPIO_NUM_22
#define PIN_SPI_MOSI  GPIO_NUM_21
#define PIN_SPI_MISO  GPIO_NUM_6
#define PIN_SPI_CS    GPIO_NUM_7
#define PIN_SPI_READY GPIO_NUM_18

static void IRAM_ATTR post_setup_cb(spi_slave_transaction_t *t)
{
	(void)t;
	gpio_set_level(PIN_SPI_READY, 1);
}

static void IRAM_ATTR post_trans_cb(spi_slave_transaction_t *t)
{
	(void)t;
	gpio_set_level(PIN_SPI_READY, 0);
}

static void spi_slave_task(void *arg)
{
	(void)arg;

	/* DMA-capable 4-byte aligned 160-byte frame buffers */
	esp_frame_t *tx_buf = heap_caps_calloc(1, ESP_FRAME_SIZE, MALLOC_CAP_DMA);
	esp_frame_t *rx_buf = heap_caps_calloc(1, ESP_FRAME_SIZE, MALLOC_CAP_DMA);
	assert(tx_buf && rx_buf);

	uint8_t next_cmd = ESP_CMD_NOP;
	uint8_t reply_seq = 0;
	bool send_status_next = false;

	for (;;) {
		/* Prepare response frame to shift out during the next master transaction */
		memset(tx_buf, 0, ESP_FRAME_SIZE);
		uint16_t plen = 0;
		uint8_t flags = net_bridge_flags();
		if (send_status_next) {
			send_status_next = false;
			next_cmd = ESP_CMD_STATUS;
			plen = (uint16_t)net_bridge_format_status((char *)tx_buf->payload, ESP_MAX_PAYLOAD);
		} else {
			size_t got = net_bridge_rx_pop(tx_buf->payload, ESP_MAX_PAYLOAD);
			if (got > 0) {
				next_cmd = ESP_CMD_DATA;
				plen = (uint16_t)got;
			} else {
				next_cmd = ESP_CMD_NOP;
			}
		}
		esp_frame_seal(tx_buf, ESP_MAGIC_S2M, reply_seq, next_cmd, flags, 0, plen);

		memset(rx_buf, 0, ESP_FRAME_SIZE);
		spi_slave_transaction_t trans;
		memset(&trans, 0, sizeof trans);
		trans.length = ESP_FRAME_SIZE * 8u;
		trans.tx_buffer = tx_buf;
		trans.rx_buffer = rx_buf;

		esp_err_t err = spi_slave_transmit(SPI2_HOST, &trans, portMAX_DELAY);
		if (err != ESP_OK)
			continue;

		if (!esp_frame_valid(rx_buf, ESP_MAGIC_M2S))
			continue;

		reply_seq = rx_buf->seq;
		switch (rx_buf->cmd) {
		case ESP_CMD_NOP:
		case ESP_CMD_PING:
			break;

		case ESP_CMD_CONFIG_WIFI: {
			/* payload: "ssid\0pass\0" */
			const char *ssid = (const char *)rx_buf->payload;
			size_t slen = strnlen(ssid, rx_buf->len);
			const char *pass = (slen + 1 < rx_buf->len) ? (ssid + slen + 1) : "";
			net_bridge_set_wifi(ssid, pass);
			break;
		}
		case ESP_CMD_CONFIG_TS: {
			/* payload: "auth_key\0hostname\0" */
			const char *key = (const char *)rx_buf->payload;
			size_t klen = strnlen(key, rx_buf->len);
			const char *host = (klen + 1 < rx_buf->len) ? (key + klen + 1) : "mac-iipi";
			net_bridge_set_tailscale(key, host);
			break;
		}
		case ESP_CMD_CONNECT: {
			char host[64];
			size_t n = rx_buf->len < sizeof host - 1 ? rx_buf->len : sizeof host - 1;
			memcpy(host, rx_buf->payload, n);
			host[n] = '\0';
			net_bridge_connect(host, rx_buf->arg);
			break;
		}
		case ESP_CMD_LISTEN:
			net_bridge_listen(rx_buf->arg);
			break;
		case ESP_CMD_ACCEPT:
			net_bridge_accept();
			break;
		case ESP_CMD_CLOSE:
			net_bridge_close();
			break;
		case ESP_CMD_CLOSE_LISTEN:
			net_bridge_close_listen();
			break;
		case ESP_CMD_DATA:
			if (rx_buf->len > 0)
				(void)net_bridge_tx_push(rx_buf->payload, rx_buf->len);
			break;
		case ESP_CMD_STATUS:
			send_status_next = true;
			break;
		default:
			break;
		}
	}
}

void spi_bridge_start(void)
{
	gpio_config_t rdy = {
		.pin_bit_mask = 1ull << PIN_SPI_READY,
		.mode = GPIO_MODE_OUTPUT,
		.pull_up_en = GPIO_PULLUP_DISABLE,
		.pull_down_en = GPIO_PULLDOWN_DISABLE,
		.intr_type = GPIO_INTR_DISABLE,
	};
	ESP_ERROR_CHECK(gpio_config(&rdy));
	gpio_set_level(PIN_SPI_READY, 0);

	spi_bus_config_t buscfg = {
		.mosi_io_num = PIN_SPI_MOSI,
		.miso_io_num = PIN_SPI_MISO,
		.sclk_io_num = PIN_SPI_SCK,
		.quadwp_io_num = -1,
		.quadhd_io_num = -1,
		.max_transfer_sz = ESP_FRAME_SIZE,
	};
	spi_slave_interface_config_t slvcfg = {
		.spics_io_num = PIN_SPI_CS,
		.flags = 0,
		.queue_size = 1,
		.mode = 0,
		.post_setup_cb = post_setup_cb,
		.post_trans_cb = post_trans_cb,
	};
	gpio_set_pull_mode(PIN_SPI_MOSI, GPIO_PULLUP_ONLY);
	gpio_set_pull_mode(PIN_SPI_SCK, GPIO_PULLUP_ONLY);
	gpio_set_pull_mode(PIN_SPI_CS, GPIO_PULLUP_ONLY);

	ESP_ERROR_CHECK(spi_slave_initialize(SPI2_HOST, &buscfg, &slvcfg, SPI_DMA_CH_AUTO));
	ESP_LOGI(TAG, "SPI2 slave ready (SCK=%d MOSI=%d MISO=%d CS=%d RDY=%d)",
		 PIN_SPI_SCK, PIN_SPI_MOSI, PIN_SPI_MISO, PIN_SPI_CS, PIN_SPI_READY);

	xTaskCreate(spi_slave_task, "spi_bridge", 4096, NULL, 10, NULL);
}
