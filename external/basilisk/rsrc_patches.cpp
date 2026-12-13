/*
 *  rsrc_patches.cpp - Resource patches
 *
 *  Basilisk II (C) 1997-2008 Christian Bauer
 *
 *  This program is free software; you can redistribute it and/or modify
 *  it under the terms of the GNU General Public License as published by
 *  the Free Software Foundation; either version 2 of the License, or
 *  (at your option) any later version.
 *
 *  This program is distributed in the hope that it will be useful,
 *  but WITHOUT ANY WARRANTY; without even the implied warranty of
 *  MERCHANTABILITY or FITNESS FOR A PARTICULAR PURPOSE.  See the
 *  GNU General Public License for more details.
 *
 *  You should have received a copy of the GNU General Public License
 *  along with this program; if not, write to the Free Software
 *  Foundation, Inc., 59 Temple Place, Suite 330, Boston, MA  02111-1307  USA
 */

#include <string.h>
#include <stdio.h>

#include "sysdeps.h"
#include "cpu_emulation.h"
#include "macos_util.h"
#include "main.h"
#include "prefs.h"
#include "emul_op.h"
#include "audio.h"
#include "audio_defs.h"
#include "rsrc_patches.h"
#include "dott_blit.h"
#include "dott_mix.h"
#include "wc2_blit.h"

#if ENABLE_MON
#include "mon.h"
#endif

#define DEBUG 0
#include "debug.h"


/*
 *  Search resource for byte string, return offset (or 0)
 */

static uint32 find_rsrc_data(const uint8 *rsrc, uint32 max, const uint8 *search, uint32 search_len, uint32 ofs = 0)
{
	if (max < search_len)
		return 0;
	while (ofs <= max - search_len) {
		if (!memcmp(rsrc + ofs, search, search_len))
			return ofs;
		ofs++;
	}
	return 0;
}


/*
 *  Install SynchIdleTime() patch
 */

static void patch_idle_time(uint8 *p, uint32 size, int n = 1)
{
	if (!PrefsFindBool("idlewait"))
		return;

	static const uint8 dat[] = {0x70, 0x03, 0xa0, 0x9f};
	uint32 base = find_rsrc_data(p, size, dat, sizeof(dat));
	if (base >= 0x80) {
		uint8 *pbase = p + base - 0x80;
		static const uint8 dat2[] = {0x20, 0x78, 0x02, 0xb6, 0x41, 0xe8, 0x00, 0x80};
		base = find_rsrc_data(pbase, 0x80, dat2, sizeof(dat2));
		if (base) {
			uint16 *p16 = (uint16 *)(pbase + base);
			*p16++ = htons(M68K_EMUL_OP_IDLE_TIME);
			*p16 = htons(M68K_NOP);
			FlushCodeCache(pbase + base, 4);
			D(bug("  patch %d applied\n", n));
		}
	}
}



/*
 *  Day of the Tentacle 1.0 draws the game view with its own copy routines
 *  (CODE 1, 257,324 bytes, offsets 0x1c06-0x2e66) rather than QuickDraw,
 *  its sprites into the view with a masked copy (offset 0xea3e), and mixes
 *  its sound with its own mixer (offset 0x7b10).
 *  Each routine starts with a link a6; we replace that with an EMUL_OP
 *  plus a nop, and the EMUL_OP does the link.  The op counts
 *  calls and pixels per routine (DottReport).  Two run natively
 *  (dott_blit.c, dott_mix.c) and return straight to the caller: the 2x
 *  doubling copy at 0x1e02, the one the game uses in its default video
 *  mode, the masked copy and the mixer.
 */
static const struct { uint16 offset; int16 link; } dott_entry[] = {
	{0x1c06, 0}, {0x1c66, 0}, {0x1d34, 0}, {0x1e02, 0}, {0x1f48, 0}, {0x203e, 0},
	{0x210e, 0}, {0x21de, 0}, {0x232c, 0}, {0x2422, 0}, {0x254e, 0}, {0x257a, 0},
	{0x27a2, 0}, {0x28c2, 0}, {0x298e, 0}, {0x2a78, 0}, {0x2b90, 0},
	{0xea3e, -14},		// mac030: the masked copy
	{0x7b10, 0},		// mac030: the mixer
};
enum { DOTT_N = sizeof(dott_entry) / sizeof(dott_entry[0]), DOTT_MASKED = 17, DOTT_MIX = 18 };
static_assert(DOTT_N == M68K_EMUL_OP_DOTT_COUNT, "one opcode per routine");
static uint32 dott_calls[DOTT_N], dott_pixels[DOTT_N], dott_native;

