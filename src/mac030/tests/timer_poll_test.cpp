// SPDX-License-Identifier: GPL-2.0-or-later
/* Time Manager deadlines polled from the CPU loop (plan Task 3; Review Focus 2).
 * Links Basilisk's timer.cpp with a fake clock and a fake Execute68k. */
#include "sysdeps.h"
#include "cpu_emulation.h"
#include "main.h"
#include "timer.h"
extern "C" {
#include "check.h"
}

/* Fake clock (replaces the per-build mac030_now_us) */
static uint64_t fake_now;
extern "C" uint64_t mac030_now_us(void) { return fake_now; }

/* What timer.cpp needs from the rest of Basilisk */
uint32 InterruptFlags;
void SetInterruptFlag(uint32 f) { InterruptFlags |= f; }
void ClearInterruptFlag(uint32 f) { InterruptFlags &= ~f; }
void TriggerInterrupt(void) {}
static uint32 ran[8];
static int nran;
static uint32 reprime_task;	// a task whose routine primes itself again for 1ms
extern "C" void Execute68k(uint32 addr, M68kRegisters *r)
{
	(void)addr;
	if (nran < 8)
		ran[nran++] = r->a[1];
	if (r->a[1] == reprime_task)
		PrimeTime(reprime_task, -1000);
}

static uint8_t ram[65536];

enum { TASK_A = 0x1000, TASK_B = 0x1100, TASK_C = 0x1200 };

static void install(uint32 tm)
{
	memset(ram + tm, 0, 32);
	WriteMacInt32(tm + 6, 0x4000);	/* tmAddr: any nonzero routine */
	InsTime(tm, 0xA058);		/* plain InsTime */
}

/* Poll as the CPU loop does: when due, run the interrupt's TimerInterrupt. */
static bool poll_at(uint64_t us)
{
	fake_now = us;
	if (!TimerPollDue(fake_now))
		return false;
	TimerInterrupt();
	return true;
}

int main(void)
{
	memmap_t m = { ram, NULL, NULL, NULL, sizeof ram, 0 };
	memmap_init(&m);
	TimerInit();

	fake_now = 0;
	CHECK(!TimerPollDue(0));

	install(TASK_A); install(TASK_B);
	PrimeTime(TASK_A, 5);		/* 5 ms */
	PrimeTime(TASK_B, 2);		/* 2 ms */
	CHECK(!poll_at(1900));
	CHECK(poll_at(2000));
	CHECK(nran == 1 && ran[0] == TASK_B);
	CHECK(!poll_at(4999));
	CHECK(poll_at(5000));
	CHECK(nran == 2 && ran[1] == TASK_A);
	CHECK(!poll_at(100000));

	/* RmvTime before it fires: the next deadline is the other task's */
	nran = 0;
	fake_now = 200000;
	PrimeTime(TASK_A, 5);		/* due 205000 */
	PrimeTime(TASK_B, 2);		/* due 202000 */
	RmvTime(TASK_B);
	CHECK(!poll_at(202000));
	CHECK(poll_at(205000));
	CHECK(nran == 1 && ran[0] == TASK_A);

	/* A task that primes itself from inside TimerInterrupt is due again 1ms later */
	nran = 0;
	install(TASK_C);
	reprime_task = TASK_C;
	fake_now = 300000;
	PrimeTime(TASK_C, -500);	/* 500 us */
	CHECK(poll_at(300500));
	CHECK(nran == 1 && ran[0] == TASK_C);
	CHECK(!poll_at(301499));
	CHECK(poll_at(301500));
	CHECK(nran == 2);
	/* RmvTime on a task already past its deadline (its interrupt hasn't run):
	 * the remaining time written to tmCount is 0, as on the desktop */
	reprime_task = 0;
	RmvTime(TASK_C);
	enum { TASK_D = 0x1300 };
	install(TASK_D);
	fake_now = 400000;
	PrimeTime(TASK_D, 1);		/* due 401000 */
	fake_now = 401500;		/* 500 us overdue, not polled */
	RmvTime(TASK_D);
	CHECK(ReadMacInt32(TASK_D + 10) == 0);

	/* Extended Time Manager: RmvTime saves remaining negative microseconds as
	 * 32-bit int32 in tmCount; re-priming with PrimeTime(tm, 0) must read all
	 * 32 bits (not unsigned 16-bit high word 0xFFFF -> +65.5 s!) */
	enum { TASK_E = 0x1400 };
	memset(ram + TASK_E, 0, 32);
	WriteMacInt32(TASK_E + 6, 0x4000);
	InsTime(TASK_E, 0xA458);	/* InsXTime (bit 10 set -> qType bit 14) */
	fake_now = 500000;
	PrimeTime(TASK_E, -1000);	/* due 501000 */
	fake_now = 500400;		/* 600 us remaining */
	RmvTime(TASK_E);
	CHECK((int32)ReadMacInt32(TASK_E + 10) == -600);
	InsTime(TASK_E, 0xA458);
	nran = 0;
	PrimeTime(TASK_E, 0);		/* resume remaining -600 us from now (500400 -> 501000) */
	CHECK(!poll_at(500999));
	CHECK(poll_at(501000));
	CHECK(nran == 1 && ran[0] == TASK_E);

	/* TimerReset clears pending deadlines so TimerPollDue doesn't fire spuriously */
	fake_now = 600000;
	PrimeTime(TASK_E, 10);
	TimerReset();
	CHECK(!TimerPollDue(700000));
	return CHECK_DONE("timer_poll_test");
}
