/* Day of the Tentacle's sound mixer (CODE 1 offset 0x7b10) done natively:
 * the result must match the 68k routine, modelled here register by
 * register and label by label (the addresses are the routine's, loaded at
 * 0x39bcd0), and calls it doesn't handle must be left to the 68k code. */
#include <stdlib.h>
#include <string.h>
#include "memmap.h"
#include "dott_mix.h"
#include "check.h"

static uint8_t *ram;
enum { RAM_SIZE = 8u << 20, LOW = 1u << 20 };

static uint32_t rb(uint32_t a) { return ram[a]; }
static uint32_t rl(uint32_t a) { return (uint32_t)ram[a] << 24 | ram[a + 1] << 16 | ram[a + 2] << 8 | ram[a + 3]; }
static void wb(uint32_t a, uint32_t v) { ram[a] = (uint8_t)v; }
static void wl(uint32_t a, uint32_t v) { ram[a] = v >> 24; ram[a + 1] = v >> 16; ram[a + 2] = v >> 8; ram[a + 3] = (uint8_t)v; }

/* 68k register pieces */
static uint32_t W(uint32_t r) { return r & 0xffff; }
static void setw(uint32_t *r, uint32_t v) { *r = (*r & 0xffff0000u) | (v & 0xffff); }
static void setb(uint32_t *r, uint32_t v) { *r = (*r & 0xffffff00u) | (v & 0xff); }
static uint32_t swp(uint32_t v) { return v << 16 | v >> 16; }
static int dbra(uint32_t *r) { setw(r, W(*r) - 1); return W(*r) != 0xffff; }
static uint32_t ix(uint32_t base, uint32_t d) { return base + (uint32_t)(int32_t)(int16_t)W(d); }

static uint32_t D0, D1, D2, D3, D4, D5, D6, D7, A0, A1, A2, A3, A4;
static int X;
static void addw_D4_D3(void) { uint32_t s = W(D3) + W(D4); X = s > 0xffff; setw(&D3, s); }

/* 39be72: the current voice ended.  Returns 1 for "no voice left" (the
 * routine pops the return address and pads). */
static int voice_sub(const dott_mix_args *a)
{
	wb(A4 + 7, rb(A4 + 7) & ~1u);
	wl(A4 + 0x64, 0x7fffffff);
	wb(A4 + 0xb, rb(A4 + 0xb) | 1);
	A4 = a->voices; A1 = A4 + 0x78;
	D1 = rl(A4 + 0x64); D2 = rl(A1 + 0x64);
	if (D1 == D2) return 1;
	if (!((int32_t)D1 < (int32_t)D2)) A4 = A1;
	if (rl(A4 + 0x30) == D4) {
		D7 -= D6; D7 += rl(A4 + 0x10);
	} else {
		D7 = rl(A4 + 0x10); D3 = 0; D4 = rl(A4 + 0x30);
	}
	A3 = D7; D2 = D4 >> 16; D6 = rl(A4 + 0x14);
	return 0;
}

