/* Day of the Tentacle 1.0's sound mixer, natively (dott_mix.h).
 *
 * The 68k routine, at 0x7b10 in CODE 1:
 *  1. clears count/2 accumulator longs, each holding two 16-bit sums;
 *  2. for each active channel of a linked list, resamples its 8-bit data
 *     with a 16.16 step, looks each byte up in a volume table and adds the
 *     results pairwise to the accumulator, wrapping to a loop point or
 *     padding with 0x80 when the data ends;
 *  3. mixes the speech voice (the lower-priority of two, at double weight),
 *     handing over to the other voice when it ends;
 *  4. converts each sum through a table, after adding a bias of
 *     (14 - n) * 128 where n counts what was mixed, into the output.
 * The quirks are kept: after a channel wraps, its next read still uses the
 * unwrapped pointer, and a voice handover keeps the old voice's volume.
 *
 * Reads from Mac memory are bounds-checked; the channel and voice updates
 * are queued and written only once the whole mix is known to succeed, so a
 * failure leaves nothing changed but the accumulator and the output
 * buffer, which the 68k fallback clears and rewrites in full. */
#include <string.h>
#include "memmap.h"
#include "dott_mix.h"

enum { MAX_CHANNELS = 32, MAX_WRITES = 6 * MAX_CHANNELS + 16 };

typedef struct {
	const uint8_t *ram;
	uint32_t size;
	int bad;		/* a read went outside RAM */
	/* bit 31 of addr_len = 1 for 1-byte write, 0 for 4-byte write (RAM < 2 GB) */
	struct { uint32_t addr_len, value; } w[MAX_WRITES];
	int nw;
} mix_t;

static inline uint32_t rd8(mix_t *m, uint32_t a)
{
	if (a >= m->size) { m->bad = 1; return 0; }
	return m->ram[a];
}

static uint32_t rd32(mix_t *m, uint32_t a)
{
	if (a >= m->size || m->size - a < 4) { m->bad = 1; return 0; }
	const uint8_t *p = m->ram + a;
	return (uint32_t)p[0] << 24 | p[1] << 16 | p[2] << 8 | p[3];
}

static void later(mix_t *m, uint32_t addr, uint32_t value, int len)
{
	if (m->nw == MAX_WRITES || addr >= m->size || m->size - addr < (uint32_t)len) {
		m->bad = 1;
		return;
	}
	m->w[m->nw].addr_len = addr | (len == 1 ? 0x80000000u : 0u);
	m->w[m->nw].value = value;
	m->nw++;
}

/* The accumulator: big-endian longs in Mac RAM */
static inline void acc_add(uint8_t *p, uint32_t v)
{
	uint32_t x = (uint32_t)p[0] << 24 | p[1] << 16 | p[2] << 8 | p[3];
	x += v;
	p[0] = (uint8_t)(x >> 24); p[1] = (uint8_t)(x >> 16); p[2] = (uint8_t)(x >> 8); p[3] = (uint8_t)x;
}

/* bclr #0,7(ch) and bset #0,11(ch): the channel is done */
static void finish_flags(mix_t *m, uint32_t ch, uint8_t b7, uint8_t b11)
{
	later(m, ch + 7, b7 & ~1u, 1);
	later(m, ch + 11, b11 | 1u, 1);
}

/* One resampled byte through the volume table.  pos is the 68k's D7; the
 * read uses rp, its A3, which a loop wrap doesn't update. */
typedef struct {
	uint32_t pos, rp, frac, end;	/* frac is all of D3: only its low word moves */
	uint32_t step_frac, step_int;	/* the low and high words of the step */
	uint32_t vt;			/* volume table */
} cursor_t;

static inline uint32_t sample(mix_t *m, cursor_t *c)
{
	uint32_t s = rd8(m, c->rp);
	uint32_t f = (c->frac & 0xffff) + c->step_frac;
	c->frac = (c->frac & 0xffff0000u) | (f & 0xffff);
	c->pos += c->step_int + (f >> 16);
	c->rp = c->pos;
	return rd8(m, c->vt + s);
}

