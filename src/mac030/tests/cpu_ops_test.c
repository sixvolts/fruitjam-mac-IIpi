/* 68030 addressing modes, MOVEM.L (RAM fast path + low-RAM/FB fallbacks),
 * RAM<->ROM PC transitions, stack/SR/RTE switching, 68030 scaled & full EAs,
 * and deterministic 68030 integer kernels checked against native C oracles. */
#include <stdint.h>
#include <stdlib.h>
#include <string.h>
#include "m68k.h"
#include "optable.h"
#include "memmap.h"
#include "check.h"

extern m68k_handler_t *m68ki_instruction_jump_table;

unsigned int bii_read8(unsigned int a) { uint8_t *p = memmap_mac2host(a, 1); return p ? p[0] : 0; }
unsigned int bii_read16(unsigned int a) { uint8_t *p = memmap_mac2host(a, 2); return p ? (p[0] << 8) | p[1] : 0; }
unsigned int bii_read32(unsigned int a) { uint8_t *p = memmap_mac2host(a, 4); return p ? (uint32_t)p[0] << 24 | p[1] << 16 | p[2] << 8 | p[3] : 0; }
void bii_write8(unsigned int a, unsigned int v) { uint8_t *p = memmap_mac2host_writable(a, 1); if (p) p[0] = v; }
void bii_write16(unsigned int a, unsigned int v) { uint8_t *p = memmap_mac2host_writable(a, 2); if (p) { p[0] = v >> 8; p[1] = v; } }
void bii_write32(unsigned int a, unsigned int v) { uint8_t *p = memmap_mac2host_writable(a, 4); if (p) { p[0] = v >> 24; p[1] = v >> 16; p[2] = v >> 8; p[3] = v; } }
int basilisk_illg(int op) { (void)op; return 0; }
int basilisk_aline(int op) { (void)op; return 0; }
void basilisk_instr_hook(unsigned int pc) { (void)pc; }

static uint8_t *g_ram, *g_rom, *g_fb;
static const uint32_t RAM_SZ = 1u << 20;
static const uint32_t ROM_SZ = 512u << 10;

static void wr16(uint8_t *base, uint32_t off, uint16_t v)
{
	base[off] = (uint8_t)(v >> 8);
	base[off + 1] = (uint8_t)v;
}

static void wr32(uint8_t *base, uint32_t off, uint32_t v)
{
	base[off] = (uint8_t)(v >> 24);
	base[off + 1] = (uint8_t)(v >> 16);
	base[off + 2] = (uint8_t)(v >> 8);
	base[off + 3] = (uint8_t)v;
}

static uint32_t rd32(const uint8_t *base, uint32_t off)
{
	return (uint32_t)base[off] << 24 | (uint32_t)base[off + 1] << 16 |
	       (uint32_t)base[off + 2] << 8 | base[off + 3];
}

static void reset_to(uint32_t pc, uint32_t sp)
{
	wr32(g_ram, 0, sp);
	wr32(g_ram, 4, pc);
	m68k_pulse_reset();
	m68k_set_reg(M68K_REG_SR, 0x2000);
	m68k_set_reg(M68K_REG_VBR, 0);
}

/* 1. RAM <-> ROM control-flow and PC-relative addressing (validates greg_pcbase) */
static void test_ram_rom_transitions(void)
{
	const uint32_t rom_base = RAM_SZ;
	/* ROM routine at ROM+0x100:
	 *   lea    (table,pc), a0    ; pc=rom+0x102 -> disp=+0x12 -> rom+0x114
	 *   move.l (a0), d0          ; 0x12345678
	 *   add.l  (4,a0), d0        ; + 0x11111111 = 0x23456789
	 *   bra.l  ram_helper        ; 32-bit branch back to RAM 0x2100!
	 * ROM+0x114: dc.l 0x12345678, 0x11111111 */
	uint32_t p = 0x100;
	wr16(g_rom, p, 0x41fa); p += 2; wr16(g_rom, p, 0x0012); p += 2; /* lea ($12,pc), a0 */
	wr16(g_rom, p, 0x2010); p += 2;                                 /* move.l (a0), d0 */
	wr16(g_rom, p, 0xd0a8); p += 2; wr16(g_rom, p, 0x0004); p += 2; /* add.l (4,a0), d0 */
	uint32_t bral_pc = rom_base + p + 2;
	wr16(g_rom, p, 0x60ff); p += 2;                                 /* bra.l 0x2100 */
	wr32(g_rom, p, 0x2100u - bral_pc); p += 4;
	CHECK(p == 0x110);
	wr32(g_rom, 0x114, 0x12345678u);
	wr32(g_rom, 0x118, 0x11111111u);

	/* RAM helper at 0x2100:
	 *   addi.l #$01010101, d0
	 *   rts                      ; returns to caller in RAM */
	p = 0x2100;
	wr16(g_ram, p, 0x0680); p += 2; wr32(g_ram, p, 0x01010101u); p += 4;
	wr16(g_ram, p, 0x4e75); /* rts */

	/* RAM caller at 0x2000:
	 *   jsr    (rom_base+0x100).l
	 *   stop   #$2000 */
	p = 0x2000;
	wr16(g_ram, p, 0x4eb9); p += 2; wr32(g_ram, p, rom_base + 0x100u); p += 4;
	wr16(g_ram, p, 0x4e72); p += 2; wr16(g_ram, p, 0x2000);

	reset_to(0x2000, 0x4000);
	m68k_execute(500);
	CHECK(m68k_get_reg(NULL, M68K_REG_PC) == 0x200a);
	CHECK(m68k_get_reg(NULL, M68K_REG_A7) == 0x4000);
	CHECK(m68k_get_reg(NULL, M68K_REG_A0) == rom_base + 0x114u);
	CHECK(m68k_get_reg(NULL, M68K_REG_D0) == 0x2446688au);
}

