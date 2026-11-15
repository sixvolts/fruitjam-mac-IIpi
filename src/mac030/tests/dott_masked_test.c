/* Day of the Tentacle's masked copy (CODE 1 offset 0xea3e) done natively:
 * the result must match the 68k routine, modelled here step by step with
 * its word arithmetic and clipping, and anything outside the common case
 * must be left to the 68k code. */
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
static uint32_t rd32(uint32_t a) { uint8_t *p = host(a); return (uint32_t)p[0] << 24 | p[1] << 16 | p[2] << 8 | p[3]; }
static int16_t rd16(uint32_t a) { uint8_t *p = host(a); return (int16_t)(p[0] << 8 | p[1]); }
static void wr32(uint32_t a, uint32_t v) { uint8_t *p = host(a); p[0] = v >> 24; p[1] = v >> 16; p[2] = v >> 8; p[3] = v; }
static void wr16(uint32_t a, int v) { uint8_t *p = host(a); p[0] = (uint8_t)(v >> 8); p[1] = (uint8_t)v; }

/* A bitmap is {base.l, width.w, height.w}; a clip rect {left, top, width, height} */
static void bitmap(uint32_t at, uint32_t base, int w, int h) { wr32(at, base); wr16(at + 4, w); wr16(at + 6, h); }
static void rect(uint32_t at, int l, int t, int w, int h) { wr16(at, l); wr16(at + 2, t); wr16(at + 4, w); wr16(at + 6, h); }

/* The 68k routine, instruction group by instruction group */
static void model(const dott_masked_args *a)
{
	int16_t cl, ct, cw, ch;
	if (a->clip) {
		cl = rd16(a->clip); ct = rd16(a->clip + 2); cw = rd16(a->clip + 4); ch = rd16(a->clip + 6);
	} else {
		cl = 0; ct = 0; cw = rd16(a->dst_map + 4); ch = rd16(a->dst_map + 6);
	}
	int16_t sx = 0, sy = 0;
	int16_t w = rd16(a->src_map + 4), h = rd16(a->src_map + 6);
	int16_t x = a->x, y = a->y;
	int32_t d1 = (int32_t)cl - x;
	int16_t d2 = (int16_t)d1;
	if ((int16_t)d1 > 0) { sx += d2; w -= d2; x += d2; }
	d1 = (int32_t)ct - y; d2 = (int16_t)d1;
	if ((int16_t)d1 > 0) { sy += d2; h -= d2; y += d2; }
	int32_t right = (int32_t)cw + cl;
	if ((int32_t)w + x > right) w = (int16_t)(right - x);
	int32_t bottom = (int32_t)ch + ct;
	if ((int32_t)h + y > bottom) h = (int16_t)(bottom - y);
	if (w <= 0 || h <= 0) return;
	int32_t drb = rd16(a->dst_map + 4), srb = rd16(a->src_map + 4);
	uint32_t d = rd32(a->dst_map) + (uint32_t)((int32_t)y * drb) + (uint32_t)(int32_t)x;
	uint32_t s = rd32(a->src_map) + (uint32_t)((int32_t)sy * srb) + (uint32_t)(int32_t)sx;
	for (int16_t row = h; row > 0; row--) {
		for (int16_t n = w; n != 0; n--) {
			uint32_t b = *host(s);
			if ((int32_t)b != (int32_t)a->key) *host(d) = (uint8_t)b;
			d++; s++;
		}
		d += (uint32_t)(drb - w);
		s += (uint32_t)(srb - w);
	}
}

static void fill(uint8_t *p, size_t n, unsigned seed)
{
	for (size_t i = 0; i < n; i++) p[i] = (uint8_t)((i * 131 + seed * 17) >> 2);
}

/* Native and model from the same memory; 1 when they agree and the native
 * code took (or left) the call as WANT says */
