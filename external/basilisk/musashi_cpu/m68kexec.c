/* mac030 (board): m68k_execute's instruction loop with the CPU pointer, PC,
 * IR and cycle count in registers (see Musashi/m68kcpu.h, MAC030_GREG_TU).
 * The handlers (m68kops.c) are built the same way.  Calls out of these files
 * that may read or change the CPU state go through the wrappers below, which
 * write the registers back to m68ki_cpu first and reload them after. */
#define MAC030_GREG_FILE 1
#include "Musashi/m68kcpu.h"

#if MAC030_GREG_BUILD
extern void m68040_fpu_op0_mem(void);
extern void m68040_fpu_op1_mem(void);
extern void m68881_mmu_ops_mem(void);

/* Entered only through m68k_execute's trampoline, which saved the caller's
 * registers; the loop is m68k_execute's (m68kcpu.c) */
void M68K_FAST_FUNC(m68ki_run_greg)(void)
{
	MAC030_GREG_LOAD();
	do {
		m68ki_trace_t1();
		m68ki_use_data_space();
		m68ki_instr_hook(REG_PC);
		REG_PPC = REG_PC;
		REG_IR = m68ki_read_opcode_16();
#ifdef M68K_DISPATCH
		M68K_DISPATCH(REG_IR);
#else
		instruction_jump_table[REG_IR]();
#endif
		m68ki_remaining_cycles -= CYC_INSTRUCTION(REG_IR);
		m68ki_exception_if_trace();
	} while (GET_CYCLES() > 0);
	MAC030_GREG_SPILL();
}

/* EMUL_OPs (and Execute68k's nested m68k_execute) and A-line traps */
int M68K_FAST_FUNC(mac030_greg_illg)(int opcode)
{
	MAC030_GREG_SPILL();
	int r = basilisk_illg(opcode);
	MAC030_GREG_LOAD();
	return r;
}

int M68K_FAST_FUNC(mac030_greg_aline)(int opcode)
{
	MAC030_GREG_SPILL();
	int r = basilisk_aline(opcode);
	MAC030_GREG_LOAD();
	return r;
}

/* FPU and MMU instructions are handled in m68kcpu.c, with the state in memory */
void m68040_fpu_op0(void) { MAC030_GREG_SPILL(); m68040_fpu_op0_mem(); MAC030_GREG_LOAD(); }
void m68040_fpu_op1(void) { MAC030_GREG_SPILL(); m68040_fpu_op1_mem(); MAC030_GREG_LOAD(); }
void m68881_mmu_ops(void) { MAC030_GREG_SPILL(); m68881_mmu_ops_mem(); MAC030_GREG_LOAD(); }
#endif