static void model(const dott_mix_args *a)
{
	D5 = a->count; setw(&D5, W(D5) >> 1); A2 = a->acc; setw(&D5, W(D5) - 1);
clr:	wl(A2, 0); A2 += 4; if (dbra(&D5)) goto clr;
	D0 = a->chans; if (!D0) goto voices;
chan:	setw(&D5, a->count); A4 = D0; setw(&D5, W(D5) >> 1); A2 = a->acc; setw(&D5, W(D5) - 1);
	if (rl(A4 + 4) == 0) goto next;
	D0 = rl(A4 + 0x48);
	if (rl(A4 + 0x44) != 0) { D2 = 12; D0 -= D2; if ((int32_t)D0 < 0) D0 = 0; wl(A4 + 0x48, D0); }
	if (D0 == 0) { wb(A4 + 7, rb(A4 + 7) & ~1u); wb(A4 + 0xb, rb(A4 + 0xb) | 1); goto next; }
	D0 >>= 2; D0 <<= 8; A0 = a->volume + D0;
	D7 = rl(A4 + 0x28); A3 = D7; D3 = rl(A4 + 0x2c); D4 = rl(A4 + 0x30);
	D2 = D4; setw(&D2, 0); D2 = swp(D2);
	D6 = rl(A4 + 0x18); if (!D6) D6 = rl(A4 + 0x14);
	D0 = 0;
L1:	setb(&D0, rb(A3)); addw_D4_D3(); setb(&D0, rb(ix(A0, D0))); D7 += D2 + X;
	D0 = swp(D0); A3 = D7;
	if ((int32_t)D7 >= (int32_t)D6) goto wrapA;
L2:	addw_D4_D3(); setb(&D0, rb(A3)); D7 += D2 + X; setb(&D0, rb(ix(A0, D0))); A3 = D7;
	if ((int32_t)D7 >= (int32_t)D6) goto wrapB;
L3:	wl(A2, rl(A2) + D0); A2 += 4;
	if (dbra(&D5)) goto L1;
	wl(A4 + 0x28, D7); wl(A4 + 0x2c, D3); goto count1;
wrapA:	setw(&D0, 0x80); D1 = rl(A4 + 0x1c); if (!D1) goto finish; D7 += D1; D7 -= D6; goto L2;
wrapB:	D1 = rl(A4 + 0x1c); if (!D1) goto finish; D7 += D1; D7 -= D6; goto L3;
finish:	wl(A2, rl(A2) + D0); A2 += 4; D0 = 0x00800080;
	while (dbra(&D5)) { wl(A2, rl(A2) + D0); A2 += 4; }
	wb(A4 + 7, rb(A4 + 7) & ~1u); wb(A4 + 0xb, rb(A4 + 0xb) | 1);
count1:	D5 = swp(D5); D5 += 1; D5 = swp(D5);
next:	D0 = rl(A4); if (D0) goto chan;

voices:	setw(&D5, a->count); A2 = a->acc; setw(&D5, W(D5) >> 1); setw(&D5, W(D5) - 1);
	A4 = a->voices; A1 = A4 + 0x78; D1 = rl(A4 + 0x64); D2 = rl(A1 + 0x64);
	if (D1 == D2) goto final;
	if (!((int32_t)D1 < (int32_t)D2)) A4 = A1;
	D0 = rl(A4 + 0x48); D0 >>= 2; D0 <<= 8; A0 = a->volume + D0;
	D7 = rl(A4 + 0x28); A3 = D7; D3 = rl(A4 + 0x2c); D4 = rl(A4 + 0x30);
	D2 = D4; setw(&D2, 0); D2 = swp(D2); D6 = rl(A4 + 0x14);
V1:	D0 = 0; addw_D4_D3(); setb(&D0, rb(A3)); D7 += D2 + X; setb(&D0, rb(ix(A0, D0))); A3 = D7;
	D0 = swp(D0);
	if ((int32_t)D7 >= (int32_t)D6) { setw(&D0, 0x80); if (voice_sub(a)) goto vend; goto V2; }
V2:	addw_D4_D3(); setb(&D0, rb(A3)); D7 += D2 + X; setb(&D0, rb(ix(A0, D0))); A3 = D7;
	if ((int32_t)D7 >= (int32_t)D6) { if (voice_sub(a)) goto vend; goto V3; }
V3:	D0 <<= 1; wl(A2, rl(A2) + D0); A2 += 4;
	if (dbra(&D5)) goto V1;
	wl(A4 + 0x28, D7); wl(A4 + 0x2c, D3); goto count2;
vend:	D0 <<= 1; wl(A2, rl(A2) + D0); A2 += 4; D0 = 0x01000100;
	while (dbra(&D5)) { wl(A2, rl(A2) + D0); A2 += 4; }
count2:	D5 = swp(D5); D5 += 2; D5 = swp(D5);

final:	A2 = a->out; setw(&D5, a->count); setw(&D5, W(D5) >> 2); setw(&D5, W(D5) - 1);
	D0 = swp(D5);
	if (W(D0) == 0) {
		D0 = 0x80808080;
		do { wl(A2, D0); A2 += 4; } while (dbra(&D5));
		return;
	}
	A0 = a->acc; A1 = a->clip;
	setw(&D0, -W(D0)); setw(&D0, W(D0) + 14); setw(&D0, W(D0) << 7);
	setw(&D1, W(D0)); D1 = swp(D1); setw(&D1, W(D0));
	do {
		D0 = rl(A0); A0 += 4; D0 += D1; D0 = swp(D0);
		setb(&D2, rb(ix(A1, D0))); D2 <<= 8; D0 = swp(D0);
		setb(&D2, rb(ix(A1, D0))); D2 <<= 8;
		D0 = rl(A0); A0 += 4; D0 += D1; D0 = swp(D0);
		setb(&D2, rb(ix(A1, D0))); D2 <<= 8; D0 = swp(D0);
		setb(&D2, rb(ix(A1, D0)));
		wl(A2, D2); A2 += 4;
	} while (dbra(&D5));
}

