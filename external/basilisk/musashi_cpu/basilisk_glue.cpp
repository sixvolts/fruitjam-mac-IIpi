/*
 *  basilisk_glue.cpp - Glue the Musashi CPU to Basilisk II (pico-mac PLAN-030 A2)
 *
 *  Replaces uae_cpu_2021/basilisk_glue.cpp.  Musashi runs as a 68030 with
 *  no PMMU; the FPU follows the "fpu" pref.  Basilisk II on macOS uses
 *  DIRECT_ADDRESSING, so a Mac address is a host address minus MEMBaseDiff.
 *
 *  Basilisk II (C) 1997-2008 Christian Bauer.  GPLv2 or later.
 */

#include "sysdeps.h"

#include <stdio.h>

#include "cpu_emulation.h"
#include "main.h"
#include "prefs.h"
#include "emul_op.h"
#include "rom_patches.h"
#include "timer.h"
#include "video.h"

#include "Musashi/m68k.h"
#include "musashi_regs.h"
#include "mips_cap.h"
#include "rsrc_patches.h"
#if PICO_ON_DEVICE
#include "input.h"
#endif

#include <stdlib.h>
#include <string.h>
#include <time.h>

// RAM and ROM pointers
uint32 RAMBaseMac = 0;		// RAM base (Mac address space)
uint8 *RAMBaseHost;		// RAM base (host address space)
uint32 RAMSize;			// Size of RAM
uint32 ROMBaseMac;		// ROM base (Mac address space)
uint8 *ROMBaseHost;		// ROM base (host address space)
uint32 ROMSize;			// Size of ROM

// Mac frame buffer
uint8 *MacFrameBaseHost;	// Frame buffer base (host address space)
uint32 MacFrameSize;		// Size of frame buffer
int MacFrameLayout;		// Frame buffer layout

uintptr MEMBaseDiff;		// Mac address + MEMBaseDiff = host address

// From main_unix.cpp: RAM and ROM share one allocation of RAMSize +
// ROM_MAX_SIZE bytes, and the scratch area is separate.
extern uint8 *ScratchMem;
static const uint32 ROM_MAX_SIZE = 0x100000;
static const uint32 SCRATCH_MEM_SIZE = 0x10000;

// Mac address ranges backed by host memory; anything else is absent
// hardware, which reads as 0 and ignores writes.
static uint32 ram_rom_end, scratch_start;

// The frame buffer.  With DIRECT_ADDRESSING the video driver only tells the
// monitor its Mac address (MacFrameBaseHost stays NULL), so read it from there.
static uint32 fb_start, fb_size;

// Run the CPU in short slices so pending interrupts are seen promptly
#if MAC030 && PICO_ON_DEVICE
// mac030: 1000 instructions (~0.3ms on the board) between interrupt and
// timer polls, which cost ~1% at 250
static const int SLICE_CYCLES = 8000;
#else
static const int SLICE_CYCLES = 2000;
#endif
static uint64_t insn_count;	// instructions executed, for BII_MIPS_CAP
#if PICO_ON_DEVICE
/* mac030: cycles m68k_execute reports.  Without cycle counting Musashi charges
 * 8 per instruction (a few more for movem and exceptions), so cycles / 8
 * estimates instructions without a per-instruction hook. */
static uint64_t cycle_count;
#define MAC030_EXECUTE() (cycle_count += m68k_execute(SLICE_CYCLES))
#else
#define MAC030_EXECUTE() m68k_execute(SLICE_CYCLES)
#endif
#if MAC030
extern "C" uint64_t mac030_insn_count(void) { return insn_count; }	// mac030: for boot reports
#endif

static volatile bool exec_return;	// EXEC_RETURN reached in Execute68k()


/*
 *  Debug trace: the last few PCs, dumped once at the first bad access
 */

static const unsigned int TRACE_LEN = 4096;
static const unsigned int TRACE_DUMP = 60;
static uint32 trace_pc[TRACE_LEN];
static unsigned int trace_pos;
static bool trace_dumped;
static void dump_trace(const char *why);
#if !PICO_ON_DEVICE
extern "C" uint64_t *mac030_ophist;
uint64_t *mac030_ophist;
#endif

