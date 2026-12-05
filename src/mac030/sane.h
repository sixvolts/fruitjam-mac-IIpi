/* Native 68k Apple SANE (_FP68K, trap 0xA9EB) fast path.
 * Executes common IEEE 80-bit SANE ops directly in C using softfloat and
 * returns 1 with *new_sp and *ccr_out (-1 if CCR unchanged, else 0..31).
 * Returns 0 without modifying guest memory for NaNs, enabled FP halts,
 * unnormal operands, or rare ops so the Mac OS _FP68K trap handles them. */
#ifndef MAC030_SANE_H
#define MAC030_SANE_H

#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

int mac030_sane_fp68k(uint32_t sp, uint32_t *new_sp, int *ccr_out);

#ifdef __cplusplus
}
#endif

#endif