/* ---- scenarios ---- */
enum {
	ACC = 0x10000, OUT = 0x20000, VOL = 0x30000, CLIP = 0x48000, VOICES = 0x60000,
	CHANS = 0x61000, DATA = 0x80000,
};

static uint32_t rnd_state = 1;
static uint32_t rnd(void) { rnd_state = rnd_state * 1103515245u + 12345u; return rnd_state >> 8; }

/* A channel or voice struct: data at DATA + off, len bytes long */
static void stream(uint32_t s, uint32_t off, uint32_t len, uint32_t pos, uint32_t step,
		   uint32_t loop, int use_alt_end, uint32_t vol, int fading)
{
	memset(ram + s, 0, 0x78);
	wl(s + 4, 1 | (rnd() & 0xff00));		/* active, with other bits */
	wl(s + 8, rnd() & 0xfe);			/* done flag clear */
	wl(s + 0x10, DATA + off);			/* start */
	wl(s + 0x14, use_alt_end ? DATA + off + len + 999 : DATA + off + len);
	wl(s + 0x18, use_alt_end ? DATA + off + len : 0);
	wl(s + 0x1c, loop ? DATA + off + loop : 0);
	wl(s + 0x28, DATA + off + pos);
	wl(s + 0x2c, rnd() & 0xffffu ? (rnd() << 16) | (rnd() & 0xffff) : 0);
	wl(s + 0x30, step);
	wl(s + 0x44, (uint32_t)fading);
	wl(s + 0x48, vol);
	wl(s + 0x64, 0x7fffffff);
}

static int same_after(const dott_mix_args *a, int want_native)
{
	static uint8_t before[LOW], ref[LOW];
	memcpy(before, ram, LOW);
	int native = dott_mix(a);
	if (native != want_native) return 0;
	if (!native) {	/* only the scratch the 68k rewrites may differ */
		memcpy(ram + ACC, before + ACC, 0x10000);
		memcpy(ram + OUT, before + OUT, 0x10000);
		return !memcmp(ram, before, LOW);
	}
	memcpy(ref, ram, LOW);
	memcpy(ram, before, LOW);
	model(a);
	int same = !memcmp(ram, ref, LOW);
	if (!same)
		for (uint32_t i = 0; i < LOW; i++)
			if (ram[i] != ref[i]) { printf("  first difference at %06x: model %02x native %02x\n", i, ram[i], ref[i]); break; }
	return same;
}

static const uint32_t steps[] = { 0x8000, 0x10000, 0x12345, 0x18000, 0x20000, 0x2f000 };

