/* Unit tests for Warcraft II (CODE 19) native blit and fog routines. */
#include <stdint.h>
#include <stdlib.h>
#include <string.h>
#include "check.h"
#include "memmap.h"
#include "wc2_blit.h"

static uint8_t ram[0x100000], rom[0x1000], scratch[MEMMAP_SCRATCH_SIZE], fb[MEMMAP_FB_SIZE];

static void init_mem(void)
{
	memmap_t m = { ram, rom, scratch, fb, sizeof ram, sizeof rom };
	memmap_init(&m);
	for (uint32_t i = 0; i < sizeof ram; i++)
		ram[i] = (uint8_t)((i * 31u + 7u) ^ (i >> 8));
	for (uint32_t i = 0; i < sizeof fb; i++)
		fb[i] = (uint8_t)((i * 17u + 3u) & 0xffu);
}

static void test_rect_and_masked_copy(void)
{
	init_mem();
	uint32_t src = 0x10000u, dst = 0x20000u;
	for (int y = 0; y < 8; y++)
		for (int x = 0; x < 17; x++)
			ram[src + y * 24 + x] = (uint8_t)((x + y) % 5 == 0 ? 0 : (y * 17 + x + 1));

	CHECK(wc2_rect_copy(src, dst, 17, 8, 7, 15) == 1);
	for (int y = 0; y < 8; y++)
		CHECK(memcmp(ram + dst + y * 32, ram + src + y * 24, 17) == 0);

	uint8_t fb_before[MEMMAP_FB_SIZE];
	memcpy(fb_before, fb, sizeof fb);
	CHECK(wc2_masked_copy(src, MEMMAP_FB_MAC + 100, 17, 8, 7, 640 - 17) == 1);
	for (int y = 0; y < 8; y++) {
		for (int x = 0; x < 17; x++) {
			uint8_t s = ram[src + y * 24 + x];
			uint8_t want = s ? s : fb_before[100 + y * 640 + x];
			CHECK(fb[100 + y * 640 + x] == want);
		}
	}

	CHECK(wc2_rect_copy(0x10000u, 0x10010u, 32, 4, 0, 0) == 0);
	CHECK(wc2_masked_copy(0x10000u, 0x10010u, 32, 4, 0, 0) == 0);
}

static void test_viewport_copy(void)
{
	init_mem();
	const uint32_t ring_base = 0x40000u;
	const uint32_t dst = 0x90000u;
	uint32_t src_off = 0x3fb00u;
	uint32_t w = 0x1c0u;
	uint16_t h = 6;
	CHECK(wc2_viewport_copy(src_off, ring_base + src_off, dst, w, h) == 1);
	for (uint32_t r = 0; r < h; r++) {
		uint32_t row_off = (src_off + r * 0x200u) & 0x3ffffu;
		for (uint32_t x = 0; x < w; x++) {
			uint8_t want = ram[ring_base + ((row_off + x) & 0x3ffffu)];
			CHECK(ram[dst + r * 640u + x] == want);
		}
	}
	CHECK(wc2_viewport_copy(0, ring_base, dst, 10, 4) == 0);
	CHECK(wc2_viewport_copy(0, ring_base, sizeof ram - 10, 448, 4) == 0);
	/* Regression: w > 0x200 (ring row stride) or src_off == ring_sz must reject cleanly */
	CHECK(wc2_viewport_copy(0x3fd90u, ring_base + 0x3fd90u, dst, 640, 4) == 0);
	CHECK(wc2_viewport_copy(0x40000u, ring_base + 0x40000u, dst, 448, 4) == 0);
}

static void test_tiles_and_fog(void)
{
	init_mem();
	uint32_t dst = 0x10000u;
	CHECK(wc2_black_tile(dst) == 1);
	for (int y = 0; y < 32; y++)
		for (int x = 0; x < 32; x++)
			CHECK(ram[dst + y * 640 + x] == 0xffu);

	uint8_t before[32 * 640];
	dst = 0x20000u;
	memcpy(before, ram + dst, sizeof before);
	CHECK(wc2_fog_tile(dst) == 1);
	for (int y = 0; y < 32; y++) {
		for (int x = 0; x < 32; x++) {
			uint8_t want = ((x ^ y) & 1) == 0 ? 0xffu : before[y * 640 + x];
			CHECK(ram[dst + y * 640 + x] == want);
		}
	}

	uint32_t tiles = 0x30000u;
	uint32_t t1 = tiles + 1024u;
	for (int y = 0; y < 32; y++)
		for (int x = 0; x < 32; x++)
			ram[t1 + y * 32 + x] = (uint8_t)((x == y) ? 0 : (x + y + 1));

	dst = 0x50000u;
	memcpy(before, ram + dst, sizeof before);
	CHECK(wc2_masked_tile(tiles, 4, dst) == 1);
	for (int y = 0; y < 32; y++)
		for (int x = 0; x < 32; x++) {
			uint8_t s = ram[t1 + y * 32 + x];
			CHECK(ram[dst + y * 640 + x] == (s ? s : before[y * 640 + x]));
		}

	dst = 0x60000u;
	memcpy(before, ram + dst, sizeof before);
	CHECK(wc2_masked_tile(tiles, 4 | 2, dst) == 1);
	for (int y = 0; y < 32; y++)
		for (int x = 0; x < 32; x++) {
			uint8_t s = ram[t1 + y * 32 + (31 - x)];
			CHECK(ram[dst + y * 640 + x] == (s ? s : before[y * 640 + x]));
		}

	CHECK(wc2_masked_tile(tiles, 4 | 1, dst) == 0);
	CHECK(wc2_masked_tile(tiles, 4 | 3, dst) == 0);
	CHECK(wc2_masked_tile(tiles, 0, dst) == 1);
}

int main(void)
{
	test_rect_and_masked_copy();
	test_viewport_copy();
	test_tiles_and_fog();
	return CHECK_DONE("wc2_blit_test");
}