static uint32 fnv1a(const uint8 *p, uint32 from, uint32 to)
{
	uint32 h = 0x811c9dc5;
	for (uint32 i = from; i < to; i++)
		h = (h ^ p[i]) * 0x01000193;
	return h;
}

static void patch_dott(uint8 *p, uint32 size)
{
	if (size < 257324 || size > 257324 + 16)	// CheckLoad's size is the heap block's
		return;
	// The mixer's hash is of the bytes as loaded, before the game relocates
	// its lea xxx.l operands
	if (fnv1a(p, 0x1c06, 0x2e68) != 0xb1cd17f0 || fnv1a(p, 0xea3e, 0xeba2) != 0xc46a0ac6 ||
	    fnv1a(p, 0x7b10, 0x7b10 + DOTT_MIX_LENGTH) != 0x63b163a3)
		return;
	for (int i = 0; i < DOTT_N; i++) {
		uint16 *p16 = (uint16 *)(p + dott_entry[i].offset);
		p16[0] = htons(M68K_EMUL_OP_DOTT_BLIT + i);
		p16[1] = htons(M68K_NOP);
		FlushCodeCache(p16, 4);
	}
	fprintf(stderr, "dott: patched %d routines in CODE 1\n", DOTT_N);
}

/* The mixer's absolute address operand at OFF, if the lea before it is
 * the expected one (OPCODE), else 0 */
static uint32 mix_operand(uint32 routine, uint32 off, uint16 opcode)
{
	return ReadMacInt16(routine + off - 2) == opcode ? ReadMacInt32(routine + off) : 0;
}

bool DottBlitOp(M68kRegisters *r, int i, uint32 pc)
{
	uint32 sp = r->a[7];
	dott_calls[i]++;
	if (i == DOTT_MIX) {
		dott_mix_args a;
		a.out = ReadMacInt32(sp + 4);
		a.count = ReadMacInt32(sp + 8);
		a.chans = ReadMacInt32(sp + 12);
		a.acc = mix_operand(pc, DOTT_MIX_OPERAND_ACC, 0x45f9);		// lea xxx.l,a2
		a.volume = mix_operand(pc, DOTT_MIX_OPERAND_VOLUME, 0x41f9);	// lea xxx.l,a0
		a.voices = mix_operand(pc, DOTT_MIX_OPERAND_VOICES, 0x49f9);	// lea xxx.l,a4
		a.clip = mix_operand(pc, DOTT_MIX_OPERAND_CLIP, 0x43f9);	// lea xxx.l,a1
		dott_pixels[i] += a.count;	// output bytes
		if (a.acc && a.volume && a.voices && a.clip && dott_mix(&a)) {
			dott_native++;
			return true;
		}
	} else if (i == DOTT_MASKED) {
		dott_masked_args a;
		a.dst_map = ReadMacInt32(sp + 4);
		a.clip = ReadMacInt32(sp + 8);
		a.x = (int16)ReadMacInt16(sp + 12);
		a.y = (int16)ReadMacInt16(sp + 14);
		a.src_map = ReadMacInt32(sp + 16);
		a.key = (int16)ReadMacInt16(sp + 20);
		if (memmap_mac2host(a.src_map, 8))
			dott_pixels[i] += (uint32)ReadMacInt16(a.src_map + 4) * ReadMacInt16(a.src_map + 6);
		if (dott_blit_masked(&a)) {
			dott_native++;
			return true;
		}
	} else {
		dott_pixels[i] += ReadMacInt32(sp + 16) * ReadMacInt32(sp + 20);	// width * height
		if (dott_entry[i].offset == 0x1e02) {		// the 2x doubling copy
			dott_blit_args a;
			uint32 *arg = &a.dst;
			for (int k = 0; k < 8; k++)
				arg[k] = ReadMacInt32(sp + 4 + 4 * k);
			if (dott_blit_double(&a)) {
				dott_native++;
				return true;
			}
		}
	}
	// link a6,#n, then on into the 68k routine
	WriteMacInt32(sp - 4, r->a[6]);
	r->a[6] = sp - 4;
	r->a[7] = sp - 4 + dott_entry[i].link;
	return false;
}