/* 2. MOVEM.L: fast RAM path, low-RAM (<64) fallback, high-RAM boundary, and FB fallback */
static void test_movem_one(uint32_t start_ea, uint16_t mask, int is_fb)
{
	/* Prepare unique register values D0-D7, A0-A6 */
	uint32_t orig[16];
	for (int i = 0; i < 16; i++)
		orig[i] = 0xa0000000u + (uint32_t)i * 0x01010101u;
	orig[8 + 5] = start_ea; /* A5 is our transfer base register */

	/* Code at 0x2000:
	 *   movem.l <pd_mask>, -(a5)  ; 0x48e5, pd_mask
	 *   stop #$2000
	 * Remember: -(An) mask bit i corresponds to register 15-i (bit 0 = A7, bit 15 = D0). */
	uint16_t pd_mask = 0;
	for (int i = 0; i < 16; i++)
		if (mask & (1u << i))
			pd_mask |= (uint16_t)(1u << (15 - i));

	wr16(g_ram, 0x2000, 0x48e5); wr16(g_ram, 0x2002, pd_mask);
	wr16(g_ram, 0x2004, 0x4e72); wr16(g_ram, 0x2006, 0x2000);

	reset_to(0x2000, 0x4000);
	for (int i = 0; i < 8; i++) {
		m68k_set_reg((m68k_register_t)(M68K_REG_D0 + i), orig[i]);
		if (i != 7)
			m68k_set_reg((m68k_register_t)(M68K_REG_A0 + i), orig[8 + i]);
	}
	orig[15] = 0x4000;
	m68k_execute(500);

	int count = __builtin_popcount(mask);
	uint32_t end_ea = start_ea - (uint32_t)count * 4u;
	CHECK(m68k_get_reg(NULL, M68K_REG_A5) == end_ea);

	/* Verify stored longs in memory (lowest address holds lowest-numbered reg) */
	uint32_t cursor = end_ea;
	for (int i = 0; i < 16; i++) {
		if (!(mask & (1u << i)))
			continue;
		uint32_t got = is_fb ? rd32(g_fb, cursor - MEMMAP_FB_MAC) : rd32(g_ram, cursor);
		CHECK(got == orig[i]);
		cursor += 4;
	}

	/* Now test MOVEM.L (a5)+, <mask> (0x4cdd, mask) restoring into zeroed regs */
	wr16(g_ram, 0x2000, 0x4cdd); wr16(g_ram, 0x2002, mask);
	wr16(g_ram, 0x2004, 0x4e72); wr16(g_ram, 0x2006, 0x2000);
	reset_to(0x2000, 0x4000);
	for (int i = 0; i < 8; i++) {
		m68k_set_reg((m68k_register_t)(M68K_REG_D0 + i), 0);
		if (i != 7)
			m68k_set_reg((m68k_register_t)(M68K_REG_A0 + i), 0);
	}
	m68k_set_reg(M68K_REG_A5, end_ea);
	m68k_execute(500);

	CHECK(m68k_get_reg(NULL, M68K_REG_A5) == start_ea);
	for (int i = 0; i < 15; i++) {
		if (i == 8 + 5) continue; /* A5 overwritten by post-increment */
		uint32_t got = m68k_get_reg(NULL, (m68k_register_t)(i < 8 ? M68K_REG_D0 + i : M68K_REG_A0 + i - 8));
		CHECK(got == ((mask & (1u << i)) ? orig[i] : 0u));
	}
}

static void test_movem(void)
{
	/* Note: avoid bit 13 (A5) in mask for round-trip clarity, and test bit 15 (SP) separately */
	static const uint16_t masks[] = { 0x0000, 0x0001, 0x0080, 0x4000, 0x5aa5, 0x1f7f };
	for (size_t i = 0; i < sizeof(masks) / sizeof(masks[0]); i++) {
		test_movem_one(0x8000, masks[i], 0);           /* normal RAM fast path */
		test_movem_one(0x003c, masks[i], 0);           /* low RAM (<64) fallback path */
		test_movem_one(RAM_SZ, masks[i], 0);           /* top of RAM boundary */
		test_movem_one(MEMMAP_FB_MAC + 256, masks[i], 1); /* framebuffer fallback path */
	}

	/* Also test MOVEM.L d0-d3, (8,a5) (re_di: 0x48ed) and MOVEM.L (8,a5), d4-d7 (er_di: 0x4ced) */
	wr16(g_ram, 0x2000, 0x48ed); wr16(g_ram, 0x2002, 0x000f); wr16(g_ram, 0x2004, 0x0008);
	wr16(g_ram, 0x2006, 0x4ced); wr16(g_ram, 0x2008, 0x00f0); wr16(g_ram, 0x200a, 0x0008);
	wr16(g_ram, 0x200c, 0x4e72); wr16(g_ram, 0x200e, 0x2000);
	reset_to(0x2000, 0x4000);
	m68k_set_reg(M68K_REG_A5, 0x9000);
	m68k_set_reg(M68K_REG_D0, 0x11111111u);
	m68k_set_reg(M68K_REG_D1, 0x22222222u);
	m68k_set_reg(M68K_REG_D2, 0x33333333u);
	m68k_set_reg(M68K_REG_D3, 0x44444444u);
	m68k_execute(500);
	CHECK(m68k_get_reg(NULL, M68K_REG_D4) == 0x11111111u);
	CHECK(m68k_get_reg(NULL, M68K_REG_D5) == 0x22222222u);
	CHECK(m68k_get_reg(NULL, M68K_REG_D6) == 0x33333333u);
	CHECK(m68k_get_reg(NULL, M68K_REG_D7) == 0x44444444u);
}

/* 3. LINK / UNLK / PEA / RTD / RTE and Supervisor <-> User SP switching */
static void test_stack_and_sr(void)
{
	/* LINK A6, #-16; MOVE.L #$cafe1234, (-4,A6); PEA (-4,A6); MOVEA.L (SP)+, A0;
	 * MOVE.L (A0), D0; UNLK A6; STOP #$2000 */
	uint32_t p = 0x2000;
	wr16(g_ram, p, 0x4e56); p += 2; wr16(g_ram, p, 0xfff0); p += 2;
	wr16(g_ram, p, 0x2d7c); p += 2; wr32(g_ram, p, 0xcafe1234u); p += 4; wr16(g_ram, p, 0xfffc); p += 2;
	wr16(g_ram, p, 0x486e); p += 2; wr16(g_ram, p, 0xfffc); p += 2;
	wr16(g_ram, p, 0x205f); p += 2;
	wr16(g_ram, p, 0x2010); p += 2;
	wr16(g_ram, p, 0x4e5e); p += 2;
	wr16(g_ram, p, 0x4e72); p += 2; wr16(g_ram, p, 0x2000);

	reset_to(0x2000, 0x4000);
	m68k_set_reg(M68K_REG_A6, 0x12345678u);
	m68k_execute(500);
	CHECK(m68k_get_reg(NULL, M68K_REG_D0) == 0xcafe1234u);
	CHECK(m68k_get_reg(NULL, M68K_REG_A0) == 0x3ff8u);
	CHECK(m68k_get_reg(NULL, M68K_REG_A6) == 0x12345678u);
	CHECK(m68k_get_reg(NULL, M68K_REG_A7) == 0x4000u);

	/* Format-0 RTE switching from Supervisor (ISP=0x4000) to User (USP=0x6000)
	 * and jumping into ROM+0x300, which reads SP into D1 and TRAP #0 back to Supervisor! */
	const uint32_t rom_base = RAM_SZ;
	wr32(g_ram, 32 * 4, 0x2200); /* TRAP #0 vector -> 0x2200 */

	/* Stack format-0 frame at 0x3ff8: SR=0x0015 (User, X+Z+C), PC=rom_base+0x300, fmt/vec=0x0000 */
	wr16(g_ram, 0x3ff8, 0x0015);
	wr32(g_ram, 0x3ffa, rom_base + 0x300u);
	wr16(g_ram, 0x3ffe, 0x0000);

	/* 0x2000: rte */
	wr16(g_ram, 0x2000, 0x4e73);

	/* ROM+0x300 (User mode): move.l a7, d1; trap #0 */
	wr16(g_rom, 0x300, 0x220f);
	wr16(g_rom, 0x302, 0x4e40);

	/* 0x2200 (TRAP #0 handler in Supervisor mode): move.l a7, d2; stop #$2000 */
	wr16(g_ram, 0x2200, 0x240f);
	wr16(g_ram, 0x2202, 0x4e72);
	wr16(g_ram, 0x2204, 0x2000);

	reset_to(0x2000, 0x3ff8);
	m68k_set_reg(M68K_REG_USP, 0x6000);
	m68k_execute(500);
	CHECK(m68k_get_reg(NULL, M68K_REG_D1) == 0x6000u);  /* ran on USP in user mode */
	CHECK(m68k_get_reg(NULL, M68K_REG_D2) == 0x3ff8u);  /* back on ISP with 8-byte frame */
	CHECK(rd32(g_ram, 0x3ffa) == rom_base + 0x304u);     /* stacked return PC in ROM */
}

