/* Native 68k Apple SANE (_FP68K, trap 0xA9EB) unit tests: checks arithmetic,
 * conversions, comparisons/CCR, rounding modes, exceptions, sign/env ops,
 * System 7.5 wrapper recognition, and fallback paths inside Musashi. */
#include <math.h>
#include <stdlib.h>
#include <string.h>
#include "m68k.h"
#include "optable.h"
#include "memmap.h"
#include "sane.h"
#include "check.h"

extern m68k_handler_t *m68ki_instruction_jump_table;
extern int mac030_atrap_ok;

unsigned int bii_read8(unsigned int a) { uint8_t *p = memmap_mac2host(a, 1); return p ? p[0] : 0; }
unsigned int bii_read16(unsigned int a) { uint8_t *p = memmap_mac2host(a, 2); return p ? (p[0] << 8) | p[1] : 0; }
unsigned int bii_read32(unsigned int a) { uint8_t *p = memmap_mac2host(a, 4); return p ? (uint32_t)p[0] << 24 | p[1] << 16 | p[2] << 8 | p[3] : 0; }
void bii_write8(unsigned int a, unsigned int v) { uint8_t *p = memmap_mac2host_writable(a, 1); if (p) p[0] = v; }
void bii_write16(unsigned int a, unsigned int v) { uint8_t *p = memmap_mac2host_writable(a, 2); if (p) { p[0] = v >> 8; p[1] = v; } }
void bii_write32(unsigned int a, unsigned int v) { uint8_t *p = memmap_mac2host_writable(a, 4); if (p) { p[0] = v >> 24; p[1] = v >> 16; p[2] = v >> 8; p[3] = v; } }
int basilisk_illg(int op) { (void)op; return 0; }
int basilisk_aline(int op) { (void)op; return 0; }
void basilisk_instr_hook(unsigned int pc) { (void)pc; }

static void wr16(uint8_t *b, uint32_t o, uint16_t v) { b[o] = (uint8_t)(v >> 8); b[o + 1] = (uint8_t)v; }
static void wr32(uint8_t *b, uint32_t o, uint32_t v) { b[o] = (uint8_t)(v >> 24); b[o + 1] = (uint8_t)(v >> 16); b[o + 2] = (uint8_t)(v >> 8); b[o + 3] = (uint8_t)v; }
static void wr64(uint8_t *b, uint32_t o, uint64_t v) { wr32(b, o, (uint32_t)(v >> 32)); wr32(b, o + 4, (uint32_t)v); }
static uint16_t rd16(const uint8_t *b, uint32_t o) { return (uint16_t)((uint16_t)b[o] << 8 | b[o + 1]); }
static uint32_t rd32(const uint8_t *b, uint32_t o) { return (uint32_t)b[o] << 24 | (uint32_t)b[o + 1] << 16 | (uint32_t)b[o + 2] << 8 | b[o + 3]; }
static uint64_t rd64(const uint8_t *b, uint32_t o) { return ((uint64_t)rd32(b, o) << 32) | rd32(b, o + 4); }

static void wr_ext(uint8_t *b, uint32_t o, uint16_t hi, uint64_t lo) { wr16(b, o, hi); wr64(b, o + 2, lo); }
static void wr_dbl(uint8_t *b, uint32_t o, double v) { uint64_t u; memcpy(&u, &v, 8); wr64(b, o, u); }
static double rd_dbl(const uint8_t *b, uint32_t o) { uint64_t u = rd64(b, o); double v; memcpy(&v, &u, 8); return v; }
static void wr_sgl(uint8_t *b, uint32_t o, float v) { uint32_t u; memcpy(&u, &v, 4); wr32(b, o, u); }
static float rd_sgl(const uint8_t *b, uint32_t o) { uint32_t u = rd32(b, o); float v; memcpy(&v, &u, 4); return v; }

