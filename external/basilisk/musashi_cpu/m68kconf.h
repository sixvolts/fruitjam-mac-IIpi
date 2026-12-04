/*
 *  m68kconf.h - Musashi configuration for Basilisk II (pico-mac PLAN-030 A2)
 *
 *  A 68030 with no PMMU, matching the pico-mac firmware target.  Based on
 *  umac's include/m68kconf.h so the two stay comparable.  The FPU is
 *  switched at runtime with m68k_fpu_present.
 */

#ifndef M68KCONF__HEADER
#define M68KCONF__HEADER

#define OPT_OFF             0
#define OPT_ON              1
#define OPT_SPECIFY_HANDLER 2

/* mac030: on the board (GCC), the files that run instructions keep the CPU
 * pointer, PC, IR and cycle count in registers (Musashi/m68kcpu.h,
 * m68kexec.c).  CMake defines MAC030_GREG_FILE for those files only. */
#if MAC030 && PICO_ON_DEVICE && !MAC030_COUNT_INSNS && defined(__GNUC__) && !defined(__clang__)
#define MAC030_GREG_BUILD 1
#if MAC030_GREG_FILE
#define MAC030_GREG_TU 1
#endif
#endif

#ifndef M68K_COMPILE_FOR_MAME
#define M68K_COMPILE_FOR_MAME      OPT_OFF
#endif

#if M68K_COMPILE_FOR_MAME == OPT_OFF

/* Musashi's CPU-class tests only work with the lower classes enabled too:
 * with 020 off, CPU_TYPE_IS_020_PLUS is 0 and CPU_TYPE_IS_000 is 1; with
 * EC020 off, CPU_TYPE_IS_010_LESS is a constant 1, so effective addresses
 * use the 68000 path (no scaled index).  Enable 010/EC020/020 so a 68030
 * really behaves as one; the CPU type is still chosen at runtime. */
#define M68K_EMULATE_010            OPT_ON
#define M68K_EMULATE_EC020          OPT_ON
#define M68K_EMULATE_020            OPT_ON
#define M68K_EMULATE_030            OPT_ON
#define M68K_EMULATE_040            OPT_OFF
#define M68K_EMULATE_PMMU           OPT_OFF

#define M68K_SEPARATE_READS         OPT_OFF
#define M68K_SIMULATE_PD_WRITES     OPT_OFF

/* Autovectored interrupts; Basilisk II only raises level 1 */
#define M68K_EMULATE_INT_ACK        OPT_OFF
#define M68K_INT_ACK_CALLBACK(A)    0

#define M68K_EMULATE_BKPT_ACK       OPT_OFF
#define M68K_BKPT_ACK_CALLBACK()    0
#define M68K_EMULATE_TRACE          OPT_OFF
#define M68K_EMULATE_RESET          OPT_OFF
#define M68K_RESET_CALLBACK()
#define M68K_CMPILD_HAS_CALLBACK    OPT_OFF
#define M68K_CMPILD_CALLBACK(v,r)
#define M68K_RTE_HAS_CALLBACK       OPT_OFF
#define M68K_RTE_CALLBACK()
#define M68K_TAS_HAS_CALLBACK       OPT_OFF
#define M68K_TAS_CALLBACK()         1

/* Basilisk II's EMUL_OP opcodes (0x71xx) arrive as illegal instructions */
#define M68K_ILLG_HAS_CALLBACK      OPT_SPECIFY_HANDLER
#if MAC030_GREG_TU	/* the CPU's state is in registers: m68kexec.c's wrappers sync it */
#define M68K_ILLG_CALLBACK(opcode)  mac030_greg_illg(opcode)
#else
#define M68K_ILLG_CALLBACK(opcode)  basilisk_illg(opcode)
#endif

/* pico-mac addition: A-line traps can be taken by the host (Egret stub) */
#define M68K_ALINE_HAS_CALLBACK     OPT_ON
#if MAC030_GREG_TU
#define M68K_ALINE_CALLBACK         mac030_greg_aline
#else
#define M68K_ALINE_CALLBACK         basilisk_aline
#endif

#define M68K_EMULATE_FC             OPT_OFF
#define M68K_SET_FC_CALLBACK(A)
#define M68K_MONITOR_PC             OPT_OFF
#define M68K_SET_PC_CALLBACK(A)
/* Debug: record recent PCs, dumped at the first bad memory access */
#if MAC030 && PICO_ON_DEVICE && !MAC030_COUNT_INSNS
/* mac030: no per-instruction hook on the board (PERF_STATS builds count) */
#define M68K_INSTRUCTION_HOOK       OPT_OFF
#else
#define M68K_INSTRUCTION_HOOK       OPT_SPECIFY_HANDLER
#endif
#define M68K_INSTRUCTION_CALLBACK(pc) basilisk_instr_hook(pc)
#define M68K_EMULATE_PREFETCH       OPT_OFF
#define M68K_EMULATE_ADDRESS_ERROR  OPT_OFF
#define M68K_LOG_ENABLE             OPT_OFF
#define M68K_LOG_1010_1111          OPT_OFF
#define M68K_LOG_FILEHANDLE         stderr
#define M68K_DASM_ENABLE            OPT_ON