/* 4. 68030 scaled brief EA and full-format memory-indirect EA */
static void test_030_indexed_ea(void)
{
	/* Table at 0x5000: 8 longs = 0x100..0x800 */
	for (uint32_t i = 0; i < 8; i++)
		wr32(g_ram, 0x5000 + i * 4, (i + 1) * 0x100u);
	/* Pointer to table at 0x5100 */
	wr32(g_ram, 0x5100, 0x5000u);

	/* Brief scaled EA: move.l (4, a0, d0.w*4), d1
	 *   opcode = 0x2230, ext = 0x0404 (D0.w, scale=4 [bits 10:9 = 10], disp=4) */
	uint32_t p = 0x2000;
	wr16(g_ram, p, 0x2230); p += 2; wr16(g_ram, p, 0x0404); p += 2;
	/* Full memory-indirect pre-indexed EA: move.l ([0x100, a0], d0.l*4, 4), d2
	 *   post-indexed: ([bd=0x100, A0], D0.L*4, od=4)
	 *   ext = 0x0d26: D0.L (bit11=1), scale=4 (10), full (bit8=1), BS=0, IS=0,
	 *         BD=word (10), I/IS=110 (postindex + word outer disp) */
	wr16(g_ram, p, 0x2430); p += 2;
	wr16(g_ram, p, 0x0d26); p += 2;
	wr16(g_ram, p, 0x0100); p += 2; /* bd = 0x100 -> *(0x5100) = 0x5000 */
	wr16(g_ram, p, 0x0004); p += 2; /* od = 4 */
	wr16(g_ram, p, 0x4e72); p += 2; wr16(g_ram, p, 0x2000);

	reset_to(0x2000, 0x4000);
	m68k_set_reg(M68K_REG_A0, 0x5000);
	m68k_set_reg(M68K_REG_D0, 3); /* index 3 -> offset 12 + 4 = 16 -> entry[4] = 0x500 */
	m68k_execute(500);
	CHECK(m68k_get_reg(NULL, M68K_REG_D1) == 0x500u);
	CHECK(m68k_get_reg(NULL, M68K_REG_D2) == 0x500u);
}

/* 5. Synthetic 68030 kernels checked against native C reference */
static uint32_t ref_fib(uint32_t n)
{
	return n <= 1 ? n : ref_fib(n - 1) + ref_fib(n - 2);
}

static void test_kernels(void)
{
	/* Kernel A: recursive fib(14) = 377 (exercises JSR/BSR, stack frames, CMP, Bcc, ADD, RTS)
	 *   fib (0x2010):
	 *     cmpi.l #1, d0       ; 0c80 0000 0001
	 *     ble.s  .done        ; 6f16 (+22 -> 0x202e)
	 *     move.l d2, -(sp)    ; 2f02
	 *     move.l d0, -(sp)    ; 2f00
	 *     subq.l #1, d0       ; 5380
	 *     bsr.s  fib          ; 61ee (-18 -> 0x2010)
	 *     move.l d0, d2       ; 2400
	 *     move.l (sp)+, d0    ; 201f
	 *     subq.l #2, d0       ; 5580
	 *     bsr.s  fib          ; 61e4 (-28 -> 0x2010)
	 *     add.l  d2, d0       ; d082
	 *     move.l (sp)+, d2    ; 241f
	 *   .done (0x202e):
	 *     rts                 ; 4e75 */
	uint32_t p = 0x2000;
	wr16(g_ram, p, 0x610e); p += 2; /* bsr.s +14 -> 0x2010 */
	wr16(g_ram, p, 0x4e72); p += 2; wr16(g_ram, p, 0x2000);
	p = 0x2010;
	wr16(g_ram, p, 0x0c80); p += 2; wr32(g_ram, p, 1); p += 4;
	wr16(g_ram, p, 0x6f16); p += 2; /* ble.s 0x202e (pc=0x2018 + 0x16 = 0x202e) */
	wr16(g_ram, p, 0x2f02); p += 2;
	wr16(g_ram, p, 0x2f00); p += 2;
	wr16(g_ram, p, 0x5380); p += 2;
	wr16(g_ram, p, 0x61ee); p += 2; /* pc=0x2020 - 18 = 0x200e? Wait: 0x2020 - 0x10 = 0x2010 -> -16 = 0xf0! */
	/* Let's compute exact displacements programmatically! */
	p = 0x2010;
	uint32_t fib_addr = p;
	wr16(g_ram, p, 0x0c80); p += 2; wr32(g_ram, p, 1); p += 4;
	uint32_t ble_at = p; p += 2;
	wr16(g_ram, p, 0x2f02); p += 2;
	wr16(g_ram, p, 0x2f00); p += 2;
	wr16(g_ram, p, 0x5380); p += 2;
	wr16(g_ram, p, (uint16_t)(0x6100u | ((fib_addr - (p + 2)) & 0xffu))); p += 2;
	wr16(g_ram, p, 0x2400); p += 2;
	wr16(g_ram, p, 0x201f); p += 2;
	wr16(g_ram, p, 0x5580); p += 2;
	wr16(g_ram, p, (uint16_t)(0x6100u | ((fib_addr - (p + 2)) & 0xffu))); p += 2;
	wr16(g_ram, p, 0xd082); p += 2;
	wr16(g_ram, p, 0x241f); p += 2;
	uint32_t done_at = p;
	wr16(g_ram, ble_at, (uint16_t)(0x6f00u | ((done_at - (ble_at + 2)) & 0xffu)));
	wr16(g_ram, p, 0x4e75); p += 2;

	reset_to(0x2000, 0x4000);
	m68k_set_reg(M68K_REG_D0, 14);
	m68k_execute(500000);
	CHECK(m68k_get_reg(NULL, M68K_REG_D0) == ref_fib(14));
	CHECK(m68k_get_reg(NULL, M68K_REG_A7) == 0x4000u);

	/* Kernel B: FNV-1a-like checksum over 256 bytes in RAM using DBF + EOR + MULU.L (68020/030) */
	uint32_t ref_hash = 0x811c9dc5u;
	for (uint32_t i = 0; i < 256; i++) {
		uint8_t b = (uint8_t)((i * 73u + 19u) & 0xffu);
		g_ram[0x6000 + i] = b;
		ref_hash = (ref_hash ^ b) * 0x01000193u;
	}
	/* 0x2000:
	 *   clr.l  d2
	 * loop (0x2002):
	 *   move.b (a0)+, d2     ; 1418
	 *   eor.l  d2, d0        ; b580
	 *   mulu.l d1, d0        ; 4c01 0000 (68020+ 32x32->32!)
	 *   dbf    d3, loop      ; 51cb fff6
	 *   stop   #$2000 */
	p = 0x2000;
	wr16(g_ram, p, 0x4282); p += 2;
	uint32_t loop_at = p;
	wr16(g_ram, p, 0x1418); p += 2;
	wr16(g_ram, p, 0xb580); p += 2;
	wr16(g_ram, p, 0x4c01); p += 2; wr16(g_ram, p, 0x0000); p += 2;
	wr16(g_ram, p, 0x51cb); p += 2;
	wr16(g_ram, p, (uint16_t)(loop_at - p)); p += 2;
	wr16(g_ram, p, 0x4e72); p += 2; wr16(g_ram, p, 0x2000);

	reset_to(0x2000, 0x4000);
	m68k_set_reg(M68K_REG_A0, 0x6000);
	m68k_set_reg(M68K_REG_D0, 0x811c9dc5u);
	m68k_set_reg(M68K_REG_D1, 0x01000193u);
	m68k_set_reg(M68K_REG_D3, 255);
	m68k_execute(500000);
	CHECK(m68k_get_reg(NULL, M68K_REG_D0) == ref_hash);
	CHECK(m68k_get_reg(NULL, M68K_REG_A0) == 0x6100u);
}

