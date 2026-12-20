/* ======================================================================== */
/* ========================= LICENSING & COPYRIGHT ======================== */
/* ======================================================================== */
/*
 *                                  MUSASHI
 *                                Version 4.5
 *
 * A portable Motorola M680x0 processor emulation engine.
 * Copyright Karl Stenerud.  All rights reserved.
 *
 * Permission is hereby granted, free of charge, to any person obtaining a copy
 * of this software and associated documentation files (the "Software"), to deal
 * in the Software without restriction, including without limitation the rights
 * to use, copy, modify, merge, publish, distribute, sublicense, and/or sell
 * copies of the Software, and to permit persons to whom the Software is
 * furnished to do so, subject to the following conditions:
 *
 * The above copyright notice and this permission notice shall be included in
 * all copies or substantial portions of the Software.

 * THE SOFTWARE IS PROVIDED "AS IS", WITHOUT WARRANTY OF ANY KIND, EXPRESS OR
 * IMPLIED, INCLUDING BUT NOT LIMITED TO THE WARRANTIES OF MERCHANTABILITY,
 * FITNESS FOR A PARTICULAR PURPOSE AND NONINFRINGEMENT. IN NO EVENT SHALL THE
 * AUTHORS OR COPYRIGHT HOLDERS BE LIABLE FOR ANY CLAIM, DAMAGES OR OTHER
 * LIABILITY, WHETHER IN AN ACTION OF CONTRACT, TORT OR OTHERWISE, ARISING FROM,
 * OUT OF OR IN CONNECTION WITH THE SOFTWARE OR THE USE OR OTHER DEALINGS IN
 * THE SOFTWARE.
 */




#ifndef M68KCPU__HEADER
#define M68KCPU__HEADER

#ifdef __cplusplus
extern "C" {
#endif

#include "m68k.h"

#include <limits.h>

#include <setjmp.h>

/* ======================================================================== */
/* ==================== ARCHITECTURE-DEPENDANT DEFINES ==================== */
/* ======================================================================== */

/* Check for > 32bit sizes */
#if UINT_MAX > 0xffffffff
	#define M68K_INT_GT_32_BIT  1
#else
	#define M68K_INT_GT_32_BIT  0
#endif

/* Data types used in this emulation core */
#undef sint8
#undef sint16
#undef sint32
#undef sint64
#undef uint8
#undef uint16
#undef uint32
#undef uint64
#undef sint
#undef uint

typedef signed   char  sint8;  		/* ASG: changed from char to signed char */
typedef signed   short sint16;
typedef signed   int   sint32; 		/* AWJ: changed from long to int */
typedef unsigned char  uint8;
typedef unsigned short uint16;
typedef unsigned int   uint32; 			/* AWJ: changed from long to int */

/* signed and unsigned int must be at least 32 bits wide */
typedef signed   int sint;
typedef unsigned int uint;


#if M68K_USE_64_BIT
typedef signed   long long sint64;
typedef unsigned long long uint64;
#else
typedef sint32 sint64;
typedef uint32 uint64;
#endif /* M68K_USE_64_BIT */

/* U64 and S64 are used to wrap long integer constants. */
#ifdef __GNUC__
#define U64(val) val##ULL
#define S64(val) val##LL
#else
#define U64(val) val
#define S64(val) val
#endif

#include "softfloat/milieu.h"
#include "softfloat/softfloat.h"


/* Allow for architectures that don't have 8-bit sizes */
#if UCHAR_MAX == 0xff
	#define MAKE_INT_8(A) (sint8)(A)
#else
	#undef  sint8
	#define sint8  signed   int
	#undef  uint8
	#define uint8  unsigned int
	static inline sint MAKE_INT_8(uint value)
	{
		return (value & 0x80) ? value | ~0xff : value & 0xff;
	}
#endif /* UCHAR_MAX == 0xff */


/* Allow for architectures that don't have 16-bit sizes */
#if USHRT_MAX == 0xffff
	#define MAKE_INT_16(A) (sint16)(A)
#else
	#undef  sint16
	#define sint16 signed   int
	#undef  uint16
	#define uint16 unsigned int
	static inline sint MAKE_INT_16(uint value)
	{
		return (value & 0x8000) ? value | ~0xffff : value & 0xffff;
	}
#endif /* USHRT_MAX == 0xffff */


/* Allow for architectures that don't have 32-bit sizes */
#if UINT_MAX == 0xffffffff
	#define MAKE_INT_32(A) (sint32)(A)
#else
	#undef  sint32
	#define sint32  signed   int
	#undef  uint32
	#define uint32  unsigned int
	static inline sint MAKE_INT_32(uint value)
	{
		return (value & 0x80000000) ? value | ~0xffffffff : value & 0xffffffff;
	}
#endif /* UINT_MAX == 0xffffffff */




/* ======================================================================== */
/* ============================ GENERAL DEFINES =========================== */
/* ======================================================================== */

/* Exception Vectors handled by emulation */
#define EXCEPTION_RESET                    0
#define EXCEPTION_BUS_ERROR                2 /* This one is not emulated! */
#define EXCEPTION_ADDRESS_ERROR            3 /* This one is partially emulated (doesn't stack a proper frame yet) */
#define EXCEPTION_ILLEGAL_INSTRUCTION      4
#define EXCEPTION_ZERO_DIVIDE              5
#define EXCEPTION_CHK                      6
#define EXCEPTION_TRAPV                    7
#define EXCEPTION_PRIVILEGE_VIOLATION      8
#define EXCEPTION_TRACE                    9
#define EXCEPTION_1010                    10
#define EXCEPTION_1111                    11
#define EXCEPTION_FORMAT_ERROR            14
#define EXCEPTION_UNINITIALIZED_INTERRUPT 15
#define EXCEPTION_SPURIOUS_INTERRUPT      24
#define EXCEPTION_INTERRUPT_AUTOVECTOR    24
#define EXCEPTION_TRAP_BASE               32

/* Function codes set by CPU during data/address bus activity */
#define FUNCTION_CODE_USER_DATA          1
#define FUNCTION_CODE_USER_PROGRAM       2
#define FUNCTION_CODE_SUPERVISOR_DATA    5
#define FUNCTION_CODE_SUPERVISOR_PROGRAM 6
#define FUNCTION_CODE_CPU_SPACE          7

/* CPU types for deciding what to emulate */
#define CPU_TYPE_000	(0x00000001)
#define CPU_TYPE_008    (0x00000002)
#define CPU_TYPE_010    (0x00000004)
#define CPU_TYPE_EC020  (0x00000008)
#define CPU_TYPE_020    (0x00000010)
#define CPU_TYPE_EC030  (0x00000020)
#define CPU_TYPE_030    (0x00000040)
#define CPU_TYPE_EC040  (0x00000080)
#define CPU_TYPE_LC040  (0x00000100)
#define CPU_TYPE_040    (0x00000200)
#define CPU_TYPE_SCC070 (0x00000400)

/* Different ways to stop the CPU */
#define STOP_LEVEL_STOP 1
#define STOP_LEVEL_HALT 2

/* Used for 68000 address error processing */
#define INSTRUCTION_YES 0
#define INSTRUCTION_NO  0x08
#define MODE_READ       0x10
#define MODE_WRITE      0

#define RUN_MODE_NORMAL              0
#define RUN_MODE_BERR_AERR_RESET_WSF 1 /* writing stack frame */
#define RUN_MODE_BERR_AERR_RESET     2 /* stack frame done */

#ifndef NULL
#define NULL ((void*)0)
#endif

/* ======================================================================== */
/* ================================ MACROS ================================ */
/* ======================================================================== */


/* ---------------------------- General Macros ---------------------------- */

/* Bit Isolation Macros */
#define BIT_0(A)  ((A) & 0x00000001)
#define BIT_1(A)  ((A) & 0x00000002)
#define BIT_2(A)  ((A) & 0x00000004)
#define BIT_3(A)  ((A) & 0x00000008)
#define BIT_4(A)  ((A) & 0x00000010)
#define BIT_5(A)  ((A) & 0x00000020)
#define BIT_6(A)  ((A) & 0x00000040)
#define BIT_7(A)  ((A) & 0x00000080)
#define BIT_8(A)  ((A) & 0x00000100)
#define BIT_9(A)  ((A) & 0x00000200)
#define BIT_A(A)  ((A) & 0x00000400)
#define BIT_B(A)  ((A) & 0x00000800)
#define BIT_C(A)  ((A) & 0x00001000)
#define BIT_D(A)  ((A) & 0x00002000)
#define BIT_E(A)  ((A) & 0x00004000)
#define BIT_F(A)  ((A) & 0x00008000)
#define BIT_10(A) ((A) & 0x00010000)
#define BIT_11(A) ((A) & 0x00020000)
#define BIT_12(A) ((A) & 0x00040000)
#define BIT_13(A) ((A) & 0x00080000)
#define BIT_14(A) ((A) & 0x00100000)
#define BIT_15(A) ((A) & 0x00200000)
#define BIT_16(A) ((A) & 0x00400000)
#define BIT_17(A) ((A) & 0x00800000)
#define BIT_18(A) ((A) & 0x01000000)
#define BIT_19(A) ((A) & 0x02000000)
#define BIT_1A(A) ((A) & 0x04000000)
#define BIT_1B(A) ((A) & 0x08000000)
#define BIT_1C(A) ((A) & 0x10000000)
#define BIT_1D(A) ((A) & 0x20000000)
#define BIT_1E(A) ((A) & 0x40000000)
#define BIT_1F(A) ((A) & 0x80000000)

/* Get the most significant bit for specific sizes */
#define GET_MSB_8(A)  ((A) & 0x80)
#define GET_MSB_9(A)  ((A) & 0x100)
#define GET_MSB_16(A) ((A) & 0x8000)
#define GET_MSB_17(A) ((A) & 0x10000)
#define GET_MSB_32(A) ((A) & 0x80000000)
#if M68K_USE_64_BIT
#define GET_MSB_33(A) ((A) & 0x100000000)
#endif /* M68K_USE_64_BIT */

/* Isolate nibbles */
#define LOW_NIBBLE(A)  ((A) & 0x0f)
#define HIGH_NIBBLE(A) ((A) & 0xf0)

/* These are used to isolate 8, 16, and 32 bit sizes */
#define MASK_OUT_ABOVE_2(A)  ((A) & 3)
#define MASK_OUT_ABOVE_8(A)  ((A) & 0xff)
#define MASK_OUT_ABOVE_16(A) ((A) & 0xffff)
#define MASK_OUT_BELOW_2(A)  ((A) & ~3)
#define MASK_OUT_BELOW_8(A)  ((A) & ~0xff)
#define MASK_OUT_BELOW_16(A) ((A) & ~0xffff)

/* No need to mask if we are 32 bit */
#if M68K_INT_GT_32_BIT || M68K_USE_64_BIT
	#define MASK_OUT_ABOVE_32(A) ((A) & 0xffffffff)
	#define MASK_OUT_BELOW_32(A) ((A) & ~0xffffffff)
#else
	#define MASK_OUT_ABOVE_32(A) (A)
	#define MASK_OUT_BELOW_32(A) 0
#endif /* M68K_INT_GT_32_BIT || M68K_USE_64_BIT */

/* Simulate address lines of 68k family */
/* A config may define ADDRESS_68K, e.g. as (A) for a fixed 32-bit CPU,
 * to drop the per-access mask (pico-mac addition) */
#ifndef ADDRESS_68K
#define ADDRESS_68K(A) ((A)&CPU_ADDRESS_MASK)
#endif


/* Shift & Rotate Macros. */
#define LSL(A, C) ((A) << (C))
#define LSR(A, C) ((A) >> (C))

/* Some > 32-bit optimizations */
#if M68K_INT_GT_32_BIT
	/* Shift left and right */
	#define LSR_32(A, C) ((A) >> (C))
	#define LSL_32(A, C) ((A) << (C))
#else
	/* We have to do this because the morons at ANSI decided that shifts
	 * by >= data size are undefined.
	 */
	#define LSR_32(A, C) ((C) < 32 ? (A) >> (C) : 0)
	#define LSL_32(A, C) ((C) < 32 ? (A) << (C) : 0)
#endif /* M68K_INT_GT_32_BIT */

#if M68K_USE_64_BIT
	#define LSL_32_64(A, C) ((A) << (C))
	#define LSR_32_64(A, C) ((A) >> (C))
	#define ROL_33_64(A, C) (LSL_32_64(A, C) | LSR_32_64(A, 33-(C)))
	#define ROR_33_64(A, C) (LSR_32_64(A, C) | LSL_32_64(A, 33-(C)))
#endif /* M68K_USE_64_BIT */

#define ROL_8(A, C)      MASK_OUT_ABOVE_8(LSL(A, C) | LSR(A, 8-(C)))
#define ROL_9(A, C)                      (LSL(A, C) | LSR(A, 9-(C)))
#define ROL_16(A, C)    MASK_OUT_ABOVE_16(LSL(A, C) | LSR(A, 16-(C)))
#define ROL_17(A, C)                     (LSL(A, C) | LSR(A, 17-(C)))
#define ROL_32(A, C)    MASK_OUT_ABOVE_32(LSL_32(A, C) | LSR_32(A, 32-(C)))
#define ROL_33(A, C)                     (LSL_32(A, C) | LSR_32(A, 33-(C)))

#define ROR_8(A, C)      MASK_OUT_ABOVE_8(LSR(A, C) | LSL(A, 8-(C)))
#define ROR_9(A, C)                      (LSR(A, C) | LSL(A, 9-(C)))
#define ROR_16(A, C)    MASK_OUT_ABOVE_16(LSR(A, C) | LSL(A, 16-(C)))
#define ROR_17(A, C)                     (LSR(A, C) | LSL(A, 17-(C)))
#define ROR_32(A, C)    MASK_OUT_ABOVE_32(LSR_32(A, C) | LSL_32(A, 32-(C)))
#define ROR_33(A, C)                     (LSR_32(A, C) | LSL_32(A, 33-(C)))



/* ------------------------------ CPU Access ------------------------------ */

/* Access the CPU registers */
#ifdef M68K_FIXED_CPU_TYPE
/* M68K_FIXED_CPU_TYPE is a public M68K_CPU_TYPE_* value; CPU_TYPE holds the
 * internal CPU_TYPE_* bits.  They only coincide for the 68000, so map one
 * to the other (a constant expression, so every CPU_TYPE_IS_* test folds).
 * (pico-mac fix) */
#define CPU_TYPE ( \
	(M68K_FIXED_CPU_TYPE) == M68K_CPU_TYPE_68000   ? CPU_TYPE_000 : \
	(M68K_FIXED_CPU_TYPE) == M68K_CPU_TYPE_68010   ? CPU_TYPE_010 : \
	(M68K_FIXED_CPU_TYPE) == M68K_CPU_TYPE_68EC020 ? CPU_TYPE_EC020 : \
	(M68K_FIXED_CPU_TYPE) == M68K_CPU_TYPE_68020   ? CPU_TYPE_020 : \
	(M68K_FIXED_CPU_TYPE) == M68K_CPU_TYPE_68EC030 ? CPU_TYPE_EC030 : \
	(M68K_FIXED_CPU_TYPE) == M68K_CPU_TYPE_68030   ? CPU_TYPE_030 : \
	(M68K_FIXED_CPU_TYPE) == M68K_CPU_TYPE_68EC040 ? CPU_TYPE_EC040 : \
	(M68K_FIXED_CPU_TYPE) == M68K_CPU_TYPE_68LC040 ? CPU_TYPE_LC040 : \
	(M68K_FIXED_CPU_TYPE) == M68K_CPU_TYPE_68040   ? CPU_TYPE_040 : \
	CPU_TYPE_SCC070)
#else
#define CPU_TYPE         m68ki_cpu.cpu_type
#endif

#define REG_DA           m68ki_cpu.dar /* easy access to data and address regs */
#define REG_DA_SAVE           m68ki_cpu.dar_save
#define REG_D            m68ki_cpu.dar
#define REG_A            (m68ki_cpu.dar+8)
#define REG_PPC 		 m68ki_cpu.ppc
#if MAC030_GREG_TU
#define REG_PC           greg_pc	/* mac030: in a register, see below */
#else
#define REG_PC           m68ki_cpu.pc
#endif
#define REG_SP_BASE      m68ki_cpu.sp
#define REG_USP          m68ki_cpu.sp[0]
#define REG_ISP          m68ki_cpu.sp[4]
#define REG_MSP          m68ki_cpu.sp[6]
#define REG_SP           m68ki_cpu.dar[15]
#define REG_VBR          m68ki_cpu.vbr
#define REG_SFC          m68ki_cpu.sfc
#define REG_DFC          m68ki_cpu.dfc
#define REG_CACR         m68ki_cpu.cacr
#define REG_CAAR         m68ki_cpu.caar
#if MAC030_GREG_TU
#define REG_IR           greg_ir
#else
#define REG_IR           m68ki_cpu.ir
#endif

#define REG_FP           m68ki_cpu.fpr
#define REG_FPCR         m68ki_cpu.fpcr
#define REG_FPSR         m68ki_cpu.fpsr
#define REG_FPIAR        m68ki_cpu.fpiar

#define FLAG_T1          m68ki_cpu.t1_flag
#define FLAG_T0          m68ki_cpu.t0_flag
#define FLAG_S           m68ki_cpu.s_flag
#define FLAG_M           m68ki_cpu.m_flag
#define FLAG_X           m68ki_cpu.x_flag
#define FLAG_N           m68ki_cpu.n_flag
#define FLAG_Z           m68ki_cpu.not_z_flag
#define FLAG_V           m68ki_cpu.v_flag
#define FLAG_C           m68ki_cpu.c_flag
#define FLAG_INT_MASK    m68ki_cpu.int_mask

#define CPU_INT_LEVEL    m68ki_cpu.int_level /* ASG: changed from CPU_INTS_PENDING */
#define CPU_STOPPED      m68ki_cpu.stopped
#define CPU_PREF_ADDR    m68ki_cpu.pref_addr
#define CPU_PREF_DATA    m68ki_cpu.pref_data
#define CPU_ADDRESS_MASK m68ki_cpu.address_mask
#define CPU_SR_MASK      m68ki_cpu.sr_mask
#define CPU_INSTR_MODE   m68ki_cpu.instr_mode
#define CPU_RUN_MODE     m68ki_cpu.run_mode

#if M68K_DYNAMIC_INSTR_TABLES && M68K_CYCLE_COUNTING
#define CYC_INSTRUCTION(x)      m68ki_cpu.cyc_instruction[x]
#else
#define CYC_INSTRUCTION(x)      (8)
#endif

#define CYC_EXCEPTION    m68ki_cpu.cyc_exception
#define CYC_BCC_NOTAKE_B m68ki_cpu.cyc_bcc_notake_b
#define CYC_BCC_NOTAKE_W m68ki_cpu.cyc_bcc_notake_w
#define CYC_DBCC_F_NOEXP m68ki_cpu.cyc_dbcc_f_noexp
#define CYC_DBCC_F_EXP   m68ki_cpu.cyc_dbcc_f_exp
#define CYC_SCC_R_TRUE   m68ki_cpu.cyc_scc_r_true
#define CYC_MOVEM_W      m68ki_cpu.cyc_movem_w
#define CYC_MOVEM_L      m68ki_cpu.cyc_movem_l
#define CYC_SHIFT        m68ki_cpu.cyc_shift
#define CYC_RESET        m68ki_cpu.cyc_reset
#define HAS_PMMU	 m68ki_cpu.has_pmmu
#define PMMU_ENABLED	 m68ki_cpu.pmmu_enabled
#define RESET_CYCLES	 m68ki_cpu.reset_cycles