/* Runtime-built tables, so handlers match the 68030; the firmware's static
 * table is 68000-only and needs checking before it can run an 030. */
#define M68K_DYNAMIC_INSTR_TABLES   OPT_ON
#if MAC030 && PICO_ON_DEVICE
/* mac030: the per-CPU cycle table is 320KB of SRAM; Basilisk times nothing by
 * CPU cycles, so the board charges a flat 8 per instruction */
#define M68K_CYCLE_COUNTING         OPT_OFF
#else
#define M68K_CYCLE_COUNTING         OPT_ON
#endif
#if MAC030
/* mac030: a fixed 68030 lets every CPU_TYPE_IS_* test fold at compile time
 * (Musashi maps the public enum to its internal bits; the old mismatch is
 * fixed), and brief extension words are decoded inline (as bench030) */
#define M68K_FIXED_CPU_TYPE         M68K_CPU_TYPE_68030
#define M68K_INLINE_BRIEF_EA        1
#endif
#define M68K_BUS_ERR_ENABLE         OPT_OFF
#define M68K_USE_64_BIT             OPT_ON

#ifdef __cplusplus
extern "C" {
#endif
unsigned int bii_read8(unsigned int addr);
unsigned int bii_read16(unsigned int addr);
unsigned int bii_read32(unsigned int addr);
void bii_write8(unsigned int addr, unsigned int v);
void bii_write16(unsigned int addr, unsigned int v);
void bii_write32(unsigned int addr, unsigned int v);
int basilisk_illg(int opcode);
int basilisk_aline(int opcode);
int mac030_greg_illg(int opcode);	/* m68kexec.c */
int mac030_greg_aline(int opcode);
void basilisk_instr_hook(unsigned int pc);
#ifdef __cplusplus
}
#endif

#if MAC030 && PICO_ON_DEVICE
/* mac030: m68k_execute and the profile's hot handlers (decorated by
 * decorate_ops.py from tools/fn_hot_mac030.txt) run from SRAM */
#define M68K_FAST_FUNC(x) __attribute__((section(".time_critical." #x))) x
#endif

#if MAC030 && PICO_ON_DEVICE
/* mac030: dispatch through the paged opcode table in SRAM (src/mac030/optable.h) */
#include "optable.h"
extern optable_t mac030_optable;
extern m68k_handler_t mac030_opblocks[];
#define M68K_DISPATCH(op) mac030_optable.map[(op) >> 5][(op) & 31]()
#endif

#if MAC030
/* mac030: Basilisk runs the Mac 32-bit clean (no 24-bit mode), so the
 * address bus needs no mask (bench030 measured +5.9%) */
#define ADDRESS_68K(A) (A)
#endif

#if MAC030
/* mac030: inline fast paths (as bench030's BENCH_FASTPATH): Mac RAM is one
 * host block from address 0, and the ROM (flash on the board) starts at
 * ram_size, so reads of either, including every instruction fetch, skip the
 * glue.  Everything else, and reads straddling a region's end, take the
 * glue's region lookup.  Mac memory is big-endian bytes. */
#include "memmap.h"
#if PICO_ON_DEVICE
/* On the board the map is fixed (boot030.cpp checks it), so the bounds and
 * bases are constants and each access needs no loads to find them */
#define MAC030_RAM_PTR ((unsigned char *)0x11000000u)		/* PSRAM, cached */
#define MAC030_RAM_SZ  ((unsigned int)MAC030_RAM_MB << 20)
#define MAC030_ROM_PTR ((const unsigned char *)0x10180000u)	/* ROM030_ROM_XIP */
#define MAC030_ROM_SZ  0x80000u
#else
#define MAC030_RAM_PTR memmap.ram
#define MAC030_RAM_SZ  memmap.ram_size
#define MAC030_ROM_PTR memmap.rom
#define MAC030_ROM_SZ  memmap.rom_size
#endif
/* Big-endian loads and stores as one host access plus a byte swap (as
 * bench030); the M33 allows unaligned accesses to SRAM and the XIP windows */
#include <string.h>
#if PICO_ON_DEVICE && defined(__GNUC__)
/* ldrh zero-extends and rev16 keeps the top half zero, so skip the uxth
 * GCC adds after __builtin_bswap16 (one cycle off every opcode fetch) */