static void test_move32_pi_pi(void)
{
	/* Verify MOVE.L (A0)+, (A1)+ raw fast path across RAM->RAM, RAM->FB,
	 * negative/positive/zero/LSB-0x80 CCR flags, and (A0)+,(A0)+ */
	const uint32_t vals[4] = { 0x80000001u, 0x00000080u, 0x00000000u, 0x7fffffffu };
	const uint16_t exp_ccr[4] = { 0x08, 0x00, 0x04, 0x00 }; /* N, none, Z, none */
	for (int i = 0; i < 4; i++)
		wr32(g_ram, 0x7000 + (uint32_t)i * 4, vals[i]);

	/* Run each value into RAM (0x7100) and into FB (MEMMAP_FB_MAC + 16), capturing SR */
	uint32_t p = 0x2000;
	wr16(g_ram, p, 0x22d8); p += 2; /* move.l (a0)+, (a1)+ */
	wr16(g_ram, p, 0x40c7); p += 2; /* move sr, d7 */
	wr16(g_ram, p, 0x4e72); p += 2; wr16(g_ram, p, 0x2000);
	for (int mode = 0; mode < 2; mode++) {
		uint32_t dst_base = mode == 0 ? 0x7100u : (MEMMAP_FB_MAC + 16u);
		for (int i = 0; i < 4; i++) {
			reset_to(0x2000, 0x4000);
			m68k_set_reg(M68K_REG_SR, 0x2013); /* X=1, V=1, C=1 */
			m68k_set_reg(M68K_REG_A0, 0x7000u + (uint32_t)i * 4);
			m68k_set_reg(M68K_REG_A1, dst_base + (uint32_t)i * 4);
			m68k_execute(50);
			uint32_t got = mode == 0 ? rd32(g_ram, 0x7100u + (uint32_t)i * 4)
						 : rd32(g_fb, 16u + (uint32_t)i * 4);
			CHECK(got == vals[i]);
			CHECK((m68k_get_reg(NULL, M68K_REG_D7) & 0x1fu) == (0x10u | exp_ccr[i]));
			CHECK(m68k_get_reg(NULL, M68K_REG_A0) == 0x7004u + (uint32_t)i * 4);
			CHECK(m68k_get_reg(NULL, M68K_REG_A1) == dst_base + 4u + (uint32_t)i * 4);
		}
	}

	/* Same register: move.l (a0)+, (a0)+ copies *(a0) to *(a0+4) and advances a0 by 8 */
	wr32(g_ram, 0x7200, 0xdeadbeefu);
	wr32(g_ram, 0x7204, 0);
	p = 0x2000;
	wr16(g_ram, p, 0x20d8); p += 2; /* move.l (a0)+, (a0)+ */
	wr16(g_ram, p, 0x4e72); p += 2; wr16(g_ram, p, 0x2000);
	reset_to(0x2000, 0x4000);
	m68k_set_reg(M68K_REG_A0, 0x7200);
	m68k_execute(50);
	CHECK(rd32(g_ram, 0x7204) == 0xdeadbeefu);
	CHECK(m68k_get_reg(NULL, M68K_REG_A0) == 0x7208u);
}

