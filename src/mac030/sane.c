/* Native 68k Apple SANE (_FP68K, trap 0xA9EB) accelerator (sane.h).
 *
 * Implements the Apple Numerics Manual (2nd ed.) 68k SANE ABI using Musashi's
 * IEEE 80-bit softfloat engine:
 *   - 2-arg ops: sp+0 opword (u16), sp+2 dst (u32), sp+6 src (u32), pops 10 B
 *   - 1-arg ops: sp+0 opword (u16), sp+2 dst (u32), pops 6 B
 *   - FPState environment word at low-memory $0A4A (u16):
 *       bits 14..13 rounding mode (0=nearest, 1=+inf, 2=-inf, 3=zero)
 *       bits 12..8  accrued exceptions (inexact, div0, overflow, underflow, invalid)
 *       bits  6..5  rounding precision (0=ext, 1=double, 2=single)
 *       bits  4..0  halt enables (any non-zero -> fall back to ROM)
 */
#include <stdint.h>
#include <stddef.h>
#include <string.h>
#include "config.h"
#include "memmap.h"
#include "sane.h"

/* Basic types expected by Musashi's softfloat/mamesf.h */
typedef int8_t   sint8;
typedef uint8_t  uint8;
typedef int16_t  sint16;
typedef uint16_t uint16;
typedef int32_t  sint32;
typedef uint32_t uint32;
typedef int64_t  sint64;
typedef uint64_t uint64;
#include "softfloat/milieu.h"
#include "softfloat/softfloat.h"

enum {
	SANE_FPSTATE_ADDR = 0x0a4au,

	/* Opword low-5-bit opcodes */
	SANE_FOADD    = 0x00,
	SANE_FOSETENV = 0x01,
	SANE_FOSUB    = 0x02,
	SANE_FOGETENV = 0x03,
	SANE_FOMUL    = 0x04,
	SANE_FODIV    = 0x06,
	SANE_FOCMP    = 0x08,
	SANE_FOCPX    = 0x0a,
	SANE_FONEG    = 0x0d,
	SANE_FOZ2X    = 0x0e,
	SANE_FOABS    = 0x0f,
	SANE_FOX2Z    = 0x10,
	SANE_FOCPYSGN = 0x11,
	SANE_FOSQRT   = 0x12,
	SANE_FORTI    = 0x14,
	SANE_FOTTI    = 0x16,

	/* Format field ((op >> 11) & 7) */
	SANE_FMT_EXT  = 0,
	SANE_FMT_DBL  = 1,
	SANE_FMT_SGL  = 2,
	SANE_FMT_I16  = 4,
	SANE_FMT_I32  = 5,
	SANE_FMT_COMP = 6,
};

static inline uint16_t rd16(const uint8_t *p)
{
	return (uint16_t)((uint16_t)p[0] << 8 | p[1]);
}

static inline uint32_t rd32(const uint8_t *p)
{
	return (uint32_t)p[0] << 24 | (uint32_t)p[1] << 16 |
	       (uint32_t)p[2] << 8  | (uint32_t)p[3];
}

static inline uint64_t rd64(const uint8_t *p)
{
	return ((uint64_t)rd32(p) << 32) | rd32(p + 4);
}

static inline void wr16(uint8_t *p, uint16_t v)
{
	p[0] = (uint8_t)(v >> 8);
	p[1] = (uint8_t)v;
}

static inline void wr32(uint8_t *p, uint32_t v)
{
	p[0] = (uint8_t)(v >> 24);
	p[1] = (uint8_t)(v >> 16);
	p[2] = (uint8_t)(v >> 8);
	p[3] = (uint8_t)v;
}

static inline void wr64(uint8_t *p, uint64_t v)
{
	wr32(p, (uint32_t)(v >> 32));
	wr32(p + 4, (uint32_t)v);
}

static inline uint8_t *mac_rw(uint32_t addr, uint32_t len)
{
	if (__builtin_expect(addr < memmap.ram_size && len <= memmap.ram_size - addr, 1))
		return memmap.ram + addr;
	return NULL;
}