extern "C" void MAC030_FAST(basilisk_instr_hook)(unsigned int pc)	/* mac030: SRAM on the board */
{
	insn_count++;
#if PICO_ON_DEVICE	/* mac030: on the board the hook only counts (PERF_STATS builds) */
	return;
#else
	if (mac030_ophist) {
		const uint8_t *p = memmap_mac2host(pc, 2);
		if (p)
			mac030_ophist[((uint16)p[0] << 8) | p[1]]++;
	}
#endif
	if (trace_pos < 4) {
		char buf[100];
		m68k_disassemble(buf, pc, M68K_CPU_TYPE_68030);
		fprintf(stderr, "musashi: start %2u  %08x  %s\n", trace_pos, pc, buf);
	}
	musashi_difftrace(pc);
	static uint32 last_pc;
	if (pc < 0x1000 && last_pc >= 0x1000)
		dump_trace("jump into low memory");
	last_pc = pc;
	trace_pc[trace_pos++ % TRACE_LEN] = pc;
}

static void dump_trace(const char *why)
{
	if (trace_dumped)
		return;
	trace_dumped = true;
	fprintf(stderr, "musashi: trace before %s:\n", why);
	unsigned int n = trace_pos < TRACE_DUMP ? trace_pos : TRACE_DUMP;
	for (unsigned int i = trace_pos - n; i != trace_pos; i++) {
		char buf[100];
		uint32 pc = trace_pc[i % TRACE_LEN];
		m68k_disassemble(buf, pc, M68K_CPU_TYPE_68030);
		fprintf(stderr, "  %08x  %s\n", pc, buf);
	}
	fprintf(stderr, "  SR %04x  A7 %08x  VBR %08x\n", m68k_get_reg(NULL, M68K_REG_SR),
		m68k_get_reg(NULL, M68K_REG_A7), m68k_get_reg(NULL, M68K_REG_VBR));
}


/*
 *  Memory access from the CPU
 */

static unsigned int unmapped_reads, unmapped_writes, rom_writes;

static inline uint8 *cpu_host_addr(uint32 addr, uint32 len)
{
#if MAC030	/* mac030: the four-region map; the ROM window past the ROM is unmapped */
	return memmap_mac2host(addr, len);
#endif
	if (addr <= ram_rom_end - len)
		return (uint8 *)(MEMBaseDiff + addr);
	if (addr - fb_start < fb_size && addr - fb_start <= fb_size - len)
		return (uint8 *)(MEMBaseDiff + addr);
	if (ScratchMem && addr - scratch_start <= SCRATCH_MEM_SIZE - len)
		return (uint8 *)(MEMBaseDiff + addr);
	return NULL;
}

static inline bool is_rom(uint32 addr)
{
	return addr - ROMBaseMac < ROMSize;
}

static uint8 *MAC030_FAST(read_addr)(uint32 addr, uint32 len)
{
	uint8 *p = cpu_host_addr(addr, len);
	if (!p)
		dump_trace("unmapped read");
	if (!p && unmapped_reads++ < 20)
		fprintf(stderr, "musashi: read of unmapped %08x (%u bytes) at pc %08x\n",
			addr, len, m68k_get_reg(NULL, M68K_REG_PPC));
	return p;
}

/* Debug: BII_WATCH=<hex address> watches 68k writes to that longword (not
 * writes from native code).  The first write that changes it dumps the
 * last 60 PCs (who got there); the last 32 writes are kept and dumped when
 * the value hasn't changed for 3 seconds (a stall). */
static uint32 watch_addr = 0xffffffff;
static const unsigned int WATCH_LEN = 32;
static struct { uint32 value, addr, pc; uint64_t insn; } watch_ring[WATCH_LEN];
static unsigned int watch_pos;
static bool watch_path_dumped;
static uint64_t watch_last_change_ns;
static uint32 watch_last_value;
static unsigned int watch_zeroed;	// changes to 0 (a game frame for DOTT's counter)

static void watch_init(void)
{
	const char *w = getenv("BII_WATCH");
	if (w)
		watch_addr = (uint32)strtoul(w, NULL, 16);
}

static void watch_check(uint32 addr, uint32 len);