void DottReport(void)
{
	char line[160];
	int n = 0;
	for (int i = 0; i < DOTT_N && n < (int)sizeof(line) - 32; i++)
		if (dott_calls[i]) {
			n += snprintf(line + n, sizeof(line) - n, " %x:%u/%uk", dott_entry[i].offset,
				      (unsigned)dott_calls[i], (unsigned)(dott_pixels[i] >> 10));
			dott_calls[i] = dott_pixels[i] = 0;
		}
	if (n)
		fprintf(stderr, "dott: calls/kpixels%s, native %u\n", line, (unsigned)dott_native);
	dott_native = 0;
}

/*
 *  Warcraft II v1.22 (CODE 19, 14,060 bytes): native tile/viewport/fog blitters.
 *  Each routine starts with a 4-byte instruction replaced with EMUL_OP + NOP;
 *  if the native routine declines, Wc2BlitOp emulates that instruction and
 *  continues into the 68k body.
 */
static const uint16 wc2_offset[M68K_EMUL_OP_WC2_COUNT] = {
	0x001a,	// rect copy (A5 globals)
	0x00cc,	// transparent-0 sprite copy
	0x0214,	// 256KB circular tile-cache viewport copy
	0x06ac,	// 32x32 solid 0xff tile fill
	0x06dc,	// 32x32 transparent-0 tile blit
	0x0924,	// 32x32 checkerboard fog-of-war dither
};

static void patch_wc2(uint8 *p, uint32 size)
{
	if (size < 14060 || size > 14060 + 16)
		return;
	if (fnv1a(p, 0x001a, 0x010c) != 0x42542790u ||
	    fnv1a(p, 0x0214, 0x0320) != 0x3aa7a4e1u ||
	    fnv1a(p, 0x06ac, 0x097e) != 0x6b3cee2bu)
		return;
	for (int i = 0; i < M68K_EMUL_OP_WC2_COUNT; i++) {
		uint16 *p16 = (uint16 *)(p + wc2_offset[i]);
		p16[0] = htons(M68K_EMUL_OP_WC2_BLIT + i);
		p16[1] = htons(M68K_NOP);
		FlushCodeCache(p16, 4);
	}
	fprintf(stderr, "wc2: patched %d routines in CODE 19\n", M68K_EMUL_OP_WC2_COUNT);
}