static inline unsigned int mac030_be16(const unsigned char *p)
{ unsigned short h; memcpy(&h, p, 2); unsigned int v = h; __asm__("rev16 %0, %0" : "+r"(v)); return v; }
#else
static inline unsigned int mac030_be16(const unsigned char *p)
{ unsigned short v; memcpy(&v, p, 2); return __builtin_bswap16(v); }
#endif
static inline unsigned int mac030_be32(const unsigned char *p)
{ unsigned int v; memcpy(&v, p, 4); return __builtin_bswap32(v); }
static inline void mac030_st16(unsigned char *p, unsigned int x)
{ unsigned short v = __builtin_bswap16((unsigned short)x); memcpy(p, &v, 2); }
static inline void mac030_st32(unsigned char *p, unsigned int x)
{ unsigned int v = __builtin_bswap32(x); memcpy(p, &v, 4); }
static inline unsigned int mac030_rd8(unsigned int a)
{
	if (__builtin_expect(a < MAC030_RAM_SZ, 1)) return MAC030_RAM_PTR[a];
	if (__builtin_expect(a - MAC030_RAM_SZ < MAC030_ROM_SZ, 1)) return MAC030_ROM_PTR[a - MAC030_RAM_SZ];
	return bii_read8(a);
}
static inline unsigned int mac030_rd16(unsigned int a)
{
	if (__builtin_expect(a <= MAC030_RAM_SZ - 2, 1)) return mac030_be16(MAC030_RAM_PTR + a);
	if (__builtin_expect(a - MAC030_RAM_SZ <= MAC030_ROM_SZ - 2, 1)) return mac030_be16(MAC030_ROM_PTR + (a - MAC030_RAM_SZ));
	return bii_read16(a);
}
static inline unsigned int mac030_rd32(unsigned int a)
{
	if (__builtin_expect(a <= MAC030_RAM_SZ - 4, 1)) return mac030_be32(MAC030_RAM_PTR + a);
	if (__builtin_expect(a - MAC030_RAM_SZ <= MAC030_ROM_SZ - 4, 1)) return mac030_be32(MAC030_ROM_PTR + (a - MAC030_RAM_SZ));
	return bii_read32(a);
}
/* Stack pops always hit RAM; skip the unreachable ROM check */
static inline unsigned int mac030_rd16_ram(unsigned int a)
{
	if (__builtin_expect(a <= MAC030_RAM_SZ - 2, 1)) return mac030_be16(MAC030_RAM_PTR + a);
	return bii_read16(a);
}
static inline unsigned int mac030_rd32_ram(unsigned int a)
{
	if (__builtin_expect(a <= MAC030_RAM_SZ - 4, 1)) return mac030_be32(MAC030_RAM_PTR + a);
	return bii_read32(a);
}
static inline void mac030_wr8(unsigned int a, unsigned int v)
{ if (__builtin_expect(a < MAC030_RAM_SZ, 1)) MAC030_RAM_PTR[a] = v; else bii_write8(a, v); }
static inline void mac030_wr16(unsigned int a, unsigned int v)
{ if (__builtin_expect(a <= MAC030_RAM_SZ - 2, 1)) mac030_st16(MAC030_RAM_PTR + a, v); else bii_write16(a, v); }
static inline void mac030_wr32(unsigned int a, unsigned int v)
{ if (__builtin_expect(a <= MAC030_RAM_SZ - 4, 1)) mac030_st32(MAC030_RAM_PTR + a, v); else bii_write32(a, v); }
#define m68k_read_memory_8(A)        mac030_rd8(A)
#define m68k_read_memory_16(A)       mac030_rd16(A)
#define m68k_read_memory_32(A)       mac030_rd32(A)
#define m68k_read_instr_16(A)        mac030_rd16(A)
#define m68k_read_disassembler_16(A) mac030_rd16(A)
#define m68k_read_disassembler_32(A) mac030_rd32(A)
#define m68k_write_memory_8(A, V)    mac030_wr8(A, V)
#define m68k_write_memory_16(A, V)   mac030_wr16(A, V)
#define m68k_write_memory_32(A, V)   mac030_wr32(A, V)
#else
#define m68k_read_memory_8(A)        bii_read8(A)
#define m68k_read_memory_16(A)       bii_read16(A)
#define m68k_read_memory_32(A)       bii_read32(A)
#define m68k_read_instr_16(A)        bii_read16(A)
#define m68k_read_disassembler_16(A) bii_read16(A)
#define m68k_read_disassembler_32(A) bii_read32(A)
#define m68k_write_memory_8(A, V)    bii_write8(A, V)
#define m68k_write_memory_16(A, V)   bii_write16(A, V)
#define m68k_write_memory_32(A, V)   bii_write32(A, V)
#endif

#endif /* M68K_COMPILE_FOR_MAME */

#endif /* M68KCONF__HEADER */
