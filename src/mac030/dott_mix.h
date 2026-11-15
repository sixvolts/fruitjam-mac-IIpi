/* Day of the Tentacle 1.0's software sound mixer (CODE 1 offset 0x7b10),
 * done natively.  The game mixes its 8-bit sound channels and its speech
 * voice into an 8-bit output buffer with this routine, called from its
 * Sound Manager callback; on the board it was a third of the 68k's time. */
#ifndef MAC030_DOTT_MIX_H
#define MAC030_DOTT_MIX_H
#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

/* Byte offsets of the four absolute addresses inside the routine (the
 * operands of its lea xxx.l instructions, relocated by the game after the
 * segment loads), and the routine's length */
enum {
	DOTT_MIX_OPERAND_ACC = 0x10,		/* 16-bit pair accumulator */
	DOTT_MIX_OPERAND_VOLUME = 0x6c,		/* 64 volume tables of 256 bytes */
	DOTT_MIX_OPERAND_VOICES = 0x11e,	/* the two speech voices, 0x78 apart */
	DOTT_MIX_OPERAND_CLIP = 0x23e,		/* sum-to-byte table */
	DOTT_MIX_LENGTH = 0x284,
};

typedef struct {
	uint32_t out;		/* argument 1: the 8-bit output buffer */
	uint32_t count;		/* argument 2: output bytes */
	uint32_t chans;		/* argument 3: first channel of a linked list, or 0 */
	uint32_t acc, volume, voices, clip;	/* from the routine's code */
} dott_mix_args;

/* Mix as the 68k routine does, including its quirks, and update the
 * channels and voices as it would.  Returns 1 when done, 0 to leave the
 * call to the 68k code (a count it doesn't handle, a long channel list, or
 * any address outside RAM); nothing but the accumulator and the output,
 * which the 68k routine clears and rewrites, is written before that is
 * known. */
int dott_mix(const dott_mix_args *a);

#ifdef __cplusplus
}
#endif
#endif