#define CALLBACK_INT_ACK     m68ki_cpu.int_ack_callback
#define CALLBACK_BKPT_ACK    m68ki_cpu.bkpt_ack_callback
#define CALLBACK_RESET_INSTR m68ki_cpu.reset_instr_callback
#define CALLBACK_CMPILD_INSTR m68ki_cpu.cmpild_instr_callback
#define CALLBACK_RTE_INSTR    m68ki_cpu.rte_instr_callback
#define CALLBACK_TAS_INSTR    m68ki_cpu.tas_instr_callback
#define CALLBACK_ILLG_INSTR    m68ki_cpu.illg_instr_callback
#define CALLBACK_PC_CHANGED  m68ki_cpu.pc_changed_callback
#define CALLBACK_SET_FC      m68ki_cpu.set_fc_callback
#define CALLBACK_INSTR_HOOK  m68ki_cpu.instr_hook_callback



/* ----------------------------- Configuration ---------------------------- */

/* These defines are dependant on the configuration defines in m68kconf.h */

/* Disable certain comparisons if we're not using all CPU types */
#if M68K_EMULATE_040
#define CPU_TYPE_IS_040_PLUS(A)    ((A) & (CPU_TYPE_040 | CPU_TYPE_EC040))
	#define CPU_TYPE_IS_040_LESS(A)    1
#else
	#define CPU_TYPE_IS_040_PLUS(A)    0
	#define CPU_TYPE_IS_040_LESS(A)    1
#endif

#if M68K_EMULATE_030
#define CPU_TYPE_IS_030_PLUS(A)    ((A) & (CPU_TYPE_030 | CPU_TYPE_EC030 | CPU_TYPE_040 | CPU_TYPE_EC040))
#define CPU_TYPE_IS_030_LESS(A)    1
#else
#define CPU_TYPE_IS_030_PLUS(A)	0
#define CPU_TYPE_IS_030_LESS(A)    1
#endif

#if M68K_EMULATE_020
#define CPU_TYPE_IS_020_PLUS(A)    ((A) & (CPU_TYPE_020 | CPU_TYPE_030 | CPU_TYPE_EC030 | CPU_TYPE_040 | CPU_TYPE_EC040))
	#define CPU_TYPE_IS_020_LESS(A)    1
#else
	#define CPU_TYPE_IS_020_PLUS(A)    0
	#define CPU_TYPE_IS_020_LESS(A)    1
#endif

#if M68K_EMULATE_EC020
#define CPU_TYPE_IS_EC020_PLUS(A)  ((A) & (CPU_TYPE_EC020 | CPU_TYPE_020 | CPU_TYPE_030 | CPU_TYPE_EC030 | CPU_TYPE_040 | CPU_TYPE_EC040))
	#define CPU_TYPE_IS_EC020_LESS(A)  ((A) & (CPU_TYPE_000 | CPU_TYPE_010 | CPU_TYPE_EC020))
#else
	#define CPU_TYPE_IS_EC020_PLUS(A)  CPU_TYPE_IS_020_PLUS(A)
	#define CPU_TYPE_IS_EC020_LESS(A)  CPU_TYPE_IS_020_LESS(A)
#endif

#if M68K_EMULATE_010
	#define CPU_TYPE_IS_010(A)         ((A) == CPU_TYPE_010)
#define CPU_TYPE_IS_010_PLUS(A)    ((A) & (CPU_TYPE_010 | CPU_TYPE_EC020 | CPU_TYPE_020 | CPU_TYPE_EC030 | CPU_TYPE_030 | CPU_TYPE_040 | CPU_TYPE_EC040))
#define CPU_TYPE_IS_010_LESS(A)    ((A) & (CPU_TYPE_000 | CPU_TYPE_008 | CPU_TYPE_010))
#else
	#define CPU_TYPE_IS_010(A)         0
	#define CPU_TYPE_IS_010_PLUS(A)    CPU_TYPE_IS_EC020_PLUS(A)
	#define CPU_TYPE_IS_010_LESS(A)    CPU_TYPE_IS_EC020_LESS(A)
#endif

#if M68K_EMULATE_020 || M68K_EMULATE_EC020
	#define CPU_TYPE_IS_020_VARIANT(A) ((A) & (CPU_TYPE_EC020 | CPU_TYPE_020))
#else
	#define CPU_TYPE_IS_020_VARIANT(A) 0
#endif

#if M68K_EMULATE_040 || M68K_EMULATE_020 || M68K_EMULATE_EC020 || M68K_EMULATE_010
	#define CPU_TYPE_IS_000(A)         ((A) == CPU_TYPE_000)
#else
	#define CPU_TYPE_IS_000(A)         1
#endif


#if !M68K_SEPARATE_READS
#define m68k_read_immediate_16(A) m68ki_read_program_16(A)
#define m68k_read_immediate_32(A) m68ki_read_program_32(A)

#define m68k_read_pcrelative_8(A) m68ki_read_program_8(A)
#define m68k_read_pcrelative_16(A) m68ki_read_program_16(A)
#define m68k_read_pcrelative_32(A) m68ki_read_program_32(A)
#endif /* M68K_SEPARATE_READS */


/* Enable or disable callback functions */
#if M68K_EMULATE_INT_ACK
	#if M68K_EMULATE_INT_ACK == OPT_SPECIFY_HANDLER
		#define m68ki_int_ack(A) M68K_INT_ACK_CALLBACK(A)
	#else
		#define m68ki_int_ack(A) CALLBACK_INT_ACK(A)
	#endif
#else
	/* Default action is to used autovector mode, which is most common */
	#define m68ki_int_ack(A) M68K_INT_ACK_AUTOVECTOR
#endif /* M68K_EMULATE_INT_ACK */

#if M68K_EMULATE_BKPT_ACK
	#if M68K_EMULATE_BKPT_ACK == OPT_SPECIFY_HANDLER
		#define m68ki_bkpt_ack(A) M68K_BKPT_ACK_CALLBACK(A)
	#else
		#define m68ki_bkpt_ack(A) CALLBACK_BKPT_ACK(A)
	#endif
#else
	#define m68ki_bkpt_ack(A)
#endif /* M68K_EMULATE_BKPT_ACK */

#if M68K_EMULATE_RESET
	#if M68K_EMULATE_RESET == OPT_SPECIFY_HANDLER
		#define m68ki_output_reset() M68K_RESET_CALLBACK()
	#else
		#define m68ki_output_reset() CALLBACK_RESET_INSTR()
	#endif
#else
	#define m68ki_output_reset()
#endif /* M68K_EMULATE_RESET */

#if M68K_CMPILD_HAS_CALLBACK
	#if M68K_CMPILD_HAS_CALLBACK == OPT_SPECIFY_HANDLER
		#define m68ki_cmpild_callback(v,r) M68K_CMPILD_CALLBACK(v,r)
	#else
		#define m68ki_cmpild_callback(v,r) CALLBACK_CMPILD_INSTR(v,r)
	#endif
#else
	#define m68ki_cmpild_callback(v,r)
#endif /* M68K_CMPILD_HAS_CALLBACK */

#if M68K_RTE_HAS_CALLBACK
	#if M68K_RTE_HAS_CALLBACK == OPT_SPECIFY_HANDLER
		#define m68ki_rte_callback() M68K_RTE_CALLBACK()
	#else
		#define m68ki_rte_callback() CALLBACK_RTE_INSTR()
	#endif
#else
	#define m68ki_rte_callback()
#endif /* M68K_RTE_HAS_CALLBACK */

#if M68K_TAS_HAS_CALLBACK
	#if M68K_TAS_HAS_CALLBACK == OPT_SPECIFY_HANDLER
		#define m68ki_tas_callback() M68K_TAS_CALLBACK()
	#else
		#define m68ki_tas_callback() CALLBACK_TAS_INSTR()
	#endif
#else
	#define m68ki_tas_callback() 1
#endif /* M68K_TAS_HAS_CALLBACK */

#if M68K_ILLG_HAS_CALLBACK
	#if M68K_ILLG_HAS_CALLBACK == OPT_SPECIFY_HANDLER
		#define m68ki_illg_callback(opcode) M68K_ILLG_CALLBACK(opcode)
	#else
		#define m68ki_illg_callback(opcode) CALLBACK_ILLG_INSTR(opcode)
	#endif
#else
	#define m68ki_illg_callback(opcode) 0 // Default is 0 = not handled, exception will occur
#endif /* M68K_ILLG_HAS_CALLBACK */

#if M68K_INSTRUCTION_HOOK
	#if M68K_INSTRUCTION_HOOK == OPT_SPECIFY_HANDLER
		#define m68ki_instr_hook(pc) M68K_INSTRUCTION_CALLBACK(pc)
	#else
		#define m68ki_instr_hook(pc) CALLBACK_INSTR_HOOK(pc)
	#endif
#else
	#define m68ki_instr_hook(pc)
#endif /* M68K_INSTRUCTION_HOOK */

#if M68K_MONITOR_PC
	#if M68K_MONITOR_PC == OPT_SPECIFY_HANDLER
		#define m68ki_pc_changed(A) M68K_SET_PC_CALLBACK(ADDRESS_68K(A))
	#else
		#define m68ki_pc_changed(A) CALLBACK_PC_CHANGED(ADDRESS_68K(A))
	#endif
#else
	#define m68ki_pc_changed(A)
#endif /* M68K_MONITOR_PC */


/* Enable or disable function code emulation */
#if M68K_EMULATE_FC
	#if M68K_EMULATE_FC == OPT_SPECIFY_HANDLER
		#define m68ki_set_fc(A) M68K_SET_FC_CALLBACK(A)
	#else
		#define m68ki_set_fc(A) CALLBACK_SET_FC(A)
	#endif
	#define m68ki_use_data_space() m68ki_address_space = FUNCTION_CODE_USER_DATA
	#define m68ki_use_program_space() m68ki_address_space = FUNCTION_CODE_USER_PROGRAM
	#define m68ki_get_address_space() m68ki_address_space
#else
	#define m68ki_set_fc(A)
	#define m68ki_use_data_space()
	#define m68ki_use_program_space()
	#define m68ki_get_address_space() FUNCTION_CODE_USER_DATA
#endif /* M68K_EMULATE_FC */


/* Enable or disable trace emulation */
#if M68K_EMULATE_TRACE
	/* Initiates trace checking before each instruction (t1) */
	#define m68ki_trace_t1() m68ki_tracing = FLAG_T1
	/* adds t0 to trace checking if we encounter change of flow */
	#define m68ki_trace_t0() m68ki_tracing |= FLAG_T0
	/* Clear all tracing */
	#define m68ki_clear_trace() m68ki_tracing = 0
	/* Cause a trace exception if we are tracing */
	#define m68ki_exception_if_trace() if(m68ki_tracing) m68ki_exception_trace()
#else
	#define m68ki_trace_t1()
	#define m68ki_trace_t0()
	#define m68ki_clear_trace()
	#define m68ki_exception_if_trace()
#endif /* M68K_EMULATE_TRACE */



/* Address error */
#if M68K_EMULATE_ADDRESS_ERROR
	#include <setjmp.h>

/* sigjmp() on Mac OS X and *BSD in general saves signal contexts and is super-slow, use sigsetjmp() to tell it not to */
#ifdef _BSD_SETJMP_H
extern sigjmp_buf m68ki_aerr_trap;
#define m68ki_set_address_error_trap(m68k) \
	if(sigsetjmp(m68ki_aerr_trap, 0) != 0) \
	{ \
		m68ki_exception_address_error(m68k); \
		if(CPU_STOPPED) \
		{ \
			if (m68ki_remaining_cycles > 0) \
				m68ki_remaining_cycles = 0; \
			return m68ki_initial_cycles; \
		} \
	}

#define m68ki_check_address_error(ADDR, WRITE_MODE, FC) \
	if((ADDR)&1) \
	{ \
		m68ki_aerr_address = ADDR; \
		m68ki_aerr_write_mode = WRITE_MODE; \
		m68ki_aerr_fc = FC; \
		siglongjmp(m68ki_aerr_trap, 1); \
	}
#else
extern jmp_buf m68ki_aerr_trap;
	#define m68ki_set_address_error_trap() \
		if(setjmp(m68ki_aerr_trap) != 0) \
		{ \
			m68ki_exception_address_error(); \
			if(CPU_STOPPED) \
			{ \
				SET_CYCLES(0); \
				return m68ki_initial_cycles; \
			} \
			/* ensure we don't re-enter execution loop after an
			   address error if there's no more cycles remaining */ \
			if(GET_CYCLES() <= 0) \
			{ \
				/* return how many clocks we used */ \
				return m68ki_initial_cycles - GET_CYCLES(); \
			} \
		}

	#define m68ki_check_address_error(ADDR, WRITE_MODE, FC) \
		if((ADDR)&1) \
		{ \
			m68ki_aerr_address = ADDR; \
			m68ki_aerr_write_mode = WRITE_MODE; \
			m68ki_aerr_fc = FC; \
			longjmp(m68ki_aerr_trap, 1); \
		}
#endif

	#define m68ki_check_address_error_010_less(ADDR, WRITE_MODE, FC) \
		if (CPU_TYPE_IS_010_LESS(CPU_TYPE)) \
		{ \
			m68ki_check_address_error(ADDR, WRITE_MODE, FC) \
		}
#else
	#define m68ki_set_address_error_trap()
	#define m68ki_check_address_error(ADDR, WRITE_MODE, FC)
	#define m68ki_check_address_error_010_less(ADDR, WRITE_MODE, FC)
#endif /* M68K_ADDRESS_ERROR */

/* Logging */
#if M68K_LOG_ENABLE
	#include <stdio.h>
	extern FILE* M68K_LOG_FILEHANDLE
	extern const char *const m68ki_cpu_names[];

	#define M68K_DO_LOG(A) if(M68K_LOG_FILEHANDLE) fprintf A
	#if M68K_LOG_1010_1111
		#define M68K_DO_LOG_EMU(A) if(M68K_LOG_FILEHANDLE) fprintf A
	#else
		#define M68K_DO_LOG_EMU(A)
	#endif
#else
	#define M68K_DO_LOG(A)
	#define M68K_DO_LOG_EMU(A)
#endif



/* -------------------------- EA / Operand Access ------------------------- */

/*
 * The general instruction format follows this pattern:
 * .... XXX. .... .YYY
 * where XXX is register X and YYY is register Y
 */
/* Data Register Isolation */
#define DX (REG_D[(REG_IR >> 9) & 7])
#define DY (REG_D[REG_IR & 7])
/* Address Register Isolation */
#define AX (REG_A[(REG_IR >> 9) & 7])
#define AY (REG_A[REG_IR & 7])


/* Effective Address Calculations */
#define EA_AY_AI_8()   AY                                    /* address register indirect */
#define EA_AY_AI_16()  EA_AY_AI_8()
#define EA_AY_AI_32()  EA_AY_AI_8()
#define EA_AY_PI_8()   (AY++)                                /* postincrement (size = byte) */
#define EA_AY_PI_16()  ((AY+=2)-2)                           /* postincrement (size = word) */
#define EA_AY_PI_32()  ((AY+=4)-4)                           /* postincrement (size = long) */
#define EA_AY_PD_8()   (--AY)                                /* predecrement (size = byte) */
#define EA_AY_PD_16()  (AY-=2)                               /* predecrement (size = word) */
#define EA_AY_PD_32()  (AY-=4)                               /* predecrement (size = long) */
#define EA_AY_DI_8()   (AY+MAKE_INT_16(m68ki_read_imm_16())) /* displacement */
#define EA_AY_DI_16()  EA_AY_DI_8()
#define EA_AY_DI_32()  EA_AY_DI_8()
#define EA_AY_IX_8()   m68ki_get_ea_ix(AY)                   /* indirect + index */
#define EA_AY_IX_16()  EA_AY_IX_8()
#define EA_AY_IX_32()  EA_AY_IX_8()

#define EA_AX_AI_8()   AX
#define EA_AX_AI_16()  EA_AX_AI_8()
#define EA_AX_AI_32()  EA_AX_AI_8()
#define EA_AX_PI_8()   (AX++)
#define EA_AX_PI_16()  ((AX+=2)-2)
#define EA_AX_PI_32()  ((AX+=4)-4)
#define EA_AX_PD_8()   (--AX)
#define EA_AX_PD_16()  (AX-=2)
#define EA_AX_PD_32()  (AX-=4)
#define EA_AX_DI_8()   (AX+MAKE_INT_16(m68ki_read_imm_16()))
#define EA_AX_DI_16()  EA_AX_DI_8()
#define EA_AX_DI_32()  EA_AX_DI_8()
#define EA_AX_IX_8()   m68ki_get_ea_ix(AX)
#define EA_AX_IX_16()  EA_AX_IX_8()
#define EA_AX_IX_32()  EA_AX_IX_8()

#define EA_A7_PI_8()   ((REG_A[7]+=2)-2)
#define EA_A7_PD_8()   (REG_A[7]-=2)

#define EA_AW_8()      MAKE_INT_16(m68ki_read_imm_16())      /* absolute word */
#define EA_AW_16()     EA_AW_8()
#define EA_AW_32()     EA_AW_8()
#define EA_AL_8()      m68ki_read_imm_32()                   /* absolute long */
#define EA_AL_16()     EA_AL_8()
#define EA_AL_32()     EA_AL_8()
#define EA_PCDI_8()    m68ki_get_ea_pcdi()                   /* pc indirect + displacement */
#define EA_PCDI_16()   EA_PCDI_8()
#define EA_PCDI_32()   EA_PCDI_8()
#define EA_PCIX_8()    m68ki_get_ea_pcix()                   /* pc indirect + index */
#define EA_PCIX_16()   EA_PCIX_8()
#define EA_PCIX_32()   EA_PCIX_8()


#define OPER_I_8()     m68ki_read_imm_8()
#define OPER_I_16()    m68ki_read_imm_16()
#define OPER_I_32()    m68ki_read_imm_32()



/* --------------------------- Status Register ---------------------------- */

/* Flag Calculation Macros */
#define CFLAG_8(A) (A)
#define CFLAG_16(A) ((A)>>8)

#if M68K_INT_GT_32_BIT
	#define CFLAG_ADD_32(S, D, R) ((R)>>24)
	#define CFLAG_SUB_32(S, D, R) ((R)>>24)
	#define CFLAG_ADDX_32(S, D, R) ((R)>>24)
	#define CFLAG_SUBX_32(S, D, R) ((R)>>24)