bool Wc2BlitOp(M68kRegisters *r, int i)
{
	uint32 sp = r->a[7];
	uint32 a5 = r->a[5];
	switch (i) {
	case 0:	// 0x001a: link a6,#0
		if (wc2_rect_copy(ReadMacInt32(a5 + 0x3456), ReadMacInt32(a5 + 0x345a),
				  ReadMacInt32(a5 + 0x3446), ReadMacInt32(a5 + 0x344a),
				  (int32)ReadMacInt32(a5 + 0x344e), (int32)ReadMacInt32(a5 + 0x3452)))
			return true;
		WriteMacInt32(sp - 4, r->a[6]);
		r->a[6] = sp - 4;
		r->a[7] = sp - 4;
		return false;
	case 1:	// 0x00cc: movem.l d5-d7/a4,-(sp)
		if (wc2_masked_copy(ReadMacInt32(sp + 0x14), ReadMacInt32(sp + 0x18),
				    ReadMacInt32(sp + 0x04), ReadMacInt32(sp + 0x08),
				    (int32)ReadMacInt32(sp + 0x0c), (int32)ReadMacInt32(sp + 0x10)))
			return true;
		sp -= 16;
		WriteMacInt32(sp + 0,  r->d[5]);
		WriteMacInt32(sp + 4,  r->d[6]);
		WriteMacInt32(sp + 8,  r->d[7]);
		WriteMacInt32(sp + 12, r->a[4]);
		r->a[7] = sp;
		return false;
	case 2:	// 0x0214: movem.l d4-d7/a4,-(sp)
		if (wc2_viewport_copy(ReadMacInt32(sp + 0x04), ReadMacInt32(sp + 0x08),
				      ReadMacInt32(sp + 0x0c), ReadMacInt32(sp + 0x10),
				      ReadMacInt16(sp + 0x14))) {
			WriteMacInt16(sp + 0x14, 0);
			return true;
		}
		sp -= 20;
		WriteMacInt32(sp + 0,  r->d[4]);
		WriteMacInt32(sp + 4,  r->d[5]);
		WriteMacInt32(sp + 8,  r->d[6]);
		WriteMacInt32(sp + 12, r->d[7]);
		WriteMacInt32(sp + 16, r->a[4]);
		r->a[7] = sp;
		return false;
	case 3:	// 0x06ac: movea.l (4,sp),a0
		if (wc2_black_tile(ReadMacInt32(sp + 4)))
			return true;
		r->a[0] = ReadMacInt32(sp + 4);
		return false;
	case 4:	// 0x06dc: movem.l d4-d5,-(sp)
		if (wc2_masked_tile(ReadMacInt32(a5 + 0x7036), ReadMacInt16(sp + 4),
				    ReadMacInt32(sp + 6)))
			return true;
		sp -= 8;
		WriteMacInt32(sp + 0, r->d[4]);
		WriteMacInt32(sp + 4, r->d[5]);
		r->a[7] = sp;
		return false;
	case 5:	// 0x0924: movea.l (4,sp),a0
		if (wc2_fog_tile(ReadMacInt32(sp + 4)))
			return true;
		r->a[0] = ReadMacInt32(sp + 4);
		return false;
	}
	return false;
}

/*
 *  Resource patches via vCheckLoad
 */

