/*
 *  musashi_regs.c - Musashi internals needed by the Basilisk II glue
 *
 *  Compiled as C next to Musashi so it can use m68kcpu.h's inline helpers.
 */

#include "Musashi/m68kcpu.h"
#include "musashi_regs.h"

#include <stdio.h>
#include <stdlib.h>

/* Differential trace, same record format as the UAE build: with
 * BII_DIFFTRACE=<file>, write PC, D0-D7, A0-A7 and SR before each of the
 * first 3M instructions (70 bytes each, little-endian). */
void musashi_difftrace(unsigned int pc)
{
	static FILE *f;
	static unsigned long left;
	static int checked;
	if (!checked) {
		const char *path = getenv("BII_DIFFTRACE");
		checked = 1;
		if (path && (f = fopen(path, "wb")))
			left = 3000000;
	}
	if (!left)
		return;
	uint32 rec[17];
	unsigned short sr = m68ki_get_sr();
	rec[0] = pc;
	for (int i = 0; i < 8; i++) {
		rec[1 + i] = REG_D[i];
		rec[9 + i] = REG_A[i];
	}
	fwrite(rec, 4, 17, f);
	fwrite(&sr, 2, 1, f);
	if (--left == 0)
		fclose(f);
}

/* Reset the CPU the way Basilisk II expects: supervisor mode, interrupts
 * masked, a temporary stack, and execution starting in the ROM (Basilisk
 * II doesn't use the reset vectors at address 0). */
void musashi_reset(unsigned int pc, unsigned int sp)
{
	m68k_pulse_reset();
	m68ki_set_sr_noint(0x2700);	/* flags clear, as in Basilisk II's UAE reset */
	REG_SP = sp;
	m68ki_jump(pc);
}

unsigned int musashi_get_sr(void)
{
	return m68ki_get_sr();
}

/* Set SR without the interrupt check that m68k_set_reg() does, so an EMUL_OP
 * handler can't have an interrupt taken in the middle of it. */
void musashi_set_sr_noint(unsigned int sr)
{
	m68ki_set_sr_noint(sr);
}