static void watch_dump_ring(const char *why)
{
	fprintf(stderr, "watch: %s; last %u writes to %08x, oldest first:\n", why,
		watch_pos < WATCH_LEN ? watch_pos : WATCH_LEN, watch_addr);
	unsigned int n = watch_pos < WATCH_LEN ? watch_pos : WATCH_LEN;
	for (unsigned int i = watch_pos - n; i != watch_pos; i++) {
		unsigned int k = i % WATCH_LEN;
		fprintf(stderr, "watch:   %08x (write %08x) pc %08x insn %llu\n", watch_ring[k].value,
			watch_ring[k].addr, watch_ring[k].pc, (unsigned long long)watch_ring[k].insn);
	}
}

static uint8 *MAC030_FAST(write_addr)(uint32 addr, uint32 len)
{
	if (is_rom(addr)) {
		dump_trace("ROM write");
		if (rom_writes++ < 5)
			fprintf(stderr, "musashi: ignored ROM write at %08x\n", addr);
		return NULL;
	}
	uint8 *p = cpu_host_addr(addr, len);
	if (!p)
		dump_trace("unmapped write");
	if (!p && unmapped_writes++ < 20)
		fprintf(stderr, "musashi: write to unmapped %08x (%u bytes) at pc %08x\n",
			addr, len, m68k_get_reg(NULL, M68K_REG_PPC));
	return p;
}

static uint64_t now_ns(void);

static void MAC030_FAST(watch_check)(uint32 addr, uint32 len)
{
	if (addr + len <= watch_addr || addr >= watch_addr + 4)
		return;
	uint8 *w = cpu_host_addr(watch_addr, 4);
	uint32 v = w ? (w[0] << 24) | (w[1] << 16) | (w[2] << 8) | w[3] : 0;
	unsigned int k = watch_pos++ % WATCH_LEN;
	watch_ring[k].value = v;
	watch_ring[k].addr = addr;
	watch_ring[k].pc = m68k_get_reg(NULL, M68K_REG_PPC);
	watch_ring[k].insn = insn_count;
	if (v != watch_last_value) {
		if (v == 0)
			watch_zeroed++;
		watch_last_value = v;
		watch_last_change_ns = now_ns();
		if (!watch_path_dumped && v != 0) {
			watch_path_dumped = true;
			fprintf(stderr, "watch: first change to %08x at pc %08x; last PCs:\n", v,
				watch_ring[k].pc);
			for (unsigned int i = trace_pos - TRACE_DUMP; i != trace_pos; i++) {
				char buf[100];
				uint32 pc = trace_pc[i % TRACE_LEN];
				m68k_disassemble(buf, pc, M68K_CPU_TYPE_68030);
				fprintf(stderr, "watch:   %08x  %s\n", pc, buf);
			}
		}
	}
}

#if MAC030
/* The frame buffer first: the inline accessors (m68kconf.h) cover only RAM
 * and ROM, so screen drawing lands here.  Keep the rare fallback out of line
 * so the FB fast path compiles as a small leaf function in SRAM. */
#define FB_READ(len, load) { \
	uint32 off = addr - MEMMAP_FB_MAC; \
	if (__builtin_expect(off < MEMMAP_FB_SIZE && off + (len) <= MEMMAP_FB_SIZE, 1)) { \
		const uint8 *f = memmap.fb + off; \
		return load; \
	} \
}
#define FB_WRITE(len, store) { \
	uint32 off = addr - MEMMAP_FB_MAC; \
	if (__builtin_expect(off < MEMMAP_FB_SIZE && off + (len) <= MEMMAP_FB_SIZE, 1)) { \
		uint8 *f = memmap.fb + off; \
		store; \
		return; \
	} \
}
#else
#define FB_READ(len, load)
#define FB_WRITE(len, store)
#endif
#if MAC030 && PICO_ON_DEVICE
/* BII_WATCH is a desktop debugging aid (getenv); on the board it only costs */
#define WATCH_CHECK(addr, len)
#else
#define WATCH_CHECK(addr, len) watch_check(addr, len)
#endif

static unsigned int __attribute__((noinline)) bii_read8_slow(unsigned int addr)
{
	uint8 *p = read_addr(addr, 1);
	return p ? p[0] : 0;
}

static unsigned int __attribute__((noinline)) bii_read16_slow(unsigned int addr)
{
	uint8 *p = read_addr(addr, 2);
	return p ? (p[0] << 8) | p[1] : 0;
}

