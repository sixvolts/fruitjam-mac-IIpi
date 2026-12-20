/* Native A-trap dispatch and _BlockMove unit tests: verifies the native
 * fast path (m68kcpu.h / memmap.c) across Toolbox, auto-pop, OS (bit 8 = 0/1),
 * _BlockMove/_BlockMoveData, and fallback paths. */
#include <stdlib.h>
#include <string.h>
#include "m68k.h"
#include "optable.h"
#include "memmap.h"
#include "check.h"

extern m68k_handler_t *m68ki_instruction_jump_table;
extern int mac030_atrap_ok;

/* Minimal callbacks; all valid accesses hit RAM/ROM inline */
unsigned int bii_read8(unsigned int a) { uint8_t *p = memmap_mac2host(a, 1); return p ? p[0] : 0; }
unsigned int bii_read16(unsigned int a) { uint8_t *p = memmap_mac2host(a, 2); return p ? (p[0] << 8) | p[1] : 0; }
unsigned int bii_read32(unsigned int a) { uint8_t *p = memmap_mac2host(a, 4); return p ? (uint32_t)p[0] << 24 | p[1] << 16 | p[2] << 8 | p[3] : 0; }
void bii_write8(unsigned int a, unsigned int v) { uint8_t *p = memmap_mac2host_writable(a, 1); if (p) p[0] = v; }
void bii_write16(unsigned int a, unsigned int v) { uint8_t *p = memmap_mac2host_writable(a, 2); if (p) { p[0] = v >> 8; p[1] = v; } }
void bii_write32(unsigned int a, unsigned int v) { uint8_t *p = memmap_mac2host_writable(a, 4); if (p) { p[0] = v >> 24; p[1] = v >> 16; p[2] = v >> 8; p[3] = v; } }
int basilisk_illg(int op) { (void)op; return 0; }
int basilisk_aline(int op) { (void)op; return 0; }
void basilisk_instr_hook(unsigned int pc) { (void)pc; }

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

/* Install minimal clean-room 68k OS trap return epilogues at the ROM offsets
 * mac030_dispatch_atrap() targets:
 *   +0x9a0a (bit 8 = 0): pop A0, A1, D1, D2, A2; tst.w D0; addq.w #4, SP; rts
 *   +0x9a26 (bit 8 = 1): pop A1, D1, D2, A2; tst.w D0; addq.w #4, SP; rts */
static void install_test_epilogues(uint8_t *rom)
{
	const uint16_t ep_keep_a0[] = {
		0x205f, /* movea.l (sp)+, a0 */
		0x225f, /* movea.l (sp)+, a1 */
		0x221f, /* move.l  (sp)+, d1 */
		0x241f, /* move.l  (sp)+, d2 */
		0x245f, /* movea.l (sp)+, a2 */
		0x4a40, /* tst.w   d0        */
		0x584f, /* addq.w  #4, sp    */
		0x4e75, /* rts               */
	};
	for (size_t i = 0; i < sizeof(ep_keep_a0) / sizeof(ep_keep_a0[0]); i++)
		wr16(rom, 0x9a0au + (uint32_t)i * 2, ep_keep_a0[i]);
	for (size_t i = 1; i < sizeof(ep_keep_a0) / sizeof(ep_keep_a0[0]); i++)
		wr16(rom, 0x9a26u + (uint32_t)(i - 1) * 2, ep_keep_a0[i]);
}

static void reset_cpu_for_test(uint8_t *ram, uint32_t pc, uint32_t sp)
{
	wr32(ram, 0, sp);
	wr32(ram, 4, pc);
	m68k_pulse_reset();
	m68k_set_reg(M68K_REG_SR, 0x2000);
	m68k_set_reg(M68K_REG_VBR, 0);
}

static void seed_regs(uint32_t sp)
{
	for (int i = 0; i < 8; i++) {
		m68k_set_reg((m68k_register_t)(M68K_REG_D0 + i), 0x11110000u + (uint32_t)i * 0x101u);
		m68k_set_reg((m68k_register_t)(M68K_REG_A0 + i), 0x22220000u + (uint32_t)i * 0x101u);
	}
	m68k_set_reg(M68K_REG_D2, 0x80001234u);
	m68k_set_reg(M68K_REG_A7, sp);
}

