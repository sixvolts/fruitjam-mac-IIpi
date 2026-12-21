/* The part of the SD driver's interface that glue.c uses; the card itself is
 * the test's */
#pragma once
#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>
enum {
	SD_BLOCK_DEVICE_ERROR_NONE = 0,
	SD_BLOCK_DEVICE_ERROR_WOULD_BLOCK = 1 << 0,
	SD_BLOCK_DEVICE_ERROR_UNSUPPORTED = 1 << 1,
	SD_BLOCK_DEVICE_ERROR_PARAMETER = 1 << 2,
	SD_BLOCK_DEVICE_ERROR_NO_INIT = 1 << 3,
	SD_BLOCK_DEVICE_ERROR_NO_DEVICE = 1 << 4,
	SD_BLOCK_DEVICE_ERROR_WRITE_PROTECTED = 1 << 5,
	SD_BLOCK_DEVICE_ERROR_UNUSABLE = 1 << 6,
	SD_BLOCK_DEVICE_ERROR_NO_RESPONSE = 1 << 7,
	SD_BLOCK_DEVICE_ERROR_CRC = 1 << 8,
	SD_BLOCK_DEVICE_ERROR_ERASE = 1 << 9,
	SD_BLOCK_DEVICE_ERROR_WRITE = 1 << 10,
};
typedef struct sd_card_t sd_card_t;
struct sd_card_t {
	int m_Status;
	int (*init)(sd_card_t *);
	int (*read_blocks)(sd_card_t *, uint8_t *, uint64_t, uint32_t);
	int (*write_blocks)(sd_card_t *, const uint8_t *, uint64_t, uint32_t);
};
sd_card_t *sd_get_by_num(size_t num);
bool sd_init_driver(void);
bool sd_card_detect(sd_card_t *);
uint64_t sd_sectors(sd_card_t *);