static unsigned int __attribute__((noinline)) bii_read32_slow(unsigned int addr)
{
	uint8 *p = read_addr(addr, 4);
	return p ? (p[0] << 24) | (p[1] << 16) | (p[2] << 8) | p[3] : 0;
}

static void __attribute__((noinline)) bii_write8_slow(unsigned int addr, unsigned int v)
{
	uint8 *p = write_addr(addr, 1);
	if (p)
		p[0] = v;
	WATCH_CHECK(addr, 1);
}

static void __attribute__((noinline)) bii_write16_slow(unsigned int addr, unsigned int v)
{
	uint8 *p = write_addr(addr, 2);
	if (p) {
		p[0] = v >> 8;
		p[1] = v;
	}
	WATCH_CHECK(addr, 2);
}

static void __attribute__((noinline)) bii_write32_slow(unsigned int addr, unsigned int v)
{
	uint8 *p = write_addr(addr, 4);
	if (p) {
		p[0] = v >> 24;
		p[1] = v >> 16;
		p[2] = v >> 8;
		p[3] = v;
	}
	WATCH_CHECK(addr, 4);
}

extern "C" unsigned int MAC030_FAST(bii_read8)(unsigned int addr)
{
	FB_READ(1, f[0])
	return bii_read8_slow(addr);
}

extern "C" unsigned int MAC030_FAST(bii_read16)(unsigned int addr)
{
	FB_READ(2, mac030_be16(f))
	return bii_read16_slow(addr);
}

extern "C" unsigned int MAC030_FAST(bii_read32)(unsigned int addr)
{
	FB_READ(4, mac030_be32(f))
	return bii_read32_slow(addr);
}

extern "C" void MAC030_FAST(bii_write8)(unsigned int addr, unsigned int v)
{
	FB_WRITE(1, f[0] = v)
	bii_write8_slow(addr, v);
}

extern "C" void MAC030_FAST(bii_write16)(unsigned int addr, unsigned int v)
{
	FB_WRITE(2, mac030_st16(f, v))
	bii_write16_slow(addr, v);
}

extern "C" void MAC030_FAST(bii_write32)(unsigned int addr, unsigned int v)
{
	FB_WRITE(4, mac030_st32(f, v))
	bii_write32_slow(addr, v);
}


/*
 *  Registers between Musashi and EMUL_OP routines
 */

static void get_regs(M68kRegisters *r)
{
	for (int i = 0; i < 8; i++) {
		r->d[i] = m68k_get_reg(NULL, (m68k_register_t)(M68K_REG_D0 + i));
		r->a[i] = m68k_get_reg(NULL, (m68k_register_t)(M68K_REG_A0 + i));
	}
	r->sr = musashi_get_sr();
	r->usp = m68k_get_reg(NULL, M68K_REG_USP);
	r->isp = m68k_get_reg(NULL, M68K_REG_ISP);
	r->msp = m68k_get_reg(NULL, M68K_REG_MSP);
	r->pc = m68k_get_reg(NULL, M68K_REG_PC);
}

static void set_regs(const M68kRegisters *r)
{
	// SR first: changing S or M switches which stack A7 is
	if (r->sr != musashi_get_sr())
		musashi_set_sr_noint(r->sr);
	for (int i = 0; i < 8; i++) {
		m68k_set_reg((m68k_register_t)(M68K_REG_D0 + i), r->d[i]);
		m68k_set_reg((m68k_register_t)(M68K_REG_A0 + i), r->a[i]);
	}
}


/*
 *  Interrupts.  TriggerInterrupt() may be called from other threads, so the
 *  CPU thread raises the line itself between slices.
 */

// Basilisk II's interrupt is level-triggered (pending while InterruptFlags is
// non-zero), but Musashi without M68K_EMULATE_INT_ACK clears its level after
// taking an interrupt, so re-assert it every slice.
static void update_frame_buffer(void);

#if MAC030
/* mac030: the ticks and the Time Manager deadline are polled here, every
 * slice, including slices run inside Execute68k (no timer threads). */
#include "clock.h"
#include "audio_board.h"
#include "serial_board.h"
extern bool tick_inhibit;
extern "C" void mac030_on_60hz(void);
extern "C" void mac030_on_1hz(void);
static mac030_clock_t mac030_clock;
static bool mac030_clock_started;
static uint64_t mac030_last_us;