static void test_blockmove(uint8_t *ram, uint8_t *rom, uint8_t *fb)
{
	for (uint32_t i = 0; i < 256; i++) {
		ram[0x4000 + i] = (uint8_t)(i * 3 + 7);
		rom[0x100 + i] = (uint8_t)(i ^ 0x5a);
	}
	/* Non-overlapping forward copies (sizes 0, 1, 3, 15, 16, 73, unaligned) */
	uint32_t lens[] = {0, 1, 3, 15, 16, 73};
	for (size_t k = 0; k < sizeof(lens) / sizeof(lens[0]); k++) {
		uint32_t n = lens[k];
		memset(ram + 0x5000, 0xee, 100);
		CHECK(mac030_blockmove(0x4000 + (uint32_t)k, 0x5001, (int32_t)n) == 1);
		CHECK(memcmp(ram + 0x5001, ram + 0x4000 + k, n) == 0);
		CHECK(ram[0x5001 + n] == 0xee);
	}
	/* Negative count: no-op */
	ram[0x5000] = 0xab;
	CHECK(mac030_blockmove(0x4000, 0x5000, -5) == 1);
	CHECK(ram[0x5000] == 0xab);

	/* Overlapping backward copy (dst > src) */
	uint8_t ref[128];
	for (int i = 0; i < 128; i++)
		ram[0x6000 + i] = ref[i] = (uint8_t)(i + 1);
	memmove(ref + 7, ref, 65);
	CHECK(mac030_blockmove(0x6000, 0x6007, 65) == 1);
	CHECK(memcmp(ram + 0x6000, ref, 128) == 0);

	/* Overlapping forward copy (dst < src) */
	for (int i = 0; i < 128; i++)
		ram[0x6000 + i] = ref[i] = (uint8_t)(i + 1);
	memmove(ref, ref + 5, 67);
	CHECK(mac030_blockmove(0x6005, 0x6000, 67) == 1);
	CHECK(memcmp(ram + 0x6000, ref, 128) == 0);

	/* ROM -> RAM and RAM -> FB */
	CHECK(mac030_blockmove(memmap.ram_size + 0x100, 0x7000, 41) == 1);
	CHECK(memcmp(ram + 0x7000, rom + 0x100, 41) == 0);
	CHECK(mac030_blockmove(0x7000, MEMMAP_FB_MAC + 13, 41) == 1);
	CHECK(memcmp(fb + 13, rom + 0x100, 41) == 0);

	/* Writes to ROM or unmapped addresses must fall back (return 0) */
	CHECK(mac030_blockmove(0x7000, memmap.ram_size + 0x100, 16) == 0);
	CHECK(mac030_blockmove(0x50000000u, 0x7000, 16) == 0);
}

static void test_toolbox_entry(uint8_t *ram, uint32_t ram_sz, uint16_t op)
{
	int autopop = (op & 0x0400u) != 0;
	memset(ram + 0x2000, 0, 0x2000);
	wr32(ram, 0x28, ram_sz + 0x99b0u);
	wr32(ram, 0x0e00 + ((op & 0x3ffu) << 2), 0x3000);

	wr16(ram, 0x2000, op);
	wr16(ram, 0x2002, 0x4e71);
	/* Handler at 0x3000: move sr, d7; stop #$2000 */
	wr16(ram, 0x3000, 0x40c7);
	wr16(ram, 0x3002, 0x4e72);
	wr16(ram, 0x3004, 0x2000);

	wr32(ram, 0x2800, 0xdeadbeefu);
	reset_cpu_for_test(ram, 0x2000, 0x2800);
	seed_regs(0x2800);
	/* Start with opposite X so we verify X is actively set/cleared to match
	 * the ROM dispatcher's subi.w #$AC00, D2 (X=1 without auto-pop, X=0 with). */
	m68k_set_reg(M68K_REG_SR, autopop ? 0x2015 : 0x2005);

	mac030_atrap_ok = 1;
	m68k_execute(200);

	CHECK(m68k_get_reg(NULL, M68K_REG_PC) == 0x3006);
	/* Toolbox dispatch preserves all caller regs and matches ROM SR/CCR */
	for (int i = 0; i < 7; i++) {
		uint32_t exp_d = (i == 2) ? 0x80001234u : (0x11110000u + (uint32_t)i * 0x101u);
		CHECK(m68k_get_reg(NULL, (m68k_register_t)(M68K_REG_D0 + i)) == exp_d);
		CHECK(m68k_get_reg(NULL, (m68k_register_t)(M68K_REG_A0 + i)) == 0x22220000u + (uint32_t)i * 0x101u);
	}
	if (autopop) {
		CHECK(m68k_get_reg(NULL, M68K_REG_A7) == 0x2800);
		CHECK(rd32(ram, 0x2800) == 0xdeadbeefu);
	} else {
		CHECK(m68k_get_reg(NULL, M68K_REG_A7) == 0x27fc);
		CHECK(rd32(ram, 0x27fc) == 0x2002);
		CHECK(rd32(ram, 0x2800) == 0xdeadbeefu);
	}
	/* Supervisor mode; X=0 for auto-pop, X=1 for non-auto-pop; N=1 (D2<0), Z=V=C=0 */
	CHECK((m68k_get_reg(NULL, M68K_REG_D7) & 0xffffu) == (autopop ? 0x2008u : 0x2018u));
}

