/* mac030 (board): m68k_execute's instruction loop with the CPU pointer, PC,
 * IR and cycle count in registers (see Musashi/m68kcpu.h, MAC030_GREG_TU).
 * The handlers (m68kops.c) are built the same way.  Calls out of these files
 * that may read or change the CPU state go through the wrappers below, which
 * write the registers back to m68ki_cpu first and reload them after. */
#define MAC030_GREG_FILE 1
#include <stddef.h>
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
#if !M68K_EMULATE_TRACE && !M68K_EMULATE_FC && !M68K_INSTRUCTION_HOOK && !M68K_CYCLE_COUNTING && defined(__thumb2__) && defined(M68K_DISPATCH)
	_Static_assert(offsetof(m68ki_cpu_core, ppc) <= 124 && (offsetof(m68ki_cpu_core, ppc) & 3) == 0,
		       "m68ki_cpu_core.ppc must fit 16-bit Thumb str offset");
	/* Tight 11-instruction Thumb-2 loop: avoids GCC's extra mov r3, r5 and
	 * 3-insn r8 decrement (sub+cmp+mov) around global register variables. */
	m68k_handler_t *const *map = mac030_optable.map;
#if MAC030_TAIL_DISPATCH
	/* P1 Step 2: straight-line SRAM leaf handlers inline fetch+decode+bx
	 * using r10 = mac030_optable.map without checking r8 or storing ppc.
	 * Control-flow leaf handlers jump to mac030_dispatch_next (which
	 * charges 24 cycles per basic block, ~3 insns avg, and checks r8);
	 * non-leaf and flash handlers return to mac030_dispatch_restore_lr. */
	register m68k_handler_t *const *map_r10 __asm__("r10") = map;
	__asm__ volatile(
		"adr.w  lr, mac030_dispatch_restore_lr\n\t"
		"orr    lr, lr, #1\n\t"
		"b.n    2f\n\t"
		".balign 4\n\t"
		".global mac030_dispatch_restore_lr\n\t"
		".thumb_func\n\t"
		".type  mac030_dispatch_restore_lr, %%function\n\t"
		"mac030_dispatch_restore_lr:\n\t"
		"adr.w  lr, mac030_dispatch_restore_lr\n\t"
		"orr    lr, lr, #1\n\t"
		".global mac030_dispatch_next\n\t"
		".thumb_func\n\t"
		".type  mac030_dispatch_next, %%function\n\t"
		"mac030_dispatch_next:\n\t"
		"subs.w r8, r8, #24\n\t"
		"ble.n  3f\n\t"
		"2:\n\t"
		"ldrh.w r6, [r5, r9]\n\t"
		"adds   r5, #2\n\t"
		"rev16  r6, r6\n\t"
		"lsrs   r3, r6, #5\n\t"
		"ldr.w  r3, [r10, r3, lsl #2]\n\t"
		"and.w  r2, r6, #31\n\t"
		"ldr.w  r3, [r3, r2, lsl #2]\n\t"
		"bx     r3\n\t"
		"3:\n\t"
		: "+r"(greg_pc), "+r"(greg_ir), "+r"(greg_cyc), "+r"(greg_pcbase)
		: "r"(greg_cpu), "r"(map_r10)
		: "r0", "r1", "r2", "r3", "r12", "lr", "cc", "memory");
#else
	__asm__ volatile(
		"1:\n\t"
		"str    r5, [r4, #%c[ppc]]\n\t"
		"ldrh.w r6, [r5, r9]\n\t"
		"adds   r5, #2\n\t"
		"rev16  r6, r6\n\t"
		"lsrs   r3, r6, #5\n\t"
		"ldr.w  r3, [%[map], r3, lsl #2]\n\t"
		"and.w  r2, r6, #31\n\t"
		"ldr.w  r3, [r3, r2, lsl #2]\n\t"
		"blx    r3\n\t"
		"subs.w r8, r8, #8\n\t"
		"bgt.n  1b\n\t"
		: "+r"(greg_pc), "+r"(greg_ir), "+r"(greg_cyc), "+r"(greg_pcbase)
		: "r"(greg_cpu), [map] "r"(map), [ppc] "i"(offsetof(m68ki_cpu_core, ppc))
		: "r0", "r1", "r2", "r3", "r12", "lr", "cc", "memory");
#endif
#else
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
#endif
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