#else
	#define CFLAG_ADD_32(S, D, R) ((uint32)(R) < (uint32)(D) ? CFLAG_SET : CFLAG_CLEAR)
	#define CFLAG_SUB_32(S, D, R) ((uint32)(D) < (uint32)(S) ? CFLAG_SET : CFLAG_CLEAR)
	#define CFLAG_ADDX_32(S, D, R) (((S & D) | (~R & (S | D)))>>23)
	#define CFLAG_SUBX_32(S, D, R) (((S & R) | (~D & (S | R)))>>23)
#endif /* M68K_INT_GT_32_BIT */

#define VFLAG_ADD_8(S, D, R) ((S^R) & (D^R))
#define VFLAG_ADD_16(S, D, R) (((S^R) & (D^R))>>8)
#define VFLAG_ADD_32(S, D, R) (((S^R) & (D^R))>>24)

#define VFLAG_SUB_8(S, D, R) ((S^D) & (R^D))
#define VFLAG_SUB_16(S, D, R) (((S^D) & (R^D))>>8)
#define VFLAG_SUB_32(S, D, R) (((S^D) & (R^D))>>24)

#define NFLAG_8(A) (A)
#define NFLAG_16(A) ((A)>>8)
#define NFLAG_32(A) ((A)>>24)
#define NFLAG_64(A) ((A)>>56)

#if defined(__BYTE_ORDER__) && __BYTE_ORDER__ == __ORDER_LITTLE_ENDIAN__
/* Set N, V and C in one 32-bit store to nvc_flags */
#define M68K_SET_NVC_N00(n) (m68ki_cpu.nvc_flags = (uint8)(n))
#define M68K_SET_NVC_000()  (m68ki_cpu.nvc_flags = 0)
#define M68K_SET_NVC(n, v, c) \
	(m68ki_cpu.nvc_flags = (uint32)(uint8)(n) | ((uint32)(uint8)(v) << 8) | ((uint32)(uint16)(c) << 16))
#define M68K_SET_NVCX(n, v, c) do { \
	uint _m68k_c = (uint)(c); \
	m68ki_cpu.nvc_flags = (uint32)(uint8)(n) | ((uint32)(uint8)(v) << 8) | ((uint32)(uint16)_m68k_c << 16); \
	m68ki_cpu.x_flag = (uint16)_m68k_c; \
} while (0)
#else
#define M68K_SET_NVC_N00(n) do { FLAG_N = (n); FLAG_V = VFLAG_CLEAR; FLAG_C = CFLAG_CLEAR; } while (0)
#define M68K_SET_NVC_000()  do { FLAG_N = NFLAG_CLEAR; FLAG_V = VFLAG_CLEAR; FLAG_C = CFLAG_CLEAR; } while (0)
#define M68K_SET_NVC(n, v, c) do { FLAG_N = (n); FLAG_V = (v); FLAG_C = (c); } while (0)
#define M68K_SET_NVCX(n, v, c) do { uint _m68k_c = (uint)(c); FLAG_N = (n); FLAG_V = (v); FLAG_C = _m68k_c; FLAG_X = _m68k_c; } while (0)
#endif

#define ZFLAG_8(A) MASK_OUT_ABOVE_8(A)
#define ZFLAG_16(A) MASK_OUT_ABOVE_16(A)
#define ZFLAG_32(A) MASK_OUT_ABOVE_32(A)


/* Flag values */
#define NFLAG_SET   0x80
#define NFLAG_CLEAR 0
#define CFLAG_SET   0x100
#define CFLAG_CLEAR 0
#define XFLAG_SET   0x100
#define XFLAG_CLEAR 0
#define VFLAG_SET   0x80
#define VFLAG_CLEAR 0
#define ZFLAG_SET   0
#define ZFLAG_CLEAR 0xffffffff

#define SFLAG_SET   4
#define SFLAG_CLEAR 0
#define MFLAG_SET   2
#define MFLAG_CLEAR 0

/* Turn flag values into 1 or 0 */
#define XFLAG_AS_1() ((FLAG_X>>8)&1)
#define NFLAG_AS_1() ((FLAG_N>>7)&1)
#define VFLAG_AS_1() ((FLAG_V>>7)&1)
#define ZFLAG_AS_1() (!FLAG_Z)
#define CFLAG_AS_1() ((FLAG_C>>8)&1)


/* Conditions */
#define COND_CS() (FLAG_C&0x100)
#define COND_CC() (!COND_CS())
#define COND_VS() (FLAG_V&0x80)
#define COND_VC() (!COND_VS())
#define COND_NE() FLAG_Z
#define COND_EQ() (!COND_NE())
#define COND_MI() (FLAG_N&0x80)
#define COND_PL() (!COND_MI())
#define COND_LT() ((FLAG_N^FLAG_V)&0x80)
#define COND_GE() (!COND_LT())
#define COND_HI() (COND_CC() && COND_NE())
#define COND_LS() (COND_CS() || COND_EQ())
#define COND_GT() (COND_GE() && COND_NE())
#define COND_LE() (COND_LT() || COND_EQ())

/* Reversed conditions */
#define COND_NOT_CS() COND_CC()
#define COND_NOT_CC() COND_CS()
#define COND_NOT_VS() COND_VC()
#define COND_NOT_VC() COND_VS()
#define COND_NOT_NE() COND_EQ()
#define COND_NOT_EQ() COND_NE()
#define COND_NOT_MI() COND_PL()
#define COND_NOT_PL() COND_MI()
#define COND_NOT_LT() COND_GE()
#define COND_NOT_GE() COND_LT()
#define COND_NOT_HI() COND_LS()
#define COND_NOT_LS() COND_HI()
#define COND_NOT_GT() COND_LE()
#define COND_NOT_LE() COND_GT()

/* Not real conditions, but here for convenience */
#define COND_XS() (FLAG_X&0x100)
#define COND_XC() (!COND_XS)


/* Get the condition code register */
#define m68ki_get_ccr() ((COND_XS() >> 4) | \
						 (COND_MI() >> 4) | \
						 (COND_EQ() << 2) | \
						 (COND_VS() >> 6) | \
						 (COND_CS() >> 8))

/* Get the status register */
#define m68ki_get_sr() ( FLAG_T1              | \
						 FLAG_T0              | \
						(FLAG_S        << 11) | \
						(FLAG_M        << 11) | \
						 FLAG_INT_MASK        | \
						 m68ki_get_ccr())



/* ---------------------------- Cycle Counting ---------------------------- */

#define ADD_CYCLES(A)    m68ki_remaining_cycles += (A)
#if M68K_CYCLE_COUNTING
#define USE_CYCLES(A)    m68ki_remaining_cycles -= (A)
#else
/* mac030: without cycle counting every instruction costs a flat
 * CYC_INSTRUCTION, charged in m68k_execute's loop; the handlers' extra
 * charges (branches, dbf, shifts) only cost a load and a store each */
#define USE_CYCLES(A)    ((void)0)
#endif
#define SET_CYCLES(A)    m68ki_remaining_cycles = A
#define GET_CYCLES()     m68ki_remaining_cycles
#define USE_ALL_CYCLES() m68ki_remaining_cycles %= CYC_INSTRUCTION(REG_IR)



/* ----------------------------- Read / Write ----------------------------- */

/* Read from the current address space */
#define m68ki_read_8(A)  m68ki_read_8_fc (A, FLAG_S | m68ki_get_address_space())
#define m68ki_read_16(A) m68ki_read_16_fc(A, FLAG_S | m68ki_get_address_space())
#define m68ki_read_32(A) m68ki_read_32_fc(A, FLAG_S | m68ki_get_address_space())

/* Write to the current data space */
#define m68ki_write_8(A, V)  m68ki_write_8_fc (A, FLAG_S | FUNCTION_CODE_USER_DATA, V)
#define m68ki_write_16(A, V) m68ki_write_16_fc(A, FLAG_S | FUNCTION_CODE_USER_DATA, V)
#define m68ki_write_32(A, V) m68ki_write_32_fc(A, FLAG_S | FUNCTION_CODE_USER_DATA, V)

#if M68K_SIMULATE_PD_WRITES
#define m68ki_write_32_pd(A, V) m68ki_write_32_pd_fc(A, FLAG_S | FUNCTION_CODE_USER_DATA, V)
#else
#define m68ki_write_32_pd(A, V) m68ki_write_32_fc(A, FLAG_S | FUNCTION_CODE_USER_DATA, V)
#endif

/* Map PC-relative reads */
#define m68ki_read_pcrel_8(A) m68k_read_pcrelative_8(A)
#define m68ki_read_pcrel_16(A) m68k_read_pcrelative_16(A)
#define m68ki_read_pcrel_32(A) m68k_read_pcrelative_32(A)

/* Read from the program space */
#define m68ki_read_program_8(A) 	m68ki_read_8_fc(A, FLAG_S | FUNCTION_CODE_USER_PROGRAM)
#define m68ki_read_program_16(A) 	m68ki_read_16_fc(A, FLAG_S | FUNCTION_CODE_USER_PROGRAM)
#define m68ki_read_program_32(A) 	m68ki_read_32_fc(A, FLAG_S | FUNCTION_CODE_USER_PROGRAM)

/* Read from the data space */
#define m68ki_read_data_8(A) 	m68ki_read_8_fc(A, FLAG_S | FUNCTION_CODE_USER_DATA)
#define m68ki_read_data_16(A) 	m68ki_read_16_fc(A, FLAG_S | FUNCTION_CODE_USER_DATA)
#define m68ki_read_data_32(A) 	m68ki_read_32_fc(A, FLAG_S | FUNCTION_CODE_USER_DATA)



/* ======================================================================== */
/* =============================== PROTOTYPES ============================= */
/* ======================================================================== */

typedef union
{
	uint64 i;
	double f;
} fp_reg;

typedef struct
{
	/* Most-used items at the front (offset 0..124 fits Thumb 16-bit ldr/str).
	 * dar[16] at offset 0 lets REG_D[x] index [r4, x, lsl #2] in one insn;
	 * n_flag/v_flag/c_flag packed in one aligned word lets GCC merge N+V=0+C=0
	 * stores into a single 32-bit str. */
	uint dar[16];      /* Data and Address Registers (0..63) */
	uint not_z_flag;   /* Zero, inverted for speedups (64) */
	union {
		uint32 nvc_flags;  /* Packed N(byte 0), V(byte 1), C(halfword 2..3) */
		struct {
			uint8 n_flag;      /* Negative, bit 7 (68) */
			uint8 v_flag;      /* Overflow, bit 7 (69) */
			uint16 c_flag;     /* Carry, bit 8 (70) */
		};
	};
	uint16 x_flag;     /* Extend, bit 8 (72) */
	uint8 s_flag;      /* Supervisor (74) */
	uint8 m_flag;      /* Master/Interrupt state (75) */
	uint ir;           /* Instruction Register (76) */
	uint ppc;          /* Previous program counter (80) */
	uint pc;           /* Program Counter (84) */
	uint vbr;          /* Vector Base Register (m68010+) (88) */
	uint int_mask;     /* I0-I2 (92) */
	uint int_level;    /* State of interrupt pins IPL0-IPL2 (96) */
	uint stopped;      /* Stopped state (100) */
	uint t1_flag;      /* Trace 1 (104) */
	uint t0_flag;      /* Trace 0 (108) */
#ifndef M68K_FIXED_CPU_TYPE
	uint cpu_type;     /* CPU Type: 68000, 68008, 68010, 68EC020, 68020, 68EC030, 68030, 68EC040, or 68040 */
#endif
#ifdef M68K_BUS_ERR_ENABLE
	uint dar_save[16];  /* Saved Data and Address Registers (pushed onto the
						   stack when a bus error occurs)*/
#endif
	uint sp[7];        /* User, Interrupt, and Master Stack Pointers */
	uint sfc;          /* Source Function Code Register (m68010+) */
	uint dfc;          /* Destination Function Code Register (m68010+) */
	uint cacr;         /* Cache Control Register (m68020, unemulated) */
	uint caar;         /* Cache Address Register (m68020, unemulated) */
	floatx80 fpr[8];     /* FPU Data Register (m68030/040) */
	uint fpiar;        /* FPU Instruction Address Register (m68040) */
	uint fpsr;         /* FPU Status Register (m68040) */
	uint fpcr;         /* FPU Control Register (m68040) */
	uint pref_addr;    /* Last prefetch address */
	uint pref_data;    /* Data in the prefetch queue */
	uint address_mask; /* Available address pins */
	uint sr_mask;      /* Implemented status register bits */
	uint instr_mode;   /* Stores whether we are in instruction mode or group 0/1 exception mode */
	uint run_mode;     /* Stores whether we are processing a reset, bus error, address error, or something else */
	int    has_pmmu;     /* Indicates if a PMMU available (yes on 030, 040, no on EC030) */
	int    pmmu_enabled; /* Indicates if the PMMU is enabled */
	int    fpu_just_reset; /* Indicates the FPU was just reset */
	uint reset_cycles;

	/* Clocks required for instructions / exceptions */
	uint cyc_bcc_notake_b;
	uint cyc_bcc_notake_w;
	uint cyc_dbcc_f_noexp;
	uint cyc_dbcc_f_exp;
	uint cyc_scc_r_true;
	uint cyc_movem_w;
	uint cyc_movem_l;
	uint cyc_shift;
	uint cyc_reset;

	/* Virtual IRQ lines state */
	uint virq_state;
	uint nmi_pending;

	/* PMMU registers */
	uint mmu_crp_aptr, mmu_crp_limit;
	uint mmu_srp_aptr, mmu_srp_limit;
	uint mmu_tc;
	uint16 mmu_sr;

	const uint8* cyc_instruction;
	const uint8* cyc_exception;

	/* Callbacks to host */
	int  (*int_ack_callback)(int int_line);           /* Interrupt Acknowledge */
	void (*bkpt_ack_callback)(unsigned int data);     /* Breakpoint Acknowledge */
	void (*reset_instr_callback)(void);               /* Called when a RESET instruction is encountered */
 	void (*cmpild_instr_callback)(unsigned int, int); /* Called when a CMPI.L #v, Dn instruction is encountered */
 	void (*rte_instr_callback)(void);                 /* Called when a RTE instruction is encountered */
	int  (*tas_instr_callback)(void);                 /* Called when a TAS instruction is encountered, allows / disallows writeback */
	int  (*illg_instr_callback)(int);                 /* Called when an illegal instruction is encountered, allows handling */
	void (*pc_changed_callback)(unsigned int new_pc); /* Called when the PC changes by a large amount */
	void (*set_fc_callback)(unsigned int new_fc);     /* Called when the CPU function code changes */
	void (*instr_hook_callback)(unsigned int pc);     /* Called every instruction cycle prior to execution */

} m68ki_cpu_core;


extern m68ki_cpu_core m68ki_cpu;
extern sint           m68ki_remaining_cycles;

#if MAC030_GREG_TU
/* mac030: in the files that run instructions (the handlers and the run
 * loop, m68kexec.c), the CPU pointer, PC, IR, cycle count and cached
 * PC-to-host offset live in callee-saved registers instead of memory.
 * Everything else (m68kcpu.c's API, musashi_regs.c, Basilisk) uses the
 * struct, so the registers are written back before any call out that may
 * read or change CPU state and reloaded after (m68kexec.c's wrappers), and
 * m68k_execute enters the loop through a trampoline that saves r4-r6,r8,r9. */
#include <stdint.h>
extern m68ki_cpu_core m68ki_cpu_mem __asm__("m68ki_cpu");
extern sint           m68ki_cycles_mem __asm__("m68ki_remaining_cycles");
register m68ki_cpu_core *greg_cpu    __asm__("r4");
register unsigned int    greg_pc     __asm__("r5");
register unsigned int    greg_ir     __asm__("r6");
register sint            greg_cyc    __asm__("r8");	/* r7 is Thumb's frame pointer */
register uintptr_t       greg_pcbase __asm__("r9");	/* host_base - mac_base for current PC region */
extern const uint16 mac030_bad_pc_insn[2];
static inline uintptr_t mac030_calc_pcbase(unsigned int pc)
{
	if (__builtin_expect(pc < MAC030_RAM_SZ, 1))
		return (uintptr_t)MAC030_RAM_PTR;
	if (__builtin_expect(pc - MAC030_RAM_SZ < MAC030_ROM_SZ, 1))
		return (uintptr_t)MAC030_ROM_PTR - MAC030_RAM_SZ;
	return (uintptr_t)mac030_bad_pc_insn - (uintptr_t)pc;
}
#define m68ki_cpu              (*greg_cpu)
#define m68ki_remaining_cycles greg_cyc
#define MAC030_GREG_SPILL() (m68ki_cpu_mem.pc = greg_pc, m68ki_cpu_mem.ir = greg_ir, m68ki_cycles_mem = greg_cyc)
#define MAC030_GREG_LOAD()  (greg_cpu = &m68ki_cpu_mem, greg_pc = m68ki_cpu_mem.pc, \
			     greg_ir = m68ki_cpu_mem.ir, greg_cyc = m68ki_cycles_mem, \
			     greg_pcbase = mac030_calc_pcbase(greg_pc))
#undef m68ki_pc_changed
#define m68ki_pc_changed(A) (greg_pcbase = mac030_calc_pcbase(A))
#endif
extern uint           m68ki_tracing;
extern const uint8    m68ki_shift_8_table[];
extern const uint16   m68ki_shift_16_table[];
extern const uint     m68ki_shift_32_table[];
extern const uint8    m68ki_exception_cycle_table[][256];
extern uint           m68ki_address_space;
extern const uint8    m68ki_ea_idx_cycle_table[];

extern uint           m68ki_aerr_address;
extern uint           m68ki_aerr_write_mode;
extern uint           m68ki_aerr_fc;

/* Forward declarations to keep some of the macros happy */
static inline uint m68ki_read_16_fc (uint address, uint fc);
static inline uint m68ki_read_32_fc (uint address, uint fc);
static inline uint m68ki_get_ea_ix(uint An);
static inline void m68ki_check_interrupts(void);            /* ASG: check for interrupts */

/* quick disassembly (used for logging) */
char* m68ki_disassemble_quick(unsigned int pc, unsigned int cpu_type);


/* ======================================================================== */
/* =========================== UTILITY FUNCTIONS ========================== */
/* ======================================================================== */


/* ---------------------------- Read Immediate ---------------------------- */

extern uint pmmu_translate_addr(uint addr_in);

/* Handles all immediate reads, does address error check, function code setting,
 * and prefetching if they are enabled in m68kconf.h
 */
static inline uint m68ki_read_imm_16(void)
{
	m68ki_set_fc(FLAG_S | FUNCTION_CODE_USER_PROGRAM); /* auto-disable (see m68kcpu.h) */
	m68ki_check_address_error(REG_PC, MODE_READ, FLAG_S | FUNCTION_CODE_USER_PROGRAM); /* auto-disable (see m68kcpu.h) */

#if M68K_SEPARATE_READS
#if M68K_EMULATE_PMMU
	if (PMMU_ENABLED)
	    address = pmmu_translate_addr(address);
#endif
#endif

#if M68K_EMULATE_PREFETCH
{
	uint result;
	if(REG_PC != CPU_PREF_ADDR)
	{
		CPU_PREF_ADDR = REG_PC;
		CPU_PREF_DATA = m68k_read_immediate_16(ADDRESS_68K(CPU_PREF_ADDR));
	}
	result = MASK_OUT_ABOVE_16(CPU_PREF_DATA);
	REG_PC += 2;
	CPU_PREF_ADDR = REG_PC;
	CPU_PREF_DATA = m68k_read_immediate_16(ADDRESS_68K(CPU_PREF_ADDR));
	return result;
}
#elif MAC030_GREG_TU
	uint pc = REG_PC;
	REG_PC = pc + 2;
	return mac030_be16((const unsigned char *)(greg_pcbase + pc));
#else
	REG_PC += 2;
	return m68k_read_immediate_16(ADDRESS_68K(REG_PC-2));
#endif /* M68K_EMULATE_PREFETCH */
}

