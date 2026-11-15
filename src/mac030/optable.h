/* Paged opcode table for Musashi (parent spec, Memory).  The flat table has
 * 65,536 handler pointers (256KB); in blocks of 32 entries only ~437 are
 * unique, so a 2,048-entry map plus the unique blocks fit in ~60KB of SRAM.
 * Dispatch is one halfword load, an add and one word load. */
#ifndef MAC030_OPTABLE_H
#define MAC030_OPTABLE_H

#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

typedef void (*m68k_handler_t)(void);

#define OPTABLE_MAX_BLOCKS 448u	/* 437 used by Musashi's 68030 table; 56KB */

typedef struct {
	uint16_t map[2048];	/* block i's first entry, as an index into blocks */
	m68k_handler_t *blocks;
	uint32_t nblocks;
} optable_t;

/* Pack a 65,536-entry flat table into blocks of 32.  'blocks' holds
 * max_blocks*32 entries.  Returns the number of unique blocks, or 0 if they
 * don't fit (max_blocks*32 must also fit in 16 bits). */
uint32_t optable_pack(optable_t *t, m68k_handler_t const *flat,
		      m68k_handler_t *blocks, uint32_t max_blocks);

static inline m68k_handler_t optable_lookup(const optable_t *t, uint16_t op)
{
	return t->blocks[t->map[op >> 5] + (op & 31)];
}

#ifdef __cplusplus
}
#endif

#endif
