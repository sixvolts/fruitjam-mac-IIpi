/* Warcraft II (v1.22, CODE 19) native blit and fog-of-war routines (wc2_blit.h). */
#include <string.h>
#include "memmap.h"
#include "wc2_blit.h"

/* Host pointer for a span in RAM or the frame buffer */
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

static int span_2d(uint32_t mac, uint32_t w, uint32_t h, int32_t stride,
		   uint8_t **out_base, uint8_t **out_lo, uint8_t **out_hi)
{
	int64_t last = (int64_t)mac + (int64_t)(h - 1u) * (int64_t)stride;
	if (last < 0 || last > 0xffffffffLL)
		return 0;
	uint8_t *p0 = span(mac, w);
	uint8_t *p1 = span((uint32_t)last, w);
	if (!p0 || !p1 || (intptr_t)((uintptr_t)p1 - (uintptr_t)p0) != (intptr_t)(last - (int64_t)mac))
		return 0;
	*out_base = p0;
	*out_lo = (uintptr_t)p0 < (uintptr_t)p1 ? p0 : p1;
	*out_hi = ((uintptr_t)p0 > (uintptr_t)p1 ? p0 : p1) + w;
	return 1;
}

int wc2_rect_copy(uint32_t src, uint32_t dst, uint32_t w, uint32_t h,
		  int32_t src_bump, int32_t dst_bump)
{
	if (w == 0 || h == 0)
		return 1;
	if (w > 0x10000u || h > 0x10000u)
		return 0;
	int64_t s_stride = (int64_t)w + (int64_t)src_bump;
	int64_t d_stride = (int64_t)w + (int64_t)dst_bump;
	if (s_stride < -0x100000 || s_stride > 0x100000 ||
	    d_stride < -0x100000 || d_stride > 0x100000)
		return 0;
	uint8_t *s, *s_lo, *s_hi, *d, *d_lo, *d_hi;
	if (!span_2d(src, w, h, (int32_t)s_stride, &s, &s_lo, &s_hi) ||
	    !span_2d(dst, w, h, (int32_t)d_stride, &d, &d_lo, &d_hi))
		return 0;
	if ((uintptr_t)s_lo < (uintptr_t)d_hi && (uintptr_t)d_lo < (uintptr_t)s_hi)
		return 0;
	for (uint32_t r = 0; r < h; r++, s += s_stride, d += d_stride)
		memcpy(d, s, w);
	return 1;
}

int wc2_masked_copy(uint32_t src, uint32_t dst, uint32_t w, uint32_t h,
		    int32_t src_bump, int32_t dst_bump)
{
	if (w == 0 || h == 0)
		return 1;
	if (w > 0x10000u || h > 0x10000u)
		return 0;
	int64_t s_stride = (int64_t)w + (int64_t)src_bump;
	int64_t d_stride = (int64_t)w + (int64_t)dst_bump;
	if (s_stride < -0x100000 || s_stride > 0x100000 ||
	    d_stride < -0x100000 || d_stride > 0x100000)
		return 0;
	uint8_t *s, *s_lo, *s_hi, *d, *d_lo, *d_hi;
	if (!span_2d(src, w, h, (int32_t)s_stride, &s, &s_lo, &s_hi) ||
	    !span_2d(dst, w, h, (int32_t)d_stride, &d, &d_lo, &d_hi))
		return 0;
	if ((uintptr_t)s_lo < (uintptr_t)d_hi && (uintptr_t)d_lo < (uintptr_t)s_hi)
		return 0;
	for (uint32_t r = 0; r < h; r++, s += s_stride, d += d_stride) {
		for (uint32_t x = 0; x < w; x++) {
			uint8_t px = s[x];
			if (px)
				d[x] = px;
		}
	}
	return 1;
}

int wc2_viewport_copy(uint32_t src_off, uint32_t src, uint32_t dst,
		      uint32_t w, uint16_t h)
{
	const uint32_t ring_sz = 0x40000u;
	const uint32_t row_stride = 0x200u;
	if (h == 0 || w < 16u || (w & 15u) != 0 || w > row_stride)
		return 0;
	if (src_off >= ring_sz || src < src_off)
		return 0;
	uint32_t ring_base = src - src_off;
	uint8_t *ring = span(ring_base, ring_sz);
	uint64_t dlen = (uint64_t)(h - 1u) * 640u + w;
	uint8_t *d = span(dst, dlen);
	if (!ring || !d ||
	    ((uintptr_t)ring < (uintptr_t)d + dlen && (uintptr_t)d < (uintptr_t)ring + ring_sz))
		return 0;

	uint32_t off = src_off;
	for (uint32_t r = 0; r < h; r++, d += 640u) {
		if (off + w <= ring_sz) {
			memcpy(d, ring + off, w);
		} else {
			uint32_t n1 = ring_sz - off;
			memcpy(d, ring + off, n1);
			memcpy(d + n1, ring, w - n1);
		}
		off = (off + row_stride) & (ring_sz - 1u);
	}
	return 1;
}

int wc2_black_tile(uint32_t dst)
{
	uint8_t *d = span(dst, 31u * 640u + 32u);
	if (!d)
		return 0;
	for (int y = 0; y < 32; y++, d += 640)
		memset(d, 0xff, 32);
	return 1;
}

int wc2_masked_tile(uint32_t tiles_base, uint16_t tile, uint32_t dst)
{
	uint32_t idx = (uint32_t)(tile & 0xfffcu);
	if (idx == 0)
		return 1;
	uint32_t flip = tile & 3u;
	if (flip != 0 && flip != 2u)
		return 0;	/* let 68k handle rare flip modes 1/3 */
	uint8_t *s = span(tiles_base + (idx << 8), 1024u);
	uint8_t *d = span(dst, 31u * 640u + 32u);
	if (!s || !d || ((uintptr_t)s < (uintptr_t)d + 31u * 640u + 32u && (uintptr_t)d < (uintptr_t)s + 1024u))
		return 0;
	if (flip == 0) {
		for (int y = 0; y < 32; y++, s += 32, d += 640) {
			for (int x = 0; x < 32; x++) {
				uint8_t px = s[x];
				if (px)
					d[x] = px;
			}
		}
	} else {
		/* flip == 2: horizontal mirror */
		for (int y = 0; y < 32; y++, s += 32, d += 640) {
			for (int x = 0; x < 32; x++) {
				uint8_t px = s[31 - x];
				if (px)
					d[x] = px;
			}
		}
	}
	return 1;
}

int wc2_fog_tile(uint32_t dst)
{
	uint8_t *d = span(dst, 31u * 640u + 32u);
	if (!d)
		return 0;
	for (int y = 0; y < 16; y++, d += 1280) {
		uint8_t *r0 = d;
		uint8_t *r1 = d + 640;
		for (int x = 0; x < 32; x += 2) {
			r0[x] = 0xff;
			r1[x + 1] = 0xff;
		}
	}
	return 1;
}
