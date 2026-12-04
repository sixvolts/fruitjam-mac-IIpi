/* Exhaustive 68030 CPU flag, arithmetic, logic, shift, and Bcc/Scc/DBcc
 * tests: validates Musashi's packed NVC flags, 32-bit carry/overflow macros,
 * ADDX/SUBX/NEGX extend paths, and condition-code evaluation against an
 * independent 64-bit C reference oracle. */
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

enum {
	CCR_C = 0x01,
	CCR_V = 0x02,
	CCR_Z = 0x04,
	CCR_N = 0x08,
	CCR_X = 0x10,
};

static uint8_t *g_ram;

static void wr16(uint32_t off, uint16_t v)
{
	g_ram[off] = (uint8_t)(v >> 8);
	g_ram[off + 1] = (uint8_t)v;
}

static void wr32(uint32_t off, uint32_t v)
{
	g_ram[off] = (uint8_t)(v >> 24);
	g_ram[off + 1] = (uint8_t)(v >> 16);
	g_ram[off + 2] = (uint8_t)(v >> 8);
	g_ram[off + 3] = (uint8_t)v;
}

/* Execute a short sequence at 0x2000 followed by: move sr, d7; stop #$2000.
 * Returns final CCR (low 5 bits of saved SR in D7). */
static uint32_t run_seq(const uint16_t *words, size_t nwords, uint32_t d0, uint32_t d1, uint16_t init_ccr)
{
	uint32_t pc = 0x2000;
	for (size_t i = 0; i < nwords; i++, pc += 2)
		wr16(pc, words[i]);
	wr16(pc, 0x40c7); pc += 2; /* move sr, d7 */
	wr16(pc, 0x4e72); pc += 2; /* stop #$2000 */
	wr16(pc, 0x2000);

	wr32(0, 0x4000);
	wr32(4, 0x2000);
	m68k_pulse_reset();
	m68k_set_reg(M68K_REG_SR, 0x2000u | (init_ccr & 0x1fu));
	m68k_set_reg(M68K_REG_D0, d0);
	m68k_set_reg(M68K_REG_D1, d1);
	m68k_set_reg(M68K_REG_D7, 0);
	m68k_execute(200);
	return m68k_get_reg(NULL, M68K_REG_D7) & 0x1fu;
}

static uint32_t ref_add_flags(uint64_t dst, uint64_t src, uint64_t x_in, int bits, int is_extend, uint32_t prev_z)
{
	uint64_t mask = (bits == 32) ? 0xffffffffull : ((1ull << bits) - 1ull);
	uint64_t msb  = 1ull << (bits - 1);
	uint64_t d = dst & mask, s = src & mask;
	uint64_t sum = d + s + x_in;
	uint64_t r = sum & mask;
	uint32_t f = 0;
	if (sum > mask) f |= CCR_C | CCR_X;
	if (((~(d ^ s)) & (d ^ r)) & msb) f |= CCR_V;
	if (r & msb) f |= CCR_N;
	if (is_extend) {
		if (r == 0 && prev_z) f |= CCR_Z;
	} else {
		if (r == 0) f |= CCR_Z;
	}
	return f;
}

static uint32_t ref_sub_flags(uint64_t dst, uint64_t src, uint64_t x_in, int bits, int is_extend, int keep_x, uint32_t prev_ccr)
{
	uint64_t mask = (bits == 32) ? 0xffffffffull : ((1ull << bits) - 1ull);
	uint64_t msb  = 1ull << (bits - 1);
	uint64_t d = dst & mask, s = src & mask;
	uint64_t diff = d - s - x_in;
	uint64_t r = diff & mask;
	uint32_t f = 0;
	if (d < s + x_in) f |= CCR_C | (keep_x ? 0 : CCR_X);
	if (keep_x && (prev_ccr & CCR_X)) f |= CCR_X;
	if (((d ^ s) & (d ^ r)) & msb) f |= CCR_V;
	if (r & msb) f |= CCR_N;
	if (is_extend) {
		if (r == 0 && (prev_ccr & CCR_Z)) f |= CCR_Z;
	} else {
		if (r == 0) f |= CCR_Z;
	}
	return f;
}

