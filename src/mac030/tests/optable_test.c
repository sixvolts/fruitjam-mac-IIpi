/* Paged opcode table (plan Task 4): Musashi's real 68030 table, packed, must
 * look up every opcode exactly as the flat table does. */
#include <stdlib.h>
#include "m68k.h"
#include "optable.h"
#include "check.h"

extern m68k_handler_t *m68ki_instruction_jump_table;	/* mac030: a pointer, filled by m68k_init */

/* The CPU core's callbacks; never called here */
unsigned int bii_read8(unsigned int a) { (void)a; return 0; }
unsigned int bii_read16(unsigned int a) { (void)a; return 0; }
unsigned int bii_read32(unsigned int a) { (void)a; return 0; }
void bii_write8(unsigned int a, unsigned int v) { (void)a; (void)v; }
void bii_write16(unsigned int a, unsigned int v) { (void)a; (void)v; }
void bii_write32(unsigned int a, unsigned int v) { (void)a; (void)v; }
int basilisk_illg(int op) { (void)op; return 0; }
int basilisk_aline(int op) { (void)op; return 0; }
void basilisk_instr_hook(unsigned int pc) { (void)pc; }

static void h0(void) {}

int main(void)
{
	static m68k_handler_t blocks[OPTABLE_MAX_BLOCKS * 32];
	static optable_t t;

	m68ki_instruction_jump_table = malloc(0x10000 * sizeof(m68k_handler_t));
	m68k_init();
	m68k_set_cpu_type(M68K_CPU_TYPE_68030);
	m68k_handler_t *flat = m68ki_instruction_jump_table;

	uint32_t n = optable_pack(&t, flat, blocks, OPTABLE_MAX_BLOCKS);
	printf("optable_test: %u unique blocks (%u bytes)\n", n,
	       (unsigned)(n * 32 * sizeof(m68k_handler_t) + sizeof t.map));
	CHECK(n >= 1 && n <= OPTABLE_MAX_BLOCKS);
	int bad = 0;
	for (uint32_t op = 0; op < 0x10000; op++)
		if (optable_lookup(&t, (uint16_t)op) != flat[op])
			bad++;
	CHECK(bad == 0);

	/* 2048 distinct blocks don't fit in OPTABLE_MAX_BLOCKS */
	m68k_handler_t *synth = malloc(0x10000 * sizeof(m68k_handler_t));
	for (uint32_t op = 0; op < 0x10000; op++)
		synth[op] = (op & 31) == 0 ? (m68k_handler_t)(uintptr_t)(0x1000 + op) : h0;
	CHECK(optable_pack(&t, synth, blocks, OPTABLE_MAX_BLOCKS) == 0);
	return CHECK_DONE("optable_test");
}