static inline const uint8_t *mac_ro(uint32_t addr, uint32_t len)
{
	if (__builtin_expect(addr < memmap.ram_size && len <= memmap.ram_size - addr, 1))
		return memmap.ram + addr;
	if (addr >= memmap.ram_size) {
		uint32_t off = addr - memmap.ram_size;
		if (off < memmap.rom_size && len <= memmap.rom_size - off)
			return memmap.rom + off;
	}
	return NULL;
}

static inline int is_x80_nan(floatx80 x)
{
	return (x.high & 0x7fffu) == 0x7fffu && (x.low << 1) != 0;
}

/* Load a non-NaN, normalized (or zero/subnormal/inf) 80-bit extended value */
static inline int load_ext(const uint8_t *p, floatx80 *out)
{
	uint16_t hi = rd16(p);
	uint64_t lo = rd64(p + 2);
	uint16_t exp = hi & 0x7fffu;
	if (__builtin_expect(exp == 0x7fffu, 0)) {
		if ((lo << 1) != 0)
			return 0; /* NaN -> ROM for exact SANE NaN payload */
		lo = 0x8000000000000000ULL;
	} else if (__builtin_expect((exp == 0 && lo != 0) || (exp != 0 && (lo >> 63) == 0), 0)) {
		/* 68k SANE extended subnormals use exponent -16383 (x87 softfloat uses -16382),
		 * and unnormals need SANE normalization -> fall back to ROM. */
		return 0;
	}
	out->high = hi;
	out->low = lo;
	return 1;
}

static inline void store_ext(uint8_t *p, floatx80 x)
{
	/* Apple 68k SANE encodes +/-Inf with integer bit 0 (7fff/ffff 0000...). */
	uint64_t lo = ((x.high & 0x7fffu) == 0x7fffu && (x.low << 1) == 0) ? 0ULL : x.low;
	wr16(p, x.high);
	wr64(p + 2, lo);
}

static inline uint32_t fmt_size(uint32_t fmt)
{
	switch (fmt) {
	case SANE_FMT_EXT:  return 10;
	case SANE_FMT_DBL:  return 8;
	case SANE_FMT_SGL:  return 4;
	case SANE_FMT_I16:  return 2;
	case SANE_FMT_I32:  return 4;
	case SANE_FMT_COMP: return 8;
	default:            return 0;
	}
}

static int load_fmt(uint32_t addr, uint32_t fmt, floatx80 *out)
{
	uint32_t sz = fmt_size(fmt);
	if (!sz)
		return 0;
	const uint8_t *p = mac_ro(addr, sz);
	if (!p)
		return 0;
	switch (fmt) {
	case SANE_FMT_EXT:
		return load_ext(p, out);
	case SANE_FMT_DBL: {
		uint64_t v = rd64(p);
		if (__builtin_expect((v & 0x7ff0000000000000ULL) == 0x7ff0000000000000ULL &&
				     (v & 0x000fffffffffffffULL) != 0, 0))
			return 0;
		*out = float64_to_floatx80(v);
		return 1;
	}
	case SANE_FMT_SGL: {
		uint32_t v = rd32(p);
		if (__builtin_expect((v & 0x7f800000u) == 0x7f800000u &&
				     (v & 0x007fffffu) != 0, 0))
			return 0;
		*out = float32_to_floatx80(v);
		return 1;
	}
	case SANE_FMT_I16:
		*out = int32_to_floatx80((int32_t)(int16_t)rd16(p));
		return 1;
	case SANE_FMT_I32:
		*out = int32_to_floatx80((int32_t)rd32(p));
		return 1;
	case SANE_FMT_COMP: {
		int64_t v = (int64_t)rd64(p);
		if (__builtin_expect(v == (-9223372036854775807LL - 1LL), 0))
			return 0; /* Comp NaN */
		*out = int64_to_floatx80(v);
		return 1;
	}
	default:
		return 0;
	}
}

static inline uint16_t sf_to_sane_flags(int8 f)
{
	uint16_t m = 0;
	if (f & float_flag_invalid)   m |= 0x0100u;
	if (f & float_flag_underflow) m |= 0x0200u;
	if (f & float_flag_overflow)  m |= 0x0400u;
	if (f & float_flag_divbyzero) m |= 0x0800u;
	if (f & float_flag_inexact)   m |= 0x1000u;
	return m;
}