/* Read an opcode.  Properties:  always aligned! */
static inline uint m68ki_read_opcode_16(void)
{
	/* FIXME: fc, check addr err, check PMMU, etc. */
#if MAC030_GREG_TU
	uint pc = REG_PC;
	REG_PC = pc + 2;
	return mac030_be16((const unsigned char *)(greg_pcbase + pc));
#else
	REG_PC += 2;
	return m68k_read_instr_16(ADDRESS_68K(REG_PC-2));
#endif
}

static inline uint m68ki_peek_imm_16(void)
{
#if MAC030_GREG_TU
	return mac030_be16((const unsigned char *)(greg_pcbase + REG_PC));
#else
	return m68k_read_immediate_16(ADDRESS_68K(REG_PC));
#endif
}

static inline uint m68ki_read_imm_8(void)
{
	/* map read immediate 8 to read immediate 16 */
	return MASK_OUT_ABOVE_8(m68ki_read_imm_16());
}

static inline uint m68ki_read_imm_32(void)
{
#if M68K_SEPARATE_READS
#if M68K_EMULATE_PMMU
	if (PMMU_ENABLED)
	    address = pmmu_translate_addr(address);
#endif
#endif

#if M68K_EMULATE_PREFETCH
	uint temp_val;

	m68ki_set_fc(FLAG_S | FUNCTION_CODE_USER_PROGRAM); /* auto-disable (see m68kcpu.h) */
	m68ki_check_address_error(REG_PC, MODE_READ, FLAG_S | FUNCTION_CODE_USER_PROGRAM); /* auto-disable (see m68kcpu.h) */

	if(REG_PC != CPU_PREF_ADDR)
	{
		CPU_PREF_ADDR = REG_PC;
		CPU_PREF_DATA = m68k_read_immediate_16(ADDRESS_68K(CPU_PREF_ADDR));
	}
	temp_val = MASK_OUT_ABOVE_16(CPU_PREF_DATA);
	REG_PC += 2;
	CPU_PREF_ADDR = REG_PC;
	CPU_PREF_DATA = m68k_read_immediate_16(ADDRESS_68K(CPU_PREF_ADDR));

	temp_val = MASK_OUT_ABOVE_32((temp_val << 16) | MASK_OUT_ABOVE_16(CPU_PREF_DATA));
	REG_PC += 2;
	CPU_PREF_ADDR = REG_PC;
	CPU_PREF_DATA = m68k_read_immediate_16(ADDRESS_68K(CPU_PREF_ADDR));

	return temp_val;
#elif MAC030_GREG_TU
	uint pc = REG_PC;
	REG_PC = pc + 4;
	return mac030_be32((const unsigned char *)(greg_pcbase + pc));
#else
	m68ki_set_fc(FLAG_S | FUNCTION_CODE_USER_PROGRAM); /* auto-disable (see m68kcpu.h) */
	m68ki_check_address_error(REG_PC, MODE_READ, FLAG_S | FUNCTION_CODE_USER_PROGRAM); /* auto-disable (see m68kcpu.h) */
	REG_PC += 4;
	return m68k_read_immediate_32(ADDRESS_68K(REG_PC-4));
#endif /* M68K_EMULATE_PREFETCH */
}

/* ------------------------- Top level read/write ------------------------- */

/* Handles all memory accesses (except for immediate reads if they are
 * configured to use separate functions in m68kconf.h).
 * All memory accesses must go through these top level functions.
 * These functions will also check for address error and set the function
 * code if they are enabled in m68kconf.h.
 */
static inline uint m68ki_read_8_fc(uint address, uint fc)
{
	(void)fc;
	m68ki_set_fc(fc); /* auto-disable (see m68kcpu.h) */

#if M68K_EMULATE_PMMU
	if (PMMU_ENABLED)
	    address = pmmu_translate_addr(address);
#endif

	return m68k_read_memory_8(ADDRESS_68K(address));
}
static inline uint m68ki_read_16_fc(uint address, uint fc)
{
	(void)fc;
	m68ki_set_fc(fc); /* auto-disable (see m68kcpu.h) */
	m68ki_check_address_error_010_less(address, MODE_READ, fc); /* auto-disable (see m68kcpu.h) */

#if M68K_EMULATE_PMMU
	if (PMMU_ENABLED)
	    address = pmmu_translate_addr(address);
#endif

	return m68k_read_memory_16(ADDRESS_68K(address));
}
static inline uint m68ki_read_32_fc(uint address, uint fc)
{
	(void)fc;
	m68ki_set_fc(fc); /* auto-disable (see m68kcpu.h) */
	m68ki_check_address_error_010_less(address, MODE_READ, fc); /* auto-disable (see m68kcpu.h) */

#if M68K_EMULATE_PMMU
	if (PMMU_ENABLED)
	    address = pmmu_translate_addr(address);
#endif

	return m68k_read_memory_32(ADDRESS_68K(address));
}

static inline void m68ki_write_8_fc(uint address, uint fc, uint value)
{
	(void)fc;
	m68ki_set_fc(fc); /* auto-disable (see m68kcpu.h) */

#if M68K_EMULATE_PMMU
	if (PMMU_ENABLED)
	    address = pmmu_translate_addr(address);
#endif

	m68k_write_memory_8(ADDRESS_68K(address), value);
}
static inline void m68ki_write_16_fc(uint address, uint fc, uint value)
{
	(void)fc;
	m68ki_set_fc(fc); /* auto-disable (see m68kcpu.h) */
	m68ki_check_address_error_010_less(address, MODE_WRITE, fc); /* auto-disable (see m68kcpu.h) */

#if M68K_EMULATE_PMMU
	if (PMMU_ENABLED)
	    address = pmmu_translate_addr(address);
#endif

	m68k_write_memory_16(ADDRESS_68K(address), value);
}
static inline void m68ki_write_32_fc(uint address, uint fc, uint value)
{
	(void)fc;
	m68ki_set_fc(fc); /* auto-disable (see m68kcpu.h) */
	m68ki_check_address_error_010_less(address, MODE_WRITE, fc); /* auto-disable (see m68kcpu.h) */

#if M68K_EMULATE_PMMU
	if (PMMU_ENABLED)
	    address = pmmu_translate_addr(address);
#endif

	m68k_write_memory_32(ADDRESS_68K(address), value);
}

#if M68K_SIMULATE_PD_WRITES
static inline void m68ki_write_32_pd_fc(uint address, uint fc, uint value)
{
	(void)fc;
	m68ki_set_fc(fc); /* auto-disable (see m68kcpu.h) */
	m68ki_check_address_error_010_less(address, MODE_WRITE, fc); /* auto-disable (see m68kcpu.h) */

#if M68K_EMULATE_PMMU
	if (PMMU_ENABLED)
	    address = pmmu_translate_addr(address);
#endif

	m68k_write_memory_32_pd(ADDRESS_68K(address), value);
}
#endif

/* --------------------- Effective Address Calculation -------------------- */

/* The program counter relative addressing modes cause operands to be
 * retrieved from program space, not data space.
 */
static inline uint m68ki_get_ea_pcdi(void)
{
	uint old_pc = REG_PC;
	m68ki_use_program_space(); /* auto-disable */
	return old_pc + MAKE_INT_16(m68ki_read_imm_16());
}


static inline uint m68ki_get_ea_pcix(void)
{
	m68ki_use_program_space(); /* auto-disable */
	return m68ki_get_ea_ix(REG_PC);
}

/* Indexed addressing modes are encoded as follows:
 *
 * Base instruction format:
 * F E D C B A 9 8 7 6 | 5 4 3 | 2 1 0
 * x x x x x x x x x x | 1 1 0 | BASE REGISTER      (An)
 *
 * Base instruction format for destination EA in move instructions:
 * F E D C | B A 9    | 8 7 6 | 5 4 3 2 1 0
 * x x x x | BASE REG | 1 1 0 | X X X X X X       (An)
 *
 * Brief extension format:
 *  F  |  E D C   |  B  |  A 9  | 8 | 7 6 5 4 3 2 1 0
 * D/A | REGISTER | W/L | SCALE | 0 |  DISPLACEMENT
 *
 * Full extension format:
 *  F     E D C      B     A 9    8   7    6    5 4       3   2 1 0
 * D/A | REGISTER | W/L | SCALE | 1 | BS | IS | BD SIZE | 0 | I/IS
 * BASE DISPLACEMENT (0, 16, 32 bit)                (bd)
 * OUTER DISPLACEMENT (0, 16, 32 bit)               (od)
 *
 * D/A:     0 = Dn, 1 = An                          (Xn)
 * W/L:     0 = W (sign extend), 1 = L              (.SIZE)
 * SCALE:   00=1, 01=2, 10=4, 11=8                  (*SCALE)
 * BS:      0=add base reg, 1=suppress base reg     (An suppressed)
 * IS:      0=add index, 1=suppress index           (Xn suppressed)
 * BD SIZE: 00=reserved, 01=NULL, 10=Word, 11=Long  (size of bd)
 *
 * IS I/IS Operation
 * 0  000  No Memory Indirect
 * 0  001  indir prex with null outer
 * 0  010  indir prex with word outer
 * 0  011  indir prex with long outer
 * 0  100  reserved
 * 0  101  indir postx with null outer
 * 0  110  indir postx with word outer
 * 0  111  indir postx with long outer
 * 1  000  no memory indirect
 * 1  001  mem indir with null outer
 * 1  010  mem indir with word outer
 * 1  011  mem indir with long outer
 * 1  100-111  reserved
 */
#if M68K_INLINE_BRIEF_EA
/* pico-mac: the 68000-style and brief formats are inlined at each use;
 * only the 020+ full extension format is a call. */
static uint m68ki_get_ea_ix_full(uint An, uint extension) __attribute__((noinline));

static inline __attribute__((always_inline)) uint m68ki_get_ea_ix(uint An)
{
	uint extension = m68ki_read_imm_16();
	uint Xn;

	if(CPU_TYPE_IS_010_LESS(CPU_TYPE) || !BIT_8(extension))
	{
		Xn = REG_DA[extension>>12];     /* Xn */
		if(!BIT_B(extension))           /* W/L */
			Xn = MAKE_INT_16(Xn);
		if(CPU_TYPE_IS_EC020_PLUS(CPU_TYPE))
			Xn <<= (extension>>9) & 3;  /* SCALE */
		return An + Xn + MAKE_INT_8(extension);
	}
	return m68ki_get_ea_ix_full(An, extension);
}