static void test_os_entry_and_roundtrip(uint8_t *ram, uint32_t ram_sz, uint16_t op)
{
	int keep_a0 = (op & 0x0100u) == 0;
	memset(ram + 0x2000, 0, 0x2000);
	wr32(ram, 0x28, ram_sz + 0x99b0u);
	wr32(ram, 0x0400 + ((op & 0x0ffu) << 2), 0x3000);

	/* 1) Inspect stack frame and registers on handler entry */
	wr16(ram, 0x2000, op);
	wr16(ram, 0x3000, 0x4e72);
	wr16(ram, 0x3002, 0x2000);
	wr32(ram, 0x2800, 0xdeadbeefu);

	reset_cpu_for_test(ram, 0x2000, 0x2800);
	seed_regs(0x2800);
	mac030_atrap_ok = 1;
	m68k_execute(200);

	uint32_t exp_sp = keep_a0 ? 0x27e0u : 0x27e4u;
	uint32_t exp_ep = ram_sz + (keep_a0 ? 0x9a0au : 0x9a26u);
	CHECK(m68k_get_reg(NULL, M68K_REG_PC) == 0x3004);
	CHECK(m68k_get_reg(NULL, M68K_REG_A7) == exp_sp);
	CHECK(m68k_get_reg(NULL, M68K_REG_D1) == (0x11110000u | op));
	CHECK(m68k_get_reg(NULL, M68K_REG_D2) == (0x80000000u | (op & 0x01ffu)));
	CHECK(m68k_get_reg(NULL, M68K_REG_A2) == 0x2002u);
	CHECK(rd32(ram, exp_sp) == exp_ep);
	if (keep_a0)
		CHECK(rd32(ram, 0x27e4) == 0x22220000u); /* saved A0 */
	CHECK(rd32(ram, 0x27e8) == 0x22220101u); /* saved A1 */
	CHECK(rd32(ram, 0x27ec) == 0x11110101u); /* saved D1 */
	CHECK(rd32(ram, 0x27f0) == 0x80001234u); /* saved D2 */
	CHECK(rd32(ram, 0x27f4) == 0x22220202u); /* saved A2 */
	CHECK(rd32(ram, 0x27fc) == 0x2002u);     /* caller return PC */

	/* 2) Full round-trip through the epilogue stub */
	/* 0x2000: <op>; move sr, d7; stop #$2000 */
	wr16(ram, 0x2000, op);
	wr16(ram, 0x2002, 0x40c7);
	wr16(ram, 0x2004, 0x4e72);
	wr16(ram, 0x2006, 0x2000);
	/* Handler at 0x3000: moveq #-1, d0; movea.l #$12345678, a0; moveq #7, d1; rts */
	wr16(ram, 0x3000, 0x70ff);
	wr16(ram, 0x3002, 0x207c); wr32(ram, 0x3004, 0x12345678u);
	wr16(ram, 0x3008, 0x7207);
	wr16(ram, 0x300a, 0x4e75);

	reset_cpu_for_test(ram, 0x2000, 0x2800);
	m68k_set_reg(M68K_REG_D0, 0x55555555u);
	m68k_set_reg(M68K_REG_D1, 0xaaaaaaaau);
	m68k_set_reg(M68K_REG_A0, 0x00001234u);
	mac030_atrap_ok = 1;
	m68k_execute(500);

	CHECK(m68k_get_reg(NULL, M68K_REG_PC) == 0x2008);
	CHECK(m68k_get_reg(NULL, M68K_REG_A7) == 0x2800);
	CHECK(m68k_get_reg(NULL, M68K_REG_D0) == 0xffffffffu);
	CHECK(m68k_get_reg(NULL, M68K_REG_D1) == 0xaaaaaaaau);
	CHECK(m68k_get_reg(NULL, M68K_REG_A0) == (keep_a0 ? 0x00001234u : 0x12345678u));
	CHECK((m68k_get_reg(NULL, M68K_REG_D7) & 0x0f) == 0x08); /* N=1, Z=0, V=0, C=0 */
}

