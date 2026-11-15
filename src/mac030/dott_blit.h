/* Day of the Tentacle 1.0's copy routines done natively: the 2x doubling
 * copy (CODE 1 offset 0x1e02), with which the game copies its 320-wide view
 * to the screen, each source pixel becoming 2x2; and the masked copy
 * (offset 0xea3e) that draws sprites into the view. */
#ifndef MAC030_DOTT_BLIT_H
#define MAC030_DOTT_BLIT_H
#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

/* The routine's eight long arguments, in stack order */
typedef struct {
	uint32_t dst, rowbytes, src, width, height, src_rowbytes, x, y;
} dott_blit_args;

/* Copy height rows of width source bytes from src (src_rowbytes apart),
 * each byte twice, into two screen rows starting at dst + 2y*rowbytes + 2x.
 * Returns 1 when done, 0 to leave an unusual call (sizes past the
 * routine's word counters, a span outside RAM and the frame buffer,
 * overlapping spans) to the 68k code. */
int dott_blit_double(const dott_blit_args *a);

/* The masked copy at CODE 1 offset 0xea3e: its arguments in stack order.
 * Bitmaps are {base.l, width.w, height.w} (width is also the row pitch);
 * a clip rect is {left, top, width, height}, words; NULL clips to dst. */
typedef struct {
	uint32_t dst_map, clip;
	int16_t x, y;
	uint32_t src_map;
	int16_t key;	/* source bytes equal to this are left out */
} dott_masked_args;

/* Copy the src bitmap to (x, y) in dst, clipped, skipping key bytes, as
 * the 68k routine does.  Returns 1 when done, 0 to leave the call to the
 * 68k code (a header or span outside RAM and the frame buffer, or source
 * and destination overlapping). */
int dott_blit_masked(const dott_masked_args *a);

#ifdef __cplusplus
}
#endif
#endif
