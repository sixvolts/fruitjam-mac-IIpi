/* Scan conversion for the 030 machine's 640-pixel lines: the Mac's palette
 * as RGB565, one line of 1-bit or 8-bit pixels to RGB565, and the rule for
 * when a line of the scan-out ring may be filled.  Portable: host-tested,
 * and used by mac030-host's screenshots and the board's HSTX scan-out. */
#ifndef MAC030_SCAN_H
#define MAC030_SCAN_H
#include <stdint.h>
#ifdef __cplusplus
extern "C" {
#endif

#define MAC030_SCAN_W 640
#define MAC030_SCAN_RING 16

typedef struct {
	volatile uint32_t depth;	/* 1, 4 or 8 */
	volatile uint32_t row_bytes;
	uint16_t lut[256];		/* RGB565 per Mac pixel value */
} mac030_scan_t;
extern mac030_scan_t mac030_scan;

/* Convert num RGB triples into lut[0..num-1]; later entries unchanged. */
void mac030_palette_rgb565(uint16_t lut[256], const uint8_t *rgb, int num);
/* 640 pixels from src (depth 1: MSB leftmost; depth 4: high nibble
 * leftmost; depth 8: one byte each).
 * src must be 4-byte aligned for depth 8. */
void mac030_scan_line(uint16_t *dst, const uint8_t *src, uint32_t depth, const uint16_t *lut);
/* Absolute line numbers: want if pos <= want < pos + ring - 1; pos if
 * want < pos (late: the caller counts it); otherwise -1 (wait). */
int32_t mac030_scan_next(int32_t want, int32_t pos, int32_t ring);

#ifdef __cplusplus
}
#endif
#endif