static int same_after(const dott_masked_args *a, int want_native, unsigned seed)
{
	static uint8_t ram_ref[1 << 20], fb_ref[MEMMAP_FB_SIZE];
	/* pixels only: the bitmap headers and rects at 0xf0000 up stay put */
	fill(ram + 0x10000, 0xe0000, seed); fill(fb, MEMMAP_FB_SIZE, seed + 1);
	memcpy(ram_ref, ram, sizeof(ram_ref)); memcpy(fb_ref, fb, sizeof(fb_ref));
	int native = dott_blit_masked(a);
	if (native != want_native) return 0;
	if (!native) return 1;
	uint8_t *r = ram, *f = fb;
	ram = ram_ref; fb = fb_ref;
	model(a);
	ram = r; fb = f;
	return !memcmp(ram, ram_ref, sizeof(ram_ref)) && !memcmp(fb, fb_ref, sizeof(fb_ref));
}

enum { DST = 0xf0000, SRC = 0xf0010, CLIP = 0xf0020 };

int main(void)
{
	const uint32_t ram_size = 8u << 20, rom_size = 512u << 10;
	ram = calloc(1, ram_size); rom = calloc(1, rom_size);
	scratch = calloc(1, MEMMAP_SCRATCH_SIZE); fb = calloc(1, MEMMAP_FB_SIZE);
	memmap_t m = { ram, rom, scratch, fb, ram_size, rom_size };
	memmap_init(&m);

	/* A 320x200 view buffer in RAM, a 37x29 sprite */
	bitmap(DST, 0x20000, 320, 200);
	bitmap(SRC, 0x40000, 37, 29);
	dott_masked_args a = { DST, 0, 100, 50, SRC, 0x35 };
	CHECK(same_after(&a, 1, 1));

	/* Every key value the test pattern hits, and -1 (no transparency) */
	int bad = 0;
	for (int key = -1; key < 256; key += 7) {
		a.key = (int16_t)key;
		bad += !same_after(&a, 1, (unsigned)key + 3);
	}
	CHECK(bad == 0);
	a.key = 0x35;

	/* Clipped by the view on every side, and fully outside */
	static const int16_t pos[][2] = { {-10, 50}, {300, 50}, {100, -20}, {100, 190},
					  {-36, -28}, {319, 199}, {-37, 0}, {320, 0}, {0, 200}, {-500, 30000} };
	bad = 0;
	for (unsigned i = 0; i < sizeof(pos) / sizeof(pos[0]); i++) {
		a.x = pos[i][0]; a.y = pos[i][1];
		bad += !same_after(&a, 1, i);
	}
	CHECK(bad == 0);

	/* An explicit clip rect inside the view */
	rect(CLIP, 40, 30, 120, 60);
	a.clip = CLIP;
	bad = 0;
	for (int x = 20; x < 180; x += 13)
		for (int y = 10; y < 100; y += 11) {
			a.x = (int16_t)x; a.y = (int16_t)y;
			bad += !same_after(&a, 1, (unsigned)(x * y));
		}
	CHECK(bad == 0);
	a.clip = 0;

	/* Straight to the screen (frame buffer, 640 wide) */
	bitmap(DST, MEMMAP_FB_MAC, 640, 480);
	a.x = 600; a.y = 460;
	CHECK(same_after(&a, 1, 9));
	bitmap(DST, 0x20000, 320, 200);

	/* Left to the 68k code */
	a.x = 100; a.y = 50;
	bitmap(DST, ram_size - 1000, 320, 200);		/* destination runs off RAM */
	CHECK(same_after(&a, 0, 0));
	bitmap(DST, 0x20000, 320, 200);
	bitmap(SRC, 0x20000 + 51 * 320, 37, 29);	/* source overlaps the destination */
	CHECK(same_after(&a, 0, 0));
	bitmap(SRC, 0x40000, 37, 29);

	/* A clip wider than the destination's rows: rows overlap, and the
	 * result depends on the 68k's write order, which the native copy keeps */
	bitmap(DST, 0x20000, 20, 200);
	rect(CLIP, 0, 0, 400, 200);
	a.clip = CLIP; a.x = 3; a.y = 5;
	CHECK(same_after(&a, 1, 5));
	a.clip = 0; a.x = 100; a.y = 50;
	bitmap(DST, 0x20000, 320, 200);
	a.dst_map = ram_size + 16;			/* the bitmap header itself is not in RAM */
	CHECK(same_after(&a, 0, 0));
	return CHECK_DONE("dott_masked_test");
}
