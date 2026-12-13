/*
 *  cpu_emulation.h - CPU interface for the Musashi core (pico-mac PLAN-030 A2)
 *
 *  Same interface as uae_cpu_2021/cpu_emulation.h, so the rest of
 *  Basilisk II builds unchanged.  Basilisk II on macOS uses
 *  DIRECT_ADDRESSING: Mac address = host address - MEMBaseDiff.
 *
 *  Basilisk II (C) 1997-2008 Christian Bauer.  GPLv2 or later.
 */

#ifndef CPU_EMULATION_H
#define CPU_EMULATION_H

#include <string.h>

typedef uint32 uaecptr;

// RAM and ROM pointers (allocated and set by main_*.cpp)
extern uint32 RAMBaseMac;	// RAM base (Mac address space)
extern uint8 *RAMBaseHost;	// RAM base (host address space)
extern uint32 RAMSize;		// Size of RAM
extern uint32 ROMBaseMac;	// ROM base (Mac address space)
extern uint8 *ROMBaseHost;	// ROM base (host address space)
extern uint32 ROMSize;		// Size of ROM

extern uintptr MEMBaseDiff;	// Mac address + MEMBaseDiff = host address

// Mac frame buffer (allocated by VideoInit())
const uint32 MacFrameBaseMac = 0xa0000000;
extern uint8 *MacFrameBaseHost;
extern uint32 MacFrameSize;
extern int MacFrameLayout;

enum {
	FLAYOUT_NONE,
	FLAYOUT_DIRECT,
	FLAYOUT_HOST_555,
	FLAYOUT_HOST_565,
	FLAYOUT_HOST_888
};

// Mac memory access from host code (drivers, ROM patches).  These are only
// used for addresses Basilisk II itself allocated, so no range checks.
#if MAC030
/* mac030: RAM, ROM, scratch and frame buffer are separate host blocks on the
 * board, so addresses go through the four-region map (src/mac030/memmap.h). */
#include "memmap.h"
static inline uint8 *Mac2HostAddr(uint32 addr) {return memmap_mac2host(addr, 1);}
static inline uint32 Host2MacAddr(uint8 *addr) {return memmap_host2mac(addr);}
#else
static inline uint8 *Mac2HostAddr(uint32 addr) {return (uint8 *)(MEMBaseDiff + addr);}
static inline uint32 Host2MacAddr(uint8 *addr) {return (uint32)((uintptr)addr - MEMBaseDiff);}
#endif

static inline uint32 ReadMacInt32(uint32 addr) {uint8 *p = Mac2HostAddr(addr); return ((uint32)p[0] << 24) | ((uint32)p[1] << 16) | ((uint32)p[2] << 8) | p[3];}
static inline uint32 ReadMacInt16(uint32 addr) {uint8 *p = Mac2HostAddr(addr); return (p[0] << 8) | p[1];}
static inline uint32 ReadMacInt8(uint32 addr) {return *Mac2HostAddr(addr);}
static inline void WriteMacInt32(uint32 addr, uint32 l) {uint8 *p = Mac2HostAddr(addr); p[0] = l >> 24; p[1] = l >> 16; p[2] = l >> 8; p[3] = l;}
static inline void WriteMacInt16(uint32 addr, uint32 w) {uint8 *p = Mac2HostAddr(addr); p[0] = w >> 8; p[1] = w;}
static inline void WriteMacInt8(uint32 addr, uint32 b) {*Mac2HostAddr(addr) = b;}

static inline void *Mac_memset(uint32 addr, int c, size_t n) {return memset(Mac2HostAddr(addr), c, n);}
static inline void *Mac2Host_memcpy(void *dest, uint32 src, size_t n) {return memcpy(dest, Mac2HostAddr(src), n);}
static inline void *Host2Mac_memcpy(uint32 dest, const void *src, size_t n) {return memcpy(Mac2HostAddr(dest), src, n);}
static inline void *Mac2Mac_memcpy(uint32 dest, uint32 src, size_t n) {return memcpy(Mac2HostAddr(dest), Mac2HostAddr(src), n);}

// 680x0 emulation
extern bool Init680x0(void);
extern void Exit680x0(void);
extern void Start680x0(void);		// Reset and start 680x0 (doesn't return)
extern void InitFrameBufferMapping(void);

struct M68kRegisters;
extern "C" void Execute68k(uint32 addr, M68kRegisters *r);	// Execute 68k code from EMUL_OP routine
extern "C" void Execute68kTrap(uint16 trap, M68kRegisters *r);	// Execute MacOS 68k trap from EMUL_OP routine

extern void TriggerInterrupt(void);	// Trigger interrupt level 1 (InterruptFlags must be set first)
extern void TriggerNMI(void);		// Trigger interrupt level 7

#endif
