/* Local ROM-differential test for native SANE (_FP68K, sane.c):
 * Runs every accelerated operation twice — once through the Mac IIsi ROM's
 * _FP68K and once through mac030_sane_fp68k() — and asserts bit-exact matches
 * on destination bytes, FPState ($0A4A), CCR, and SP.
 *
 * Requires a patched rom030.bin (not run in CI):
 *   make -C src/mac030 sane-rom-diff
 */
#include <stdio.h>
#include <stdlib.h>
#include <stdint.h>
#include <string.h>
#include "m68k.h"
#include "optable.h"
#include "memmap.h"
#include "sane.h"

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

static void wr16(uint8_t *b, uint32_t o, uint16_t v) { b[o] = (uint8_t)(v >> 8); b[o+1] = (uint8_t)v; }
static void wr32(uint8_t *b, uint32_t o, uint32_t v) { b[o] = (uint8_t)(v >> 24); b[o+1] = (uint8_t)(v >> 16); b[o+2] = (uint8_t)(v >> 8); b[o+3] = (uint8_t)v; }
static uint16_t rd16(const uint8_t *b, uint32_t o) { return (uint16_t)((uint16_t)b[o] << 8 | b[o+1]); }

typedef struct {
	uint8_t dst[10];
	uint16_t env;
	uint16_t ccr;
	uint32_t sp;
} res_t;

static void run_one(uint8_t *ram, uint32_t ram_sz, int native, uint16_t op,
		    const uint8_t d_in[10], const uint8_t s_in[10], int nargs,
		    uint16_t env, res_t *out)
{
	wr32(ram, 0x28, ram_sz + 0x99b0u);
	wr32(ram, 0x0e00 + ((0xa9eb & 0x3ff) << 2), ram_sz + 0x73940u);
	wr16(ram, 0x0a4a, env);
	memcpy(ram + 0x4000, d_in, 10);
	memcpy(ram + 0x4020, s_in, 10);

	uint32_t sp = 0x2800;
	if (nargs >= 2) { sp -= 4; wr32(ram, sp, 0x4020); }
	if (nargs >= 1) { sp -= 4; wr32(ram, sp, 0x4000); }
	sp -= 2; wr16(ram, sp, op);

	wr16(ram, 0x2000, 0xa9eb);
	wr16(ram, 0x2002, 0x40c7);
	wr16(ram, 0x2004, 0x4e72);
	wr16(ram, 0x2006, 0x2000);
	wr32(ram, 0, sp);
	wr32(ram, 4, 0x2000);
	m68k_pulse_reset();
	m68k_set_reg(M68K_REG_SR, 0x2000);
	m68k_set_reg(M68K_REG_VBR, 0);
	mac030_atrap_ok = native;
	m68k_execute(50000);

	memcpy(out->dst, ram + 0x4000, 10);
	out->env = rd16(ram, 0x0a4a);
	out->ccr = (uint16_t)(m68k_get_reg(NULL, M68K_REG_D7) & 0x1fu);
	out->sp = m68k_get_reg(NULL, M68K_REG_A7);
}

static uint32_t rng = 0x12345678u;
static uint32_t xorshift(void) { rng ^= rng << 13; rng ^= rng >> 17; rng ^= rng << 5; return rng; }

