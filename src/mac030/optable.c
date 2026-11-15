/* Paged opcode table; see optable.h. */
#include <string.h>
#include "optable.h"

uint32_t optable_pack(optable_t *t, m68k_handler_t const *flat,
		      m68k_handler_t *blocks, uint32_t max_blocks)
{
	const size_t bytes = 32 * sizeof(m68k_handler_t);
	uint32_t n = 0;

	if (max_blocks * 32 > 0x10000)
		return 0;
	for (uint32_t b = 0; b < 2048; b++) {
		const m68k_handler_t *src = flat + b * 32;
		uint32_t k;
		for (k = 0; k < n; k++)	/* run once at boot: linear search is fine */
			if (memcmp(blocks + k * 32, src, bytes) == 0)
				break;
		if (k == n) {
			if (n == max_blocks)
				return 0;
			memcpy(blocks + n * 32, src, bytes);
			n++;
		}
		t->map[b] = (uint16_t)(k * 32);
	}
	t->blocks = blocks;
	t->nblocks = n;
	return n;
}