static void test_add_sub_cmp_neg(void)
{
	static const uint32_t vals[] = {
		0x00000000u, 0x00000001u, 0x0000007fu, 0x00000080u,
		0x000000ffu, 0x00007fffu, 0x00008000u, 0x0000ffffu,
		0x7fffffffu, 0x80000000u, 0x80000001u, 0xffffffffu,
		0x12345678u, 0xedcba988u, 0x55555555u, 0xaaaaaaaau,
	};
	const size_t n = sizeof(vals) / sizeof(vals[0]);

	for (size_t i = 0; i < n; i++) {
		for (size_t j = 0; j < n; j++) {
			uint32_t d = vals[i], s = vals[j];

			/* ADD.L D1, D0 (0xd081) */
			{
				uint16_t op = 0xd081;
				uint32_t ccr = run_seq(&op, 1, d, s, 0x1f);
				CHECK(m68k_get_reg(NULL, M68K_REG_D0) == (uint32_t)(d + s));
				CHECK(ccr == ref_add_flags(d, s, 0, 32, 0, 0));
			}
			/* ADD.W D1, D0 (0xd041) */
			{
				uint16_t op = 0xd041;
				uint32_t ccr = run_seq(&op, 1, d, s, 0x1f);
				uint32_t exp = (d & 0xffff0000u) | ((d + s) & 0xffffu);
				CHECK(m68k_get_reg(NULL, M68K_REG_D0) == exp);
				CHECK(ccr == ref_add_flags(d, s, 0, 16, 0, 0));
			}
			/* ADD.B D1, D0 (0xd001) */
			{
				uint16_t op = 0xd001;
				uint32_t ccr = run_seq(&op, 1, d, s, 0x1f);
				uint32_t exp = (d & 0xffffff00u) | ((d + s) & 0xffu);
				CHECK(m68k_get_reg(NULL, M68K_REG_D0) == exp);
				CHECK(ccr == ref_add_flags(d, s, 0, 8, 0, 0));
			}
			/* SUB.L D1, D0 (0x9081) */
			{
				uint16_t op = 0x9081;
				uint32_t ccr = run_seq(&op, 1, d, s, 0x1f);
				CHECK(m68k_get_reg(NULL, M68K_REG_D0) == (uint32_t)(d - s));
				CHECK(ccr == ref_sub_flags(d, s, 0, 32, 0, 0, 0x1f));
			}
			/* SUB.W D1, D0 (0x9041) */
			{
				uint16_t op = 0x9041;
				uint32_t ccr = run_seq(&op, 1, d, s, 0x1f);
				uint32_t exp = (d & 0xffff0000u) | ((d - s) & 0xffffu);
				CHECK(m68k_get_reg(NULL, M68K_REG_D0) == exp);
				CHECK(ccr == ref_sub_flags(d, s, 0, 16, 0, 0, 0x1f));
			}
			/* CMP.L D1, D0 (0xb081) -- must preserve X! */
			for (uint16_t xin = 0; xin <= CCR_X; xin += CCR_X) {
				uint16_t op = 0xb081;
				uint32_t ccr = run_seq(&op, 1, d, s, xin | CCR_V | CCR_C);
				CHECK(m68k_get_reg(NULL, M68K_REG_D0) == d);
				CHECK(ccr == ref_sub_flags(d, s, 0, 32, 0, 1, xin));
			}
			/* ADDX.L D1, D0 (0xd181) and SUBX.L D1, D0 (0x9181) with X=0/1, Z=0/1 */
			for (int x = 0; x <= 1; x++) {
				for (int z = 0; z <= 1; z++) {
					uint16_t init = (uint16_t)((x ? CCR_X : 0) | (z ? CCR_Z : 0) | CCR_V | CCR_C);
					uint16_t op_addx = 0xd181;
					uint32_t ccr_a = run_seq(&op_addx, 1, d, s, init);
					CHECK(m68k_get_reg(NULL, M68K_REG_D0) == (uint32_t)(d + s + (uint32_t)x));
					CHECK(ccr_a == ref_add_flags(d, s, (uint64_t)x, 32, 1, (uint32_t)z));

					uint16_t op_subx = 0x9181;
					uint32_t ccr_s = run_seq(&op_subx, 1, d, s, init);
					CHECK(m68k_get_reg(NULL, M68K_REG_D0) == (uint32_t)(d - s - (uint32_t)x));
					CHECK(ccr_s == ref_sub_flags(d, s, (uint64_t)x, 32, 1, 0, init));
				}
			}
		}

		/* NEG.L D0 (0x4480) and NEGX.L D0 (0x4080) */
		uint32_t v = vals[i];
		{
			uint16_t op = 0x4480;
			uint32_t ccr = run_seq(&op, 1, v, 0, 0x1f);
			CHECK(m68k_get_reg(NULL, M68K_REG_D0) == (uint32_t)(0u - v));
			CHECK(ccr == ref_sub_flags(0, v, 0, 32, 0, 0, 0x1f));
		}
		for (int x = 0; x <= 1; x++) {
			for (int z = 0; z <= 1; z++) {
				uint16_t init = (uint16_t)((x ? CCR_X : 0) | (z ? CCR_Z : 0));
				uint16_t op = 0x4080;
				uint32_t ccr = run_seq(&op, 1, v, 0, init);
				CHECK(m68k_get_reg(NULL, M68K_REG_D0) == (uint32_t)(0u - v - (uint32_t)x));
				CHECK(ccr == ref_sub_flags(0, v, (uint64_t)x, 32, 1, 0, init));
			}
		}
	}
}

