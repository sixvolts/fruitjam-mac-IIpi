/* The 030 machine's scan conversion: Mac palette to RGB565, one line of
 * 1-, 4- or 8-bit pixels to RGB565, and when a ring line may be filled. */
#include <string.h>
#include "scan.h"
#include "check.h"

int main(void)
{
	uint16_t lut[256] = {0};
	uint8_t rgb[] = {255,255,255, 0,0,0, 255,0,0, 0,255,0, 0,0,255, 0x84,0x82,0x08};
	mac030_palette_rgb565(lut, rgb, 6);
	CHECK(lut[0] == 0xFFFF && lut[1] == 0x0000 && lut[2] == 0xF800);
	CHECK(lut[3] == 0x07E0 && lut[4] == 0x001F && lut[5] == 0x8401);
	CHECK(lut[6] == 0);				/* untouched */

	/* 8-bit: every pixel through the table */
	for (int i = 0; i < 256; i++) lut[i] = (uint16_t)(i * 3 + 1);
	static uint8_t src[640] __attribute__((aligned(4)));
	static uint16_t dst[640] __attribute__((aligned(4)));
	for (int i = 0; i < 640; i++) src[i] = (uint8_t)(i * 7);
	mac030_scan_line(dst, src, 8, lut);
	int bad = 0;
	for (int i = 0; i < 640; i++) bad += dst[i] != lut[src[i]];
	CHECK(bad == 0);

	/* 1-bit: MSB first */
	memset(src, 0, 80); src[0] = 0x80; src[1] = 0x01; src[79] = 0xFF;
	mac030_scan_line(dst, src, 1, lut);
	CHECK(dst[0] == lut[1] && dst[1] == lut[0] && dst[7] == lut[0]);
	CHECK(dst[8] == lut[0] && dst[15] == lut[1]);
	CHECK(dst[632] == lut[1] && dst[639] == lut[1]);

	/* 4-bit: high nibble leftmost */
	for (int i = 0; i < 320; i++) src[i] = (uint8_t)(i * 11);
	mac030_scan_line(dst, src, 4, lut);
	bad = 0;
	for (int i = 0; i < 640; i++)
		bad += dst[i] != lut[i & 1 ? src[i / 2] & 15 : src[i / 2] >> 4];
	CHECK(bad == 0);
	CHECK(dst[0] == lut[0] && dst[2] == lut[0] && dst[3] == lut[0xB]);	/* bytes 0x00, 0x0B */

	/* ring rule */
	CHECK(mac030_scan_next(0, 0, 16) == 0);
	CHECK(mac030_scan_next(14, 0, 16) == 14);
	CHECK(mac030_scan_next(15, 0, 16) == -1);
	CHECK(mac030_scan_next(5, 10, 16) == 10);	/* late: skip ahead */
	CHECK(mac030_scan_next(480, 470, 16) == 480);	/* across a frame */
	return CHECK_DONE("scan_test");
}