static void MAC030_FAST(mac030_poll)(void)
{
	uint64_t now = mac030_now_us();
	mac030_last_us = now;
	if (__builtin_expect(!mac030_clock_started, 0)) {
		mac030_clock_init(&mac030_clock, now);
		mac030_clock_started = true;
	}
	uint32 flags = mac030_clock_poll(&mac030_clock, now, tick_inhibit);
	if (__builtin_expect(flags != 0, 0)) {
		if (flags & INTFLAG_60HZ)
			mac030_on_60hz();
		if (flags & INTFLAG_1HZ) {
			WriteMacInt32(0x20c, TimerDateTime());
			mac030_on_1hz();
		}
	}
	if (__builtin_expect(TimerPollDue(now), 0))
		flags |= INTFLAG_TIMER;
	/* mac030: the next sound block, when the DAC's ring has room (audio_board.cpp) */
	if (__builtin_expect(mac030_audio_want_block(), 0))
		flags |= INTFLAG_AUDIO;
	if (__builtin_expect(mac030_serial_poll(now), 0))
		flags |= INTFLAG_SERIAL;
	if (__builtin_expect(flags != 0, 0))
		SetInterruptFlag(flags);
}
#endif

static void MAC030_FAST(update_irq)(void)
{
#if MAC030
	mac030_poll();
#endif
	m68k_set_irq(InterruptFlags ? 1 : 0);
#if !MAC030
	update_frame_buffer();
#endif
}

void TriggerInterrupt(void)
{
	idle_resume();
}

void TriggerNMI(void)
{
	// Not implemented (as in the UAE glue)
}


/*
 *  Host callbacks from Musashi
 */

// Illegal instructions: Basilisk II's EMUL_OPs live in the illegal 0x71xx
// "moveq" encodings.  Return 1 if handled.
extern "C" int basilisk_illg(int opcode)
{
	if ((opcode & 0xff00) != 0x7100)
		return 0;

	if (opcode == M68K_EXEC_RETURN) {
		exec_return = true;
		m68k_end_timeslice();
		return 1;
	}

	M68kRegisters r;
	get_regs(&r);
	if ((unsigned)(opcode - M68K_EMUL_OP_DOTT_BLIT) < (unsigned)M68K_EMUL_OP_DOTT_COUNT) {
		if (DottBlitOp(&r, opcode - M68K_EMUL_OP_DOTT_BLIT, m68k_get_reg(NULL, M68K_REG_PPC))) {	// done: rts
			uint32 ret = ReadMacInt32(r.a[7]);
			r.a[7] += 4;
			set_regs(&r);
			m68k_set_reg(M68K_REG_PC, ret);
			return 1;
		}
	} else if ((unsigned)(opcode - M68K_EMUL_OP_WC2_BLIT) < (unsigned)M68K_EMUL_OP_WC2_COUNT) {
		if (Wc2BlitOp(&r, opcode - M68K_EMUL_OP_WC2_BLIT)) {	// done: rts
			uint32 ret = ReadMacInt32(r.a[7]);
			r.a[7] += 4;
			set_regs(&r);
			m68k_set_reg(M68K_REG_PC, ret);
			return 1;
		}
	} else
		EmulOp(opcode, &r);
	set_regs(&r);
	return 1;
}

// A-line traps.  Basilisk II has no Egret, so _EgretDispatch (A092) is
// unimplemented with Egret ROMs (IIsi, Classic II, LC); report success
// instead of letting the Mac bomb.  System 7.1 installs the ROM's own
// _EgretDispatch, which then waits for Egret hardware that isn't there, so
// the stub takes the trap whatever is installed.  TODO: a real Egret
// driver (PRAM, clock, ADB).
static int __attribute__((noinline)) egret_stub(void);

// Every A-line trap passes here first, so keep the check in SRAM and the
// rare Egret stub out of line
extern "C" int MAC030_FAST(basilisk_aline)(int opcode)
{
	if (opcode != 0xa092)
		return 0;
	return egret_stub();
}

