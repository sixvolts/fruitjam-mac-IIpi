#pragma once
#include <stddef.h>
#include <stdint.h>
int spi_write_read_blocking(void *spi, const uint8_t *tx, uint8_t *rx, size_t n);
