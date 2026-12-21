/* Shared SPI1 framing protocol between RP2350 (master) and ESP32-C6 (slave).
 *
 * Every SPI1 transaction is a fixed-length 160-byte full-duplex frame:
 *   Master -> Slave: esp_frame_t with magic = ESP_MAGIC_M2S (0xA5)
 *   Slave  -> Master: esp_frame_t with magic = ESP_MAGIC_S2M (0x5A)
 *
 * Handshake:
 *   ESP32-C6 drives READY/BUSY (ESP IO18 -> RP2350 GPIO 3) HIGH when its SPI
 *   slave DMA buffer is armed for the next 160-byte transaction, and LOW while
 *   processing the completed frame and preparing the next response. */
#ifndef MAC030_ESP_PROTO_H
#define MAC030_ESP_PROTO_H

#include <stddef.h>
#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

#define ESP_PROTO_VERSION    1u
#define ESP_MAGIC_M2S        0xA5u
#define ESP_MAGIC_S2M        0x5Au
#define ESP_FRAME_SIZE       160u
#define ESP_FRAME_HEADER     10u
#define ESP_FRAME_TRAILER    2u
#define ESP_MAX_PAYLOAD      (ESP_FRAME_SIZE - ESP_FRAME_HEADER - ESP_FRAME_TRAILER) /* 148 */

/* Master -> Slave commands */
enum {
	ESP_CMD_NOP          = 0x00,	/* Poll status & pull RX data */
	ESP_CMD_PING         = 0x01,	/* Probe bridge presence / version */
	ESP_CMD_CONFIG_WIFI  = 0x02,	/* payload: "ssid\0pass\0" */
	ESP_CMD_CONFIG_TS    = 0x03,	/* payload: "auth_key\0hostname\0" */
	ESP_CMD_CONNECT      = 0x04,	/* arg = port; payload = host (NUL-term) */
	ESP_CMD_LISTEN       = 0x05,	/* arg = port (0 = stop) */
	ESP_CMD_ACCEPT       = 0x06,	/* Accept pending incoming call */
	ESP_CMD_CLOSE        = 0x07,	/* Close active data socket */
	ESP_CMD_CLOSE_LISTEN = 0x08,	/* Close listener socket */
	ESP_CMD_DATA         = 0x09,	/* Send payload[0..len-1] to active socket */
	ESP_CMD_STATUS       = 0x0A,	/* Request human-readable status in next reply */
};

/* Slave -> Master status bits (in frame.flags) */
enum {
	ESP_STAT_WIFI_UP     = (1u << 0),
	ESP_STAT_TS_UP       = (1u << 1),
	ESP_STAT_CONNECTING  = (1u << 2),
	ESP_STAT_CONNECTED   = (1u << 3),
	ESP_STAT_LISTENING   = (1u << 4),
	ESP_STAT_INCOMING    = (1u << 5),
	ESP_STAT_RX_MORE     = (1u << 6),	/* More RX bytes queued on ESP32 */
	ESP_STAT_TX_FULL     = (1u << 7),	/* ESP32 TX queue full; master should retry */
};

/* Packed 160-byte wire frame (little-endian multi-byte fields). */
typedef struct __attribute__((packed)) {
	uint8_t  magic;			/* 0: ESP_MAGIC_M2S or ESP_MAGIC_S2M */
	uint8_t  version;		/* 1: ESP_PROTO_VERSION */
	uint8_t  seq;			/* 2: rolling sequence number */
	uint8_t  cmd;			/* 3: master cmd (or slave echoed cmd) */
	uint8_t  flags;			/* 4: slave ESP_STAT_* bits (0 from master) */
	uint8_t  reserved;		/* 5: 0 (or slave error code) */
	uint16_t arg;			/* 6: port number or aux argument */
	uint16_t len;			/* 8: valid payload bytes (0..ESP_MAX_PAYLOAD) */
	uint8_t  payload[ESP_MAX_PAYLOAD]; /* 10..157 */
	uint16_t crc16;			/* 158..159: CRC-16/CCITT-FALSE over bytes 0..157 */
} esp_frame_t;

typedef char esp_frame_size_check[(sizeof(esp_frame_t) == ESP_FRAME_SIZE) ? 1 : -1];

static inline uint16_t esp_crc16(const uint8_t *data, size_t len)
{
	uint16_t crc = 0xFFFFu;
	for (size_t i = 0; i < len; i++) {
		crc ^= (uint16_t)data[i] << 8;
		for (int b = 0; b < 8; b++) {
			if (crc & 0x8000u)
				crc = (uint16_t)((crc << 1) ^ 0x1021u);
			else
				crc <<= 1;
		}
	}
	return crc;
}

static inline void esp_frame_seal(esp_frame_t *f, uint8_t magic, uint8_t seq,
				  uint8_t cmd, uint8_t flags, uint16_t arg, uint16_t len)
{
	if (len > ESP_MAX_PAYLOAD)
		len = ESP_MAX_PAYLOAD;
	f->magic = magic;
	f->version = ESP_PROTO_VERSION;
	f->seq = seq;
	f->cmd = cmd;
	f->flags = flags;
	f->reserved = 0;
	f->arg = arg;
	f->len = len;
	f->crc16 = esp_crc16((const uint8_t *)f, ESP_FRAME_SIZE - ESP_FRAME_TRAILER);
}

static inline int esp_frame_valid(const esp_frame_t *f, uint8_t expect_magic)
{
	if (f->magic != expect_magic || f->version != ESP_PROTO_VERSION || f->len > ESP_MAX_PAYLOAD)
		return 0;
	uint16_t calc = esp_crc16((const uint8_t *)f, ESP_FRAME_SIZE - ESP_FRAME_TRAILER);
	return calc == f->crc16;
}

#ifdef __cplusplus
}
#endif

#endif