static int egret_stub(void)
{
	static unsigned int logged;
	uint32 pb = m68k_get_reg(NULL, M68K_REG_A0);
	if (logged++ < 60)
		fprintf(stderr, "egret: type %02x cmd %02x param %08x count %d buf %08x (pc %08x)\n",
			ReadMacInt8(pb), ReadMacInt8(pb + 1), ReadMacInt32(pb + 2),
			(int16)ReadMacInt16(pb + 6), ReadMacInt32(pb + 8),
			m68k_get_reg(NULL, M68K_REG_PPC));
	WriteMacInt16(pb + 14, 0);	// pbResult = noErr (EgretPB layout from memory, unverified)
	m68k_set_reg(M68K_REG_D0, 0);
	// Match ROM OS-trap epilogue (tst.w d0 -> Z=1, N=V=C=0, X preserved)
	uint32 sr = m68k_get_reg(NULL, M68K_REG_SR);
	m68k_set_reg(M68K_REG_SR, (sr & ~0x0fu) | 0x04u);
	return 1;
}


/*
 *  Initialize 680x0 emulation, CheckROM() must have been called first
 */

bool Init680x0(void)
{
	RAMBaseMac = 0;
	ROMBaseMac = Host2MacAddr(ROMBaseHost);
	ram_rom_end = RAMSize + ROM_MAX_SIZE;
	if (ScratchMem)
		scratch_start = Host2MacAddr(ScratchMem) - SCRATCH_MEM_SIZE / 2;

	m68k_init();
	m68k_set_cpu_type(M68K_CPU_TYPE_68030);
	m68k_fpu_present = PrefsFindBool("fpu") ? 1 : 0;
#if MAC030
	extern int mac030_atrap_ok;
	extern int mac030_rom_blit_ok;
	extern int mac030_rom_blit_unaligned_ok;
	uint32 disp_h = 0x811c9dc5u;
	if (ROMSize >= 0x9a34u) {
		for (uint32 i = 0; i < 0x84u; i++)
			disp_h = (disp_h ^ ROMBaseHost[0x99b0u + i]) * 0x01000193u;
	}
	mac030_atrap_ok = (RAMSize >= 0x2000 && ROMSize >= 0x9a34u && disp_h == 0x7175085du);
	uint32 blit_h = 0x811c9dc5u;
	if (ROMSize >= 0x2ce0cu) {
		for (uint32 i = 0; i < 60u; i++)
			blit_h = (blit_h ^ ROMBaseHost[0x2cdd0u + i]) * 0x01000193u;
	}
	mac030_rom_blit_ok = (ROMSize >= 0x2ce0cu && blit_h == 0x14c156eau);
	uint32 ublit_h = 0x811c9dc5u;
	if (ROMSize >= 0x2ce30u) {
		for (uint32 i = 0; i < 32u; i++)
			ublit_h = (ublit_h ^ ROMBaseHost[0x2ce10u + i]) * 0x01000193u;
	}
	mac030_rom_blit_unaligned_ok = (ROMSize >= 0x2ce30u && ublit_h == 0xa3c39ad8u);
#endif
	fprintf(stderr, "musashi: 68030, FPU %s, RAM %u KB, ROM at %08x\n",
		m68k_fpu_present ? "on" : "off", RAMSize / 1024, ROMBaseMac);
	return true;
}

void Exit680x0(void)
{
}

// Track the first monitor's frame buffer (cheap; called every slice, since
// mode switches don't call InitFrameBufferMapping() with DIRECT_ADDRESSING)
static void update_frame_buffer(void)
{
	if (VideoMonitors.empty())
		return;
	const monitor_desc *m = VideoMonitors[0];
	const video_mode &mode = m->get_current_mode();
	fb_start = m->get_mac_frame_base();
	fb_size = mode.bytes_per_row * mode.y;
}

void InitFrameBufferMapping(void)
{
	update_frame_buffer();
}


/*
 *  Reset and start 680x0 emulation (doesn't return)
 */

/*
 *  BII_MIPS_CAP=<MIPS> limits the emulated instruction rate, so the desktop
 *  can imitate the board.  It models only the instruction rate, not the
 *  board's memory or I/O costs.  The achieved rate goes to stderr each second.
 *  BII_MIPS_CAP_FILE=<path> instead reads the cap from a file, rechecked each
 *  second, so it can change while the Mac runs (empty or "none" = no cap).
 */