static void test_blockmove_trap(uint8_t *ram, uint8_t *rom, uint32_t ram_sz)
{
	/* Native _BlockMove (0xA02E) when trap $2E and jCacheFlush ($6f4) are in ROM */
	wr32(ram, 0x28, ram_sz + 0x99b0u);
	wr32(ram, 0x0400 + 0x2e * 4, ram_sz + 0xc9b0u);
	wr32(ram, 0x06f4, ram_sz + 0x9a7cu);
	wr16(ram, 0x2000, 0xa02e); /* _BlockMove */
	wr16(ram, 0x2002, 0x40c7); /* move sr, d7 */
	wr16(ram, 0x2004, 0x4e72); /* stop #$2000 */
	wr16(ram, 0x2006, 0x2000);
	/* Fallback marker at ROM+0xc9b0 and RAM 0x3200: moveq #99, d6; stop #$2000 */
	wr16(rom, 0xc9b0, 0x7c63);
	wr16(rom, 0xc9b2, 0x4e72);
	wr16(rom, 0xc9b4, 0x2000);
	wr16(ram, 0x3200, 0x7c63);
	wr16(ram, 0x3202, 0x4e72);
	wr16(ram, 0x3204, 0x2000);

	for (int i = 0; i < 37; i++)
		ram[0x8000 + i] = (uint8_t)(0x40 + i);
	memset(ram + 0x9000, 0, 64);
	reset_cpu_for_test(ram, 0x2000, 0x2800);
	m68k_set_reg(M68K_REG_A0, 0x8000);
	m68k_set_reg(M68K_REG_A1, 0x9000);
	m68k_set_reg(M68K_REG_D0, 37);
	m68k_set_reg(M68K_REG_D6, 0);
	mac030_atrap_ok = 1;
	m68k_execute(100);
	CHECK(m68k_get_reg(NULL, M68K_REG_PC) == 0x2008);
	CHECK(m68k_get_reg(NULL, M68K_REG_D0) == 0);
	CHECK(m68k_get_reg(NULL, M68K_REG_D6) == 0); /* fast path taken */
	CHECK(m68k_get_reg(NULL, M68K_REG_A0) == 0x8000);
	CHECK(m68k_get_reg(NULL, M68K_REG_A1) == 0x9000);
	CHECK(m68k_get_reg(NULL, M68K_REG_A7) == 0x2800);
	CHECK((m68k_get_reg(NULL, M68K_REG_D7) & 0x0f) == 0x04); /* Z=1 */
	CHECK(memcmp(ram + 0x9000, ram + 0x8000, 37) == 0);

	/* Patched jCacheFlush ($6f4 in RAM) forces 0xA02E to fall back
	 * to the OS trap table, whereas _BlockMoveData (0xA22E) stays native. */
	wr32(ram, 0x06f4, 0x00004000u);
	wr16(ram, 0x4000, 0x4e75);
	reset_cpu_for_test(ram, 0x2000, 0x2800);
	m68k_set_reg(M68K_REG_A0, 0x8000);
	m68k_set_reg(M68K_REG_A1, 0x9000);
	m68k_set_reg(M68K_REG_D0, 37);
	m68k_set_reg(M68K_REG_D6, 0);
	m68k_execute(100);
	CHECK(m68k_get_reg(NULL, M68K_REG_D6) == 99); /* fell back to OS trap */

	wr16(ram, 0x2000, 0xa22e); /* _BlockMoveData (bit 9 set) */
	memset(ram + 0x9000, 0, 64);
	reset_cpu_for_test(ram, 0x2000, 0x2800);
	m68k_set_reg(M68K_REG_A0, 0x8000);
	m68k_set_reg(M68K_REG_A1, 0x9000);
	m68k_set_reg(M68K_REG_D0, 37);
	m68k_set_reg(M68K_REG_D6, 0);
	m68k_execute(100);
	CHECK(m68k_get_reg(NULL, M68K_REG_PC) == 0x2008);
	CHECK(m68k_get_reg(NULL, M68K_REG_D6) == 0);
	CHECK(memcmp(ram + 0x9000, ram + 0x8000, 37) == 0);

	/* Patched trap $2E in RAM makes even 0xA22E fall back to the guest handler */
	wr32(ram, 0x0400 + 0x2e * 4, 0x3200);
	reset_cpu_for_test(ram, 0x2000, 0x2800);
	m68k_set_reg(M68K_REG_A0, 0x8000);
	m68k_set_reg(M68K_REG_A1, 0x9000);
	m68k_set_reg(M68K_REG_D0, 37);
	m68k_set_reg(M68K_REG_D6, 0);
	m68k_execute(100);
	CHECK(m68k_get_reg(NULL, M68K_REG_D6) == 99);
}