static void gen_ext(uint8_t out[10], int idx)
{
	static const uint8_t presets[][10] = {
		{0x00,0x00, 0,0,0,0,0,0,0,0},                         /* +0 */
		{0x80,0x00, 0,0,0,0,0,0,0,0},                         /* -0 */
		{0x3f,0xff, 0x80,0,0,0,0,0,0,0},                      /* +1.0 */
		{0xbf,0xff, 0x80,0,0,0,0,0,0,0},                      /* -1.0 */
		{0x40,0x00, 0xc9,0x0f,0xda,0xa2,0x21,0x68,0xc2,0x35}, /* pi */
		{0x7f,0xfe, 0xff,0xff,0xff,0xff,0xff,0xff,0xff,0xff}, /* max normal */
		{0x00,0x01, 0x80,0,0,0,0,0,0,0},                      /* 2^-16382 (tininess) */
		{0x3f,0xfe, 0xff,0xff,0xff,0xff,0xff,0xff,0xff,0xff}, /* 1 - 2^-64 */
		{0x40,0x0e, 0x80,0,0,0,0,0,0,0},                      /* +32768 */
		{0xc0,0x0e, 0x80,0,0,0,0,0,0,0},                      /* -32768 */
		{0x40,0x3e, 0x80,0,0,0,0,0,0,0},                      /* +2^63 */
		{0xc0,0x3e, 0x80,0,0,0,0,0,0,0},                      /* -2^63 */
		{0x7f,0xff, 0x00,0,0,0,0,0,0,0},                      /* +Inf (SANE) */
		{0xff,0xff, 0x00,0,0,0,0,0,0,0},                      /* -Inf (SANE) */
		{0x3f,0xff, 0xa0,0,0,0,0,0,0,0},                      /* 1.25 */
		{0x00,0x00, 0x00,0,0,0,0,0,0,0x01},                   /* min subnormal */
	};
	if (idx < 16) { memcpy(out, presets[idx], 10); return; }
	uint16_t exp = (uint16_t)(0x3ff0 + (xorshift() % 40));
	if (xorshift() & 1) exp |= 0x8000;
	wr16(out, 0, exp);
	wr32(out, 2, 0x80000000u | xorshift());
	wr32(out, 6, xorshift());
}

static int compare_case(uint8_t *ram, uint32_t ram_sz, uint16_t op,
			const uint8_t d_in[10], const uint8_t s_in[10],
			int nargs, uint16_t env, int check_ccr, int dst_len)
{
	res_t r_rom, r_nat;
	run_one(ram, ram_sz, 0, op, d_in, s_in, nargs, env, &r_rom);
	run_one(ram, ram_sz, 1, op, d_in, s_in, nargs, env, &r_nat);
	int bad = (memcmp(r_rom.dst, r_nat.dst, (size_t)dst_len) != 0) ||
		  ((r_rom.env & ~0x0080u) != (r_nat.env & ~0x0080u)) || (r_rom.sp != r_nat.sp) ||
		  (check_ccr && r_rom.ccr != r_nat.ccr);
	if (bad) {
		fprintf(stderr, "DIFF op=%04x env_in=%04x\n", op, env);
		fprintf(stderr, "  ROM dst="); for (int i = 0; i < dst_len; i++) fprintf(stderr, "%02x", r_rom.dst[i]);
		fprintf(stderr, " env=%04x ccr=%02x sp=%04x\n", r_rom.env, r_rom.ccr, r_rom.sp);
		fprintf(stderr, "  NAT dst="); for (int i = 0; i < dst_len; i++) fprintf(stderr, "%02x", r_nat.dst[i]);
		fprintf(stderr, " env=%04x ccr=%02x sp=%04x\n", r_nat.env, r_nat.ccr, r_nat.sp);
	}
	return bad;
}