static uint32_t ref_nz00(uint32_t val, int bits, uint16_t init_ccr)
{
	uint32_t mask = (bits == 32) ? 0xffffffffu : ((1u << bits) - 1u);
	uint32_t msb  = 1u << (bits - 1);
	uint32_t v = val & mask;
	uint32_t f = init_ccr & CCR_X; /* X preserved, V=0, C=0 */
	if (v == 0) f |= CCR_Z;
	if (v & msb) f |= CCR_N;
	return f;
}

static void test_nvc_clear_ops(void)
{
	/* Verify packed M68K_SET_NVC_N00 / M68K_SET_NVC_000 clears V and C while
	 * preserving X across MOVE, MOVEQ, TST, AND, OR, EOR, CLR, EXT, SWAP, NOT */
	static const uint32_t vals[] = {
		0x00000000u, 0x00000001u, 0x00000080u, 0x00008000u,
		0x7fffffffu, 0x80000000u, 0xffffffffu, 0x80007fffu,
	};
	for (size_t i = 0; i < sizeof(vals) / sizeof(vals[0]); i++) {
		uint32_t v = vals[i];
		for (uint16_t xin = 0; xin <= CCR_X; xin += CCR_X) {
			uint16_t poison = xin | CCR_N | CCR_Z | CCR_V | CCR_C;

			/* MOVE.L D1, D0 (0x2001) */
			{
				uint16_t op = 0x2001;
				CHECK(run_seq(&op, 1, 0x12345678u, v, poison) == ref_nz00(v, 32, poison));
				CHECK(m68k_get_reg(NULL, M68K_REG_D0) == v);
			}
			/* MOVE.W D1, D0 (0x3001) */
			{
				uint16_t op = 0x3001;
				CHECK(run_seq(&op, 1, 0x12345678u, v, poison) == ref_nz00(v, 16, poison));
				CHECK(m68k_get_reg(NULL, M68K_REG_D0) == (0x12340000u | (v & 0xffffu)));
			}
			/* MOVE.B D1, D0 (0x1001) */
			{
				uint16_t op = 0x1001;
				CHECK(run_seq(&op, 1, 0x12345678u, v, poison) == ref_nz00(v, 8, poison));
				CHECK(m68k_get_reg(NULL, M68K_REG_D0) == (0x12345600u | (v & 0xffu)));
			}
			/* TST.L D0 (0x4a80), TST.W D0 (0x4a40), TST.B D0 (0x4a00) */
			{
				uint16_t op = 0x4a80;
				CHECK(run_seq(&op, 1, v, 0, poison) == ref_nz00(v, 32, poison));
				op = 0x4a40;
				CHECK(run_seq(&op, 1, v, 0, poison) == ref_nz00(v, 16, poison));
				op = 0x4a00;
				CHECK(run_seq(&op, 1, v, 0, poison) == ref_nz00(v, 8, poison));
			}
			/* AND.L D1, D0 (0xc081), OR.L D1, D0 (0x8081), EOR.L D1, D0 (0xb380) */
			{
				uint32_t m = 0x8000ff01u;
				uint16_t op = 0xc081;
				CHECK(run_seq(&op, 1, v, m, poison) == ref_nz00(v & m, 32, poison));
				op = 0x8081;
				CHECK(run_seq(&op, 1, v, m, poison) == ref_nz00(v | m, 32, poison));
				op = 0xb380;
				CHECK(run_seq(&op, 1, v, m, poison) == ref_nz00(v ^ m, 32, poison));
			}
			/* CLR.L D0 (0x4280) */
			{
				uint16_t op = 0x4280;
				CHECK(run_seq(&op, 1, v, 0, poison) == (uint32_t)(xin | CCR_Z));
				CHECK(m68k_get_reg(NULL, M68K_REG_D0) == 0);
			}
			/* NOT.L D0 (0x4680) */
			{
				uint16_t op = 0x4680;
				CHECK(run_seq(&op, 1, v, 0, poison) == ref_nz00(~v, 32, poison));
				CHECK(m68k_get_reg(NULL, M68K_REG_D0) == ~v);
			}
			/* SWAP D0 (0x4840) */
			{
				uint16_t op = 0x4840;
				uint32_t sw = (v << 16) | (v >> 16);
				CHECK(run_seq(&op, 1, v, 0, poison) == ref_nz00(sw, 32, poison));
				CHECK(m68k_get_reg(NULL, M68K_REG_D0) == sw);
			}
			/* EXT.W D0 (0x4880), EXT.L D0 (0x48c0), EXTB.L D0 (0x49c0) */
			{
				uint16_t op = 0x4880;
				uint32_t ew = (v & 0xffff0000u) | ((uint16_t)(int16_t)(int8_t)v);
				CHECK(run_seq(&op, 1, v, 0, poison) == ref_nz00(ew, 16, poison));
				CHECK(m68k_get_reg(NULL, M68K_REG_D0) == ew);

				op = 0x48c0;
				uint32_t el = (uint32_t)(int32_t)(int16_t)v;
				CHECK(run_seq(&op, 1, v, 0, poison) == ref_nz00(el, 32, poison));
				CHECK(m68k_get_reg(NULL, M68K_REG_D0) == el);

				op = 0x49c0;
				uint32_t eb = (uint32_t)(int32_t)(int8_t)v;
				CHECK(run_seq(&op, 1, v, 0, poison) == ref_nz00(eb, 32, poison));
				CHECK(m68k_get_reg(NULL, M68K_REG_D0) == eb);
			}
		}
	}

	/* MOVEQ #imm, D0 across all 256 signed byte immediates */
	for (int imm = 0; imm < 256; imm++) {
		uint16_t op = (uint16_t)(0x7000u | imm);
		uint32_t exp = (uint32_t)(int32_t)(int8_t)imm;
		uint32_t ccr = run_seq(&op, 1, 0xdeadbeefu, 0, CCR_X | CCR_V | CCR_C);
		CHECK(m68k_get_reg(NULL, M68K_REG_D0) == exp);
		CHECK(ccr == ref_nz00(exp, 32, CCR_X));
	}
}