int main(void)
{
	const uint32_t ram_sz = 1u << 20, rom_sz = 512u << 10;
	uint8_t *ram = calloc(1, ram_sz);
	uint8_t *rom = calloc(1, rom_sz);
	static uint8_t scratch[MEMMAP_SCRATCH_SIZE], fb[MEMMAP_FB_SIZE];
	install_test_epilogues(rom);
	memmap_t m = { ram, rom, scratch, fb, ram_sz, rom_sz };
	memmap_init(&m);

	m68ki_instruction_jump_table = malloc(0x10000 * sizeof(m68k_handler_t));
	m68k_init();
	m68k_set_cpu_type(M68K_CPU_TYPE_68030);

	test_blockmove(ram, rom, fb);

	test_toolbox_entry(ram, ram_sz, 0xa851); /* Toolbox, no auto-pop */
	test_toolbox_entry(ram, ram_sz, 0xabff); /* Toolbox, max index */
	test_toolbox_entry(ram, ram_sz, 0xac51); /* Toolbox, auto-pop */
	test_toolbox_entry(ram, ram_sz, 0xafff); /* Toolbox, auto-pop max */

	test_os_entry_and_roundtrip(ram, ram_sz, 0xa029); /* OS, preserve A0 */
	test_os_entry_and_roundtrip(ram, ram_sz, 0xa11e); /* OS, return A0 */

	test_blockmove_trap(ram, rom, ram_sz);

	/* Patched vector 0x28 falls back to normal 68k exception */
	wr32(ram, 0x28, 0x3100);
	wr16(ram, 0x2000, 0xa851);
	wr16(ram, 0x3100, 0x4e72);
	wr16(ram, 0x3102, 0x2000);
	reset_cpu_for_test(ram, 0x2000, 0x2800);
	mac030_atrap_ok = 1;
	m68k_execute(100);
	CHECK(m68k_get_reg(NULL, M68K_REG_PC) == 0x3104);
	CHECK(m68k_get_reg(NULL, M68K_REG_A7) == 0x27f8); /* 8-byte format-0 frame */

	/* Non-zero VBR also falls back cleanly */
	wr32(ram, 0x28, ram_sz + 0x99b0u);
	wr32(ram, 0x1028, 0x3100);
	reset_cpu_for_test(ram, 0x2000, 0x2800);
	m68k_set_reg(M68K_REG_VBR, 0x1000);
	m68k_execute(100);
	CHECK(m68k_get_reg(NULL, M68K_REG_PC) == 0x3104);
	CHECK(m68k_get_reg(NULL, M68K_REG_A7) == 0x27f8);

	return CHECK_DONE("atrap_test");
}