// Re-read the cap file; true if the cap changed.  name holds its text.
static bool read_cap_file(const char *path, char *name, size_t len)
{
	char buf[32] = "";
	FILE *f = fopen(path, "r");
	if (f) {
		if (!fgets(buf, sizeof(buf), f))
			buf[0] = 0;
		fclose(f);
	}
	buf[strcspn(buf, " \t\r\n")] = 0;
	if (mips_cap_parse(buf) == 0)
		strcpy(buf, "none");
	if (strcmp(buf, name) == 0)
		return false;
	snprintf(name, len, "%s", buf);
	return true;
}

#if PICO_ON_DEVICE	/* mac030: the board's microsecond clock (clock.h); no pico headers here */
extern "C" uint64_t mac030_now_us(void);
static uint64_t now_ns(void)
{
	return mac030_now_us() * 1000u;
}
#else
static uint64_t now_ns(void)
{
	return clock_gettime_nsec_np(CLOCK_UPTIME_RAW);
}
#endif

void Start680x0(void)
{
	const char *cap_env = getenv("BII_MIPS_CAP");
	const char *cap_file = getenv("BII_MIPS_CAP_FILE");
	char cap_name[32];
	mips_cap_t cap;
	uint64_t t = now_ns();
	mips_cap_init(&cap, mips_cap_parse(cap_env), t);
	snprintf(cap_name, sizeof(cap_name), "%s", cap.per_period ? cap_env : "none");
	if (cap_file) {
		cap_name[0] = 0;
		read_cap_file(cap_file, cap_name, sizeof(cap_name));
		mips_cap_init(&cap, mips_cap_parse(cap_name), t);
	}
	watch_init();
	unsigned int report_zeroed = 0;
	uint64_t last_count = insn_count, report_count = insn_count, report_t = t;
#if PICO_ON_DEVICE
	uint64_t report_cycles = 0;
	uint64_t report_us = mac030_now_us();
#endif

	InitFrameBufferMapping();
	musashi_reset(ROMBaseMac + 0x2a, 0x2000);
	for (;;) {
		update_irq();
		MAC030_EXECUTE();

#if PICO_ON_DEVICE	/* mac030: reuse mac030_poll's timestamp; avoid 2nd timer read & *1000 */
		if (__builtin_expect(mac030_last_us - report_us >= 1000000ull, 0)) {
			uint64_t dt_us = mac030_last_us - report_us;
			TimerCheckLostWakeup();
			fprintf(stderr, "musashi: %.2f MIPS est (hook %.2f)\n",
				(cycle_count - report_cycles) / 8.0 / dt_us,
				(double)(insn_count - report_count) / dt_us);
			report_cycles = cycle_count;
			DottReport();
			mac030_input_report();
			report_count = insn_count;
			report_us = mac030_last_us;
		}
#else
		t = now_ns();
		uint64_t sleep_ns = mips_cap_account(&cap, insn_count - last_count, t);
		last_count = insn_count;
		if (sleep_ns) {
			struct timespec ts = { (time_t)(sleep_ns / 1000000000ull),
					       (long)(sleep_ns % 1000000000ull) };
			nanosleep(&ts, NULL);
		}
		if (t - report_t >= 1000000000ull) {
			TimerCheckLostWakeup();
			static bool stall_dumped;
			if (watch_pos && !stall_dumped && t - watch_last_change_ns >= 3000000000ull) {
				stall_dumped = true;
				watch_dump_ring("stalled for 3s");
			}
			if (watch_addr != 0xffffffff)
				fprintf(stderr, "musashi: %.2f MIPS (cap %s) frames %u\n",
					(insn_count - report_count) * 1e3 / (t - report_t), cap_name,
					watch_zeroed - report_zeroed);
			else
				fprintf(stderr, "musashi: %.2f MIPS (cap %s)\n",
					(insn_count - report_count) * 1e3 / (t - report_t), cap_name);
			DottReport();
			report_zeroed = watch_zeroed;
			if (cap_file && read_cap_file(cap_file, cap_name, sizeof(cap_name))) {
				mips_cap_init(&cap, mips_cap_parse(cap_name), t);
				fprintf(stderr, "musashi: cap now %s\n", cap_name);
			}
			report_count = insn_count;
			report_t = t;
		}
#endif
	}
}