static void test_move_and_or_fast(void)
{
	/* Verify MOVE.L (d,A0),(d,A1), MOVE.L (A0),(A1), OR.L D0,(d,A1)/(A1),
	 * MOVE.B/W (d,A0),D0, MOVEA.L (d,A0),A2, MOVE.B #imm,(d,A1), MOVE.B/L D0,(d,A1) */
	const uint32_t vals[4] = { 0x80000001u, 0x00000080u, 0x00000000u, 0x7fffffffu };
	const uint16_t exp_ccr[4] = { 0x08, 0x00, 0x04, 0x00 };
	for (int i = 0; i < 4; i++)
		wr32(g_ram, 0x7300 + (uint32_t)i * 4, vals[i]);

	/* 1. move.l (-4,a0), (8,a1) across RAM->RAM and RAM->FB */
	uint32_t p = 0x2000;
	wr16(g_ram, p, 0x2368); p += 2; wr16(g_ram, p, 0xfffc); p += 2; wr16(g_ram, p, 0x0008); p += 2;
	wr16(g_ram, p, 0x40c7); p += 2; /* move sr, d7 */
	wr16(g_ram, p, 0x4e72); p += 2; wr16(g_ram, p, 0x2000);
	for (int mode = 0; mode < 2; mode++) {
		uint32_t dst_base = mode == 0 ? 0x7400u : (MEMMAP_FB_MAC + 64u);
		for (int i = 0; i < 4; i++) {
			reset_to(0x2000, 0x4000);
			m68k_set_reg(M68K_REG_SR, 0x2013);
			m68k_set_reg(M68K_REG_A0, 0x7304u + (uint32_t)i * 4);
			m68k_set_reg(M68K_REG_A1, dst_base - 8u + (uint32_t)i * 4);
			m68k_execute(50);
			uint32_t got = mode == 0 ? rd32(g_ram, 0x7400u + (uint32_t)i * 4)
						 : rd32(g_fb, 64u + (uint32_t)i * 4);
			CHECK(got == vals[i]);
			CHECK((m68k_get_reg(NULL, M68K_REG_D7) & 0x1fu) == (0x10u | exp_ccr[i]));
		}
	}

	/* 2. move.l (a0), (a1) across RAM->RAM and RAM->FB */
	p = 0x2000;
	wr16(g_ram, p, 0x2290); p += 2; /* move.l (a0), (a1) */
	wr16(g_ram, p, 0x40c7); p += 2;
	wr16(g_ram, p, 0x4e72); p += 2; wr16(g_ram, p, 0x2000);
	for (int mode = 0; mode < 2; mode++) {
		uint32_t dst_base = mode == 0 ? 0x7420u : (MEMMAP_FB_MAC + 96u);
		for (int i = 0; i < 4; i++) {
			reset_to(0x2000, 0x4000);
			m68k_set_reg(M68K_REG_SR, 0x2013);
			m68k_set_reg(M68K_REG_A0, 0x7300u + (uint32_t)i * 4);
			m68k_set_reg(M68K_REG_A1, dst_base + (uint32_t)i * 4);
			m68k_execute(50);
			uint32_t got = mode == 0 ? rd32(g_ram, 0x7420u + (uint32_t)i * 4)
						 : rd32(g_fb, 96u + (uint32_t)i * 4);
			CHECK(got == vals[i]);
			CHECK((m68k_get_reg(NULL, M68K_REG_D7) & 0x1fu) == (0x10u | exp_ccr[i]));
		}
	}

	/* 3. or.l d0, (-4,a1) and or.l d0, (a1) on RAM and FB */
	p = 0x2000;
	wr16(g_ram, p, 0x81a9); p += 2; wr16(g_ram, p, 0xfffc); p += 2; /* or.l d0, (-4,a1) */
	wr16(g_ram, p, 0x40c6); p += 2; /* move sr, d6 */
	wr16(g_ram, p, 0x8191); p += 2; /* or.l d0, (a1) */
	wr16(g_ram, p, 0x40c7); p += 2; /* move sr, d7 */
	wr16(g_ram, p, 0x4e72); p += 2; wr16(g_ram, p, 0x2000);
	for (int mode = 0; mode < 2; mode++) {
		uint32_t base = mode == 0 ? 0x7440u : (MEMMAP_FB_MAC + 128u);
		if (mode == 0) { wr32(g_ram, 0x7440, 0x00ff0000u); wr32(g_ram, 0x7444, 0x00000000u); }
		else           { wr32(g_fb, 128, 0x00ff0000u);     wr32(g_fb, 132, 0x00000000u); }
		reset_to(0x2000, 0x4000);
		m68k_set_reg(M68K_REG_SR, 0x2013);
		m68k_set_reg(M68K_REG_D0, 0x80000055u);
		m68k_set_reg(M68K_REG_A1, base + 4u);
		m68k_execute(50);
		uint32_t g0 = mode == 0 ? rd32(g_ram, 0x7440) : rd32(g_fb, 128);
		uint32_t g1 = mode == 0 ? rd32(g_ram, 0x7444) : rd32(g_fb, 132);
		CHECK(g0 == 0x80ff0055u);
		CHECK(g1 == 0x80000055u);
		CHECK((m68k_get_reg(NULL, M68K_REG_D6) & 0x1fu) == 0x18u); /* X|N */
		CHECK((m68k_get_reg(NULL, M68K_REG_D7) & 0x1fu) == 0x18u); /* X|N */
	}

	/* 4. move.b/w (d,a0), d0 + movea.l (d,a0), a2 (RAM + ROM slow path) + move.b #imm,(d,a1) + move.b/l d,(d,a1) */
	wr32(g_ram, 0x7460, 0x81ab55ccu);
	wr32(g_rom, 0x0400, 0x12349876u);
	p = 0x2000;
	wr16(g_ram, p, 0x1028); p += 2; wr16(g_ram, p, 0x0001); p += 2; /* move.b (1,a0), d0 -> 0xab (N) */
	wr16(g_ram, p, 0x40c4); p += 2; /* move sr, d4 */
	wr16(g_ram, p, 0x3228); p += 2; wr16(g_ram, p, 0x0002); p += 2; /* move.w (2,a0), d1 -> 0x55cc */
	wr16(g_ram, p, 0x2468); p += 2; wr16(g_ram, p, 0x0000); p += 2; /* movea.l (0,a0), a2 -> 0x81ab55cc */
	wr16(g_ram, p, 0x137c); p += 2; wr16(g_ram, p, 0x00fe); p += 2; wr16(g_ram, p, 0xfffc); p += 2; /* move.b #$fe, (-4,a1) */
	wr16(g_ram, p, 0x40c5); p += 2; /* move sr, d5 */
	wr16(g_ram, p, 0x1340); p += 2; wr16(g_ram, p, 0x0001); p += 2; /* move.b d0, (1,a1) */
	wr16(g_ram, p, 0x1280); p += 2;                                 /* move.b d0, (a1) */
	wr16(g_ram, p, 0x2341); p += 2; wr16(g_ram, p, 0x0004); p += 2; /* move.l d1, (4,a1) */
	/* ROM slow paths via a3 = RAM_SZ + 0x400 */
	wr16(g_ram, p, 0x162b); p += 2; wr16(g_ram, p, 0x0000); p += 2; /* move.b (0,a3), d3 -> 0x12 */
	wr16(g_ram, p, 0x3c2b); p += 2; wr16(g_ram, p, 0x0002); p += 2; /* move.w (2,a3), d6 -> 0x9876 */
	wr16(g_ram, p, 0x286b); p += 2; wr16(g_ram, p, 0x0000); p += 2; /* movea.l (0,a3), a4 -> 0x12349876 */
	wr16(g_ram, p, 0x4e72); p += 2; wr16(g_ram, p, 0x2000);

	reset_to(0x2000, 0x4000);
	m68k_set_reg(M68K_REG_D0, 0x11223344u);
	m68k_set_reg(M68K_REG_D1, 0xaabb0000u);
	m68k_set_reg(M68K_REG_D3, 0xffffffffu);
	m68k_set_reg(M68K_REG_D6, 0x11110000u);
	m68k_set_reg(M68K_REG_A0, 0x7460u);
	m68k_set_reg(M68K_REG_A1, 0x7480u);
	m68k_set_reg(M68K_REG_A3, RAM_SZ + 0x400u);
	m68k_execute(500);
	CHECK(m68k_get_reg(NULL, M68K_REG_D0) == 0x112233abu);
	CHECK((m68k_get_reg(NULL, M68K_REG_D4) & 0x0fu) == 0x08u); /* N */
	CHECK(m68k_get_reg(NULL, M68K_REG_D1) == 0xaabb55ccu);
	CHECK(m68k_get_reg(NULL, M68K_REG_A2) == 0x81ab55ccu);
	CHECK(g_ram[0x747c] == 0xfeu);
	CHECK((m68k_get_reg(NULL, M68K_REG_D5) & 0x0fu) == 0x08u); /* N */
	CHECK(g_ram[0x7480] == 0xabu);
	CHECK(g_ram[0x7481] == 0xabu);
	CHECK(rd32(g_ram, 0x7484) == 0xaabb55ccu);
	CHECK(m68k_get_reg(NULL, M68K_REG_D3) == 0xffffff12u);
	CHECK(m68k_get_reg(NULL, M68K_REG_D6) == 0x11119876u);
	CHECK(m68k_get_reg(NULL, M68K_REG_A4) == 0x12349876u);
}

extern int mac030_rom_blit_ok;

/* Build clean-room synthetic Duff's device matching the +0x2cdc0..+0x2ce0e
 * control flow, then differentially compare 68k execution (ok=0) vs native (ok=1). */