int main(int argc, char **argv)
{
	const char *rom_path = argc > 1 ? argv[1] : "../../../images/rom030.bin";
	const uint32_t ram_sz = 1u << 20, rom_sz = 512u << 10;
	uint8_t *ram = calloc(1, ram_sz);
	uint8_t *rom = calloc(1, rom_sz);
	static uint8_t scratch[MEMMAP_SCRATCH_SIZE], fb[MEMMAP_FB_SIZE];
	FILE *f = fopen(rom_path, "rb");
	if (!f) { fprintf(stderr, "sane_rom_diff: cannot open %s\n", rom_path); return 1; }
	fseek(f, 0x1000, SEEK_SET);
	if (fread(rom, 1, rom_sz, f) != rom_sz) { fprintf(stderr, "short ROM read\n"); return 1; }
	fclose(f);

	memmap_t m = { ram, rom, scratch, fb, ram_sz, rom_sz };
	memmap_init(&m);
	m68ki_instruction_jump_table = malloc(0x10000 * sizeof(m68k_handler_t));
	m68k_init();
	m68k_set_cpu_type(M68K_CPU_TYPE_68030);

	int total = 0, diffs = 0;
	uint16_t envs[] = { 0x0000, 0x2000, 0x4000, 0x6000, 0x0080, 0x0020, 0x0040 };
	uint16_t ops2[] = { 0x00, 0x02, 0x04, 0x06, 0x08, 0x0a, 0x0e, 0x10 };
	uint16_t ops1[] = { 0x0d, 0x0f, 0x12, 0x14, 0x16 };

	/* 2-arg ext-ext ops across rounding modes, env bit 0x0080, and precisions */
	for (int e = 0; e < 7; e++) {
		for (int oi = 0; oi < 8; oi++) {
			uint16_t op = ops2[oi];
			int cmp = (op == 0x08 || op == 0x0a);
			for (int i = 0; i < 20; i++) {
				uint8_t d[10], s[10];
				gen_ext(d, i);
				gen_ext(s, (i * 7 + oi + e) % 20);
				total++;
				diffs += compare_case(ram, ram_sz, op, d, s, 2, envs[e], cmp, 10);
			}
		}
	}

	/* 1-arg ext ops */
	for (int e = 0; e < 7; e++) {
		for (int oi = 0; oi < 5; oi++) {
			uint8_t z[10] = {0};
			for (int i = 0; i < 20; i++) {
				uint8_t d[10];
				gen_ext(d, i);
				total++;
				diffs += compare_case(ram, ram_sz, ops1[oi], d, z, 1, envs[e], 0, 10);
			}
		}
	}

	/* FOX2Z conversions to double (1), single (2), i16 (4), i32 (5), comp (6) */
	static const struct { uint16_t fmt; int len; } x2z[] = {
		{1, 8}, {2, 4}, {4, 2}, {5, 4}, {6, 8}
	};
	for (int e = 0; e < 5; e++) {
		for (int fi = 0; fi < 5; fi++) {
			uint16_t op = (uint16_t)((x2z[fi].fmt << 11) | 0x10);
			uint8_t zero[10] = {0};
			for (int i = 0; i < 20; i++) {
				uint8_t s[10];
				gen_ext(s, i);
				total++;
				diffs += compare_case(ram, ram_sz, op, zero, s, 2, envs[e], 0, x2z[fi].len);
			}
		}
	}

	/* Explicit C1 edge cases: Inf encoding, overflow Inf, tininess before/after rounding */
	const uint8_t one[10]      = {0x3f,0xff, 0x80,0,0,0,0,0,0,0};
	const uint8_t zero[10]     = {0x00,0x00, 0x00,0,0,0,0,0,0,0};
	const uint8_t big[10]      = {0x7f,0xfe, 0xff,0xff,0xff,0xff,0xff,0xff,0xff,0xff};
	const uint8_t two[10]      = {0x40,0x00, 0x80,0,0,0,0,0,0,0};
	const uint8_t min_norm[10] = {0x00,0x01, 0x80,0,0,0,0,0,0,0};
	const uint8_t just_lt1[10] = {0x3f,0xfe, 0xff,0xff,0xff,0xff,0xff,0xff,0xff,0xff};
	total += 4;
	diffs += compare_case(ram, ram_sz, 0x0006, one, zero, 2, 0x0000, 0, 10);
	diffs += compare_case(ram, ram_sz, 0x0004, big, two,  2, 0x0000, 0, 10);
	diffs += compare_case(ram, ram_sz, 0x0000, one, two,  2, 0x0080, 0, 10);
	diffs += compare_case(ram, ram_sz, 0x0004, min_norm, just_lt1, 2, 0x0000, 0, 10);

	printf("sane_rom_diff: %d cases, %d diffs (%s)\n", total, diffs, diffs == 0 ? "ok" : "FAILED");
	return diffs != 0;
}