void CheckLoad(uint32 type, int16 id, uint8 *p, uint32 size)
{
	uint16 *p16;
	uint32 base;
	D(bug("vCheckLoad %c%c%c%c (%08x) ID %d, data %p, size %d\n", (char)(type >> 24), (char)((type >> 16) & 0xff), (char )((type >> 8) & 0xff), (char )(type & 0xff), type, id, p, size));
	
	if (type == FOURCC('C','O','D','E') && id == 1)
		patch_dott(p, size);
	if (type == FOURCC('C','O','D','E') && id == 19)
		patch_wc2(p, size);

	if (type == FOURCC('b','o','o','t') && id == 3) {
		D(bug(" boot 3 found\n"));

		// Set boot stack pointer (7.5, 7.6, 7.6.1, 8.0)
		static const uint8 dat[] = {0x22, 0x00, 0xe4, 0x89, 0x90, 0x81, 0x22, 0x40};
		base = find_rsrc_data(p, size, dat, sizeof(dat));
		if (base) {
			p16 = (uint16 *)(p + base + 6);
			*p16 = htons(M68K_EMUL_OP_FIX_BOOTSTACK);
			FlushCodeCache(p + base + 6, 2);
			D(bug("  patch 1 applied\n"));
		}

#if !ROM_IS_WRITE_PROTECTED
		// Set fake handle at 0x0000 to some safe place (so broken Mac programs won't write into Mac ROM) (7.1, 7.5, 8.0)
		static const uint8 dat2[] = {0x20, 0x78, 0x02, 0xae, 0xd1, 0xfc, 0x00, 0x01, 0x00, 0x00, 0x21, 0xc8, 0x00, 0x00};
		base = find_rsrc_data(p, size, dat2, sizeof(dat2));
		if (base) {
			p16 = (uint16 *)(p + base);

#if defined(USE_SCRATCHMEM_SUBTERFUGE)
			// Set 0x0000 to scratch memory area
			extern uint8 *ScratchMem;
			const uint32 ScratchMemBase = Host2MacAddr(ScratchMem);
			*p16++ = htons(0x207c);			// move.l	#ScratchMem,a0
			*p16++ = htons(ScratchMemBase >> 16);
			*p16++ = htons(ScratchMemBase);
			*p16++ = htons(M68K_NOP);
			*p16 = htons(M68K_NOP);
#else
#error System specific handling for writable ROM is required here
#endif
			FlushCodeCache(p + base, 14);
			D(bug("  patch 2 applied\n"));
		}

	} else if (type == FOURCC('b','o','o','t') && id == 2) {
		D(bug(" boot 2 found\n"));

		// Set fake handle at 0x0000 to some safe place (so broken Mac programs won't write into Mac ROM) (7.1, 7.5, 8.0)
		static const uint8 dat[] = {0x20, 0x78, 0x02, 0xae, 0xd1, 0xfc, 0x00, 0x01, 0x00, 0x00, 0x21, 0xc8, 0x00, 0x00};
		base = find_rsrc_data(p, size, dat, sizeof(dat));
		if (base) {
			p16 = (uint16 *)(p + base);

#if defined(USE_SCRATCHMEM_SUBTERFUGE)
			// Set 0x0000 to scratch memory area
			extern uint8 *ScratchMem;
			const uint32 ScratchMemBase = Host2MacAddr(ScratchMem);
			*p16++ = htons(0x207c);			// move.l	#ScratchMem,a0
			*p16++ = htons(ScratchMemBase >> 16);
			*p16++ = htons(ScratchMemBase);
			*p16++ = htons(M68K_NOP);
			*p16 = htons(M68K_NOP);
#else
#error System specific handling for writable ROM is required here
#endif
			FlushCodeCache(p + base, 14);
			D(bug("  patch 1 applied\n"));
		}
#endif

	} else if (type == FOURCC('P','T','C','H') && id == 630) {
		D(bug("PTCH 630 found\n"));

		// Don't replace Time Manager (Classic ROM, 6.0.3)
		static const uint8 dat[] = {0x30, 0x3c, 0x00, 0x58, 0xa2, 0x47};
		base = find_rsrc_data(p, size, dat, sizeof(dat));
		if (base) {
			p16 = (uint16 *)(p + base);
			p16[2] = htons(M68K_NOP);
			p16[7] = htons(M68K_NOP);
			p16[12] = htons(M68K_NOP);
			FlushCodeCache(p + base, 26);
			D(bug("  patch 1 applied\n"));
		}

		// Don't replace Time Manager (Classic ROM, 6.0.8)
		static const uint8 dat2[] = {0x70, 0x58, 0xa2, 0x47};
		base = find_rsrc_data(p, size, dat2, sizeof(dat2));
		if (base) {
			p16 = (uint16 *)(p + base);
			p16[1] = htons(M68K_NOP);
			p16[5] = htons(M68K_NOP);
			p16[9] = htons(M68K_NOP);
			FlushCodeCache(p + base, 20);
			D(bug("  patch 1 applied\n"));
		}

	} else if (type == FOURCC('p','t','c','h') && id == 26) {
		D(bug(" ptch 26 found\n"));

		// Trap ABC4 is initialized with absolute ROM address (7.1, 7.5, 7.6, 7.6.1, 8.0)
		static const uint8 dat[] = {0x40, 0x83, 0x36, 0x10};
		base = find_rsrc_data(p, size, dat, sizeof(dat));
		if (base) {
			p16 = (uint16 *)(p + base);
			*p16++ = htons((ROMBaseMac + 0x33610) >> 16);
			*p16 = htons((ROMBaseMac + 0x33610) & 0xffff);
			FlushCodeCache(p + base, 4);
			D(bug("  patch 1 applied\n"));
		}

	} else if (type == FOURCC('p','t','c','h') && id == 34) {
		D(bug(" ptch 34 found\n"));

		// Don't wait for VIA (Classic ROM, 6.0.8)
		static const uint8 dat[] = {0x22, 0x78, 0x01, 0xd4, 0x10, 0x11, 0x02, 0x00, 0x00, 0x30};
		base = find_rsrc_data(p, size, dat, sizeof(dat));
		if (base) {
			p16 = (uint16 *)(p + base + 14);
			*p16 = htons(M68K_NOP);
			FlushCodeCache(p + base + 14, 2);
			D(bug("  patch 1 applied\n"));
		}

		// Don't replace ADBOp() (Classic ROM, 6.0.8)
		static const uint8 dat2[] = {0x21, 0xc0, 0x05, 0xf0};
		base = find_rsrc_data(p, size, dat2, sizeof(dat2));
		if (base) {
			p16 = (uint16 *)(p + base);
			*p16++ = htons(M68K_NOP);
			*p16 = htons(M68K_NOP);
			FlushCodeCache(p + base, 4);
			D(bug("  patch 2 applied\n"));
		}

	} else if (type == FOURCC('g','p','c','h') && id == 750) {
		D(bug(" gpch 750 found\n"));

		// Don't use PTEST instruction in BlockMove() (7.5, 7.6, 7.6.1, 8.0)
		static const uint8 dat[] = {0x20, 0x5f, 0x22, 0x5f, 0x0c, 0x38, 0x00, 0x04, 0x01, 0x2f};
		base = find_rsrc_data(p, size, dat, sizeof(dat));
		if (base) {
			p16 = (uint16 *)(p + base + 4);
			*p16++ = htons(M68K_EMUL_OP_BLOCK_MOVE);
			*p16++ = htons(0x7000);
			*p16 = htons(M68K_RTS);
			FlushCodeCache(p + base + 4, 6);
			D(bug("  patch 1 applied\n"));
		}

		// Patch SynchIdleTime()
		patch_idle_time(p, size, 2);

	} else if (type == FOURCC('l','p','c','h') && id == 24) {
		D(bug(" lpch 24 found\n"));

		// Don't replace Time Manager (7.0.1, 7.1, 7.5, 7.6, 7.6.1, 8.0)
		static const uint8 dat[] = {0x70, 0x59, 0xa2, 0x47};
		base = find_rsrc_data(p, size, dat, sizeof(dat));
		if (base) {
			p16 = (uint16 *)(p + base + 2);
			*p16++ = htons(M68K_NOP);
			p16 += 3;
			*p16++ = htons(M68K_NOP);
			p16 += 7;
			*p16 = htons(M68K_NOP);
			FlushCodeCache(p + base + 2, 28);
			D(bug("  patch 1 applied\n"));
		}

	} else if (type == FOURCC('l','p','c','h') && id == 31) {
		D(bug(" lpch 31 found\n"));

		// Don't write to VIA in vSoundDead() (7.0.1, 7.1, 7.5, 7.6, 7.6.1, 8.0)
		static const uint8 dat[] = {0x20, 0x78, 0x01, 0xd4, 0x08, 0xd0, 0x00, 0x07, 0x4e, 0x75};
		base = find_rsrc_data(p, size, dat, sizeof(dat));
		if (base) {
			p16 = (uint16 *)(p + base);
			*p16 = htons(M68K_RTS);
			FlushCodeCache(p + base, 2);
			D(bug("  patch 1 applied\n"));
		}

		// Don't replace SCSI manager (7.1, 7.5, 7.6.1, 8.0)
		static const uint8 dat2[] = {0x0c, 0x6f, 0x00, 0x0e, 0x00, 0x04, 0x66, 0x0c};
		base = find_rsrc_data(p, size, dat2, sizeof(dat2));
		if (base) {
			p16 = (uint16 *)(p + base);
			*p16++ = htons(M68K_EMUL_OP_SCSI_DISPATCH);
			*p16++ = htons(0x2e49);		// move.l	a1,a7
			*p16 = htons(M68K_JMP_A0);
			FlushCodeCache(p + base, 6);
			D(bug("  patch 2 applied\n"));
		}

		// Patch SynchIdleTime()
		patch_idle_time(p, size, 3);

	} else if (type == FOURCC('t','h','n','g') && id == -16563) {
		D(bug(" thng -16563 found\n"));

		// Set audio component flags (7.5, 7.6, 7.6.1, 8.0)
		if (size >= (uint32)(componentFlags + 4)) {
			uint32 be_flags = htonl(audio_component_flags);
			memcpy(p + componentFlags, &be_flags, 4);
			D(bug("  patch 1 applied\n"));
		}

	} else if (type == FOURCC('s','i','f','t') && id == -16563) {
		D(bug(" sift -16563 found\n"));

		// Replace audio component (7.5, 7.6, 7.6.1, 8.0)
		if (size >= 32) {
			p16 = (uint16 *)p;
			*p16++ = htons(0x4e56); *p16++ = htons(0x0000);	// link		a6,#0
			*p16++ = htons(0x48e7); *p16++ = htons(0x8018);	// movem.l	d0/a3-a4,-(sp)
			*p16++ = htons(0x266e); *p16++ = htons(0x000c);	// movea.l	12(a6),a3
			*p16++ = htons(0x286e); *p16++ = htons(0x0008);	// movea.l	8(a6),a4
			*p16++ = htons(M68K_EMUL_OP_AUDIO);
			*p16++ = htons(0x2d40); *p16++ = htons(0x0010);	// move.l	d0,16(a6)
			*p16++ = htons(0x4cdf); *p16++ = htons(0x1801);	// movem.l	(sp)+,d0/a3-a4
			*p16++ = htons(0x4e5e);							// unlk		a6
			*p16++ = htons(0x4e74); *p16++ = htons(0x0008);	// rtd		#8
			FlushCodeCache(p, 32);
			D(bug("  patch 1 applied\n"));
		}

	} else if (type == FOURCC('i','n','s','t') && id == -19069) {
		D(bug(" inst -19069 found\n"));

		// Don't replace Microseconds (QuickTime 2.0)
		static const uint8 dat[] = {0x30, 0x3c, 0xa1, 0x93, 0xa2, 0x47};
		base = find_rsrc_data(p, size, dat, sizeof(dat));
		if (base) {
			p16 = (uint16 *)(p + base + 4);
			*p16 = htons(M68K_NOP);
			FlushCodeCache(p + base + 4, 2);
			D(bug("  patch 1 applied\n"));
		}

	} else if (type == FOURCC('D','R','V','R') && id == -20066) {
		D(bug("DRVR -20066 found\n"));

		// Don't access SCC in .Infra driver
		static const uint8 dat[] = {0x28, 0x78, 0x01, 0xd8, 0x48, 0xc7, 0x20, 0x0c, 0xd0, 0x87, 0x20, 0x40, 0x1c, 0x10};
		base = find_rsrc_data(p, size, dat, sizeof(dat));
		if (base) {
			p16 = (uint16 *)(p + base + 12);
			*p16 = htons(0x7a00);	// moveq #0,d6
			FlushCodeCache(p + base + 12, 2);
			D(bug("  patch 1 applied\n"));
		}

	} else if (type == FOURCC('l','t','l','k') && id == 0) {
		D(bug(" ltlk 0 found\n"));

		// Disable LocalTalk (7.0.1, 7.5, 7.6, 7.6.1, 8.0)
		if (size >= 6) {
			p16 = (uint16 *)p;
			*p16++ = htons(M68K_JMP_A0);
			*p16++ = htons(0x7000);
			*p16 = htons(M68K_RTS);
			FlushCodeCache(p, 6);
			D(bug("  patch 1 applied\n"));
		}

	} else if (type == FOURCC('D','R','V','R') && id == 41) {
		D(bug(" DRVR 41 found\n"));
		
		// Don't access ROM85 as it it was a pointer to a ROM version number (8.0, 8.1)
		static const uint8 dat[] = {0x3a, 0x2e, 0x00, 0x0a, 0x55, 0x4f, 0x3e, 0xb8, 0x02, 0x8e, 0x30, 0x1f, 0x48, 0xc0, 0x24, 0x40, 0x20, 0x40};
		base = find_rsrc_data(p, size, dat, sizeof(dat));
		if (base) {
			p16 = (uint16 *)(p + base + 4);
			*p16++ = htons(0x303c);		// move.l	#ROM85,%d0
			*p16++ = htons(0x028e);
			*p16++ = htons(M68K_NOP);
			*p16++ = htons(M68K_NOP);
			FlushCodeCache(p + base + 4, 8);
			D(bug("  patch 1 applied\n"));
		}
	}
}