static void run_rom_blit_case(uint32_t src_addr, uint32_t dst_addr, uint32_t n_longs,
			      uint32_t rows, int16_t src_bump, int16_t dst_bump,
			      uint32_t d2_mask, uint32_t d3_mask, int dst_is_fb)
{
	/* Setup entry A0 and D6 from n_longs (>= 1):
	 *   n_longs = first_longs + (d6 << 4), first_longs in 0..16 */
	uint32_t rem = n_longs & 15u;
	uint32_t d6  = (n_longs - (rem ? rem : 16u)) >> 4;
	uint32_t a0  = RAM_SZ + 0x2cdf2u - (rem ? (rem << 1) : 32u);
	if (rem == 0 && n_longs >= 16u) {
		/* Matches QuickDraw's exact encoding for multiples of 16:
		 * A0 = +0x2cdf2 (the dbra itself), D6 = n_longs / 16 */
		a0 = RAM_SZ + 0x2cdf2u;
		d6 = n_longs >> 4;
	}

	uint8_t *ref_buf = malloc(dst_is_fb ? MEMMAP_FB_SIZE : 0x20000u);
	uint32_t ref_regs[6], ref_sr;
	uint8_t *orig_ram = malloc(0x20000u);
	/* Fill test region [0x20000..0x40000) and FB with deterministic pattern */
	for (uint32_t i = 0; i < 0x20000u; i++)
		orig_ram[i] = (uint8_t)((i * 73u + 19u) ^ (i >> 7));

	for (int native = 0; native < 2; native++) {
		memcpy(g_ram + 0x20000u, orig_ram, 0x20000u);
		for (uint32_t i = 0; i < MEMMAP_FB_SIZE; i++)
			g_fb[i] = (uint8_t)((i * 37u + 5u) & 0xffu);

		mac030_rom_blit_ok = native;
		reset_to(RAM_SZ + 0x2cdc0u, 0x4000u);
		m68k_set_reg(M68K_REG_A0, a0);
		m68k_set_reg(M68K_REG_A2, (uint32_t)(uint16_t)src_bump);
		m68k_set_reg(M68K_REG_A3, (uint32_t)(uint16_t)dst_bump);
		m68k_set_reg(M68K_REG_A4, src_addr);
		m68k_set_reg(M68K_REG_A5, dst_addr);
		m68k_set_reg(M68K_REG_D0, 0xaaaa0000u);
		m68k_set_reg(M68K_REG_D1, 0xbbbb1111u);
		m68k_set_reg(M68K_REG_D2, d2_mask);
		m68k_set_reg(M68K_REG_D3, d3_mask);
		m68k_set_reg(M68K_REG_D4, ~d2_mask);
		m68k_set_reg(M68K_REG_D5, ~d3_mask);
		m68k_set_reg(M68K_REG_D6, 0xcccc0000u | d6);
		m68k_set_reg(M68K_REG_D7, 0xdddd0000u | ((rows - 1u) & 0xffffu));
		m68k_execute(500000);

		uint32_t cur_regs[6] = {
			m68k_get_reg(NULL, M68K_REG_A4),
			m68k_get_reg(NULL, M68K_REG_A5),
			m68k_get_reg(NULL, M68K_REG_D0),
			m68k_get_reg(NULL, M68K_REG_D1),
			m68k_get_reg(NULL, M68K_REG_D7),
			m68k_get_reg(NULL, M68K_REG_PC),
		};
		uint32_t cur_sr = m68k_get_reg(NULL, M68K_REG_SR) & 0x1fu;
		if (native == 0) {
			memcpy(ref_regs, cur_regs, sizeof(ref_regs));
			ref_sr = cur_sr;
			if (dst_is_fb) memcpy(ref_buf, g_fb, MEMMAP_FB_SIZE);
			else           memcpy(ref_buf, g_ram + 0x20000u, 0x20000u);
		} else {
			for (int k = 0; k < 6; k++)
				CHECK(cur_regs[k] == ref_regs[k]);
			CHECK(cur_sr == ref_sr);
			if (dst_is_fb) CHECK(memcmp(ref_buf, g_fb, MEMMAP_FB_SIZE) == 0);
			else           CHECK(memcmp(ref_buf, g_ram + 0x20000u, 0x20000u) == 0);
		}
	}
	mac030_rom_blit_ok = 0;
	free(ref_buf);
	free(orig_ram);
}

static void test_rom_blit(void)
{
	/* Synthetic 68k loop at ROM +0x2cdc0..+0x2ce10 */
	uint32_t p = 0x2cdc0u;
	wr16(g_rom, p, 0x2202); p += 2; /* move.l d2, d1 */
	wr16(g_rom, p, 0x670a); p += 2; /* beq.s +0x2cdce */
	wr16(g_rom, p, 0x201c); p += 2; /* move.l (a4)+, d0 */
	wr16(g_rom, p, 0xc084); p += 2; /* and.l d4, d0 */
	wr16(g_rom, p, 0xc295); p += 2; /* and.l (a5), d1 */
	wr16(g_rom, p, 0x8081); p += 2; /* or.l d1, d0 */
	wr16(g_rom, p, 0x2ac0); p += 2; /* move.l d0, (a5)+ */
	/* +0x2cdce: */
	wr16(g_rom, p, 0x3006); p += 2; /* move.w d6, d0 */
	wr16(g_rom, p, 0x4ed0); p += 2; /* jmp (a0) */
	for (int i = 0; i < 16; i++) {
		wr16(g_rom, p, 0x2adc); p += 2; /* move.l (a4)+, (a5)+ */
	}
	/* +0x2cdf2: */
	wr16(g_rom, p, 0x51c8); p += 2; wr16(g_rom, p, 0xffde); p += 2; /* dbra d0, +0x2cdd2 */
	/* +0x2cdf6: */
	wr16(g_rom, p, 0x2203); p += 2; /* move.l d3, d1 */
	wr16(g_rom, p, 0x670a); p += 2; /* beq.s +0x2ce04 */
	wr16(g_rom, p, 0x201c); p += 2; /* move.l (a4)+, d0 */
	wr16(g_rom, p, 0xc085); p += 2; /* and.l d5, d0 */
	wr16(g_rom, p, 0xc295); p += 2; /* and.l (a5), d1 */
	wr16(g_rom, p, 0x8081); p += 2; /* or.l d1, d0 */
	wr16(g_rom, p, 0x2ac0); p += 2; /* move.l d0, (a5)+ */
	/* +0x2ce04: */
	wr16(g_rom, p, 0xd8ca); p += 2; /* adda.w a2, a4 */
	wr16(g_rom, p, 0xdacb); p += 2; /* adda.w a3, a5 */
	wr16(g_rom, p, 0x51cf); p += 2; wr16(g_rom, p, 0xffb6); p += 2; /* dbra d7, +0x2cdc0 */
	/* +0x2ce0c: stop #$2000 */
	wr16(g_rom, p, 0x4e72); p += 2; wr16(g_rom, p, 0x2000);

	/* 1. Contiguous full-width RAM -> FB (640 bytes/row x 10 rows) */
	run_rom_blit_case(0x20000u, MEMMAP_FB_MAC, 160, 10, 0, 0, 0, 0, 1);
	/* 2. Strided RAM -> FB across widths 1, 2, 15, 16, 17, 33 */
	const uint32_t ws[6] = { 1, 2, 15, 16, 17, 33 };
	for (int i = 0; i < 6; i++)
		run_rom_blit_case(0x20100u, MEMMAP_FB_MAC + 128u, ws[i], 5, 16, 64, 0, 0, 1);
	/* 3. Negative stride (bottom-to-top) RAM -> RAM */
	run_rom_blit_case(0x28000u, 0x38000u, 16, 4, -128, -128, 0, 0, 0);
	/* 4. Masked left & right edges (single-row fast path) */
	run_rom_blit_case(0x20000u, MEMMAP_FB_MAC + 64u, 17, 4, 8, 12, 0xff000000u, 0x000000ffu, 1);
	/* 5. Overlapping multi-row RAM -> RAM scroll (down and up) */
	run_rom_blit_case(0x24000u, 0x24100u, 32, 6, 128, 128, 0, 0, 0);
	run_rom_blit_case(0x24100u, 0x24000u, 32, 6, 128, 128, 0, 0, 0);
	/* 6. Forward intra-row overlap (must fall back to 68k and match byte-for-byte) */
	run_rom_blit_case(0x25000u, 0x25004u, 12, 2, 16, 16, 0, 0, 0);
}