/* Step 2: one channel.  Returns 1 if it was mixed (it counts in n). */
static int mix_channel(mix_t *m, uint32_t ch, uint8_t *acc, uint32_t pairs, uint32_t volume)
{
	if (rd32(m, ch + 4) == 0)
		return 0;
	uint8_t b7 = (uint8_t)rd8(m, ch + 7), b11 = (uint8_t)rd8(m, ch + 11);
	int32_t vol = (int32_t)rd32(m, ch + 0x48);
	if (rd32(m, ch + 0x44)) {
		vol -= 12;
		if (vol < 0)
			vol = 0;
		later(m, ch + 0x48, (uint32_t)vol, 4);
	}
	if (vol == 0) {
		finish_flags(m, ch, b7, b11);
		return 0;
	}
	cursor_t c;
	c.vt = volume + (((uint32_t)vol >> 2) << 8);
	c.pos = c.rp = rd32(m, ch + 0x28);
	c.frac = rd32(m, ch + 0x2c);
	uint32_t step = rd32(m, ch + 0x30);
	c.step_frac = step & 0xffff;
	c.step_int = step >> 16;
	c.end = rd32(m, ch + 0x18);
	if (!c.end)
		c.end = rd32(m, ch + 0x14);
	const uint32_t loop = rd32(m, ch + 0x1c);
	if (m->bad)
		return 0;

	for (uint32_t i = 0; i < pairs; i++, acc += 4) {
		uint32_t v1 = sample(m, &c), v2;
		if ((int32_t)c.pos >= (int32_t)c.end) {
			if (!loop) {
				v2 = 0x80;
				goto ended;
			}
			c.pos = c.pos + loop - c.end;	/* rp stays unwrapped */
		}
		v2 = sample(m, &c);
		if ((int32_t)c.pos >= (int32_t)c.end) {
			if (!loop)
				goto ended;
			c.pos = c.pos + loop - c.end;
		}
		acc_add(acc, v1 << 16 | v2);
		continue;
ended:		/* the data ran out: this pair, then 0x80 padding, and done */
		acc_add(acc, v1 << 16 | v2);
		for (acc += 4, i++; i < pairs; i++, acc += 4)
			acc_add(acc, 0x00800080);
		finish_flags(m, ch, b7, b11);
		return 1;
	}
	later(m, ch + 0x28, c.pos, 4);
	later(m, ch + 0x2c, c.frac, 4);
	return 1;
}

/* Step 3's voice state: the two voices' priorities and flag bytes as
 * the mix changes them */
typedef struct {
	uint32_t base[2], prio[2];
	uint8_t b7[2], b11[2];
} voices_t;

static int lower_voice(const voices_t *v)
{
	return (int32_t)v->prio[0] < (int32_t)v->prio[1] ? 0 : 1;
}

/* The current voice ended: mark it done and pick up the other one, if
 * any.  Returns the new voice, or -1. */
static int next_voice(mix_t *m, voices_t *v, int cur, cursor_t *c, uint32_t *step)
{
	v->b7[cur] &= ~1u;
	v->prio[cur] = 0x7fffffff;
	v->b11[cur] |= 1u;
	if (v->prio[0] == v->prio[1])
		return -1;
	int nv = lower_voice(v);
	uint32_t vb = v->base[nv];
	uint32_t vstep = rd32(m, vb + 0x30);
	if (vstep == *step) {
		c->pos = c->pos - c->end + rd32(m, vb + 0x10);
	} else {
		c->pos = rd32(m, vb + 0x10);
		c->frac = 0;
		*step = vstep;
		c->step_frac = vstep & 0xffff;
	}
	c->rp = c->pos;
	c->step_int = *step >> 16;
	c->end = rd32(m, vb + 0x14);
	return nv;
}

