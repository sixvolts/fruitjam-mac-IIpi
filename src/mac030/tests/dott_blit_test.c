/* Day of the Tentacle's doubling copy (CODE 1 offset 0x1e02) done natively:
 * the result must match the 68k routine, modelled here step by step with
 * its alignment prefix, 4-pixel middle loop and suffix, and anything
 * outside the common case must be left to the 68k code. */
#include <stdlib.h>
#include <string.h>
#include "memmap.h"
#include "dott_blit.h"
#include "check.h"

static uint8_t *ram, *rom, *scratch, *fb;

static uint8_t *host(uint32_t a)
{
	return a >= MEMMAP_FB_MAC ? fb + (a - MEMMAP_FB_MAC) : ram + a;
}

/* The 68k routine, instruction group by instruction group */
static void model(const dott_blit_args *a)
{
	if (a->width == 0) return;
	int16_t d6 = (int16_t)((4 - (a->x & 3)) & 3);
	int16_t d3 = (int16_t)a->width;
	if (d3 < d6) d6 = d3;
	d3 -= d6;
	int16_t d5 = d3;
	d3 = (int16_t)((uint16_t)d3 >> 2);
	d5 -= d3 * 4;
	d3 -= 1;
	uint32_t a4 = a->src_rowbytes - a->width;
	uint32_t a3 = (a->rowbytes - a->width) * 2;
	uint32_t a0 = a->src;
	uint32_t a1 = a->dst + (uint32_t)((int32_t)(int16_t)(a->y * 2) * (int16_t)a->rowbytes) + a->x * 2;
	uint32_t a2 = a1 + a->rowbytes;
	if (a->height == 0) return;
	for (uint16_t row = 0; row < (uint16_t)a->height; row++) {
		int n = (d6 & 1) + (d6 & 2) + (d3 + 1) * 4 + (d5 & 2) + (d5 & 1);
		for (int i = 0; i < n; i++) {
			uint8_t b = *host(a0++);
			*host(a1++) = b; *host(a1++) = b;
			*host(a2++) = b; *host(a2++) = b;
		}
		a0 += a4; a1 += a3; a2 += a3;
	}
}

static void fill(uint8_t *p, size_t n, unsigned seed)
{
	for (size_t i = 0; i < n; i++) p[i] = (uint8_t)((i * 131 + seed * 17) >> 1);
}

static int same_after(const dott_blit_args *a, int want_native)
{
	static uint8_t ram_ref[1 << 20], fb_ref[MEMMAP_FB_SIZE];
	fill(ram, 1 << 20, a->width); fill(fb, MEMMAP_FB_SIZE, a->height);
	memcpy(ram_ref, ram, sizeof(ram_ref)); memcpy(fb_ref, fb, sizeof(fb_ref));
	int native = dott_blit_double(a);
	if (native != want_native) return 0;
	if (!native) return 1;
	uint8_t *r = ram, *f = fb;
	ram = ram_ref; fb = fb_ref;
	model(a);
	ram = r; fb = f;
	return !memcmp(ram, ram_ref, sizeof(ram_ref)) && !memcmp(fb, fb_ref, sizeof(fb_ref));
}

int main(void)
{
	const uint32_t ram_size = 8u << 20, rom_size = 512u << 10;
	ram = calloc(1, ram_size); rom = calloc(1, rom_size);
	scratch = calloc(1, MEMMAP_SCRATCH_SIZE); fb = calloc(1, MEMMAP_FB_SIZE);
	memmap_t m = { ram, rom, scratch, fb, ram_size, rom_size };
	memmap_init(&m);

	/* Full 320x200 game view to the screen, doubled to 640x400 at y=40 */
	dott_blit_args full = { MEMMAP_FB_MAC, 640, 0x10000, 320, 200, 320, 0, 20 };
	CHECK(same_after(&full, 1));

	/* Every alignment and the small widths that use only prefix/suffix */
	int bad = 0;
	for (uint32_t x = 0; x < 8; x++)
		for (uint32_t w = 1; w <= 13; w++) {
			dott_blit_args a = { MEMMAP_FB_MAC, 640, 0x20003, w, 3, 320, x, 5 };
			bad += !same_after(&a, 1);
		}
	CHECK(bad == 0);

	/* Into RAM (an offscreen buffer), with a source pitch wider than w */
	dott_blit_args ram_dst = { 0x40000, 704, 0x10001, 37, 9, 333, 3, 2 };
	CHECK(same_after(&ram_dst, 1));

	/* Nothing to do */
	dott_blit_args empty = full; empty.width = 0;
	CHECK(same_after(&empty, 1));
	empty = full; empty.height = 0;
	CHECK(same_after(&empty, 1));

	/* Left to the 68k code */
	dott_blit_args a = full; a.dst = ram_size;			/* the ROM */
	CHECK(same_after(&a, 0));
	a = full; a.y = 250;					/* past the frame buffer */
	CHECK(same_after(&a, 0));
	a = full; a.src = ram_size - 1000;			/* source runs off RAM */
	CHECK(same_after(&a, 0));
	a = full; a.width = 0x8000;				/* word-sized loop counts */
	CHECK(same_after(&a, 0));
	a = full; a.height = 0x10000;
	CHECK(same_after(&a, 0));
	a = full; a.y = 0x4000;					/* muls.w overflow */
	CHECK(same_after(&a, 0));
	a = full; a.rowbytes = 639;				/* doubled rows overlap */
	CHECK(same_after(&a, 0));
	a = ram_dst; a.src = 0x40000 + 704 * 4;			/* overlap */
	CHECK(same_after(&a, 0));
	return CHECK_DONE("dott_blit_test");
}