int main(void)
{
	ram = calloc(1, RAM_SIZE);
	uint8_t *rom = calloc(1, 512u << 10), *scratch = calloc(1, MEMMAP_SCRATCH_SIZE), *fb = calloc(1, MEMMAP_FB_SIZE);
	memmap_t m = { ram, rom, scratch, fb, RAM_SIZE, 512u << 10 };
	memmap_init(&m);
	for (uint32_t i = VOL; i < VOL + 0x10000; i++) ram[i] = (uint8_t)rnd();	/* 64 volume tables */
	for (uint32_t i = CLIP - 0x8000; i < CLIP + 0x8000; i++) ram[i] = (uint8_t)rnd();
	for (uint32_t i = DATA; i < DATA + 0x40000; i++) ram[i] = (uint8_t)rnd();
	dott_mix_args a = { OUT, 1024, 0, ACC, VOL, VOICES, CLIP };

	/* Nothing playing: silence */
	stream(VOICES, 0, 100, 0, 0x10000, 0, 0, 200, 0);
	stream(VOICES + 0x78, 0, 100, 0, 0x10000, 0, 0, 200, 0);
	CHECK(same_after(&a, 1));

	/* Random channel lists and voices: wraps on either sample of a pair,
	 * loops, ends, fades to zero, inactive and silent channels, voice
	 * handovers with the same and a different step, and none left */
	int bad = 0, runs = 0;
	for (int t = 0; t < 3000; t++) {
		int nch = (int)(rnd() % 7);
		uint32_t prev = 0;
		a.chans = 0;
		for (int k = nch - 1; k >= 0; k--) {
			uint32_t s = CHANS + 0x80 * (uint32_t)k, len = 50 + rnd() % 3000;
			stream(s, (rnd() % 0x30000) & ~0u, len, rnd() % len, steps[rnd() % 6],
			       rnd() % 3 ? rnd() % len : 0, (int)(rnd() & 1),
			       rnd() % 5 ? rnd() % 256 : rnd() % 13, (int)(rnd() % 4 == 0));
			if (rnd() % 8 == 0) wl(s + 4, 0);		/* inactive */
			wl(s, prev); prev = s;
			a.chans = s;
		}
		for (int v = 0; v < 2; v++) {
			uint32_t s = VOICES + 0x78 * (uint32_t)v, len = 20 + rnd() % 2500;
			stream(s, rnd() % 0x30000, len, rnd() % len, rnd() & 1 ? 0x8000 : steps[rnd() % 6], 0, 0, rnd() % 256, 0);
			wl(s + 0x64, rnd() % 3 ? rnd() % 1000 : 0x7fffffff);
		}
		if (rnd() % 4 == 0) wl(VOICES + 0x78 + 0x30, rl(VOICES + 0x30));	/* same step */
		a.count = (uint32_t)(4 << (rnd() % 10));
		runs++;
		bad += !same_after(&a, 1);
	}
	CHECK(bad == 0);
	if (bad) printf("  %d of %d random mixes differ\n", bad, runs);

	/* More than 14 sources: a negative bias */
	a.count = 256;
	uint32_t prev = 0;
	for (int k = 0; k < 20; k++) {
		uint32_t s = CHANS + 0x80 * (uint32_t)k;
		stream(s, 0x100 * (uint32_t)k, 4000, 0, 0x10000, 0, 0, 255, 0);
		wl(s, prev); prev = s;
	}
	a.chans = prev;
	CHECK(same_after(&a, 1));

	/* Left to the 68k code */
	a.count = 6;
	CHECK(same_after(&a, 0));		/* not whole output longs */
	a.count = 0x10004;
	CHECK(same_after(&a, 0));		/* past its word counters */
	a.count = 0;
	CHECK(same_after(&a, 0));
	a.count = 256;
	stream(CHANS, 0, 100, 0, 0x10000, 0, 0, 100, 0);
	wl(CHANS + 0x28, RAM_SIZE - 10);	/* data runs off RAM */
	wl(CHANS + 0x14, RAM_SIZE + 100);
	wl(CHANS, 0);
	a.chans = CHANS;
	CHECK(same_after(&a, 0));
	wl(CHANS, CHANS);			/* a list that never ends */
	stream(CHANS, 0, 100, 0, 0x10000, 0, 0, 100, 0);
	wl(CHANS, CHANS);
	CHECK(same_after(&a, 0));
	a.chans = RAM_SIZE + 64;		/* a channel outside RAM */
	CHECK(same_after(&a, 0));
	return CHECK_DONE("dott_mix_test");
}