/* Step 3.  Returns 2 if a voice was mixed, else 0. */
static int mix_voice(mix_t *m, uint32_t voices, uint8_t *acc, uint32_t pairs, uint32_t volume)
{
	voices_t v;
	for (int k = 0; k < 2; k++) {
		v.base[k] = voices + 0x78 * (uint32_t)k;
		v.prio[k] = rd32(m, v.base[k] + 0x64);
		v.b7[k] = (uint8_t)rd8(m, v.base[k] + 7);
		v.b11[k] = (uint8_t)rd8(m, v.base[k] + 11);
	}
	if (m->bad || v.prio[0] == v.prio[1])
		return 0;
	int cur = lower_voice(&v);
	uint32_t vb = v.base[cur];
	cursor_t c;
	c.vt = volume + ((rd32(m, vb + 0x48) >> 2) << 8);
	c.pos = c.rp = rd32(m, vb + 0x28);
	c.frac = rd32(m, vb + 0x2c);
	uint32_t step = rd32(m, vb + 0x30);
	c.step_frac = step & 0xffff;
	c.step_int = step >> 16;
	c.end = rd32(m, vb + 0x14);

	int done = 0;
	for (uint32_t i = 0; i < pairs && !done; i++, acc += 4) {
		uint32_t v1 = sample(m, &c), v2 = 0x80;
		if ((int32_t)c.pos >= (int32_t)c.end && (cur = next_voice(m, &v, cur, &c, &step)) < 0)
			done = 1;
		if (!done) {
			v2 = sample(m, &c);
			if ((int32_t)c.pos >= (int32_t)c.end && (cur = next_voice(m, &v, cur, &c, &step)) < 0)
				done = 1;
		}
		acc_add(acc, (v1 << 16 | v2) << 1);
		if (done)	/* no voice left: pad the rest, double weight */
			for (acc += 4, i++; i < pairs; i++, acc += 4)
				acc_add(acc, 0x01000100);
	}
	if (!done) {
		later(m, v.base[cur] + 0x28, c.pos, 4);
		later(m, v.base[cur] + 0x2c, c.frac, 4);
	}
	for (int k = 0; k < 2; k++) {
		later(m, v.base[k] + 0x64, v.prio[k], 4);
		later(m, v.base[k] + 7, v.b7[k], 1);
		later(m, v.base[k] + 11, v.b11[k], 1);
	}
	return 2;
}

int dott_mix(const dott_mix_args *a)
{
	static mix_t m;		/* the write queue is too big for core 1's stack */
	const uint32_t count = a->count;
	/* Its counters are words, and it works in whole output longs */
	if (count == 0 || count > 0xffff || (count & 3))
		return 0;
	m.ram = memmap.ram;
	m.size = memmap.ram_size;
	m.bad = 0;
	m.nw = 0;
	const uint32_t pairs = count >> 1;
	if (a->acc >= m.size || m.size - a->acc < 4 * pairs || a->out >= m.size ||
	    m.size - a->out < count || a->clip >= m.size)
		return 0;
	uint8_t *acc = memmap.ram + a->acc;
	memset(acc, 0, 4 * pairs);

	uint32_t n = 0, ch = a->chans;
	for (int k = 0; ch; k++) {
		if (k == MAX_CHANNELS)
			return 0;
		n += (uint32_t)mix_channel(&m, ch, acc, pairs, a->volume);
		ch = rd32(&m, ch);
		if (m.bad)
			return 0;
	}
	n += (uint32_t)mix_voice(&m, a->voices, acc, pairs, a->volume);
	if (m.bad)
		return 0;

	/* Step 4 reads the table with signed word offsets */
	uint8_t *out = memmap.ram + a->out;
	if (n == 0) {
		memset(out, 0x80, count);
	} else {
		const uint32_t bias16 = (uint16_t)((14 - n) << 7);
		const uint32_t bias = bias16 << 16 | bias16;
		for (uint32_t i = 0; i < pairs; i++) {
			const uint8_t *p = acc + 4 * i;
			uint32_t x = ((uint32_t)p[0] << 24 | p[1] << 16 | p[2] << 8 | p[3]) + bias;
			out[2 * i] = (uint8_t)rd8(&m, a->clip + (uint32_t)(int32_t)(int16_t)(x >> 16));
			out[2 * i + 1] = (uint8_t)rd8(&m, a->clip + (uint32_t)(int32_t)(int16_t)x);
		}
		if (m.bad)
			return 0;
	}

	for (int k = 0; k < m.nw; k++) {
		uint32_t al = m.w[k].addr_len;
		uint8_t *p = memmap.ram + (al & 0x7fffffffu);
		uint32_t v = m.w[k].value;
		if (al & 0x80000000u) {
			p[0] = (uint8_t)v;
		} else {
			p[0] = (uint8_t)(v >> 24); p[1] = (uint8_t)(v >> 16); p[2] = (uint8_t)(v >> 8); p[3] = (uint8_t)v;
		}
	}
	return 1;
}
