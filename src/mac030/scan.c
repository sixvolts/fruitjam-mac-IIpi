/* See scan.h.  mac030_scan_line runs for every visible line at 60Hz on the
 * board, so it lives in SRAM there. */
#include "scan.h"

mac030_scan_t mac030_scan;

void mac030_palette_rgb565(uint16_t lut[256], const uint8_t *rgb, int num)
{
	if (num > 256)
		num = 256;
	for (int i = 0; i < num; i++, rgb += 3)
		lut[i] = (uint16_t)((rgb[0] >> 3) << 11 | (rgb[1] >> 2) << 5 | rgb[2] >> 3);
}

void MAC030_FAST(mac030_scan_line)(uint16_t *dst, const uint8_t *src, uint32_t depth, const uint16_t *lut)
{
	uint32_t *d = (uint32_t *)dst;
	if (depth == 8) {
		const uint32_t *s = (const uint32_t *)src;
		for (int i = 0; i < MAC030_SCAN_W / 4; i++) {
			uint32_t w = *s++;	/* little-endian: byte 0 is leftmost */
			*d++ = lut[w & 0xff] | (uint32_t)lut[(w >> 8) & 0xff] << 16;
			*d++ = lut[(w >> 16) & 0xff] | (uint32_t)lut[w >> 24] << 16;
		}
	} else if (depth == 4) {
		for (int i = 0; i < MAC030_SCAN_W / 2; i++) {
			uint32_t b = *src++;	/* high nibble is leftmost */
			*d++ = lut[b >> 4] | (uint32_t)lut[b & 15] << 16;
		}
	} else {
		uint32_t c0 = lut[0], c1 = lut[1];
		for (int i = 0; i < MAC030_SCAN_W / 8; i++) {
			uint32_t b = *src++;
			for (int k = 0; k < 4; k++, b <<= 2)
				*d++ = (b & 0x80 ? c1 : c0) | (b & 0x40 ? c1 : c0) << 16;
		}
	}
}

int32_t MAC030_FAST(mac030_scan_next)(int32_t want, int32_t pos, int32_t ring)
{
	if (want < pos)
		return pos;
	if (want < pos + ring - 1)
		return want;
	return -1;
}