/* Execute a single 0xA9EB (_FP68K) trap inside Musashi; returns captured CCR */
static uint16_t exec_fp68k(uint8_t *ram, uint32_t ram_sz, uint16_t op,
			   uint32_t dst, uint32_t src, int nargs, uint16_t env,
			   uint32_t trap_target, int *fell_back)
{
	wr32(ram, 0x28, ram_sz + 0x99b0u);
	wr32(ram, 0x0e00 + ((0xa9ebu & 0x3ffu) << 2), trap_target);
	wr16(ram, 0x0a4a, env);

	uint32_t sp = 0x2800;
	if (nargs >= 2) { sp -= 4; wr32(ram, sp, src); }
	if (nargs >= 1) { sp -= 4; wr32(ram, sp, dst); }
	sp -= 2; wr16(ram, sp, op);

	/* 0x2000: _FP68K; move sr, d7; stop #$2000 */
	wr16(ram, 0x2000, 0xa9eb);
	wr16(ram, 0x2002, 0x40c7);
	wr16(ram, 0x2004, 0x4e72);
	wr16(ram, 0x2006, 0x2000);

	/* Fallback sentinel at 0x3400 (and at ROM trap_target if in RAM):
	 * moveq #99, d6; stop #$2000 */
	wr16(ram, 0x3400, 0x7c63);
	wr16(ram, 0x3402, 0x4e72);
	wr16(ram, 0x3404, 0x2000);

	wr32(ram, 0, sp);
	wr32(ram, 4, 0x2000);
	m68k_pulse_reset();
	m68k_set_reg(M68K_REG_SR, 0x2000);
	m68k_set_reg(M68K_REG_VBR, 0);
	m68k_set_reg(M68K_REG_D0, 0x11223344u);
	m68k_set_reg(M68K_REG_D6, 0);
	m68k_set_reg(M68K_REG_A0, 0x55667788u);

	mac030_atrap_ok = 1;
	m68k_execute(200);

	if (fell_back)
		*fell_back = (m68k_get_reg(NULL, M68K_REG_PC) != 0x2008);
	if (m68k_get_reg(NULL, M68K_REG_PC) == 0x2008) {
		CHECK(m68k_get_reg(NULL, M68K_REG_A7) == 0x2800);
		CHECK(m68k_get_reg(NULL, M68K_REG_D0) == 0x11223344u);
		CHECK(m68k_get_reg(NULL, M68K_REG_A0) == 0x55667788u);
	}
	return (uint16_t)(m68k_get_reg(NULL, M68K_REG_D7) & 0x1fu);
}

static void put_ext_from_dbl(uint8_t *ram, uint32_t ram_sz, uint32_t ext_addr, double v)
{
	int fb = 0;
	wr_dbl(ram, 0x5000, v);
	exec_fp68k(ram, ram_sz, 0x080e, ext_addr, 0x5000, 2, 0, ram_sz + 0x73940u, &fb);
	CHECK(!fb);
}

static double get_dbl_from_ext(uint8_t *ram, uint32_t ram_sz, uint32_t ext_addr)
{
	int fb = 0;
	exec_fp68k(ram, ram_sz, 0x0810, 0x5008, ext_addr, 2, 0, ram_sz + 0x73940u, &fb);
	CHECK(!fb);
	return rd_dbl(ram, 0x5008);
}