extern int mac030_rom_blit_unaligned_ok;

static void run_unaligned_case(uint32_t src_addr, uint32_t dst_addr, int32_t bit_off,
			       uint16_t d2_cnt, int16_t step, uint32_t left_mask,
			       uint32_t right_mask, uint32_t inv_mask, int dst_is_fb)
{
	uint8_t *ref_buf = malloc(dst_is_fb ? MEMMAP_FB_SIZE : 0x20000u);
	uint8_t *orig_ram = malloc(0x20000u);
	uint32_t ref_regs[6], ref_sr;
	for (uint32_t i = 0; i < 0x20000u; i++)
		orig_ram[i] = (uint8_t)((i * 97u + 31u) ^ (i >> 6));

	for (int native = 0; native < 2; native++) {
		memcpy(g_ram + 0x20000u, orig_ram, 0x20000u);
		for (uint32_t i = 0; i < MEMMAP_FB_SIZE; i++)
			g_fb[i] = (uint8_t)((i * 53u + 11u) & 0xffu);

		mac030_rom_blit_unaligned_ok = native;
		reset_to(RAM_SZ + 0x2ce12u, 0x4000u);
		m68k_set_reg(M68K_REG_A0, (uint32_t)(uint16_t)step);
		m68k_set_reg(M68K_REG_A4, src_addr);
		m68k_set_reg(M68K_REG_A5, dst_addr);
		m68k_set_reg(M68K_REG_D0, 0x12345678u);
		m68k_set_reg(M68K_REG_D1, left_mask);
		m68k_set_reg(M68K_REG_D2, 0x55550000u | d2_cnt);
		m68k_set_reg(M68K_REG_D5, right_mask);
		m68k_set_reg(M68K_REG_D6, (uint32_t)bit_off);
		m68k_set_reg(M68K_REG_D7, inv_mask);
		m68k_execute(500000);

		uint32_t cur_regs[6] = {
			m68k_get_reg(NULL, M68K_REG_A4),
			m68k_get_reg(NULL, M68K_REG_A5),
			m68k_get_reg(NULL, M68K_REG_D0),
			m68k_get_reg(NULL, M68K_REG_D1),
			m68k_get_reg(NULL, M68K_REG_D2),
			m68k_get_reg(NULL, M68K_REG_PC),
		};
		uint32_t cur_sr = m68k_get_reg(NULL, M68K_REG_SR) & 0x1fu;
		if (native == 0) {
			memcpy(ref_regs, cur_regs, sizeof(ref_regs));
			ref_sr = cur_sr;
			if (dst_is_fb) memcpy(ref_buf, g_fb, MEMMAP_FB_SIZE);
			else           memcpy(ref_buf, g_ram + 0x20000u, 0x20000u);
		} else {
			for (int k = 0; k < 6; k++)
				CHECK(cur_regs[k] == ref_regs[k]);
			CHECK(cur_sr == ref_sr);
			if (dst_is_fb) CHECK(memcmp(ref_buf, g_fb, MEMMAP_FB_SIZE) == 0);
			else           CHECK(memcmp(ref_buf, g_ram + 0x20000u, 0x20000u) == 0);
		}
	}
	mac030_rom_blit_unaligned_ok = 0;
	free(ref_buf);
	free(orig_ram);
}

static void test_rom_blit_unaligned(void)
{
	/* Clean-room unaligned srcCopy loop at ROM +0x2ce10..+0x2ce30 */
	uint32_t p = 0x2ce10u;
	wr16(g_rom, p, 0xc285); p += 2; /* and.l d5, d1 */
	wr16(g_rom, p, 0xe9d4); p += 2; wr16(g_rom, p, 0x0980); p += 2; /* bfextu (a4){d6:32}, d0 */
	wr16(g_rom, p, 0xd8c8); p += 2; /* adda.w a0, a4 */
	wr16(g_rom, p, 0xbf80); p += 2; /* eor.l d7, d0 */
	wr16(g_rom, p, 0xc081); p += 2; /* and.l d1, d0 */
	wr16(g_rom, p, 0x4681); p += 2; /* not.l d1 */
	wr16(g_rom, p, 0xc295); p += 2; /* and.l (a5), d1 */
	wr16(g_rom, p, 0x8081); p += 2; /* or.l d1, d0 */
	wr16(g_rom, p, 0x2a80); p += 2; /* move.l d0, (a5) */
	wr16(g_rom, p, 0xdac8); p += 2; /* adda.w a0, a5 */
	wr16(g_rom, p, 0x72ff); p += 2; /* moveq #-1, d1 */
	wr16(g_rom, p, 0x5342); p += 2; /* subq.w #1, d2 */
	wr16(g_rom, p, 0x6ee6); p += 2; /* bgt.s +0x2ce12 */
	wr16(g_rom, p, 0x67e2); p += 2; /* beq.s +0x2ce10 */
	/* +0x2ce2e: stop #$2000 */
	wr16(g_rom, p, 0x4e72); p += 2; wr16(g_rom, p, 0x2000);

	/* 8-bit shifted (shift==0) RAM -> FB: counts 1, 2, 16, positive & negative D6 */
	run_unaligned_case(0x20000u, MEMMAP_FB_MAC + 16u,   8,  0,  4, 0x00ffffffu, 0xffff0000u, 0, 1);
	run_unaligned_case(0x20000u, MEMMAP_FB_MAC + 16u,  16,  1,  4, 0x00ffffffu, 0xffff0000u, 0, 1);
	run_unaligned_case(0x20000u, MEMMAP_FB_MAC + 16u,  24, 15,  4, 0x00ffffffu, 0xffff0000u, 0, 1);
	run_unaligned_case(0x20020u, MEMMAP_FB_MAC + 16u,  -8, 15,  4, 0xffffffffu, 0xffffffffu, 0, 1);
	/* Bit-shifted (1-bit/4-bit) with srcCopy and notSrcCopy (inv=-1) */
	run_unaligned_case(0x20020u, MEMMAP_FB_MAC + 64u,   3, 10,  4, 0x0fffffffu, 0xfff00000u, 0, 1);
	run_unaligned_case(0x20020u, MEMMAP_FB_MAC + 64u,  -5, 10,  4, 0x0fffffffu, 0xfff00000u, 0xffffffffu, 1);
	/* Right-to-left (step = -4) and overlapping horizontal scroll in RAM */
	run_unaligned_case(0x24100u, 0x24104u,  8, 12, -4, 0xffff0000u, 0x00ffffffu, 0, 0);
	run_unaligned_case(0x24004u, 0x24000u, 16, 12,  4, 0xffffffffu, 0xffffffffu, 0, 0);
}

