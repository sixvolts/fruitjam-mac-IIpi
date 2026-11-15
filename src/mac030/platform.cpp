// SPDX-License-Identifier: GPL-2.0-or-later
/* What Basilisk II's main.h asks of the platform, for the 030 machine:
 * single-threaded, so the interrupt flags and mutexes need no locking.
 * Replaces the corresponding parts of Unix/main_unix.cpp. */
#include "sysdeps.h"
#include "main.h"
#include "timer.h"
#include "rom030.h"
#include "xpram.h"
#include "clock.h"
#include "msgscreen.h"

const rom_patch_state_t *mac030_rom_state;	// the ROM header's state, set by the build before InitAll

int CPUType;
bool CPUIs68060;
int FPUType;
bool TwentyFourBitAddressing;
uint8 *ScratchMem;		// set by the build from the memory map (scratch + 32KB)
bool tick_inhibit;
char *vde_sock;

uint32 InterruptFlags;
void SetInterruptFlag(uint32 flag) { InterruptFlags |= flag; }
void ClearInterruptFlag(uint32 flag) { InterruptFlags &= ~flag; }

void FlushCodeCache(void *, uint32) {}

struct B2_mutex { int unused; };
B2_mutex *B2_create_mutex(void) { return new B2_mutex; }
void B2_lock_mutex(B2_mutex *) {}
void B2_unlock_mutex(B2_mutex *) {}
void B2_delete_mutex(B2_mutex *mutex) { delete mutex; }

void idle_wait(void) {}
void idle_resume(void) {}

// Per build, after XPRAM and the clock are saved: why is a MAC030_STOP_
// value (msgscreen.h).  The host exits; the board shows a message screen
// and restarts on a key.
extern "C" void mac030_quit(int why);

void ErrorAlert(const char *text) { printf("mac030: ERROR: %s\n", text); }
void WarningAlert(const char *text) { printf("mac030: warning: %s\n", text); }
bool ChoiceAlert(const char *text, const char *, const char *) { printf("mac030: %s\n", text); return false; }

static void stop(int why)
{
	SaveXPRAM();
	mac030_rtc_flush();
	mac030_quit(why);
}

// Everything but Shut Down that ends the emulation: fatal errors
void QuitEmulator(void)
{
	printf("mac030: the emulator stopped\n");
	stop(MAC030_STOP_ERROR);
}

// The Mac's Shut Down (emul_op.cpp's M68K_EMUL_OP_SHUTDOWN)
void mac030_shut_down(void)
{
	printf("mac030: the Mac shut down\n");
	stop(MAC030_STOP_SHUT_DOWN);
}