/*
 *  Run 68k code from an EMUL_OP routine until it reaches EXEC_RETURN.
 *  r->a[7] and r->sr are unused, as with the UAE glue.
 */

extern "C" int m68ki_initial_cycles;
extern "C" int m68ki_remaining_cycles;

static void run_until_exec_return(void)
{
	bool outer = exec_return;
	int outer_init = m68ki_initial_cycles;
	int outer_rem = m68ki_remaining_cycles;
	exec_return = false;
	while (!exec_return) {
		update_irq();
		MAC030_EXECUTE();
	}
	m68ki_initial_cycles = outer_init;
	m68ki_remaining_cycles = outer_rem;
	exec_return = outer;
}

static void load_regs(const M68kRegisters *r)
{
	for (int i = 0; i < 8; i++)
		m68k_set_reg((m68k_register_t)(M68K_REG_D0 + i), r->d[i]);
	for (int i = 0; i < 7; i++)
		m68k_set_reg((m68k_register_t)(M68K_REG_A0 + i), r->a[i]);
}

static void save_regs(M68kRegisters *r)
{
	for (int i = 0; i < 8; i++)
		r->d[i] = m68k_get_reg(NULL, (m68k_register_t)(M68K_REG_D0 + i));
	for (int i = 0; i < 7; i++)
		r->a[i] = m68k_get_reg(NULL, (m68k_register_t)(M68K_REG_A0 + i));
}

void Execute68kTrap(uint16 trap, struct M68kRegisters *r)
{
	uint32 oldpc = m68k_get_reg(NULL, M68K_REG_PC);
	load_regs(r);

	// Push the trap and EXEC_RETURN on the stack and run them from there
	uint32 sp = m68k_get_reg(NULL, M68K_REG_A7);
	sp -= 2;
	WriteMacInt16(sp, M68K_EXEC_RETURN);
	sp -= 2;
	WriteMacInt16(sp, trap);
	m68k_set_reg(M68K_REG_A7, sp);
	m68k_set_reg(M68K_REG_PC, sp);
	run_until_exec_return();

	m68k_set_reg(M68K_REG_A7, m68k_get_reg(NULL, M68K_REG_A7) + 4);
	m68k_set_reg(M68K_REG_PC, oldpc);
	save_regs(r);
}

void Execute68k(uint32 addr, struct M68kRegisters *r)
{
	uint32 oldpc = m68k_get_reg(NULL, M68K_REG_PC);
	load_regs(r);

	// Push EXEC_RETURN and a return address pointing at it
	uint32 sp = m68k_get_reg(NULL, M68K_REG_A7);
	sp -= 2;
	WriteMacInt16(sp, M68K_EXEC_RETURN);
	sp -= 4;
	WriteMacInt32(sp, sp + 4);
	m68k_set_reg(M68K_REG_A7, sp);
	m68k_set_reg(M68K_REG_PC, addr);
	run_until_exec_return();

	m68k_set_reg(M68K_REG_A7, m68k_get_reg(NULL, M68K_REG_A7) + 2);
	m68k_set_reg(M68K_REG_PC, oldpc);
	save_regs(r);
}


/*
 *  Register dump, used by main_unix.cpp's SIGSEGV and monitor handlers
 */

static void dumpstate(FILE *f, uaecptr *nextpc)
{
	char buf[100];
	uint32 pc = m68k_get_reg(NULL, M68K_REG_PC);
	for (int i = 0; i < 8; i++)
		fprintf(f, "D%d %08x  A%d %08x\n", i,
			m68k_get_reg(NULL, (m68k_register_t)(M68K_REG_D0 + i)), i,
			m68k_get_reg(NULL, (m68k_register_t)(M68K_REG_A0 + i)));
	unsigned int len = m68k_disassemble(buf, pc, M68K_CPU_TYPE_68030);
	fprintf(f, "SR %04x  PC %08x: %s\n", musashi_get_sr(), pc, buf);
	if (nextpc)
		*nextpc = pc + len;
}

void m68k_dumpstate(FILE *f, uaecptr *nextpc)
{
	dumpstate(f, nextpc);
}

void m68k_dumpstate(uaecptr *nextpc)
{
	dumpstate(stderr, nextpc);
}