static int ref_cond(int cc, uint16_t ccr)
{
	int c = (ccr & CCR_C) != 0;
	int v = (ccr & CCR_V) != 0;
	int z = (ccr & CCR_Z) != 0;
	int n = (ccr & CCR_N) != 0;
	switch (cc) {
	case 0x0: return 1;              /* T */
	case 0x1: return 0;              /* F */
	case 0x2: return !c && !z;       /* HI */
	case 0x3: return c || z;         /* LS */
	case 0x4: return !c;             /* CC */
	case 0x5: return c;              /* CS */
	case 0x6: return !z;             /* NE */
	case 0x7: return z;              /* EQ */
	case 0x8: return !v;             /* VC */
	case 0x9: return v;              /* VS */
	case 0xa: return !n;             /* PL */
	case 0xb: return n;              /* MI */
	case 0xc: return n == v;         /* GE */
	case 0xd: return n != v;         /* LT */
	case 0xe: return !z && (n == v); /* GT */
	case 0xf: return z || (n != v);  /* LE */
	}
	return 0;
}

static void test_conditions(void)
{
	/* Test Scc D0 and Bcc.S for all 16 CCR combinations and all 14/16 conditions */
	for (uint16_t ccr = 0; ccr < 16; ccr++) {
		for (int cc = 0; cc < 16; cc++) {
			/* Scc D0: 0x50c0 | (cc << 8) */
			uint16_t sop = (uint16_t)(0x50c0u | ((uint16_t)cc << 8));
			run_seq(&sop, 1, 0x12345600u, 0, ccr);
			uint32_t exp_s = 0x12345600u | (ref_cond(cc, ccr) ? 0xffu : 0x00u);
			CHECK(m68k_get_reg(NULL, M68K_REG_D0) == exp_s);

			if (cc >= 2) {
				/* Bcc.S +2; moveq #1, d0; (target: move sr, d7; stop) */
				uint16_t seq[2] = {
					(uint16_t)(0x6002u | ((uint16_t)cc << 8)),
					0x7001u, /* moveq #1, d0 (skipped if taken) */
				};
				run_seq(seq, 2, 0, 0, ccr);
				CHECK(m68k_get_reg(NULL, M68K_REG_D0) == (ref_cond(cc, ccr) ? 0u : 1u));
			}
		}
	}

	/* DBF loop: sum 1..10 in D1 using D0 = 9 */
	uint16_t dbf_seq[3] = {
		0xd280, /* add.l d0, d1 */
		0x51c8, /* dbf d0, -4 */
		0xfffc,
	};
	run_seq(dbf_seq, 3, 10, 0, 0);
	/* D0 starts 10: adds 10+9+...+0 = 55, final D0.w = 0xffff */
	CHECK(m68k_get_reg(NULL, M68K_REG_D1) == 55u);
	CHECK((m68k_get_reg(NULL, M68K_REG_D0) & 0xffffu) == 0xffffu);
}

