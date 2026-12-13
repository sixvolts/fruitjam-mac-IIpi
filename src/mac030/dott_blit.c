/* Day of the Tentacle 1.0's doubling copy, natively (dott_blit.h).  The
 * 68k routine moves each source long with 15 instructions; here a whole
 * 320x200 view is a 64KB read and two 256KB rows of writes. */
#include <string.h>
#include "memmap.h"
#include "dott_blit.h"

/* Host pointer for a span the routine may write: RAM or the frame buffer */
static uint8_t *span(uint32_t mac, uint64_t len)
{
	if (len <= MEMMAP_FB_SIZE) {
		uint8_t *p = memmap_fb_ptr(mac, (uint32_t)len);
		if (p)
			return p;
	}
	if (mac < memmap.ram_size && len <= memmap.ram_size - mac)
		return memmap.ram + mac;
	return NULL;
}

static void double_row(uint8_t *d, const uint8_t *s, uint32_t w)
{
	uint32_t i = 0;
#if __BYTE_ORDER__ == __ORDER_LITTLE_ENDIAN__
	for (; i + 2 <= w; i += 2) {
		uint32_t v = s[i] * 0x0101u | s[i + 1] * 0x01010000u;
		memcpy(d + 2 * i, &v, 4);
	}
#endif
	for (; i < w; i++)
		d[2 * i] = d[2 * i + 1] = s[i];
}

int MAC030_FAST(dott_blit_double)(const dott_blit_args *a)
{
	const uint32_t w = a->width, h = a->height, rb = a->rowbytes, srb = a->src_rowbytes;
	if (w == 0 || h == 0)
		return 1;	/* the routine returns at once */
	/* Its counters are words and it places the rectangle with muls.w;
	 * rows closer than 2w apart would make the write order matter */
	if (w > 0x7fff || h > 0x7fff || rb > 0x7fff || rb < 2 * w || srb > 0x7fff ||
	    a->x > 0x7fff || a->y >= 0x4000)
		return 0;
	const uint32_t dst = a->dst + 2 * a->y * rb + 2 * a->x;
	const uint64_t dlen = (uint64_t)(2 * h - 1) * rb + 2 * w;
	const uint64_t slen = (uint64_t)(h - 1) * srb + w;
	uint8_t *d = span(dst, dlen);
	const uint8_t *s = span(a->src, slen);
	if (!d || !s || ((uintptr_t)s < (uintptr_t)d + dlen && (uintptr_t)d < (uintptr_t)s + slen))
		return 0;
	for (uint32_t row = 0; row < h; row++, d += 2 * rb, s += srb) {
		double_row(d, s, w);
		memcpy(d + rb, d, 2 * w);
	}
	return 1;
}

static uint32_t be32(const uint8_t *p) { return (uint32_t)p[0] << 24 | p[1] << 16 | p[2] << 8 | p[3]; }
static int16_t be16(const uint8_t *p) { return (int16_t)(p[0] << 8 | p[1]); }

/* The 68k routine clips with word arithmetic (sums in longs, results
 * truncated to words) and copies byte by byte, row by row; the native code
 * keeps both, so even overlapping destination rows end up the same. */
int MAC030_FAST(dott_blit_masked)(const dott_masked_args *a)
{
	const uint8_t *dm = span(a->dst_map, 8), *sm = span(a->src_map, 8);
	const uint8_t *cr = a->clip ? span(a->clip, 8) : dm;
	if (!dm || !sm || !cr)
		return 0;
	int16_t cl = 0, ct = 0, cw = be16(dm + 4), ch = be16(dm + 6);
	if (a->clip) {
		cl = be16(cr); ct = be16(cr + 2); cw = be16(cr + 4); ch = be16(cr + 6);
	}
	int16_t sx = 0, sy = 0, w = be16(sm + 4), h = be16(sm + 6), x = a->x, y = a->y;
	int32_t d1 = (int32_t)cl - x;
	if ((int16_t)d1 > 0) { sx += (int16_t)d1; w -= (int16_t)d1; x += (int16_t)d1; }
	d1 = (int32_t)ct - y;
	if ((int16_t)d1 > 0) { sy += (int16_t)d1; h -= (int16_t)d1; y += (int16_t)d1; }
	const int32_t right = (int32_t)cw + cl, bottom = (int32_t)ch + ct;
	if ((int32_t)w + x > right) w = (int16_t)(right - x);
	if ((int32_t)h + y > bottom) h = (int16_t)(bottom - y);
	if (w <= 0 || h <= 0)
		return 1;	/* nothing visible: the routine returns */

	const int32_t drb = be16(dm + 4), srb = be16(sm + 4);
	const uint32_t dst = be32(dm) + (uint32_t)(y * drb) + (uint32_t)(int32_t)x;
	const uint32_t src = be32(sm) + (uint32_t)(sy * srb) + (uint32_t)(int32_t)sx;
	/* Rows step forward by the pitch; a negative pitch is left to the 68k */
	if (drb < 0 || srb < 0)
		return 0;
	const uint64_t dlen = (uint64_t)(h - 1) * drb + w, slen = (uint64_t)(h - 1) * srb + w;
	uint8_t *d = span(dst, dlen);
	const uint8_t *s = span(src, slen);
	if (!d || !s || ((uintptr_t)s < (uintptr_t)d + dlen && (uintptr_t)d < (uintptr_t)s + slen))
		return 0;
	const int32_t key = a->key;
	if (key < 0 || key > 255) {	/* no byte can match: a plain copy */
		for (int16_t row = h; row > 0; row--, d += drb, s += srb)
			memmove(d, s, (size_t)w);
		return 1;
	}
	for (int16_t row = h; row > 0; row--, d += drb, s += srb)
		for (int16_t i = 0; i < w; i++)
			if (s[i] != key)
				d[i] = s[i];
	return 1;
}
