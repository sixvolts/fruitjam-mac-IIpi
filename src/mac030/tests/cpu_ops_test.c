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
	test_stack_and_sr();
	test_030_indexed_ea();
	test_kernels();

	return CHECK_DONE("cpu_ops_test");
}