/* 68030 memory bitfield 5th-byte boundary (offset + width > 32) and BFFFO register offset */
static void test_bitfields_030(void)
{
	/* 1. BFSET (A0){1:32}: must set only bit 7 (0x80) of byte ea+4, leaving bits 6..0 intact */
	g_ram[0x6000] = 0x00; g_ram[0x6001] = 0x00; g_ram[0x6002] = 0x00; g_ram[0x6003] = 0x00;
	g_ram[0x6004] = 0x55;
	wr16(g_ram, 0x2000, 0xeed0); /* bfset (a0){1:32} */
	wr16(g_ram, 0x2002, 0x0040);
	wr16(g_ram, 0x2004, 0x40c7); /* move sr, d7 */
	wr16(g_ram, 0x2006, 0x4e72); wr16(g_ram, 0x2008, 0x2000);
	reset_to(0x2000, 0x4000);
	m68k_set_reg(M68K_REG_A0, 0x6000);
	m68k_execute(200);
	CHECK(rd32(g_ram, 0x6000) == 0x7fffffffu);
	CHECK(g_ram[0x6004] == 0xd5u); /* 0x55 | 0x80, NOT 0xff */
	CHECK((m68k_get_reg(NULL, M68K_REG_D7) & 0x04) == 0x04); /* old field was 0 -> Z=1 */

	/* 2. BFCLR (A0){7:26}: must clear only bit 7 (0x80) of byte ea+4 */
	g_ram[0x6000] = 0xff; g_ram[0x6001] = 0xff; g_ram[0x6002] = 0xff; g_ram[0x6003] = 0xff;
	g_ram[0x6004] = 0xff;
	wr16(g_ram, 0x2000, 0xecd0); /* bfclr (a0){7:26} */
	wr16(g_ram, 0x2002, 0x01da);
	wr16(g_ram, 0x2004, 0x4e72); wr16(g_ram, 0x2006, 0x2000);
	reset_to(0x2000, 0x4000);
	m68k_set_reg(M68K_REG_A0, 0x6000);
	m68k_execute(200);
	CHECK(rd32(g_ram, 0x6000) == 0xfe000000u);
	CHECK(g_ram[0x6004] == 0x7fu); /* bit 7 cleared, bits 6..0 intact (NOT 0x3f!) */

	/* 3. BFCHG (A0){1:32}: toggles only bit 7 of ea+4 */
	g_ram[0x6000] = 0x80; g_ram[0x6001] = 0x00; g_ram[0x6002] = 0x00; g_ram[0x6003] = 0x00;
	g_ram[0x6004] = 0xa5;
	wr16(g_ram, 0x2000, 0xead0); /* bfchg (a0){1:32} */
	wr16(g_ram, 0x2002, 0x0040);
	wr16(g_ram, 0x2004, 0x4e72); wr16(g_ram, 0x2006, 0x2000);
	reset_to(0x2000, 0x4000);
	m68k_set_reg(M68K_REG_A0, 0x6000);
	m68k_execute(200);
	CHECK(rd32(g_ram, 0x6000) == 0xffffffffu);
	CHECK(g_ram[0x6004] == 0x25u); /* 0xa5 ^ 0x80 */

	/* 4. BFTST (A0){1:32}: Z=1 when bits 30..0 of ea..ea+3 and bit 7 of ea+4 are 0 (bits 6..0 of ea+4 set) */
	g_ram[0x6000] = 0x80; g_ram[0x6001] = 0x00; g_ram[0x6002] = 0x00; g_ram[0x6003] = 0x00;
	g_ram[0x6004] = 0x7f;
	wr16(g_ram, 0x2000, 0xe8d0); /* bftst (a0){1:32} */
	wr16(g_ram, 0x2002, 0x0040);
	wr16(g_ram, 0x2004, 0x40c7); /* move sr, d7 */
	wr16(g_ram, 0x2006, 0x4e72); wr16(g_ram, 0x2008, 0x2000);
	reset_to(0x2000, 0x4000);
	m68k_set_reg(M68K_REG_A0, 0x6000);
	m68k_execute(200);
	CHECK((m68k_get_reg(NULL, M68K_REG_D7) & 0x0c) == 0x04); /* N=0, Z=1 */

	/* 5. BFINS D0, (A0){1:32}: writes bit 0 of D0 into bit 7 of ea+4, sets Z from inserted D0 */
	g_ram[0x6000] = 0x80; g_ram[0x6001] = 0xff; g_ram[0x6002] = 0xff; g_ram[0x6003] = 0xff;
	g_ram[0x6004] = 0xd5; /* bit 7 = 1, bits 6..0 = 0x55 */
	wr16(g_ram, 0x2000, 0xefd0); /* bfins d0, (a0){1:32} */
	wr16(g_ram, 0x2002, 0x0040);
	wr16(g_ram, 0x2004, 0x40c7); /* move sr, d7 */
	wr16(g_ram, 0x2006, 0x4e72); wr16(g_ram, 0x2008, 0x2000);
	reset_to(0x2000, 0x4000);
	m68k_set_reg(M68K_REG_A0, 0x6000);
	m68k_set_reg(M68K_REG_D0, 0); /* insert 0 over non-zero memory -> Z must be 1! */
	m68k_execute(200);
	CHECK(rd32(g_ram, 0x6000) == 0x80000000u);
	CHECK(g_ram[0x6004] == 0x55u); /* bit 7 cleared to 0, bits 6..0 preserved */
	CHECK((m68k_get_reg(NULL, M68K_REG_D7) & 0x0c) == 0x04); /* N=0, Z=1 */

	reset_to(0x2000, 0x4000);
	m68k_set_reg(M68K_REG_A0, 0x6000);
	m68k_set_reg(M68K_REG_D0, 0x12345679u); /* bit 0 = 1 -> bit 7 of ea+4 becomes 1 */
	m68k_execute(200);
	CHECK(rd32(g_ram, 0x6000) == (0x80000000u | (0x12345679u >> 1)));
	CHECK(g_ram[0x6004] == 0xd5u); /* 0x55 | 0x80, NOT 0x79! */

	/* 6. BFFFO D1{D2:16}, D3: must add full 32-bit Do (not Do & 31) */
	wr16(g_ram, 0x2000, 0xedc1); /* bfffo d1{d2:16}, d3 */
	wr16(g_ram, 0x2002, 0x3890);
	wr16(g_ram, 0x2004, 0x4e72); wr16(g_ram, 0x2006, 0x2000);
	reset_to(0x2000, 0x4000);
	m68k_set_reg(M68K_REG_D1, 0x00100000u); /* bit 11 from MSB */
	m68k_set_reg(M68K_REG_D2, 0x10000023u); /* 3 mod 32 -> 8 zeros before first 1 */
	m68k_execute(200);
	CHECK(m68k_get_reg(NULL, M68K_REG_D3) == 0x1000002bu);
}

int main(void)
{
	g_ram = calloc(1, RAM_SZ);
	g_rom = calloc(1, ROM_SZ);
	static uint8_t scratch[MEMMAP_SCRATCH_SIZE], fb[MEMMAP_FB_SIZE];
	g_fb = fb;
	memmap_t m = { g_ram, g_rom, scratch, fb, RAM_SZ, ROM_SZ };
	memmap_init(&m);

	m68ki_instruction_jump_table = malloc(0x10000 * sizeof(m68k_handler_t));
	m68k_init();
	m68k_set_cpu_type(M68K_CPU_TYPE_68030);

	test_ram_rom_transitions();
	test_movem();
	test_move32_pi_pi();
	test_move_and_or_fast();
	test_rom_blit();
	test_rom_blit_unaligned();
	test_bitfields_030();
	test_stack_and_sr();
	test_030_indexed_ea();
	test_kernels();

	return CHECK_DONE("cpu_ops_test");
}