/* Ordered comparison of two non-NaN floatx80 values -> SANE 68k CCR:
 *   Greater: 0x00, Equal: 0x04 (Z), Less: 0x19 (X|N|C) */
static inline int cmp_ordered_ccr(floatx80 a, floatx80 b)
{
	uint16_t ae = a.high & 0x7fffu, be = b.high & 0x7fffu;
	if (ae == 0 && a.low == 0 && be == 0 && b.low == 0)
		return 0x04;
	int sa = a.high >> 15, sb = b.high >> 15;
	if (sa != sb)
		return sa ? 0x19 : 0x00;
	if (ae == be && a.low == b.low)
		return 0x04;
	int mag_lt = (ae < be) || (ae == be && a.low < b.low);
	return (mag_lt ^ sa) ? 0x19 : 0x00;
}

int mac030_sane_fp68k(uint32_t sp, uint32_t *new_sp, int *ccr_out)
{
	if (__builtin_expect(memmap.ram_size < 0x1000u || sp > memmap.ram_size - 10u, 0))
		return 0;

	const uint8_t *stk = memmap.ram + sp;
	uint16_t op = rd16(stk);
	/* Reject any unknown / non-standard opword bits (e.g. 96-bit ext flag) */
	if (__builtin_expect((op & 0xc7e0u) != 0, 0))
		return 0;

	uint32_t code = op & 0x001fu;
	uint32_t fmt = (op >> 11) & 7u;
	uint16_t env = rd16(memmap.ram + SANE_FPSTATE_ADDR);

	/* Any halt-on-exception enabled -> let ROM SANE handle halt vectors */
	if (__builtin_expect((env & 0x001fu) != 0, 0))
		return 0;

	/* Fast sign/env ops that don't depend on rounding or exceptions */
	switch (code) {
	case SANE_FONEG: {
		if (fmt != SANE_FMT_EXT)
			return 0;
		uint8_t *d = mac_rw(rd32(stk + 2), 10);
		if (!d)
			return 0;
		d[0] ^= 0x80u;
		*new_sp = sp + 6u;
		*ccr_out = -1;
		return 1;
	}
	case SANE_FOABS: {
		if (fmt != SANE_FMT_EXT)
			return 0;
		uint8_t *d = mac_rw(rd32(stk + 2), 10);
		if (!d)
			return 0;
		d[0] &= 0x7fu;
		*new_sp = sp + 6u;
		*ccr_out = -1;
		return 1;
	}
	case SANE_FOCPYSGN: {
		if (fmt != SANE_FMT_EXT)
			return 0;
		/* SANE FCopySign copies sign of arg at sp+2 onto arg at sp+6 */
		const uint8_t *a = mac_ro(rd32(stk + 2), 10);
		uint8_t *b = mac_rw(rd32(stk + 6), 10);
		if (!a || !b)
			return 0;
		b[0] = (uint8_t)((b[0] & 0x7fu) | (a[0] & 0x80u));
		*new_sp = sp + 10u;
		*ccr_out = -1;
		return 1;
	}
	case SANE_FOGETENV: {
		if (fmt != 0)
			return 0;
		uint8_t *d = mac_rw(rd32(stk + 2), 2);
		if (!d)
			return 0;
		wr16(d, env);
		*new_sp = sp + 6u;
		*ccr_out = -1;
		return 1;
	}
	case SANE_FOSETENV: {
		if (fmt != 0)
			return 0;
		const uint8_t *d = mac_ro(rd32(stk + 2), 2);
		if (!d)
			return 0;
		wr16(memmap.ram + SANE_FPSTATE_ADDR, rd16(d));
		*new_sp = sp + 6u;
		*ccr_out = -1;
		return 1;
	}
	default:
		break;
	}

	/* Configure softfloat rounding mode from FPState.  Apple SANE Single/Double
	 * rounding precision (env & 0x0060) also restricts exponent range, which
	 * SoftFloat's floatx80_rounding_precision does not -> fall back to ROM. */
	if (__builtin_expect((env & 0x0060u) != 0, 0))
		return 0;
	static const int8 rmode_lut[4] = {
		float_round_nearest_even,
		float_round_up,
		float_round_down,
		float_round_to_zero,
	};
	int8 rmode = rmode_lut[(env >> 13) & 3u];
	uint16_t env_base = env & (uint16_t)~0x0080u;	/* clear stale RoundUp bit */

	/* Convert to extended (dst = ext, src = fmt): exact in extended precision */
	if (code == SANE_FOZ2X) {
		uint8_t *dst = mac_rw(rd32(stk + 2), 10);
		floatx80 x;
		if (!dst || !load_fmt(rd32(stk + 6), fmt, &x))
			return 0;
		store_ext(dst, x);
		if (env != env_base)
			wr16(memmap.ram + SANE_FPSTATE_ADDR, env_base);
		*new_sp = sp + 10u;
		*ccr_out = -1;
		return 1;
	}

	/* Compare dst (ext) vs src (fmt) -> CCR */
	if (code == SANE_FOCMP || code == SANE_FOCPX) {
		const uint8_t *dp = mac_ro(rd32(stk + 2), 10);
		floatx80 a, b;
		if (!dp || !load_ext(dp, &a) || !load_fmt(rd32(stk + 6), fmt, &b))
			return 0;
		*new_sp = sp + 10u;
		*ccr_out = cmp_ordered_ccr(a, b);
		return 1;
	}

	/* Convert from extended (src = ext at sp+6) to dst (fmt at sp+2) */
	if (code == SANE_FOX2Z) {
		uint32_t dsz = fmt_size(fmt);
		if (!dsz)
			return 0;
		uint8_t *dst = mac_rw(rd32(stk + 2), dsz);
		const uint8_t *sp_ext = mac_ro(rd32(stk + 6), 10);
		floatx80 x;
		if (!dst || !sp_ext || !load_ext(sp_ext, &x))
			return 0;

		int8 prev_rmode = float_rounding_mode;
		int8 prev_rprec = floatx80_rounding_precision;
		float_rounding_mode = rmode;
		floatx80_rounding_precision = 80;
		float_exception_flags = 0;

		uint16_t sflags = 0;
		switch (fmt) {
		case SANE_FMT_EXT:
			store_ext(dst, x);
			break;
		case SANE_FMT_DBL: {
			float64 v = floatx80_to_float64(x);
			if (__builtin_expect(float_exception_flags & float_flag_underflow, 0)) {
				float_rounding_mode = prev_rmode;
				floatx80_rounding_precision = prev_rprec;
				return 0;
			}
			wr64(dst, v);
			sflags = sf_to_sane_flags(float_exception_flags);
			break;
		}
		case SANE_FMT_SGL: {
			float32 v = floatx80_to_float32(x);
			if (__builtin_expect(float_exception_flags & float_flag_underflow, 0)) {
				float_rounding_mode = prev_rmode;
				floatx80_rounding_precision = prev_rprec;
				return 0;
			}
			wr32(dst, v);
			sflags = sf_to_sane_flags(float_exception_flags);
			break;
		}
		case SANE_FMT_I16: {
			int32_t v = floatx80_to_int32(x);
			if ((float_exception_flags & float_flag_invalid) || v < -32768 || v > 32767) {
				wr16(dst, 0x8000u);
				sflags = 0x0100u; /* Invalid only */
			} else {
				wr16(dst, (uint16_t)(int16_t)v);
				sflags = sf_to_sane_flags(float_exception_flags);
			}
			break;
		}
		case SANE_FMT_I32: {
			int32_t v = floatx80_to_int32(x);
			if (float_exception_flags & float_flag_invalid) {
				wr32(dst, 0x80000000u);
				sflags = 0x0100u;
			} else {
				wr32(dst, (uint32_t)v);
				sflags = sf_to_sane_flags(float_exception_flags);
			}
			break;
		}
		case SANE_FMT_COMP: {
			int64_t v = floatx80_to_int64(x);
			if ((float_exception_flags & float_flag_invalid) ||
			    v == (-9223372036854775807LL - 1LL)) {
				wr64(dst, 0x8000000000000000ULL);
				sflags = 0x0100u;
			} else {
				wr64(dst, (uint64_t)v);
				sflags = sf_to_sane_flags(float_exception_flags);
			}
			break;
		}
		default:
			float_rounding_mode = prev_rmode;
			floatx80_rounding_precision = prev_rprec;
			return 0;
		}
		float_rounding_mode = prev_rmode;
		floatx80_rounding_precision = prev_rprec;
		if (sflags || env != env_base)
			wr16(memmap.ram + SANE_FPSTATE_ADDR, env_base | sflags);
		*new_sp = sp + 10u;
		*ccr_out = -1;
		return 1;
	}

	/* 2-arg arithmetic: dst (ext) op= src (fmt) */
	if (code == SANE_FOADD || code == SANE_FOSUB ||
	    code == SANE_FOMUL || code == SANE_FODIV) {
		uint8_t *dst = mac_rw(rd32(stk + 2), 10);
		floatx80 a, b, res;
		if (!dst || !load_ext(dst, &a) || !load_fmt(rd32(stk + 6), fmt, &b))
			return 0;

		int8 prev_rmode = float_rounding_mode;
		int8 prev_rprec = floatx80_rounding_precision;
		float_rounding_mode = rmode;
		floatx80_rounding_precision = 80;
		float_exception_flags = 0;

		switch (code) {
		case SANE_FOADD: res = floatx80_add(a, b); break;
		case SANE_FOSUB: res = floatx80_sub(a, b); break;
		case SANE_FOMUL: res = floatx80_mul(a, b); break;
		default:         res = floatx80_div(a, b); break;
		}
		float_rounding_mode = prev_rmode;
		floatx80_rounding_precision = prev_rprec;
		/* Invalid op (NaN), underflow/tininess, or extended subnormal result -> ROM */
		if (__builtin_expect((float_exception_flags & (float_flag_invalid | float_flag_underflow)) ||
				     is_x80_nan(res) ||
				     ((res.high & 0x7fffu) == 0 && res.low != 0), 0))
			return 0;

		store_ext(dst, res);
		uint16_t sflags = sf_to_sane_flags(float_exception_flags);
		if (sflags || env != env_base)
			wr16(memmap.ram + SANE_FPSTATE_ADDR, env_base | sflags);
		*new_sp = sp + 10u;
		*ccr_out = -1;
		return 1;
	}

	/* 1-arg arithmetic on extended dst */
	if (code == SANE_FOSQRT || code == SANE_FORTI || code == SANE_FOTTI) {
		if (fmt != SANE_FMT_EXT)
			return 0;
		uint8_t *dst = mac_rw(rd32(stk + 2), 10);
		floatx80 a, res;
		if (!dst || !load_ext(dst, &a))
			return 0;

		int8 prev_rmode = float_rounding_mode;
		int8 prev_rprec = floatx80_rounding_precision;
		float_rounding_mode = (code == SANE_FOTTI) ? float_round_to_zero : rmode;
		floatx80_rounding_precision = 80;
		float_exception_flags = 0;

		if (code == SANE_FOSQRT)
			res = floatx80_sqrt(a);
		else
			res = floatx80_round_to_int(a);
		float_rounding_mode = prev_rmode;
		floatx80_rounding_precision = prev_rprec;

		/* Invalid op (NaN), underflow/tininess, or extended subnormal result -> ROM */
		if (__builtin_expect((float_exception_flags & (float_flag_invalid | float_flag_underflow)) ||
				     is_x80_nan(res) ||
				     ((res.high & 0x7fffu) == 0 && res.low != 0), 0))
			return 0;

		store_ext(dst, res);
		uint16_t sflags = sf_to_sane_flags(float_exception_flags);
		if (sflags || env != env_base)
			wr16(memmap.ram + SANE_FPSTATE_ADDR, env_base | sflags);
		*new_sp = sp + 6u;
		*ccr_out = -1;
		return 1;
	}

	return 0;
}