static uint m68ki_get_ea_ix_full(uint An, uint extension)
{
	uint Xn = 0;                        /* Index register */
	uint bd = 0;                        /* Base Displacement */
	uint od = 0;                        /* Outer Displacement */
#else
static inline uint m68ki_get_ea_ix(uint An)
{
	/* An = base register */
	uint extension = m68ki_read_imm_16();
	uint Xn = 0;                        /* Index register */
	uint bd = 0;                        /* Base Displacement */
	uint od = 0;                        /* Outer Displacement */

	if(CPU_TYPE_IS_010_LESS(CPU_TYPE))
	{
		/* Calculate index */
		Xn = REG_DA[extension>>12];     /* Xn */
		if(!BIT_B(extension))           /* W/L */
			Xn = MAKE_INT_16(Xn);

		/* Add base register and displacement and return */
		return An + Xn + MAKE_INT_8(extension);
	}

	/* Brief extension format */
	if(!BIT_8(extension))
	{
		/* Calculate index */
		Xn = REG_DA[extension>>12];     /* Xn */
		if(!BIT_B(extension))           /* W/L */
			Xn = MAKE_INT_16(Xn);
		/* Add scale if proper CPU type */
		if(CPU_TYPE_IS_EC020_PLUS(CPU_TYPE))
			Xn <<= (extension>>9) & 3;  /* SCALE */

		/* Add base register and displacement and return */
		return An + Xn + MAKE_INT_8(extension);
	}

	/* Full extension format */
#endif /* M68K_INLINE_BRIEF_EA */

	USE_CYCLES(m68ki_ea_idx_cycle_table[extension&0x3f]);

	/* Check if base register is present */
	if(BIT_7(extension))                /* BS */
		An = 0;                         /* An */

	/* Check if index is present */
	if(!BIT_6(extension))               /* IS */
	{
		Xn = REG_DA[extension>>12];     /* Xn */
		if(!BIT_B(extension))           /* W/L */
			Xn = MAKE_INT_16(Xn);
		Xn <<= (extension>>9) & 3;      /* SCALE */
	}

	/* Check if base displacement is present */
	if(BIT_5(extension))                /* BD SIZE */
		bd = BIT_4(extension) ? m68ki_read_imm_32() : (uint32)MAKE_INT_16(m68ki_read_imm_16());

	/* If no indirect action, we are done */
	if(!(extension&7))                  /* No Memory Indirect */
		return An + bd + Xn;

	/* Check if outer displacement is present */
	if(BIT_1(extension))                /* I/IS:  od */
		od = BIT_0(extension) ? m68ki_read_imm_32() : (uint32)MAKE_INT_16(m68ki_read_imm_16());

	/* Postindex */
	if(BIT_2(extension))                /* I/IS:  0 = preindex, 1 = postindex */
		return m68ki_read_32(An + bd) + Xn + od;

	/* Preindex */
	return m68ki_read_32(An + bd + Xn) + od;
}


/* Fetch operands */
static inline uint OPER_AY_AI_8(void)  {uint ea = EA_AY_AI_8();  return m68ki_read_8(ea); }
static inline uint OPER_AY_AI_16(void) {uint ea = EA_AY_AI_16(); return m68ki_read_16(ea);}
static inline uint OPER_AY_AI_32(void) {uint ea = EA_AY_AI_32(); return m68ki_read_32(ea);}
static inline uint OPER_AY_PI_8(void)  {uint ea = EA_AY_PI_8();  return m68ki_read_8(ea); }
static inline uint OPER_AY_PI_16(void) {uint ea = EA_AY_PI_16(); return m68ki_read_16(ea);}
static inline uint OPER_AY_PI_32(void) {uint ea = EA_AY_PI_32(); return m68ki_read_32(ea);}
static inline uint OPER_AY_PD_8(void)  {uint ea = EA_AY_PD_8();  return m68ki_read_8(ea); }
static inline uint OPER_AY_PD_16(void) {uint ea = EA_AY_PD_16(); return m68ki_read_16(ea);}
static inline uint OPER_AY_PD_32(void) {uint ea = EA_AY_PD_32(); return m68ki_read_32(ea);}
static inline uint OPER_AY_DI_8(void)  {uint ea = EA_AY_DI_8();  return m68ki_read_8(ea); }
static inline uint OPER_AY_DI_16(void) {uint ea = EA_AY_DI_16(); return m68ki_read_16(ea);}
static inline uint OPER_AY_DI_32(void) {uint ea = EA_AY_DI_32(); return m68ki_read_32(ea);}
static inline uint OPER_AY_IX_8(void)  {uint ea = EA_AY_IX_8();  return m68ki_read_8(ea); }
static inline uint OPER_AY_IX_16(void) {uint ea = EA_AY_IX_16(); return m68ki_read_16(ea);}
static inline uint OPER_AY_IX_32(void) {uint ea = EA_AY_IX_32(); return m68ki_read_32(ea);}

static inline uint OPER_AX_AI_8(void)  {uint ea = EA_AX_AI_8();  return m68ki_read_8(ea); }
static inline uint OPER_AX_AI_16(void) {uint ea = EA_AX_AI_16(); return m68ki_read_16(ea);}
static inline uint OPER_AX_AI_32(void) {uint ea = EA_AX_AI_32(); return m68ki_read_32(ea);}
static inline uint OPER_AX_PI_8(void)  {uint ea = EA_AX_PI_8();  return m68ki_read_8(ea); }
static inline uint OPER_AX_PI_16(void) {uint ea = EA_AX_PI_16(); return m68ki_read_16(ea);}
static inline uint OPER_AX_PI_32(void) {uint ea = EA_AX_PI_32(); return m68ki_read_32(ea);}
static inline uint OPER_AX_PD_8(void)  {uint ea = EA_AX_PD_8();  return m68ki_read_8(ea); }
static inline uint OPER_AX_PD_16(void) {uint ea = EA_AX_PD_16(); return m68ki_read_16(ea);}
static inline uint OPER_AX_PD_32(void) {uint ea = EA_AX_PD_32(); return m68ki_read_32(ea);}
static inline uint OPER_AX_DI_8(void)  {uint ea = EA_AX_DI_8();  return m68ki_read_8(ea); }
static inline uint OPER_AX_DI_16(void) {uint ea = EA_AX_DI_16(); return m68ki_read_16(ea);}
static inline uint OPER_AX_DI_32(void) {uint ea = EA_AX_DI_32(); return m68ki_read_32(ea);}
static inline uint OPER_AX_IX_8(void)  {uint ea = EA_AX_IX_8();  return m68ki_read_8(ea); }
static inline uint OPER_AX_IX_16(void) {uint ea = EA_AX_IX_16(); return m68ki_read_16(ea);}
static inline uint OPER_AX_IX_32(void) {uint ea = EA_AX_IX_32(); return m68ki_read_32(ea);}

static inline uint OPER_A7_PI_8(void)  {uint ea = EA_A7_PI_8();  return m68ki_read_8(ea); }
static inline uint OPER_A7_PD_8(void)  {uint ea = EA_A7_PD_8();  return m68ki_read_8(ea); }

static inline uint OPER_AW_8(void)     {uint ea = EA_AW_8();     return m68ki_read_8(ea); }
static inline uint OPER_AW_16(void)    {uint ea = EA_AW_16();    return m68ki_read_16(ea);}
static inline uint OPER_AW_32(void)    {uint ea = EA_AW_32();    return m68ki_read_32(ea);}
static inline uint OPER_AL_8(void)     {uint ea = EA_AL_8();     return m68ki_read_8(ea); }
static inline uint OPER_AL_16(void)    {uint ea = EA_AL_16();    return m68ki_read_16(ea);}
static inline uint OPER_AL_32(void)    {uint ea = EA_AL_32();    return m68ki_read_32(ea);}
static inline uint OPER_PCDI_8(void)   {uint ea = EA_PCDI_8();   return m68ki_read_pcrel_8(ea); }
static inline uint OPER_PCDI_16(void)  {uint ea = EA_PCDI_16();  return m68ki_read_pcrel_16(ea);}
static inline uint OPER_PCDI_32(void)  {uint ea = EA_PCDI_32();  return m68ki_read_pcrel_32(ea);}
static inline uint OPER_PCIX_8(void)   {uint ea = EA_PCIX_8();   return m68ki_read_pcrel_8(ea); }
static inline uint OPER_PCIX_16(void)  {uint ea = EA_PCIX_16();  return m68ki_read_pcrel_16(ea);}
static inline uint OPER_PCIX_32(void)  {uint ea = EA_PCIX_32();  return m68ki_read_pcrel_32(ea);}



/* ---------------------------- Stack Functions --------------------------- */

/* Push/pull data from the stack */
static inline void m68ki_push_16(uint value)
{
	REG_SP = MASK_OUT_ABOVE_32(REG_SP - 2);
	m68ki_write_16(REG_SP, value);
}

static inline void m68ki_push_32(uint value)
{
	REG_SP = MASK_OUT_ABOVE_32(REG_SP - 4);
	m68ki_write_32(REG_SP, value);
}

static inline uint m68ki_pull_16(void)
{
	REG_SP = MASK_OUT_ABOVE_32(REG_SP + 2);
#if MAC030 && !M68K_EMULATE_PMMU && !M68K_EMULATE_FC && !M68K_EMULATE_ADDRESS_ERROR
	return mac030_rd16_ram(ADDRESS_68K(REG_SP-2));
#else
	return m68ki_read_16(REG_SP-2);
#endif
}

static inline uint m68ki_pull_32(void)
{
	REG_SP = MASK_OUT_ABOVE_32(REG_SP + 4);
#if MAC030 && !M68K_EMULATE_PMMU && !M68K_EMULATE_FC && !M68K_EMULATE_ADDRESS_ERROR
	return mac030_rd32_ram(ADDRESS_68K(REG_SP-4));
#else
	return m68ki_read_32(REG_SP-4);
#endif
}


/* Increment/decrement the stack as if doing a push/pull but
 * don't do any memory access.
 */
static inline void m68ki_fake_push_16(void)
{
	REG_SP = MASK_OUT_ABOVE_32(REG_SP - 2);
}

static inline void m68ki_fake_push_32(void)
{
	REG_SP = MASK_OUT_ABOVE_32(REG_SP - 4);
}

static inline void m68ki_fake_pull_16(void)
{
	REG_SP = MASK_OUT_ABOVE_32(REG_SP + 2);
}

static inline void m68ki_fake_pull_32(void)
{
	REG_SP = MASK_OUT_ABOVE_32(REG_SP + 4);
}


/* ----------------------------- Program Flow ----------------------------- */

/* Jump to a new program location or vector.
 * These functions will also call the pc_changed callback if it was enabled
 * in m68kconf.h.
 */
static inline void m68ki_jump(uint new_pc)
{
	REG_PC = new_pc;
	m68ki_pc_changed(REG_PC);
}

static inline void m68ki_jump_vector(uint vector)
{
	REG_PC = (vector<<2) + REG_VBR;
	REG_PC = m68ki_read_data_32(REG_PC);
	m68ki_pc_changed(REG_PC);
}


/* Branch to a new memory location.
 * The 32-bit branch will call pc_changed if it was enabled in m68kconf.h.
 * So far I've found no problems with not calling pc_changed for 8 or 16
 * bit branches.
 */
static inline void m68ki_branch_8(uint offset)
{
	REG_PC += MAKE_INT_8(offset);
}

static inline void m68ki_branch_16(uint offset)
{
	REG_PC += MAKE_INT_16(offset);
}

static inline void m68ki_branch_32(uint offset)
{
	REG_PC += offset;
	m68ki_pc_changed(REG_PC);
}

/* ---------------------------- Status Register --------------------------- */

/* Set the S flag and change the active stack pointer.
 * Note that value MUST be 4 or 0.
 */
static inline void m68ki_set_s_flag(uint value)
{
	/* Backup the old stack pointer */
	REG_SP_BASE[FLAG_S | ((FLAG_S>>1) & FLAG_M)] = REG_SP;
	/* Set the S flag */
	FLAG_S = value;
	/* Set the new stack pointer */
	REG_SP = REG_SP_BASE[FLAG_S | ((FLAG_S>>1) & FLAG_M)];
}

/* Set the S and M flags and change the active stack pointer.
 * Note that value MUST be 0, 2, 4, or 6 (bit2 = S, bit1 = M).
 */
static inline void m68ki_set_sm_flag(uint value)
{
	/* Backup the old stack pointer */
	REG_SP_BASE[FLAG_S | ((FLAG_S>>1) & FLAG_M)] = REG_SP;
	/* Set the S and M flags */
	FLAG_S = value & SFLAG_SET;
	FLAG_M = value & MFLAG_SET;
	/* Set the new stack pointer */
	REG_SP = REG_SP_BASE[FLAG_S | ((FLAG_S>>1) & FLAG_M)];
}

/* Set the S and M flags.  Don't touch the stack pointer. */
static inline void m68ki_set_sm_flag_nosp(uint value)
{
	/* Set the S and M flags */
	FLAG_S = value & SFLAG_SET;
	FLAG_M = value & MFLAG_SET;
}


/* Set the condition code register */
static inline void m68ki_set_ccr(uint value)
{
	FLAG_X = BIT_4(value)  << 4;
	FLAG_N = BIT_3(value)  << 4;
	FLAG_Z = !BIT_2(value);
	FLAG_V = BIT_1(value)  << 6;
	FLAG_C = BIT_0(value)  << 8;
}

/* Set the status register but don't check for interrupts */
static inline void m68ki_set_sr_noint(uint value)
{
	/* Mask out the "unimplemented" bits */
	value &= CPU_SR_MASK;

	/* Now set the status register */
	FLAG_T1 = BIT_F(value);
	FLAG_T0 = BIT_E(value);
	FLAG_INT_MASK = value & 0x0700;
	m68ki_set_ccr(value);
	m68ki_set_sm_flag((value >> 11) & 6);
}

/* Set the status register but don't check for interrupts nor
 * change the stack pointer
 */
static inline void m68ki_set_sr_noint_nosp(uint value)
{
	/* Mask out the "unimplemented" bits */
	value &= CPU_SR_MASK;

	/* Now set the status register */
	FLAG_T1 = BIT_F(value);
	FLAG_T0 = BIT_E(value);
	FLAG_INT_MASK = value & 0x0700;
	m68ki_set_ccr(value);
	m68ki_set_sm_flag_nosp((value >> 11) & 6);
}

/* Set the status register and check for interrupts */
static inline void m68ki_set_sr(uint value)
{
	m68ki_set_sr_noint(value);
	m68ki_check_interrupts();
}


/* ------------------------- Exception Processing ------------------------- */

/* Initiate exception processing */
static inline uint m68ki_init_exception(void)
{
	/* Save the old status register */
	uint sr = m68ki_get_sr();

	/* Turn off trace flag, clear pending traces */
	FLAG_T1 = FLAG_T0 = 0;
	m68ki_clear_trace();
	/* Enter supervisor mode */
	m68ki_set_s_flag(SFLAG_SET);

	return sr;
}

/* 3 word stack frame (68000 only) */
static inline void m68ki_stack_frame_3word(uint pc, uint sr)
{
	m68ki_push_32(pc);
	m68ki_push_16(sr);
}

/* Format 0 stack frame.
 * This is the standard stack frame for 68010+.
 */
static inline void m68ki_stack_frame_0000(uint pc, uint sr, uint vector)
{
	/* Stack a 3-word frame if we are 68000 */
	if(CPU_TYPE == CPU_TYPE_000)
	{
		m68ki_stack_frame_3word(pc, sr);
		return;
	}
#if MAC030 && !M68K_EMULATE_PMMU && !M68K_EMULATE_FC && !M68K_EMULATE_ADDRESS_ERROR
	uint sp = REG_SP - 8;
	if (__builtin_expect(sp <= MAC030_RAM_SZ - 8, 1))
	{
		unsigned char *p = MAC030_RAM_PTR + sp;
		REG_SP = sp;
		mac030_st16(p, sr);
		mac030_st32(p + 2, pc);
		mac030_st16(p + 6, vector<<2);
		return;
	}
#endif
	m68ki_push_16(vector<<2);
	m68ki_push_32(pc);
	m68ki_push_16(sr);
}

/* Format 1 stack frame (68020).
 * For 68020, this is the 4 word throwaway frame.
 */
static inline void m68ki_stack_frame_0001(uint pc, uint sr, uint vector)
{
	m68ki_push_16(0x1000 | (vector<<2));
	m68ki_push_32(pc);
	m68ki_push_16(sr);
}

/* Format 2 stack frame.
 * This is used only by 68020 for trap exceptions.
 */
static inline void m68ki_stack_frame_0010(uint sr, uint vector)
{
#if MAC030_GREG_BUILD
	REG_PPC = REG_PC - 2;
#endif
	m68ki_push_32(REG_PPC);
	m68ki_push_16(0x2000 | (vector<<2));
	m68ki_push_32(REG_PC);
	m68ki_push_16(sr);
}


/* Bus error stack frame (68000 only).
 */
static inline void m68ki_stack_frame_buserr(uint sr)
{
	m68ki_push_32(REG_PC);
	m68ki_push_16(sr);
	m68ki_push_16(REG_IR);
	m68ki_push_32(m68ki_aerr_address);	/* access address */
	/* 0 0 0 0 0 0 0 0 0 0 0 R/W I/N FC
	 * R/W  0 = write, 1 = read
	 * I/N  0 = instruction, 1 = not
	 * FC   3-bit function code
	 */
	m68ki_push_16(m68ki_aerr_write_mode | CPU_INSTR_MODE | m68ki_aerr_fc);
}

/* Format 8 stack frame (68010).
 * 68010 only.  This is the 29 word bus/address error frame.
 */
static inline void m68ki_stack_frame_1000(uint pc, uint sr, uint vector)
{
	/* VERSION
	 * NUMBER
	 * INTERNAL INFORMATION, 16 WORDS
	 */
	m68ki_fake_push_32();
	m68ki_fake_push_32();
	m68ki_fake_push_32();
	m68ki_fake_push_32();
	m68ki_fake_push_32();
	m68ki_fake_push_32();
	m68ki_fake_push_32();
	m68ki_fake_push_32();

	/* INSTRUCTION INPUT BUFFER */
	m68ki_push_16(0);

	/* UNUSED, RESERVED (not written) */
	m68ki_fake_push_16();

	/* DATA INPUT BUFFER */
	m68ki_push_16(0);

	/* UNUSED, RESERVED (not written) */
	m68ki_fake_push_16();

	/* DATA OUTPUT BUFFER */
	m68ki_push_16(0);

	/* UNUSED, RESERVED (not written) */
	m68ki_fake_push_16();

	/* FAULT ADDRESS */
	m68ki_push_32(0);

	/* SPECIAL STATUS WORD */
	m68ki_push_16(0);

	/* 1000, VECTOR OFFSET */
	m68ki_push_16(0x8000 | (vector<<2));

	/* PROGRAM COUNTER */
	m68ki_push_32(pc);

	/* STATUS REGISTER */
	m68ki_push_16(sr);
}

/* Format A stack frame (short bus fault).
 * This is used only by 68020 for bus fault and address error
 * if the error happens at an instruction boundary.
 * PC stacked is address of next instruction.
 */
static inline void m68ki_stack_frame_1010(uint sr, uint vector, uint pc)
{
	/* INTERNAL REGISTER */
	m68ki_push_16(0);

	/* INTERNAL REGISTER */
	m68ki_push_16(0);

	/* DATA OUTPUT BUFFER (2 words) */
	m68ki_push_32(0);

	/* INTERNAL REGISTER */
	m68ki_push_16(0);

	/* INTERNAL REGISTER */
	m68ki_push_16(0);

	/* DATA CYCLE FAULT ADDRESS (2 words) */
	m68ki_push_32(0);

	/* INSTRUCTION PIPE STAGE B */
	m68ki_push_16(0);

	/* INSTRUCTION PIPE STAGE C */
	m68ki_push_16(0);

	/* SPECIAL STATUS REGISTER */
	m68ki_push_16(0);

	/* INTERNAL REGISTER */
	m68ki_push_16(0);

	/* 1010, VECTOR OFFSET */
	m68ki_push_16(0xa000 | (vector<<2));

	/* PROGRAM COUNTER */
	m68ki_push_32(pc);

	/* STATUS REGISTER */
	m68ki_push_16(sr);
}

/* Format B stack frame (long bus fault).
 * This is used only by 68020 for bus fault and address error
 * if the error happens during instruction execution.
 * PC stacked is address of instruction in progress.
 */
static inline void m68ki_stack_frame_1011(uint sr, uint vector, uint pc)
{
	/* INTERNAL REGISTERS (18 words) */
	m68ki_push_32(0);
	m68ki_push_32(0);
	m68ki_push_32(0);
	m68ki_push_32(0);
	m68ki_push_32(0);
	m68ki_push_32(0);
	m68ki_push_32(0);
	m68ki_push_32(0);
	m68ki_push_32(0);

	/* VERSION# (4 bits), INTERNAL INFORMATION */
	m68ki_push_16(0);

	/* INTERNAL REGISTERS (3 words) */
	m68ki_push_32(0);
	m68ki_push_16(0);

	/* DATA INTPUT BUFFER (2 words) */
	m68ki_push_32(0);

	/* INTERNAL REGISTERS (2 words) */
	m68ki_push_32(0);

	/* STAGE B ADDRESS (2 words) */
	m68ki_push_32(0);

	/* INTERNAL REGISTER (4 words) */
	m68ki_push_32(0);
	m68ki_push_32(0);

	/* DATA OUTPUT BUFFER (2 words) */
	m68ki_push_32(0);

	/* INTERNAL REGISTER */
	m68ki_push_16(0);

	/* INTERNAL REGISTER */
	m68ki_push_16(0);

	/* DATA CYCLE FAULT ADDRESS (2 words) */
	m68ki_push_32(0);

	/* INSTRUCTION PIPE STAGE B */
	m68ki_push_16(0);

	/* INSTRUCTION PIPE STAGE C */
	m68ki_push_16(0);

	/* SPECIAL STATUS REGISTER */
	m68ki_push_16(0);

	/* INTERNAL REGISTER */
	m68ki_push_16(0);

	/* 1011, VECTOR OFFSET */
	m68ki_push_16(0xb000 | (vector<<2));

	/* PROGRAM COUNTER */
	m68ki_push_32(pc);

	/* STATUS REGISTER */
	m68ki_push_16(sr);
}


/* Used for Group 2 exceptions.
 * These stack a type 2 frame on the 020.
 */
static inline void m68ki_exception_trap(uint vector)
{
	uint sr = m68ki_init_exception();

	if(CPU_TYPE_IS_010_LESS(CPU_TYPE))
		m68ki_stack_frame_0000(REG_PC, sr, vector);
	else
		m68ki_stack_frame_0010(sr, vector);

	m68ki_jump_vector(vector);

	/* Use up some clock cycles and undo the instruction's cycles */
	USE_CYCLES(CYC_EXCEPTION[vector] - CYC_INSTRUCTION(REG_IR));
}

/* Trap#n stacks a 0 frame but behaves like group2 otherwise */
static inline void m68ki_exception_trapN(uint vector)
{
	uint sr = m68ki_init_exception();
	m68ki_stack_frame_0000(REG_PC, sr, vector);
	m68ki_jump_vector(vector);

	/* Use up some clock cycles and undo the instruction's cycles */
	USE_CYCLES(CYC_EXCEPTION[vector] - CYC_INSTRUCTION(REG_IR));
}

/* Exception for trace mode */
static inline void m68ki_exception_trace(void)
{
	uint sr = m68ki_init_exception();

	if(CPU_TYPE_IS_010_LESS(CPU_TYPE))
	{
		#if M68K_EMULATE_ADDRESS_ERROR == OPT_ON
		if(CPU_TYPE_IS_000(CPU_TYPE))
		{
			CPU_INSTR_MODE = INSTRUCTION_NO;
		}
		#endif /* M68K_EMULATE_ADDRESS_ERROR */
		m68ki_stack_frame_0000(REG_PC, sr, EXCEPTION_TRACE);
	}
	else
		m68ki_stack_frame_0010(sr, EXCEPTION_TRACE);

	m68ki_jump_vector(EXCEPTION_TRACE);

	/* Trace nullifies a STOP instruction */
	CPU_STOPPED &= ~STOP_LEVEL_STOP;

	/* Use up some clock cycles */
	USE_CYCLES(CYC_EXCEPTION[EXCEPTION_TRACE]);
}

/* Exception for privilege violation */
static inline void m68ki_exception_privilege_violation(void)
{
#if MAC030_GREG_BUILD
	REG_PPC = REG_PC - 2;
#endif
	uint sr = m68ki_init_exception();

	#if M68K_EMULATE_ADDRESS_ERROR == OPT_ON
	if(CPU_TYPE_IS_000(CPU_TYPE))
	{
		CPU_INSTR_MODE = INSTRUCTION_NO;
	}
	#endif /* M68K_EMULATE_ADDRESS_ERROR */

	m68ki_stack_frame_0000(REG_PPC, sr, EXCEPTION_PRIVILEGE_VIOLATION);
	m68ki_jump_vector(EXCEPTION_PRIVILEGE_VIOLATION);

	/* Use up some clock cycles and undo the instruction's cycles */
	USE_CYCLES(CYC_EXCEPTION[EXCEPTION_PRIVILEGE_VIOLATION] - CYC_INSTRUCTION(REG_IR));
}

#if M68K_BUS_ERR_ENABLE
extern jmp_buf m68ki_bus_error_jmp_buf;

#define m68ki_check_bus_error_trap() setjmp(m68ki_bus_error_jmp_buf)

/* Exception for bus error */
static inline void m68ki_exception_bus_error(void)
{
	int i;

	/* If we were processing a bus error, address error, or reset,
	 * while writing the stack frame, this is a catastrophic failure.
	 * Halt the CPU
	 */
	if(CPU_RUN_MODE == RUN_MODE_BERR_AERR_RESET_WSF)
	{
		m68k_read_memory_8(0x00ffff01);
		CPU_STOPPED = STOP_LEVEL_HALT;
		return;
	}
	CPU_RUN_MODE = RUN_MODE_BERR_AERR_RESET_WSF;

	/* Use up some clock cycles and undo the instruction's cycles */
	USE_CYCLES(CYC_EXCEPTION[EXCEPTION_BUS_ERROR] - CYC_INSTRUCTION(REG_IR));

	for (i = 15; i >= 0; i--){
		REG_DA[i] = REG_DA_SAVE[i];
	}

	uint sr = m68ki_init_exception();

	/* Note: This is implemented for 68010 only! */
	m68ki_stack_frame_1000(REG_PPC, sr, EXCEPTION_BUS_ERROR);

	m68ki_jump_vector(EXCEPTION_BUS_ERROR);

	CPU_RUN_MODE = RUN_MODE_BERR_AERR_RESET;

	longjmp(m68ki_bus_error_jmp_buf, 1);
}
#else  /* M68K_BUS_ERR_ENABLE */
#define m68ki_check_bus_error_trap() do {} while(0)
#endif

extern int cpu_log_enabled;

/* Exception for A-Line instructions */
#if M68K_ALINE_HAS_CALLBACK
extern int M68K_ALINE_CALLBACK(int opcode);
#endif

#if MAC030 && !M68K_EMULATE_PMMU && !M68K_EMULATE_FC && !M68K_EMULATE_ADDRESS_ERROR && !M68K_EMULATE_TRACE
/* Cold fallbacks so the RAM/FB fast paths of hot MOVE/OR handlers stay leaf functions */
static void __attribute__((noinline, unused)) mac030_move32_slow(uint src, uint dst)
{
	uint res = m68ki_read_32(src);
	m68ki_write_32(dst, res);
	FLAG_Z = res;
	M68K_SET_NVC_N00(NFLAG_32(res));
}

static void __attribute__((noinline, unused)) mac030_or32_mem_slow(uint ea, uint val)
{
	uint res = val | m68ki_read_32(ea);
	m68ki_write_32(ea, res);
	FLAG_Z = res;
	M68K_SET_NVC_N00(NFLAG_32(res));
}

static void __attribute__((noinline, unused)) mac030_move8_d_slow(uint ea)
{
	uint res = m68ki_read_8(ea);
	uint *r_dst = &DX;
	*r_dst = MASK_OUT_BELOW_8(*r_dst) | res;
	FLAG_Z = res;
	M68K_SET_NVC_N00(NFLAG_8(res));
}

static void __attribute__((noinline, unused)) mac030_move16_d_slow(uint ea)
{
	uint res = m68ki_read_16(ea);
	uint *r_dst = &DX;
	*r_dst = MASK_OUT_BELOW_16(*r_dst) | res;
	FLAG_Z = res;
	M68K_SET_NVC_N00(NFLAG_16(res));
}

static void __attribute__((noinline, unused)) mac030_move32_d_slow(uint ea)
{
	uint res = m68ki_read_32(ea);
	DX = res;
	FLAG_Z = res;
	M68K_SET_NVC_N00(NFLAG_32(res));
}

static void __attribute__((noinline, unused)) mac030_movea32_slow(uint ea)
{
	AX = m68ki_read_32(ea);
}

static void __attribute__((noinline, unused)) mac030_move8_w_slow(uint ea, uint res)
{
	m68ki_write_8(ea, res);
	FLAG_Z = res;
	M68K_SET_NVC_N00(NFLAG_8(res));
}

static void __attribute__((noinline, unused)) mac030_move32_w_slow(uint ea, uint res)
{
	m68ki_write_32(ea, res);
	FLAG_Z = res;
	M68K_SET_NVC_N00(NFLAG_32(res));
}

static void __attribute__((noinline, unused)) mac030_push32_slow(uint val)
{
	m68ki_push_32(val);
}

static void __attribute__((noinline, unused)) mac030_push_jump_slow(uint ret_pc, uint target)
{
	m68ki_push_32(ret_pc);
	m68ki_jump(target);
}

static void __attribute__((noinline, unused)) mac030_rts32_slow(void)
{
	m68ki_jump(m68ki_pull_32());
}

static void __attribute__((noinline, unused)) mac030_rtd32_slow(sint disp)
{
	uint new_pc = m68ki_pull_32();
	REG_A[7] = MASK_OUT_ABOVE_32(REG_A[7] + disp);
	m68ki_jump(new_pc);
}

static void __attribute__((noinline, unused)) mac030_link16_slow(uint *r_dst, sint disp)
{
	m68ki_push_32(*r_dst);
	*r_dst = REG_A[7];
	REG_A[7] = MASK_OUT_ABOVE_32(REG_A[7] + disp);
}

static void __attribute__((noinline, unused)) mac030_unlk32_slow(uint *r_dst)
{
	REG_A[7] = *r_dst;
	*r_dst = m68ki_pull_32();
}

static void __attribute__((noinline, unused)) mac030_movem32_re_pd_slow(uint register_list, uint ea)
{
	uint count = 0;
	for (uint i = 0; i < 16; i++)
		if (register_list & (1u << i))
		{
			ea -= 4;
			m68ki_write_32(ea, REG_DA[15 - i]);
			count++;
		}
	AY = ea;
	USE_CYCLES(count << CYC_MOVEM_L);
}

static void __attribute__((noinline, unused)) mac030_movem32_re_slow(uint register_list, uint ea)
{
	uint count = 0;
	for (uint i = 0; i < 16; i++)
		if (register_list & (1u << i))
		{
			m68ki_write_32(ea, REG_DA[i]);
			ea += 4;
			count++;
		}
	USE_CYCLES(count << CYC_MOVEM_L);
}

static void __attribute__((noinline, unused)) mac030_movem32_er_pi_slow(uint register_list, uint ea)
{
	uint count = 0;
	for (uint i = 0; i < 16; i++)
		if (register_list & (1u << i))
		{
			REG_DA[i] = m68ki_read_32(ea);
			ea += 4;
			count++;
		}
	AY = ea;
	USE_CYCLES(count << CYC_MOVEM_L);
}

static void __attribute__((noinline, unused)) mac030_movem32_er_slow(uint register_list, uint ea)
{
	uint count = 0;
	for (uint i = 0; i < 16; i++)
		if (register_list & (1u << i))
		{
			REG_DA[i] = m68ki_read_32(ea);
			ea += 4;
			count++;
		}
	USE_CYCLES(count << CYC_MOVEM_L);
}

static inline __attribute__((always_inline)) uint32 mac030_rbit32(uint32 v)
{
#if defined(__arm__) && (__ARM_ARCH >= 7 || defined(__ARM_ARCH_6T2__))
	uint32 out;
	__asm__("rbit %0, %1" : "=r"(out) : "r"(v));
	return out;
#else
	v = ((v & 0x55555555u) << 1) | ((v >> 1) & 0x55555555u);
	v = ((v & 0x33333333u) << 2) | ((v >> 2) & 0x33333333u);
	v = ((v & 0x0f0f0f0fu) << 4) | ((v >> 4) & 0x0f0f0f0fu);
	return __builtin_bswap32(v);
#endif
}

static inline __attribute__((always_inline)) void mac030_move16_d_fast(uint ea)
{
	if (__builtin_expect(ea <= MAC030_RAM_SZ - 2u, 1))
	{
		uint res = mac030_be16(MAC030_RAM_PTR + ea);
		uint *r_dst = &DX;
		*r_dst = MASK_OUT_BELOW_16(*r_dst) | res;
		FLAG_Z = res;
		M68K_SET_NVC_N00(NFLAG_16(res));
		return;
	}
	mac030_move16_d_slow(ea);
}

static inline __attribute__((always_inline)) void mac030_move32_d_fast(uint ea)
{
	if (__builtin_expect(ea <= MAC030_RAM_SZ - 4u, 1))
	{
		uint res = mac030_be32(MAC030_RAM_PTR + ea);
		DX = res;
		FLAG_Z = res;
		M68K_SET_NVC_N00(NFLAG_32(res));
		return;
	}
	mac030_move32_d_slow(ea);
}

static inline __attribute__((always_inline)) void mac030_movea32_fast(uint ea)
{
	if (__builtin_expect(ea <= MAC030_RAM_SZ - 4u, 1))
	{
		AX = mac030_be32(MAC030_RAM_PTR + ea);
		return;
	}
	mac030_movea32_slow(ea);
}

static inline __attribute__((always_inline)) void mac030_push32_fast(uint val)
{
	uint sp = REG_A[7] - 4u;
	if (__builtin_expect(sp <= MAC030_RAM_SZ - 4u, 1))
	{
		REG_A[7] = sp;
		mac030_st32(MAC030_RAM_PTR + sp, val);
		return;
	}
	mac030_push32_slow(val);
}

static inline __attribute__((always_inline)) void mac030_push_jump(uint ret_pc, uint target)
{
	uint sp = REG_A[7] - 4u;
	if (__builtin_expect(sp <= MAC030_RAM_SZ - 4u, 1))
	{
		REG_A[7] = sp;
		mac030_st32(MAC030_RAM_PTR + sp, ret_pc);
		m68ki_jump(target);
		return;
	}
	mac030_push_jump_slow(ret_pc, target);
}

#if defined(__BYTE_ORDER__) && __BYTE_ORDER__ == __ORDER_LITTLE_ENDIAN__
static inline __attribute__((always_inline)) void mac030_move32_fast(uint src, uint dst)
{
	if (__builtin_expect(src <= MAC030_RAM_SZ - 4u, 1))
	{
		uint32 raw;
		memcpy(&raw, MAC030_RAM_PTR + src, 4);
		if (__builtin_expect(dst <= MAC030_RAM_SZ - 4u, 1))
		{
			memcpy(MAC030_RAM_PTR + dst, &raw, 4);
			FLAG_Z = raw;
			M68K_SET_NVC_N00(raw);
			return;
		}
		uint32 fboff = dst - MEMMAP_FB_MAC;
		if (__builtin_expect(fboff <= MEMMAP_FB_SIZE - 4u, 1))
		{
			memcpy(memmap.fb + fboff, &raw, 4);
			FLAG_Z = raw;
			M68K_SET_NVC_N00(raw);
			return;
		}
	}
	mac030_move32_slow(src, dst);
}

static inline __attribute__((always_inline)) void mac030_or32_mem_fast(uint ea, uint val)
{
	uint32 raw_val = __builtin_bswap32(val);
	if (__builtin_expect(ea <= MAC030_RAM_SZ - 4u, 1))
	{
		uint32 raw;
		memcpy(&raw, MAC030_RAM_PTR + ea, 4);
		raw |= raw_val;
		memcpy(MAC030_RAM_PTR + ea, &raw, 4);
		FLAG_Z = raw;
		M68K_SET_NVC_N00(raw);
		return;
	}
	uint32 fboff = ea - MEMMAP_FB_MAC;
	if (__builtin_expect(fboff <= MEMMAP_FB_SIZE - 4u, 1))
	{
		uint32 raw;
		memcpy(&raw, memmap.fb + fboff, 4);
		raw |= raw_val;
		memcpy(memmap.fb + fboff, &raw, 4);
		FLAG_Z = raw;
		M68K_SET_NVC_N00(raw);
		return;
	}
	mac030_or32_mem_slow(ea, val);
}
#endif

static inline __attribute__((always_inline)) void mac030_move8_w_fast(uint ea, uint res)
{
	if (__builtin_expect(ea < MAC030_RAM_SZ, 1))
	{
		MAC030_RAM_PTR[ea] = (unsigned char)res;
		FLAG_Z = res;
		M68K_SET_NVC_N00(NFLAG_8(res));
		return;
	}
	uint32 fboff = ea - MEMMAP_FB_MAC;
	if (__builtin_expect(fboff < MEMMAP_FB_SIZE, 1))
	{
		memmap.fb[fboff] = (unsigned char)res;
		FLAG_Z = res;
		M68K_SET_NVC_N00(NFLAG_8(res));
		return;
	}
	mac030_move8_w_slow(ea, res);
}

static void __attribute__((noinline, unused)) mac030_move16_w_slow(uint ea, uint res)
{
	m68ki_write_16(ea, res);
	FLAG_Z = res;
	M68K_SET_NVC_N00(NFLAG_16(res));
}

static inline __attribute__((always_inline)) void mac030_move16_w_fast(uint ea, uint res)
{
	if (__builtin_expect(ea <= MAC030_RAM_SZ - 2u, 1))
	{
		mac030_st16(MAC030_RAM_PTR + ea, res);
		FLAG_Z = res;
		M68K_SET_NVC_N00(NFLAG_16(res));
		return;
	}
	uint32 fboff = ea - MEMMAP_FB_MAC;
	if (__builtin_expect(fboff <= MEMMAP_FB_SIZE - 2u, 1))
	{
		mac030_st16(memmap.fb + fboff, res);
		FLAG_Z = res;
		M68K_SET_NVC_N00(NFLAG_16(res));
		return;
	}
	mac030_move16_w_slow(ea, res);
}

static inline __attribute__((always_inline)) void mac030_move32_w_fast(uint ea, uint res)
{
	if (__builtin_expect(ea <= MAC030_RAM_SZ - 4u, 1))
	{
		mac030_st32(MAC030_RAM_PTR + ea, res);
		FLAG_Z = res;
		M68K_SET_NVC_N00(NFLAG_32(res));
		return;
	}
	uint32 fboff = ea - MEMMAP_FB_MAC;
	if (__builtin_expect(fboff <= MEMMAP_FB_SIZE - 4u, 1))
	{
		mac030_st32(memmap.fb + fboff, res);
		FLAG_Z = res;
		M68K_SET_NVC_N00(NFLAG_32(res));
		return;
	}
	mac030_move32_w_slow(ea, res);
}

/* Brief 68020/030 index extension word (BIT_8(ext) == 0): pure register math */
static inline __attribute__((always_inline)) uint mac030_ea_ix_brief(uint An, uint ext)
{
	uint Xn = REG_DA[ext >> 12];
	if (!BIT_B(ext))
		Xn = MAKE_INT_16(Xn);
	Xn <<= (ext >> 9) & 3;
	return An + Xn + MAKE_INT_8(ext);
}

/* Full 68020/030 index extension word (BIT_8(ext) != 0): cold flash helper */
static uint __attribute__((noinline, unused)) mac030_get_ea_ix_full(uint An, uint extension)
{
	uint Xn = 0, bd = 0, od = 0;
	USE_CYCLES(m68ki_ea_idx_cycle_table[extension & 0x3f]);
	if (BIT_7(extension))
		An = 0;
	if (!BIT_6(extension)) {
		Xn = REG_DA[extension >> 12];
		if (!BIT_B(extension))
			Xn = MAKE_INT_16(Xn);
		Xn <<= (extension >> 9) & 3;
	}
	if (BIT_5(extension))
		bd = BIT_4(extension) ? m68ki_read_imm_32() : (uint32)MAKE_INT_16(m68ki_read_imm_16());
	if (!(extension & 7))
		return An + bd + Xn;
	if (BIT_1(extension))
		od = BIT_0(extension) ? m68ki_read_imm_32() : (uint32)MAKE_INT_16(m68ki_read_imm_16());
	if (BIT_2(extension))
		return m68ki_read_32(An + bd) + Xn + od;
	return m68ki_read_32(An + bd + Xn) + od;
}

static inline __attribute__((always_inline)) void mac030_move8_d_fast(uint ea)
{
	if (__builtin_expect(ea < MAC030_RAM_SZ, 1))
	{
		uint res = MAC030_RAM_PTR[ea];
		uint *r_dst = &DX;
		*r_dst = MASK_OUT_BELOW_8(*r_dst) | res;
		FLAG_Z = res;
		M68K_SET_NVC_N00(NFLAG_8(res));
		return;
	}
	mac030_move8_d_slow(ea);
}

static void __attribute__((noinline, unused)) mac030_move8_slow(uint src, uint dst)
{
	uint res = m68ki_read_8(src);
	m68ki_write_8(dst, res);
	FLAG_Z = res;
	M68K_SET_NVC_N00(NFLAG_8(res));
}

static inline __attribute__((always_inline)) void mac030_move8_fast(uint src, uint dst)
{
	if (__builtin_expect(src < MAC030_RAM_SZ && dst < MAC030_RAM_SZ, 1))
	{
		uint res = MAC030_RAM_PTR[src];
		MAC030_RAM_PTR[dst] = (unsigned char)res;
		FLAG_Z = res;
		M68K_SET_NVC_N00(NFLAG_8(res));
		return;
	}
	mac030_move8_slow(src, dst);
}

static void __attribute__((noinline, unused)) mac030_cmp8_slow(uint ea)
{
	uint src = m68ki_read_8(ea);
	uint dst = MASK_OUT_ABOVE_8(DX);
	uint res = dst - src;
	FLAG_Z = MASK_OUT_ABOVE_8(res);
	M68K_SET_NVC(NFLAG_8(res), VFLAG_SUB_8(src, dst, res), CFLAG_8(res));
}

static inline __attribute__((always_inline)) void mac030_cmp8_fast(uint ea)
{
	if (__builtin_expect(ea < MAC030_RAM_SZ, 1))
	{
		uint src = MAC030_RAM_PTR[ea];
		uint dst = MASK_OUT_ABOVE_8(DX);
		uint res = dst - src;
		FLAG_Z = MASK_OUT_ABOVE_8(res);
		M68K_SET_NVC(NFLAG_8(res), VFLAG_SUB_8(src, dst, res), CFLAG_8(res));
		return;
	}
	mac030_cmp8_slow(ea);
}

static void __attribute__((noinline, unused)) mac030_cmp16_slow(uint ea)
{
	uint src = m68ki_read_16(ea);
	uint dst = MASK_OUT_ABOVE_16(DX);
	uint res = dst - src;
	FLAG_Z = MASK_OUT_ABOVE_16(res);
	M68K_SET_NVC(NFLAG_16(res), VFLAG_SUB_16(src, dst, res), CFLAG_16(res));
}

static inline __attribute__((always_inline)) void mac030_cmp16_fast(uint ea)
{
	if (__builtin_expect(ea <= MAC030_RAM_SZ - 2u, 1))
	{
		uint src = mac030_be16(MAC030_RAM_PTR + ea);
		uint dst = MASK_OUT_ABOVE_16(DX);
		uint res = dst - src;
		FLAG_Z = MASK_OUT_ABOVE_16(res);
		M68K_SET_NVC(NFLAG_16(res), VFLAG_SUB_16(src, dst, res), CFLAG_16(res));
		return;
	}
	mac030_cmp16_slow(ea);
}

static void __attribute__((noinline, unused)) mac030_cmp32_slow(uint ea)
{
	uint src = m68ki_read_32(ea);
	uint dst = DX;
	uint res = dst - src;
	FLAG_Z = MASK_OUT_ABOVE_32(res);
	M68K_SET_NVC(NFLAG_32(res), VFLAG_SUB_32(src, dst, res), CFLAG_SUB_32(src, dst, res));
}

static inline __attribute__((always_inline)) void mac030_cmp32_fast(uint ea)
{
	if (__builtin_expect(ea <= MAC030_RAM_SZ - 4u, 1))
	{
		uint src = mac030_be32(MAC030_RAM_PTR + ea);
		uint dst = DX;
		uint res = dst - src;
		FLAG_Z = MASK_OUT_ABOVE_32(res);
		M68K_SET_NVC(NFLAG_32(res), VFLAG_SUB_32(src, dst, res), CFLAG_SUB_32(src, dst, res));
		return;
	}
	mac030_cmp32_slow(ea);
}

static void __attribute__((noinline, unused)) mac030_cmpa16_slow(uint ea)
{
	uint src = MAKE_INT_16(m68ki_read_16(ea));
	uint dst = AX;
	uint res = dst - src;
	FLAG_Z = MASK_OUT_ABOVE_32(res);
	M68K_SET_NVC(NFLAG_32(res), VFLAG_SUB_32(src, dst, res), CFLAG_SUB_32(src, dst, res));
}

static inline __attribute__((always_inline)) void mac030_cmpa16_fast(uint ea)
{
	if (__builtin_expect(ea <= MAC030_RAM_SZ - 2u, 1))
	{
		uint src = MAKE_INT_16(mac030_be16(MAC030_RAM_PTR + ea));
		uint dst = AX;
		uint res = dst - src;
		FLAG_Z = MASK_OUT_ABOVE_32(res);
		M68K_SET_NVC(NFLAG_32(res), VFLAG_SUB_32(src, dst, res), CFLAG_SUB_32(src, dst, res));
		return;
	}
	mac030_cmpa16_slow(ea);
}

static void __attribute__((noinline, unused)) mac030_cmpa32_slow(uint ea)
{
	uint src = m68ki_read_32(ea);
	uint dst = AX;
	uint res = dst - src;
	FLAG_Z = MASK_OUT_ABOVE_32(res);
	M68K_SET_NVC(NFLAG_32(res), VFLAG_SUB_32(src, dst, res), CFLAG_SUB_32(src, dst, res));
}

static inline __attribute__((always_inline)) void mac030_cmpa32_fast(uint ea)
{
	if (__builtin_expect(ea <= MAC030_RAM_SZ - 4u, 1))
	{
		uint src = mac030_be32(MAC030_RAM_PTR + ea);
		uint dst = AX;
		uint res = dst - src;
		FLAG_Z = MASK_OUT_ABOVE_32(res);
		M68K_SET_NVC(NFLAG_32(res), VFLAG_SUB_32(src, dst, res), CFLAG_SUB_32(src, dst, res));
		return;
	}
	mac030_cmpa32_slow(ea);
}

static void __attribute__((noinline, unused)) mac030_tst8_slow(uint ea)
{
	uint res = m68ki_read_8(ea);
	FLAG_Z = res;
	M68K_SET_NVC_N00(NFLAG_8(res));
}

static inline __attribute__((always_inline)) void mac030_tst8_fast(uint ea)
{
	if (__builtin_expect(ea < MAC030_RAM_SZ, 1))
	{
		uint res = MAC030_RAM_PTR[ea];
		FLAG_Z = res;
		M68K_SET_NVC_N00(NFLAG_8(res));
		return;
	}
	mac030_tst8_slow(ea);
}

static void __attribute__((noinline, unused)) mac030_tst16_slow(uint ea)
{
	uint res = m68ki_read_16(ea);
	FLAG_Z = res;
	M68K_SET_NVC_N00(NFLAG_16(res));
}

static inline __attribute__((always_inline)) void mac030_tst16_fast(uint ea)
{
	if (__builtin_expect(ea <= MAC030_RAM_SZ - 2u, 1))
	{
		uint res = mac030_be16(MAC030_RAM_PTR + ea);
		FLAG_Z = res;
		M68K_SET_NVC_N00(NFLAG_16(res));
		return;
	}
	mac030_tst16_slow(ea);
}

static void __attribute__((noinline, unused)) mac030_tst32_slow(uint ea)
{
	uint res = m68ki_read_32(ea);
	FLAG_Z = res;
	M68K_SET_NVC_N00(NFLAG_32(res));
}

static inline __attribute__((always_inline)) void mac030_tst32_fast(uint ea)
{
	if (__builtin_expect(ea <= MAC030_RAM_SZ - 4u, 1))
	{
		uint res = mac030_be32(MAC030_RAM_PTR + ea);
		FLAG_Z = res;
		M68K_SET_NVC_N00(NFLAG_32(res));
		return;
	}
	mac030_tst32_slow(ea);
}

static void __attribute__((noinline, unused)) mac030_cmpi8_slow(uint ea, uint src)
{
	uint dst = m68ki_read_8(ea);
	uint res = dst - src;
	FLAG_Z = MASK_OUT_ABOVE_8(res);
	M68K_SET_NVC(NFLAG_8(res), VFLAG_SUB_8(src, dst, res), CFLAG_8(res));
}

static inline __attribute__((always_inline)) void mac030_cmpi8_fast(uint ea, uint src)
{
	if (__builtin_expect(ea < MAC030_RAM_SZ, 1))
	{
		uint dst = MAC030_RAM_PTR[ea];
		uint res = dst - src;
		FLAG_Z = MASK_OUT_ABOVE_8(res);
		M68K_SET_NVC(NFLAG_8(res), VFLAG_SUB_8(src, dst, res), CFLAG_8(res));
		return;
	}
	mac030_cmpi8_slow(ea, src);
}

static void __attribute__((noinline, unused)) mac030_cmpi16_slow(uint ea, uint src)
{
	uint dst = m68ki_read_16(ea);
	uint res = dst - src;
	FLAG_Z = MASK_OUT_ABOVE_16(res);
	M68K_SET_NVC(NFLAG_16(res), VFLAG_SUB_16(src, dst, res), CFLAG_16(res));
}

static inline __attribute__((always_inline)) void mac030_cmpi16_fast(uint ea, uint src)
{
	if (__builtin_expect(ea <= MAC030_RAM_SZ - 2u, 1))
	{
		uint dst = mac030_be16(MAC030_RAM_PTR + ea);
		uint res = dst - src;
		FLAG_Z = MASK_OUT_ABOVE_16(res);
		M68K_SET_NVC(NFLAG_16(res), VFLAG_SUB_16(src, dst, res), CFLAG_16(res));
		return;
	}
	mac030_cmpi16_slow(ea, src);
}

static void __attribute__((noinline, unused)) mac030_cmpi32_slow(uint ea, uint src)
{
	uint dst = m68ki_read_32(ea);
	uint res = dst - src;
	FLAG_Z = MASK_OUT_ABOVE_32(res);
	M68K_SET_NVC(NFLAG_32(res), VFLAG_SUB_32(src, dst, res), CFLAG_SUB_32(src, dst, res));
}

static inline __attribute__((always_inline)) void mac030_cmpi32_fast(uint ea, uint src)
{
	if (__builtin_expect(ea <= MAC030_RAM_SZ - 4u, 1))
	{
		uint dst = mac030_be32(MAC030_RAM_PTR + ea);
		uint res = dst - src;
		FLAG_Z = MASK_OUT_ABOVE_32(res);
		M68K_SET_NVC(NFLAG_32(res), VFLAG_SUB_32(src, dst, res), CFLAG_SUB_32(src, dst, res));
		return;
	}
	mac030_cmpi32_slow(ea, src);
}

static void __attribute__((noinline, unused)) mac030_and32_er_slow(uint ea)
{
	uint res = DX &= m68ki_read_32(ea);
	FLAG_Z = res;
	M68K_SET_NVC_N00(NFLAG_32(res));
}

static inline __attribute__((always_inline)) void mac030_and32_er_fast(uint ea)
{
	if (__builtin_expect(ea <= MAC030_RAM_SZ - 4u, 1))
	{
		uint res = DX &= mac030_be32(MAC030_RAM_PTR + ea);
		FLAG_Z = res;
		M68K_SET_NVC_N00(NFLAG_32(res));
		return;
	}
	mac030_and32_er_slow(ea);
}

static void __attribute__((noinline, unused)) mac030_add32_er_slow(uint ea)
{
	uint *r_dst = &DX;
	uint src = m68ki_read_32(ea);
	uint dst = *r_dst;
	uint res = src + dst;
	M68K_SET_NVCX(NFLAG_32(res), VFLAG_ADD_32(src, dst, res), CFLAG_ADD_32(src, dst, res));
	FLAG_Z = MASK_OUT_ABOVE_32(res);
	*r_dst = FLAG_Z;
}

static inline __attribute__((always_inline)) void mac030_add32_er_fast(uint ea)
{
	if (__builtin_expect(ea <= MAC030_RAM_SZ - 4u, 1))
	{
		uint *r_dst = &DX;
		uint src = mac030_be32(MAC030_RAM_PTR + ea);
		uint dst = *r_dst;
		uint res = src + dst;
		M68K_SET_NVCX(NFLAG_32(res), VFLAG_ADD_32(src, dst, res), CFLAG_ADD_32(src, dst, res));
		FLAG_Z = MASK_OUT_ABOVE_32(res);
		*r_dst = FLAG_Z;
		return;
	}
	mac030_add32_er_slow(ea);
}

static void __attribute__((noinline, unused)) mac030_sub32_er_slow(uint ea)
{
	uint *r_dst = &DX;
	uint src = m68ki_read_32(ea);
	uint dst = *r_dst;
	uint res = dst - src;
	M68K_SET_NVCX(NFLAG_32(res), VFLAG_SUB_32(src, dst, res), CFLAG_SUB_32(src, dst, res));
	FLAG_Z = MASK_OUT_ABOVE_32(res);
	*r_dst = FLAG_Z;
}

static inline __attribute__((always_inline)) void mac030_sub32_er_fast(uint ea)
{
	if (__builtin_expect(ea <= MAC030_RAM_SZ - 4u, 1))
	{
		uint *r_dst = &DX;
		uint src = mac030_be32(MAC030_RAM_PTR + ea);
		uint dst = *r_dst;
		uint res = dst - src;
		M68K_SET_NVCX(NFLAG_32(res), VFLAG_SUB_32(src, dst, res), CFLAG_SUB_32(src, dst, res));
		FLAG_Z = MASK_OUT_ABOVE_32(res);
		*r_dst = FLAG_Z;
		return;
	}
	mac030_sub32_er_slow(ea);
}

static void __attribute__((noinline, unused)) mac030_move32_d_ix_slow(uint An, uint ext)
{
	mac030_move32_d_slow(mac030_get_ea_ix_full(An, ext));
}

static void __attribute__((noinline, unused)) mac030_move16_d_ix_slow(uint An, uint ext)
{
	mac030_move16_d_slow(mac030_get_ea_ix_full(An, ext));
}

static void __attribute__((noinline, unused)) mac030_and32_er_ix_slow(uint An, uint ext)
{
	mac030_and32_er_slow(mac030_get_ea_ix_full(An, ext));
}

static void __attribute__((noinline, unused)) mac030_lea_ix_slow(uint An, uint ext)
{
	AX = mac030_get_ea_ix_full(An, ext);
}

static void __attribute__((noinline, unused)) mac030_move32_w_ix_slow(uint An, uint ext, uint res)
{
	mac030_move32_w_slow(mac030_get_ea_ix_full(An, ext), res);
}

static void __attribute__((noinline, unused)) mac030_move16_w_ix_slow(uint An, uint ext, uint res)
{
	mac030_move16_w_slow(mac030_get_ea_ix_full(An, ext), res);
}

static void __attribute__((noinline, unused)) mac030_move8_w_ix_slow(uint An, uint ext, uint res)
{
	mac030_move8_w_slow(mac030_get_ea_ix_full(An, ext), res);
}

extern int mac030_atrap_ok;
extern int mac030_rom_blit_ok;
extern int mac030_rom_blit_unaligned_ok;
extern void mac030_copy32_sram(unsigned char *dst, const unsigned char *src, uint32 n_bytes);
extern int mac030_sane_fp68k(uint32_t sp, uint32_t *new_sp, int *ccr_out);

static inline const unsigned char *mac030_blit_src_ptr(uint32 addr, uint32 len)
{
	if (addr <= MAC030_RAM_SZ && len <= MAC030_RAM_SZ - addr)
		return MAC030_RAM_PTR + addr;
	uint32 romoff = addr - MAC030_RAM_SZ;
	if (romoff <= MAC030_ROM_SZ && len <= MAC030_ROM_SZ - romoff)
		return MAC030_ROM_PTR + romoff;
	uint32 fboff = addr - MEMMAP_FB_MAC;
	if (fboff <= MEMMAP_FB_SIZE && len <= MEMMAP_FB_SIZE - fboff)
		return memmap.fb + fboff;
	return NULL;
}

static inline unsigned char *mac030_blit_dst_ptr(uint32 addr, uint32 len)
{
	if (addr <= MAC030_RAM_SZ && len <= MAC030_RAM_SZ - addr)
		return MAC030_RAM_PTR + addr;
	uint32 fboff = addr - MEMMAP_FB_MAC;
	if (fboff <= MEMMAP_FB_SIZE && len <= MEMMAP_FB_SIZE - fboff)
		return memmap.fb + fboff;
	return NULL;
}

/* Native fast path for QuickDraw's aligned 32-bit srcCopy Duff's-device loop
 * in the Mac IIsi ROM (+0x2cdd0..+0x2ce0b, verified by FNV-1a at init).
 * Called from JMP (An) when PC == ROM+0x2cdd2. */
static int __attribute__((noinline, unused)) mac030_rom_blit(uint ea)
{
	const uint32 loop_start = MAC030_RAM_SZ + 0x2cdd2u;
	const uint32 loop_dbra  = MAC030_RAM_SZ + 0x2cdf2u;
	if (ea < loop_start || ea > loop_dbra || (ea & 1u))
		return 0;

	uint32 first_longs = (loop_dbra - ea) >> 1;
	uint32 d0_w = REG_D[0] & 0xffffu;
	uint32 n_longs = first_longs + (d0_w << 4);
	if (n_longs == 0)
		return 0;
	uint32 n_bytes = n_longs << 2;

	uint32 src0 = REG_A[4];
	uint32 dst0 = REG_A[5];
	const unsigned char *s0 = mac030_blit_src_ptr(src0, n_bytes);
	unsigned char *d0 = mac030_blit_dst_ptr(dst0, n_bytes);
	if (!s0 || !d0)
		return 0;

	/* Multi-row fast path when there are no partial left/right edge masks */
	if (REG_D[2] == 0 && REG_D[3] == 0 && d0_w == (REG_D[6] & 0xffffu)) {
		uint32 rows = (REG_D[7] & 0xffffu) + 1u;
		sint32 src_bump = (sint32)(sint16)REG_A[2];
		sint32 dst_bump = (sint32)(sint16)REG_A[3];
		int64_t src_stride = (int64_t)n_bytes + (int64_t)src_bump;
		int64_t dst_stride = (int64_t)n_bytes + (int64_t)dst_bump;
		int64_t src_last = (int64_t)src0 + (int64_t)(rows - 1u) * src_stride;
		int64_t dst_last = (int64_t)dst0 + (int64_t)(rows - 1u) * dst_stride;
		if (src_last >= 0 && src_last <= 0xffffffffLL &&
		    dst_last >= 0 && dst_last <= 0xffffffffLL) {
			const unsigned char *s_last = mac030_blit_src_ptr((uint32)src_last, n_bytes);
			unsigned char *d_last = mac030_blit_dst_ptr((uint32)dst_last, n_bytes);
			if (s_last && d_last &&
			    (intptr_t)(s_last - s0) == (intptr_t)(src_last - (int64_t)src0) &&
			    (intptr_t)(d_last - d0) == (intptr_t)(dst_last - (int64_t)dst0)) {
				const unsigned char *s_lo = s0 < s_last ? s0 : s_last;
				const unsigned char *s_hi = (s0 > s_last ? s0 : s_last) + n_bytes;
				const unsigned char *d_lo = d0 < d_last ? d0 : d_last;
				const unsigned char *d_hi = (d0 > d_last ? d0 : d_last) + n_bytes;
				if ((uintptr_t)d_hi <= (uintptr_t)s_lo || (uintptr_t)s_hi <= (uintptr_t)d_lo) {
					if (src_bump == 0 && dst_bump == 0) {
						mac030_copy32_sram(d0, s0, n_bytes * rows);
					} else {
						const unsigned char *sp = s0;
						unsigned char *dp = d0;
						for (uint32 r = 0; r < rows; r++) {
							mac030_copy32_sram(dp, sp, n_bytes);
							sp += src_stride;
							dp += dst_stride;
						}
					}
					REG_A[4] = (uint32)((int64_t)src0 + (int64_t)rows * src_stride);
					REG_A[5] = (uint32)((int64_t)dst0 + (int64_t)rows * dst_stride);
					REG_D[0] = (REG_D[0] & 0xffff0000u) | 0xffffu;
					REG_D[1] = 0;
					REG_D[7] = (REG_D[7] & 0xffff0000u) | 0xffffu;
					FLAG_Z = ZFLAG_SET;
					M68K_SET_NVC_000();
					m68ki_jump(MAC030_RAM_SZ + 0x2ce0cu);
					return 1;
				}
			}
		}
	}

	/* Single-row fast path (masked edges or overlapping multi-row blits):
	 * reject forward intra-row overlap to match 68k move.l (A4)+,(A5)+ exactly */
	if ((uintptr_t)d0 > (uintptr_t)s0 && (uintptr_t)d0 - (uintptr_t)s0 < n_bytes)
		return 0;

	if ((uintptr_t)(d0 + n_bytes) <= (uintptr_t)s0 || (uintptr_t)(s0 + n_bytes) <= (uintptr_t)d0)
		mac030_copy32_sram(d0, s0, n_bytes);
	else
		memmove(d0, s0, n_bytes);
	uint32 last = mac030_be32(d0 + n_bytes - 4u);
	FLAG_Z = last;
	M68K_SET_NVC_N00(NFLAG_32(last));
	REG_A[4] = src0 + n_bytes;
	REG_A[5] = dst0 + n_bytes;
	REG_D[0] = (REG_D[0] & 0xffff0000u) | 0xffffu;
	m68ki_jump(MAC030_RAM_SZ + 0x2cdf6u);
	return 1;
}

/* Native fast path for QuickDraw's unaligned srcCopy/notSrcCopy loop
 * in the Mac IIsi ROM (+0x2ce10..+0x2ce2f, verified by FNV-1a at init).
 * Called from BFEXTU (An){...} when PC == ROM+0x2ce14. */
static int __attribute__((noinline, unused)) MAC030_FAST(mac030_rom_blit_unaligned)(void)
{
	sint16 d2_s = (sint16)(REG_D[2] & 0xffffu);
	if (d2_s < 0)
		return 0;
	uint32 count = (uint32)d2_s + 1u;
	sint32 step = (sint32)(sint16)REG_A[0];
	sint32 bit_off = (sint32)REG_D[6];
	sint32 byte_off = bit_off >> 3;
	uint32 shift = (uint32)bit_off & 7u;
	uint32 rd_len = (shift == 0) ? 4u : 5u;

	int64_t src0 = (int64_t)REG_A[4] + (int64_t)byte_off;
	int64_t src_last = src0 + (int64_t)(count - 1u) * (int64_t)step;
	int64_t dst0 = (int64_t)REG_A[5];
	int64_t dst_last = dst0 + (int64_t)(count - 1u) * (int64_t)step;
	if (src0 < 0 || src0 > 0xffffffffLL || src_last < 0 || src_last > 0xffffffffLL ||
	    dst0 < 0 || dst0 > 0xffffffffLL || dst_last < 0 || dst_last > 0xffffffffLL)
		return 0;

	const unsigned char *s0 = mac030_blit_src_ptr((uint32)src0, rd_len);
	const unsigned char *s_last = mac030_blit_src_ptr((uint32)src_last, rd_len);
	unsigned char *d0 = mac030_blit_dst_ptr((uint32)dst0, 4u);
	unsigned char *d_last = mac030_blit_dst_ptr((uint32)dst_last, 4u);
	if (!s0 || !s_last || !d0 || !d_last ||
	    (intptr_t)((uintptr_t)s_last - (uintptr_t)s0) != (intptr_t)(src_last - src0) ||
	    (intptr_t)((uintptr_t)d_last - (uintptr_t)d0) != (intptr_t)(dst_last - dst0))
		return 0;

	uint32 mask = REG_D[1];
	uint32 right_mask = REG_D[5];
	uint32 inv = REG_D[7];
	uint32 last_d0 = REG_D[0];
	const unsigned char *sp = s0;
	unsigned char *dp = d0;

	if (shift == 0 && inv == 0 && step == 4 && count >= 3u) {
		uint32 total_bytes = count << 2;
		if ((uintptr_t)(dp + total_bytes) <= (uintptr_t)sp ||
		    (uintptr_t)(sp + total_bytes) <= (uintptr_t)dp) {
			uint32 v0 = mac030_be32(sp);
			if (mask != 0xffffffffu)
				v0 = (v0 & mask) | (mac030_be32(dp) & ~mask);
			mac030_st32(dp, v0);
			mac030_copy32_sram(dp + 4, sp + 4, (count - 2u) << 2);
			uint32 end_off = (count - 1u) << 2;
			uint32 vr = mac030_be32(sp + end_off);
			if (right_mask != 0xffffffffu)
				vr = (vr & right_mask) | (mac030_be32(dp + end_off) & ~right_mask);
			mac030_st32(dp + end_off, vr);
			last_d0 = vr;
			goto done;
		}
	}

	for (uint32 i = 0; i < count; i++) {
		uint32 m = (i == 0) ? mask : ((i == count - 1u) ? right_mask : 0xffffffffu);
		uint32 v = (shift == 0) ? mac030_be32(sp)
					: ((mac030_be32(sp) << shift) | (sp[4] >> (8u - shift)));
		v ^= inv;
		if (m != 0xffffffffu)
			v = (v & m) | (mac030_be32(dp) & ~m);
		mac030_st32(dp, v);
		last_d0 = v;
		sp += step;
		dp += step;
	}

done:
	REG_A[4] = (uint32)((int64_t)REG_A[4] + (int64_t)count * (int64_t)step);
	REG_A[5] = (uint32)((int64_t)REG_A[5] + (int64_t)count * (int64_t)step);
	REG_D[0] = last_d0;
	REG_D[1] = 0xffffffffu;
	REG_D[2] = (REG_D[2] & 0xffff0000u) | 0xffffu;
	FLAG_N = NFLAG_SET;
	FLAG_Z = 0xffffu;
	FLAG_V = VFLAG_CLEAR;
	FLAG_C = CFLAG_SET;
	FLAG_X = XFLAG_SET;
	m68ki_jump(MAC030_RAM_SZ + 0x2ce2eu);
	return 1;
}

static inline int mac030_sane_target_ok(uint target)
{
	/* Unpatched ROM _FP68K (System 7.1 / ROM directly) */
	if (target - MAC030_RAM_SZ < MAC030_ROM_SZ)
		return 1;
	/* System 7.5 wrapper: intercepts only op 0x0b (FOB2D) and jumps to ROM */
	if (target <= MAC030_RAM_SZ - 24u) {
		const unsigned char *p = MAC030_RAM_PTR + target;
		if (mac030_be32(p) == 0x2f00701fu &&
		    mac030_be32(p + 4) == 0xc06f0008u &&
		    mac030_be32(p + 8) == 0x0c00000bu &&
		    mac030_be16(p + 18) == 0x4ef9u &&
		    mac030_be32(p + 20) - MAC030_RAM_SZ < MAC030_ROM_SZ)
			return 1;
	}
	return 0;
}

/* Native fast path for the Mac IIsi ROM's A-line trap dispatcher (+0x99b0),
 * native SANE _FP68K (0xA9EB), and native _BlockMove/_BlockMoveData (0x2E).
 * Checks vector 0x28 on every trap so early boot or patched dispatchers fall
 * back to the normal 68k exception path. */
static inline int mac030_dispatch_atrap(uint op)
{
	if (__builtin_expect(!mac030_atrap_ok || !FLAG_S || REG_VBR != 0, 0))
		return 0;
	const uint rom_disp = MAC030_RAM_SZ + 0x99b0u;
	if (__builtin_expect(mac030_be32(MAC030_RAM_PTR + 0x28u) != rom_disp, 0))
		return 0;

	if (op & 0x0800u) {
		/* Toolbox trap (0xA800..0xAFFF): table at 0x0E00, 1024 entries */
		uint target = mac030_be32(MAC030_RAM_PTR + 0x0e00u + ((op & 0x03ffu) << 2));
		if (__builtin_expect(op == 0xa9ebu && mac030_sane_target_ok(target), 0)) {
			uint32_t new_sp;
			int ccr = -1;
			if (mac030_sane_fp68k(REG_SP, &new_sp, &ccr)) {
				REG_SP = new_sp;
				if (ccr >= 0) {
					FLAG_X = (ccr & 0x10) ? XFLAG_SET : XFLAG_CLEAR;
					FLAG_N = (ccr & 0x08) ? NFLAG_SET : NFLAG_CLEAR;
					FLAG_Z = (ccr & 0x04) ? ZFLAG_SET : ZFLAG_CLEAR;
					FLAG_V = (ccr & 0x02) ? VFLAG_SET : VFLAG_CLEAR;
					FLAG_C = (ccr & 0x01) ? CFLAG_SET : CFLAG_CLEAR;
				}
				return 1;
			}
		}
		if (!(op & 0x0400u)) {
			/* No auto-pop: push return PC (PPC + 2 == REG_PC) */
			uint sp = REG_SP - 4u;
			if (__builtin_expect(sp > MAC030_RAM_SZ - 4u, 0))
				return 0;
			REG_SP = sp;
			mac030_st32(MAC030_RAM_PTR + sp, REG_PC);
		}
		/* Match ROM dispatcher's subi.w #$AC00, D2 (sets X=1 without auto-pop,
		 * X=0 with auto-pop) and final move.l (A7)+, D2 flags. */
		FLAG_X = (op & 0x0400u) ? XFLAG_CLEAR : XFLAG_SET;
		uint d2 = REG_D[2];
		FLAG_Z = d2;
		M68K_SET_NVC_N00(NFLAG_32(d2));
		m68ki_jump(target);
		return 1;
	}

	/* OS trap (0xA000..0xA7FF): table at 0x0400, 256 entries */
	uint target = mac030_be32(MAC030_RAM_PTR + 0x0400u + ((op & 0x00ffu) << 2));
	if (__builtin_expect((op & 0xf9ffu) == 0xa02eu &&
			     (target - MAC030_RAM_SZ < MAC030_ROM_SZ), 0)) {
		/* _BlockMove / _BlockMoveData / Uncached: native copy when trap $2E
		 * is unpatched in ROM and either bit 9 = Data or jCacheFlush ($6f4)
		 * is in ROM or Basilisk's no-op M68K_EMUL_OP_BLOCK_MOVE patch. */
		uint jcf = mac030_be32(MAC030_RAM_PTR + 0x06f4u);
		if ((op & 0x0200u) ||
		    (jcf - MAC030_RAM_SZ < MAC030_ROM_SZ) ||
		    (jcf <= MAC030_RAM_SZ - 10u &&
		     (mac030_be16(MAC030_RAM_PTR + jcf) == 0x7130u ||
		      mac030_be16(MAC030_RAM_PTR + jcf + 4u) == 0x7130u))) {
			if (mac030_blockmove(REG_A[0], REG_A[1], (sint32)REG_D[0])) {
				REG_D[0] = 0;
				FLAG_Z = ZFLAG_SET;
				M68K_SET_NVC_000();
				return 1;
			}
		}
	}

	uint next_pc = REG_PC;
	if (!(op & 0x0100u)) {
		/* Save A0, A1, D1, D2, A2; return through ROM epilogue at +0x9a0a */
		uint sp = REG_SP - 32u;
		if (__builtin_expect(sp > MAC030_RAM_SZ - 32u, 0))
			return 0;
		unsigned char *p = MAC030_RAM_PTR + sp;
		REG_SP = sp;
		mac030_st32(p + 0,  MAC030_RAM_SZ + 0x9a0au);
		mac030_st32(p + 4,  REG_A[0]);
		mac030_st32(p + 8,  REG_A[1]);
		mac030_st32(p + 12, REG_D[1]);
		mac030_st32(p + 16, REG_D[2]);
		mac030_st32(p + 20, REG_A[2]);
		mac030_st32(p + 24, 0);
		mac030_st32(p + 28, next_pc);
		REG_D[1] = (REG_D[1] & 0xffff0000u) | op;
		REG_D[2] = (REG_D[2] & 0xffff0000u) | (op & 0x00ffu);
		REG_A[2] = next_pc;
		uint a0 = REG_A[0];
		FLAG_Z = a0;
		M68K_SET_NVC_N00(NFLAG_32(a0));
		m68ki_jump(target);
		return 1;
	} else {
		/* Don't save A0; return through ROM epilogue at +0x9a26 */
		uint sp = REG_SP - 28u;
		if (__builtin_expect(sp > MAC030_RAM_SZ - 28u, 0))
			return 0;
		unsigned char *p = MAC030_RAM_PTR + sp;
		REG_SP = sp;
		mac030_st32(p + 0,  MAC030_RAM_SZ + 0x9a26u);
		mac030_st32(p + 4,  REG_A[1]);
		mac030_st32(p + 8,  REG_D[1]);
		mac030_st32(p + 12, REG_D[2]);
		mac030_st32(p + 16, REG_A[2]);
		mac030_st32(p + 20, 0);
		mac030_st32(p + 24, next_pc);
		REG_D[1] = (REG_D[1] & 0xffff0000u) | op;
		REG_D[2] = (REG_D[2] & 0xffff0000u) | 0x0100u | (op & 0x00ffu);
		REG_A[2] = next_pc;
		uint d2b = op & 0x00ffu;
		FLAG_Z = d2b;
		M68K_SET_NVC_N00(NFLAG_8(d2b));
		m68ki_jump(target);
		return 1;
	}
}
#endif

static inline void m68ki_exception_1010(void)
{
	uint sr;
#if M68K_ALINE_HAS_CALLBACK
	/* pico-mac: let the host take an A-line trap (return nonzero if handled).
	 * Only _EgretDispatch (0xa092) is taken, so check inline before spilling
	 * registers into mac030_greg_aline. */
#if MAC030
	if (__builtin_expect(REG_IR == 0xa092, 0) && M68K_ALINE_CALLBACK(REG_IR))
		return;
#else
	if (M68K_ALINE_CALLBACK(REG_IR))
		return;
#endif
#endif
#if MAC030 && !M68K_EMULATE_PMMU && !M68K_EMULATE_FC && !M68K_EMULATE_ADDRESS_ERROR && !M68K_EMULATE_TRACE
	if (__builtin_expect(mac030_dispatch_atrap(REG_IR), 1))
		return;
#endif
#if M68K_LOG_1010_1111 == OPT_ON
	M68K_DO_LOG_EMU((M68K_LOG_FILEHANDLE "%s at %08x: called 1010 instruction %04x (%s)\n",
					 m68ki_cpu_names[CPU_TYPE], ADDRESS_68K(REG_PPC), REG_IR,
					 m68ki_disassemble_quick(ADDRESS_68K(REG_PPC))));
#endif

#if MAC030_GREG_BUILD
	REG_PPC = REG_PC - 2;
#endif
	sr = m68ki_init_exception();
	m68ki_stack_frame_0000(REG_PPC, sr, EXCEPTION_1010);
	m68ki_jump_vector(EXCEPTION_1010);

	/* Use up some clock cycles and undo the instruction's cycles */
	USE_CYCLES(CYC_EXCEPTION[EXCEPTION_1010] - CYC_INSTRUCTION(REG_IR));
}

/* Exception for F-Line instructions */
static inline void m68ki_exception_1111(void)
{
	uint sr;

#if M68K_LOG_1010_1111 == OPT_ON
	M68K_DO_LOG_EMU((M68K_LOG_FILEHANDLE "%s at %08x: called 1111 instruction %04x (%s)\n",
					 m68ki_cpu_names[CPU_TYPE], ADDRESS_68K(REG_PPC), REG_IR,
					 m68ki_disassemble_quick(ADDRESS_68K(REG_PPC))));
#endif

#if MAC030_GREG_BUILD
	REG_PPC = REG_PC - 2;
#endif
	sr = m68ki_init_exception();
	m68ki_stack_frame_0000(REG_PPC, sr, EXCEPTION_1111);
	m68ki_jump_vector(EXCEPTION_1111);

	/* Use up some clock cycles and undo the instruction's cycles */
	USE_CYCLES(CYC_EXCEPTION[EXCEPTION_1111] - CYC_INSTRUCTION(REG_IR));
}

#if M68K_ILLG_HAS_CALLBACK == OPT_SPECIFY_HANDLER
extern int m68ki_illg_callback(int);
#endif

/* Exception for illegal instructions */
static inline void m68ki_exception_illegal(void)
{
	uint sr;

#if MAC030_GREG_BUILD
	REG_PPC = REG_PC - 2;
#endif
	M68K_DO_LOG((M68K_LOG_FILEHANDLE "%s at %08x: illegal instruction %04x (%s)\n",
				 m68ki_cpu_names[CPU_TYPE], ADDRESS_68K(REG_PPC), REG_IR,
				 m68ki_disassemble_quick(ADDRESS_68K(REG_PPC))));
	if (m68ki_illg_callback(REG_IR))
	    return;

	sr = m68ki_init_exception();

	#if M68K_EMULATE_ADDRESS_ERROR == OPT_ON
	if(CPU_TYPE_IS_000(CPU_TYPE))
	{
		CPU_INSTR_MODE = INSTRUCTION_NO;
	}
	#endif /* M68K_EMULATE_ADDRESS_ERROR */

	m68ki_stack_frame_0000(REG_PPC, sr, EXCEPTION_ILLEGAL_INSTRUCTION);
	m68ki_jump_vector(EXCEPTION_ILLEGAL_INSTRUCTION);

	/* Use up some clock cycles and undo the instruction's cycles */
	USE_CYCLES(CYC_EXCEPTION[EXCEPTION_ILLEGAL_INSTRUCTION] - CYC_INSTRUCTION(REG_IR));
}

/* Exception for format errror in RTE */
static inline void m68ki_exception_format_error(void)
{
	uint sr = m68ki_init_exception();
	m68ki_stack_frame_0000(REG_PC, sr, EXCEPTION_FORMAT_ERROR);
	m68ki_jump_vector(EXCEPTION_FORMAT_ERROR);

	/* Use up some clock cycles and undo the instruction's cycles */
	USE_CYCLES(CYC_EXCEPTION[EXCEPTION_FORMAT_ERROR] - CYC_INSTRUCTION(REG_IR));
}

/* Exception for address error */
static inline void m68ki_exception_address_error(void)
{
	uint sr = m68ki_init_exception();

	/* If we were processing a bus error, address error, or reset,
	 * while writing the stack frame, this is a catastrophic failure.
	 * Halt the CPU
	 */
	if(CPU_RUN_MODE == RUN_MODE_BERR_AERR_RESET_WSF)
	{
		m68k_read_memory_8(0x00ffff01);
		CPU_STOPPED = STOP_LEVEL_HALT;
		return;
	}
	CPU_RUN_MODE = RUN_MODE_BERR_AERR_RESET_WSF;

	/* Note: This is implemented for 68000 only! */
	m68ki_stack_frame_buserr(sr);

	m68ki_jump_vector(EXCEPTION_ADDRESS_ERROR);

	CPU_RUN_MODE = RUN_MODE_BERR_AERR_RESET;

	/* Use up some clock cycles. Note that we don't need to undo the
	instruction's cycles here as we've longjmp:ed directly from the
	instruction handler without passing the part of the excecute loop
	that deducts instruction cycles */
	USE_CYCLES(CYC_EXCEPTION[EXCEPTION_ADDRESS_ERROR]);
}


/* Service an interrupt request and start exception processing */
static inline void m68ki_exception_interrupt(uint int_level)
{
	uint vector;
	uint sr;
	uint new_pc;

	#if M68K_EMULATE_ADDRESS_ERROR == OPT_ON
	if(CPU_TYPE_IS_000(CPU_TYPE))
	{
		CPU_INSTR_MODE = INSTRUCTION_NO;
	}
	#endif /* M68K_EMULATE_ADDRESS_ERROR */

	/* Turn off the stopped state */
	CPU_STOPPED &= ~STOP_LEVEL_STOP;

	/* If we are halted, don't do anything */
	if(CPU_STOPPED)
		return;

	/* Acknowledge the interrupt */
	vector = m68ki_int_ack(int_level);

	/* Get the interrupt vector */
	if(vector == M68K_INT_ACK_AUTOVECTOR)
		/* Use the autovectors.  This is the most commonly used implementation */
		vector = EXCEPTION_INTERRUPT_AUTOVECTOR+int_level;
	else if(vector == M68K_INT_ACK_SPURIOUS)
		/* Called if no devices respond to the interrupt acknowledge */
		vector = EXCEPTION_SPURIOUS_INTERRUPT;
	else if(vector > 255)
	{
		M68K_DO_LOG_EMU((M68K_LOG_FILEHANDLE "%s at %08x: Interrupt acknowledge returned invalid vector $%x\n",
				 m68ki_cpu_names[CPU_TYPE], ADDRESS_68K(REG_PC), vector));
		return;
	}

	/* Start exception processing */
	sr = m68ki_init_exception();

	/* Set the interrupt mask to the level of the one being serviced */
	FLAG_INT_MASK = int_level<<8;

	/* Get the new PC */
	new_pc = m68ki_read_data_32((vector<<2) + REG_VBR);

	/* If vector is uninitialized, call the uninitialized interrupt vector */
	if(new_pc == 0)
		new_pc = m68ki_read_data_32((EXCEPTION_UNINITIALIZED_INTERRUPT<<2) + REG_VBR);

	/* Generate a stack frame */
	m68ki_stack_frame_0000(REG_PC, sr, vector);
	if(FLAG_M && CPU_TYPE_IS_EC020_PLUS(CPU_TYPE))
	{
		/* Create throwaway frame */
		m68ki_set_sm_flag(FLAG_S);	/* clear M */
		sr |= 0x2000; /* Same as SR in master stack frame except S is forced high */
		m68ki_stack_frame_0001(REG_PC, sr, vector);
	}

	m68ki_jump(new_pc);

	/* Defer cycle counting until later */
	USE_CYCLES(CYC_EXCEPTION[vector]);

#if !M68K_EMULATE_INT_ACK
	/* Automatically clear IRQ if we are not using an acknowledge scheme */
	CPU_INT_LEVEL = 0;
#endif /* M68K_EMULATE_INT_ACK */
}


/* ASG: Check for interrupts */
static inline void m68ki_check_interrupts(void)
{
	if(m68ki_cpu.nmi_pending)
	{
		m68ki_cpu.nmi_pending = FALSE;
		m68ki_exception_interrupt(7);
	}
	else if(CPU_INT_LEVEL > FLAG_INT_MASK)
		m68ki_exception_interrupt(CPU_INT_LEVEL>>8);
}



/* ======================================================================== */
/* ============================== END OF FILE ============================= */
/* ======================================================================== */

#ifdef __cplusplus
}
#endif

#endif /* M68KCPU__HEADER */
