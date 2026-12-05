/* Warcraft II (v1.22, CODE 19) native blit and fog-of-war routines.
 * Each returns 1 when handled natively and 0 to fall back to the 68k routine. */
#ifndef MAC030_WC2_BLIT_H
#define MAC030_WC2_BLIT_H

#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

/* CODE 19 + 0x001a: 2D rectangular copy (globals at A5+0x3446..0x345a) */
int wc2_rect_copy(uint32_t src, uint32_t dst, uint32_t w, uint32_t h,
		  int32_t src_bump, int32_t dst_bump);

/* CODE 19 + 0x00cc: 2D transparent-0 sprite copy */
int wc2_masked_copy(uint32_t src, uint32_t dst, uint32_t w, uint32_t h,
		    int32_t src_bump, int32_t dst_bump);

/* CODE 19 + 0x0214: 256KB circular 512-wide tile-cache -> 640-wide viewport copy */
int wc2_viewport_copy(uint32_t src_off, uint32_t src, uint32_t dst,
		      uint32_t w, uint16_t h);

/* CODE 19 + 0x06ac: 32x32 solid 0xff tile fill (stride 640) */
int wc2_black_tile(uint32_t dst);

/* CODE 19 + 0x06dc: 32x32 transparent-0 tile blit (stride 640, flip 0 or 2) */
int wc2_masked_tile(uint32_t tiles_base, uint16_t tile, uint32_t dst);

/* CODE 19 + 0x0924: 32x32 fog-of-war checkerboard 0xff dither (stride 640) */
int wc2_fog_tile(uint32_t dst);

#ifdef __cplusplus
}
#endif
#endif