static void test_shifts_and_bits(void)
{
	/* LSL.L #1, D0 on 0x80000001 -> 0x00000002, C=1, X=1, N=0, Z=0, V=0 */
	uint16_t op = 0xe388; /* lsl.l #1, d0 */
	CHECK(run_seq(&op, 1, 0x80000001u, 0, 0) == (CCR_C | CCR_X));
	CHECK(m68k_get_reg(NULL, M68K_REG_D0) == 0x00000002u);

	/* ASR.L #1, D0 on 0x80000001 -> 0xc0000000, C=1, X=1, N=1 */
	op = 0xe280; /* asr.l #1, d0 */
	CHECK(run_seq(&op, 1, 0x80000001u, 0, 0) == (CCR_C | CCR_X | CCR_N));
	CHECK(m68k_get_reg(NULL, M68K_REG_D0) == 0xc0000000u);

	/* ROR.L #4, D0 on 0x12345678 -> 0x81234567, C=1, N=1, X preserved */
	op = 0xe898; /* ror.l #4, d0 */
	CHECK(run_seq(&op, 1, 0x12345678u, 0, 0) == (CCR_C | CCR_N));
	CHECK(m68k_get_reg(NULL, M68K_REG_D0) == 0x81234567u);

	/* BTST/BSET/BCLR/BCHG #31, D0 */
	uint16_t btst_seq[2] = {0x0800, 31};
	CHECK((run_seq(btst_seq, 2, 0x80000000u, 0, CCR_Z) & CCR_Z) == 0);
	CHECK((run_seq(btst_seq, 2, 0x7fffffffu, 0, 0) & CCR_Z) == CCR_Z);

	uint16_t bclr_seq[2] = {0x0880, 31};
	CHECK((run_seq(bclr_seq, 2, 0x80000000u, 0, 0) & CCR_Z) == 0);
	CHECK(m68k_get_reg(NULL, M68K_REG_D0) == 0u);

	uint16_t bset_seq[2] = {0x08c0, 31};
	CHECK((run_seq(bset_seq, 2, 0u, 0, 0) & CCR_Z) == CCR_Z);
	CHECK(m68k_get_reg(NULL, M68K_REG_D0) == 0x80000000u);
}

int main(void)
{
	const uint32_t ram_sz = 1u << 20, rom_sz = 512u << 10;
	g_ram = calloc(1, ram_sz);
	uint8_t *rom = calloc(1, rom_sz);
	static uint8_t scratch[MEMMAP_SCRATCH_SIZE], fb[MEMMAP_FB_SIZE];
	memmap_t m = { g_ram, rom, scratch, fb, ram_sz, rom_sz };
	memmap_init(&m);

	m68ki_instruction_jump_table = malloc(0x10000 * sizeof(m68k_handler_t));
	m68k_init();
	m68k_set_cpu_type(M68K_CPU_TYPE_68030);

	test_add_sub_cmp_neg();
	test_nvc_clear_ops();
	test_conditions();
	test_shifts_and_bits();

	return CHECK_DONE("cpu_flags_test");
}