int main(void)
{
	const uint32_t ram_sz = 1u << 20, rom_sz = 512u << 10;
	uint8_t *ram = calloc(1, ram_sz);
	uint8_t *rom = calloc(1, rom_sz);
	static uint8_t scratch[MEMMAP_SCRATCH_SIZE], fb_mem[MEMMAP_FB_SIZE];
	/* Fallback marker at ROM + 0x73940: moveq #77, d6; stop #$2000 */
	wr16(rom, 0x73940, 0x7c4d);
	wr16(rom, 0x73942, 0x4e72);
	wr16(rom, 0x73944, 0x2000);
	memmap_t m = { ram, rom, scratch, fb_mem, ram_sz, rom_sz };
	memmap_init(&m);

	m68ki_instruction_jump_table = malloc(0x10000 * sizeof(m68k_handler_t));
	m68k_init();
	m68k_set_cpu_type(M68K_CPU_TYPE_68030);

	const uint32_t rom_fp = ram_sz + 0x73940u;
	int fb = 0;

	/* 1) Conversions FOZ2X / FOX2Z across all 6 formats */
	wr16(ram, 0x4100, (uint16_t)-12345);
	exec_fp68k(ram, ram_sz, 0x200e, 0x4000, 0x4100, 2, 0, rom_fp, &fb); /* I16 -> Ext */
	CHECK(!fb && get_dbl_from_ext(ram, ram_sz, 0x4000) == -12345.0);
	exec_fp68k(ram, ram_sz, 0x2010, 0x4102, 0x4000, 2, 0, rom_fp, &fb); /* Ext -> I16 */
	CHECK(!fb && (int16_t)rd16(ram, 0x4102) == -12345 && rd16(ram, 0x0a4a) == 0);

	wr32(ram, 0x4104, (uint32_t)-1000000000);
	exec_fp68k(ram, ram_sz, 0x280e, 0x4000, 0x4104, 2, 0, rom_fp, &fb); /* I32 -> Ext */
	CHECK(!fb && get_dbl_from_ext(ram, ram_sz, 0x4000) == -1000000000.0);
	exec_fp68k(ram, ram_sz, 0x2810, 0x4108, 0x4000, 2, 0, rom_fp, &fb); /* Ext -> I32 */
	CHECK(!fb && (int32_t)rd32(ram, 0x4108) == -1000000000);

	wr64(ram, 0x4110, (uint64_t)1234567890123456LL);
	exec_fp68k(ram, ram_sz, 0x300e, 0x4000, 0x4110, 2, 0, rom_fp, &fb); /* Comp -> Ext */
	CHECK(!fb);
	exec_fp68k(ram, ram_sz, 0x3010, 0x4118, 0x4000, 2, 0, rom_fp, &fb); /* Ext -> Comp */
	CHECK(!fb && (int64_t)rd64(ram, 0x4118) == 1234567890123456LL);

	wr_sgl(ram, 0x4120, 3.25f);
	exec_fp68k(ram, ram_sz, 0x100e, 0x4000, 0x4120, 2, 0, rom_fp, &fb); /* Sgl -> Ext */
	CHECK(!fb && get_dbl_from_ext(ram, ram_sz, 0x4000) == 3.25);
	exec_fp68k(ram, ram_sz, 0x1010, 0x4124, 0x4000, 2, 0, rom_fp, &fb); /* Ext -> Sgl */
	CHECK(!fb && rd_sgl(ram, 0x4124) == 3.25f);

	/* 2) Arithmetic: ADD, SUB, MUL, DIV across mixed formats */
	put_ext_from_dbl(ram, ram_sz, 0x4000, 12.5);
	put_ext_from_dbl(ram, ram_sz, 0x4010, 3.25);
	exec_fp68k(ram, ram_sz, 0x0000, 0x4000, 0x4010, 2, 0, rom_fp, &fb); /* 12.5 + 3.25 */
	CHECK(!fb && get_dbl_from_ext(ram, ram_sz, 0x4000) == 15.75);

	wr_sgl(ram, 0x4120, 20.0f);
	exec_fp68k(ram, ram_sz, 0x1002, 0x4000, 0x4120, 2, 0, rom_fp, &fb); /* 15.75 - 20.0f = -4.25 */
	CHECK(!fb && get_dbl_from_ext(ram, ram_sz, 0x4000) == -4.25);

	wr16(ram, 0x4100, (uint16_t)-8);
	exec_fp68k(ram, ram_sz, 0x2004, 0x4000, 0x4100, 2, 0, rom_fp, &fb); /* -4.25 * -8 = 34.0 */
	CHECK(!fb && get_dbl_from_ext(ram, ram_sz, 0x4000) == 34.0);

	wr_dbl(ram, 0x4130, 8.0);
	exec_fp68k(ram, ram_sz, 0x0806, 0x4000, 0x4130, 2, 0, rom_fp, &fb); /* 34.0 / 8.0 = 4.25 */
	CHECK(!fb && get_dbl_from_ext(ram, ram_sz, 0x4000) == 4.25 && rd16(ram, 0x0a4a) == 0);

	/* Division by zero -> +Inf + DivByZero flag (0x0800) */
	wr_dbl(ram, 0x4130, 0.0);
	exec_fp68k(ram, ram_sz, 0x0806, 0x4000, 0x4130, 2, 0, rom_fp, &fb);
	CHECK(!fb && (rd16(ram, 0x0a4a) & 0x0800u) != 0);
	CHECK(isinf(get_dbl_from_ext(ram, ram_sz, 0x4000)));

	/* 3) SQRT, RTI, TTI, rounding modes */
	put_ext_from_dbl(ram, ram_sz, 0x4000, 9.0);
	exec_fp68k(ram, ram_sz, 0x0012, 0x4000, 0, 1, 0, rom_fp, &fb); /* sqrt(9) */
	CHECK(!fb && get_dbl_from_ext(ram, ram_sz, 0x4000) == 3.0 && rd16(ram, 0x0a4a) == 0);

	put_ext_from_dbl(ram, ram_sz, 0x4000, 2.0);
	exec_fp68k(ram, ram_sz, 0x0012, 0x4000, 0, 1, 0, rom_fp, &fb); /* sqrt(2) */
	CHECK(!fb && (rd16(ram, 0x0a4a) & 0x1000u) != 0); /* Inexact */
	CHECK(fabs(get_dbl_from_ext(ram, ram_sz, 0x4000) - sqrt(2.0)) < 1e-15);

	/* Round nearest-even (2.5 -> 2.0), upward (2.1 -> 3.0), downward (2.9 -> 2.0), trunc (-2.9 -> -2.0) */
	put_ext_from_dbl(ram, ram_sz, 0x4000, 2.5);
	exec_fp68k(ram, ram_sz, 0x0014, 0x4000, 0, 1, 0x0000, rom_fp, &fb);
	CHECK(!fb && get_dbl_from_ext(ram, ram_sz, 0x4000) == 2.0);

	put_ext_from_dbl(ram, ram_sz, 0x4000, 2.1);
	exec_fp68k(ram, ram_sz, 0x0014, 0x4000, 0, 1, 0x2000, rom_fp, &fb); /* +Inf */
	CHECK(!fb && get_dbl_from_ext(ram, ram_sz, 0x4000) == 3.0);

	put_ext_from_dbl(ram, ram_sz, 0x4000, 2.9);
	exec_fp68k(ram, ram_sz, 0x0014, 0x4000, 0, 1, 0x4000, rom_fp, &fb); /* -Inf */
	CHECK(!fb && get_dbl_from_ext(ram, ram_sz, 0x4000) == 2.0);

	put_ext_from_dbl(ram, ram_sz, 0x4000, -2.9);
	exec_fp68k(ram, ram_sz, 0x0016, 0x4000, 0, 1, 0x4000, rom_fp, &fb); /* FOTTI ignores -Inf */
	CHECK(!fb && get_dbl_from_ext(ram, ram_sz, 0x4000) == -2.0);

	/* 4) Overflow to Int16/Int32/Comp sets 0x8000... and Invalid only */
	put_ext_from_dbl(ram, ram_sz, 0x4000, 100000.0);
	exec_fp68k(ram, ram_sz, 0x2010, 0x4100, 0x4000, 2, 0, rom_fp, &fb);
	CHECK(!fb && rd16(ram, 0x4100) == 0x8000u && rd16(ram, 0x0a4a) == 0x0100u);

	put_ext_from_dbl(ram, ram_sz, 0x4000, 1e20);
	exec_fp68k(ram, ram_sz, 0x2810, 0x4104, 0x4000, 2, 0, rom_fp, &fb);
	CHECK(!fb && rd32(ram, 0x4104) == 0x80000000u && rd16(ram, 0x0a4a) == 0x0100u);

	/* 5) FOCMP / FOCPX CCR flags */
	put_ext_from_dbl(ram, ram_sz, 0x4000, 1.0);
	put_ext_from_dbl(ram, ram_sz, 0x4010, 2.0);
	CHECK(exec_fp68k(ram, ram_sz, 0x0008, 0x4000, 0x4010, 2, 0, rom_fp, &fb) == 0x19 && !fb); /* 1 < 2 */
	CHECK(exec_fp68k(ram, ram_sz, 0x0008, 0x4010, 0x4000, 2, 0, rom_fp, &fb) == 0x00 && !fb); /* 2 > 1 */
	CHECK(exec_fp68k(ram, ram_sz, 0x0008, 0x4010, 0x4010, 2, 0, rom_fp, &fb) == 0x04 && !fb); /* 2 == 2 */
	/* +0.0 == -0.0 */
	wr_ext(ram, 0x4000, 0x0000, 0);
	wr_ext(ram, 0x4010, 0x8000, 0);
	CHECK(exec_fp68k(ram, ram_sz, 0x000a, 0x4000, 0x4010, 2, 0, rom_fp, &fb) == 0x04 && !fb);
	/* Mixed format compare: -5.0 < -2 (Int16) */
	put_ext_from_dbl(ram, ram_sz, 0x4000, -5.0);
	wr16(ram, 0x4100, (uint16_t)-2);
	CHECK(exec_fp68k(ram, ram_sz, 0x2008, 0x4000, 0x4100, 2, 0, rom_fp, &fb) == 0x19 && !fb);

	/* 6) FONEG, FOABS, FOCPYSGN, FOGETENV, FOSETENV */
	put_ext_from_dbl(ram, ram_sz, 0x4000, 7.5);
	exec_fp68k(ram, ram_sz, 0x000d, 0x4000, 0, 1, 0, rom_fp, &fb); /* FONEG */
	CHECK(!fb && get_dbl_from_ext(ram, ram_sz, 0x4000) == -7.5);
	exec_fp68k(ram, ram_sz, 0x000f, 0x4000, 0, 1, 0, rom_fp, &fb); /* FOABS */
	CHECK(!fb && get_dbl_from_ext(ram, ram_sz, 0x4000) == 7.5);
	put_ext_from_dbl(ram, ram_sz, 0x4010, -3.0);
	/* FOCPYSGN copies sign of sp+2 (0x4000 = +7.5) onto sp+6 (0x4010 = -3.0) */
	exec_fp68k(ram, ram_sz, 0x0011, 0x4000, 0x4010, 2, 0, rom_fp, &fb);
	CHECK(!fb && get_dbl_from_ext(ram, ram_sz, 0x4000) == 7.5 &&
	      get_dbl_from_ext(ram, ram_sz, 0x4010) == 3.0);

	exec_fp68k(ram, ram_sz, 0x0003, 0x4100, 0, 1, 0x2400, rom_fp, &fb); /* FOGETENV */
	CHECK(!fb && rd16(ram, 0x4100) == 0x2400);
	wr16(ram, 0x4100, 0x4100);
	exec_fp68k(ram, ram_sz, 0x0001, 0x4100, 0, 1, 0x0000, rom_fp, &fb); /* FOSETENV */
	CHECK(!fb && rd16(ram, 0x0a4a) == 0x4100);

	/* 7) System 7.5 wrapper in RAM is recognized for non-FOB2D ops */
	uint32_t wrap = 0x3500;
	wr32(ram, wrap + 0,  0x2f00701fu);
	wr32(ram, wrap + 4,  0xc06f0008u);
	wr32(ram, wrap + 8,  0x0c00000bu);
	wr32(ram, wrap + 12, 0x4cdf0001u);
	wr16(ram, wrap + 16, 0x6706u);
	wr16(ram, wrap + 18, 0x4ef9u);
	wr32(ram, wrap + 20, rom_fp);
	put_ext_from_dbl(ram, ram_sz, 0x4000, 10.0);
	wr16(ram, 0x4100, 5);
	exec_fp68k(ram, ram_sz, 0x2000, 0x4000, 0x4100, 2, 0, wrap, &fb);
	CHECK(!fb && get_dbl_from_ext(ram, ram_sz, 0x4000) == 15.0);

	/* 8) Fallbacks: NaN input, 0/0, halt enabled, unsupported op, custom trap patch */
	wr_ext(ram, 0x4000, 0x7fff, 0x4000000000000001ULL); /* NaN */
	put_ext_from_dbl(ram, ram_sz, 0x4010, 1.0);
	exec_fp68k(ram, ram_sz, 0x0000, 0x4000, 0x4010, 2, 0, rom_fp, &fb);
	CHECK(fb && m68k_get_reg(NULL, M68K_REG_D6) == 77);

	put_ext_from_dbl(ram, ram_sz, 0x4000, 0.0);
	put_ext_from_dbl(ram, ram_sz, 0x4010, 0.0);
	exec_fp68k(ram, ram_sz, 0x0006, 0x4000, 0x4010, 2, 0, rom_fp, &fb); /* 0/0 */
	CHECK(fb && m68k_get_reg(NULL, M68K_REG_D6) == 77 && rd16(ram, 0x0a4a) == 0);

	put_ext_from_dbl(ram, ram_sz, 0x4000, 2.0);
	exec_fp68k(ram, ram_sz, 0x0000, 0x4000, 0x4010, 2, 0x0001, rom_fp, &fb); /* halt enabled */
	CHECK(fb && m68k_get_reg(NULL, M68K_REG_D6) == 77);

	exec_fp68k(ram, ram_sz, 0x000b, 0x4000, 0x4010, 2, 0, rom_fp, &fb); /* FOB2D */
	CHECK(fb && m68k_get_reg(NULL, M68K_REG_D6) == 77);

	/* Custom trap patch at 0x3400 must fall back (not intercepted) */
	put_ext_from_dbl(ram, ram_sz, 0x4000, 2.0);
	exec_fp68k(ram, ram_sz, 0x0000, 0x4000, 0x4010, 2, 0, 0x3400, &fb);
	CHECK(fb && m68k_get_reg(NULL, M68K_REG_D6) == 99);

	return CHECK_DONE("sane_test");
}
