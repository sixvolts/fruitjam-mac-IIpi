/* Host unit test for Basilisk II's serial_board.cpp (.AIn/.AOut driver). */
#include <assert.h>
#include <stdio.h>
#include <string.h>

#include "sysdeps.h"
#include "cpu_emulation.h"
#include "main.h"
#include "macos_util.h"
#include "serial.h"
#include "serial_defs.h"
#include "memmap.h"
#include "clock.h"
#include "serial_board.h"

/* Minimal mock Mac environment (16 KB RAM, fake Execute68kTrap for NewPtr/DTInstall) */
static uint8 fake_ram[16384];
static uint8 fake_rom[256];
static uint8 fake_scratch[MEMMAP_SCRATCH_SIZE];
static uint8 fake_fb[64];
static uint64_t fake_now = 1000000ull;

uint32 InterruptFlags;
void SetInterruptFlag(uint32 flag) { InterruptFlags |= flag; }
void ClearInterruptFlag(uint32 flag) { InterruptFlags &= ~flag; }
extern "C" uint64_t mac030_now_us(void) { return fake_now; }

static uint32 next_sys_ptr = 0x1000;
static uint32 last_dt_installed = 0;
static int dt_install_count = 0;
static int dispose_count = 0;

void Execute68kTrap(uint16 trap, struct M68kRegisters *r)
{
	if (trap == 0xa71e) {	// NewPtrSysClear
		uint32 sz = (r->d[0] + 3u) & ~3u;
		uint32 p = next_sys_ptr;
		next_sys_ptr += sz;
		memset(fake_ram + p, 0, sz);
		r->a[0] = p;
		r->d[0] = 0;
	} else if (trap == 0xa01f) {	// DisposePtr
		dispose_count++;
		r->d[0] = 0;
	} else if (trap == 0xa082) {	// DTInstall
		last_dt_installed = r->a[0];
		dt_install_count++;
		r->d[0] = 0;
	}
}

void Execute68k(uint32, struct M68kRegisters *) {}

/* Simple fake transport that feeds scripted RX bytes on demand */
static uint8 mock_rx[128];
static size_t mock_rx_len;
static bool mock_connected;

static int m_connect(void *, const char *, uint16_t) { mock_connected = true; return 0; }
static void m_close(void *) { mock_connected = false; }
static int m_poll_state(void *) { return mock_connected ? MODEM_TSTATE_CONNECTED : MODEM_TSTATE_CLOSED; }
static int m_read(void *, uint8_t *buf, size_t max_len)
{
	if (mock_rx_len > 0) {
		size_t n = mock_rx_len < max_len ? mock_rx_len : max_len;
		memcpy(buf, mock_rx, n);
		memmove(mock_rx, mock_rx + n, mock_rx_len - n);
		mock_rx_len -= n;
		return (int)n;
	}
	return mock_connected ? 0 : -1;
}
static int m_write(void *, const uint8_t *, size_t len) { return mock_connected ? (int)len : -1; }

static const modem_transport_t mock_tr = {
	m_connect, NULL, NULL, m_close, NULL, m_poll_state, m_read, m_write,
};

int main(void)
{
	memmap_t mm = { fake_ram, fake_rom, fake_scratch, fake_fb, sizeof fake_ram, sizeof fake_rom };
	memmap_init(&mm);

	SerialInit();
	mac030_modem_t *m = mac030_serial_modem();
	mac030_modem_set_transport(m, &mock_tr, NULL);

	const uint32 PB = 0x2000;
	const uint32 BUF = 0x2400;
	const uint32 DCE_IN = 0x2800;
	const uint32 DCE_OUT = 0x2900;

	/* Port B (.BIn/.BOut) stays closed */
	assert(SerialOpen(PB, DCE_IN, 2) == openErr);
	assert(SerialOpen(PB, DCE_OUT, 3) == openErr);

	/* Open Port A (.AIn = 0, .AOut = 1) */
	assert(SerialOpen(PB, DCE_IN, 0) == noErr);
	assert(SerialOpen(PB, DCE_OUT, 1) == noErr);

	/* Control: baud rate and handshake */
	WriteMacInt16(PB + csCode, kSERDBaudRate);
	WriteMacInt16(PB + csParam, 57600);
	assert(SerialControl(PB, DCE_OUT, 1) == noErr);
	assert(ReadMacInt16(PB + csParam) == 57600);

	WriteMacInt16(PB + csCode, kSERDVersion);
	assert(SerialStatus(PB, DCE_IN, 0) == noErr);
	assert(ReadMacInt16(PB + csParam) == 2);

	/* Write "ATE0\r" to .AOut -> immediately completes and queues "\r\nOK\r\n" */
	const char *cmd = "ATE0\r";
	memcpy(fake_ram + BUF, cmd, 5);
	WriteMacInt16(PB + ioTrap, 0);
	WriteMacInt32(PB + ioBuffer, BUF);
	WriteMacInt32(PB + ioReqCount, 5);
	assert(SerialPrime(PB, DCE_OUT, 1) == noErr);
	assert(ReadMacInt32(PB + ioActCount) == 5);

	/* SerGetBuf (kSERDInputCount) sees echoed "ATE0\r\r\nOK\r\n" = 11 bytes */
	WriteMacInt16(PB + csCode, kSERDInputCount);
	assert(SerialStatus(PB, DCE_IN, 0) == noErr);
	uint32 avail = ReadMacInt32(PB + csParam);
	assert(avail == 11);

	/* Synchronous read drains all 11 bytes immediately */
	WriteMacInt32(PB + ioBuffer, BUF);
	WriteMacInt32(PB + ioReqCount, avail);
	assert(SerialPrime(PB, DCE_IN, 0) == noErr);
	assert(ReadMacInt32(PB + ioActCount) == 11);
	assert(memcmp(fake_ram + BUF, "ATE0\r\r\nOK\r\n", 11) == 0);

	/* Dial via .AOut -> goes online, DCD asserts */
	const char *dial = "ATDT 100.64.0.2:2323\r";
	memcpy(fake_ram + BUF, dial, strlen(dial));
	WriteMacInt32(PB + ioBuffer, BUF);
	WriteMacInt32(PB + ioReqCount, (uint32)strlen(dial));
	assert(SerialPrime(PB, DCE_OUT, 1) == noErr);

	WriteMacInt16(PB + csCode, kSERDStatus);
	assert(SerialStatus(PB, DCE_IN, 0) == noErr);
	uint8 mstat = ReadMacInt8(PB + csParam + staModemStatus);
	assert((mstat & dcdEvent) != 0);
	assert((mstat & ctsEvent) != 0);

	/* Drain CONNECT message */
	WriteMacInt16(PB + csCode, kSERDInputCount);
	assert(SerialStatus(PB, DCE_IN, 0) == noErr);
	uint32 clen = ReadMacInt32(PB + csParam);
	WriteMacInt32(PB + ioBuffer, BUF);
	WriteMacInt32(PB + ioReqCount, clen);
	assert(SerialPrime(PB, DCE_IN, 0) == noErr);

	/* Async read when RX is empty -> returns ioInProgress (1) */
	WriteMacInt16(PB + ioTrap, 1 << asyncTrpBit);
	WriteMacInt32(PB + ioBuffer, BUF);
	WriteMacInt32(PB + ioReqCount, 4);
	assert(SerialPrime(PB, DCE_IN, 0) == ioInProgress);

	/* Peer sends 4 bytes; poll triggers INTFLAG_SERIAL; SerialInterrupt installs DT */
	memcpy(mock_rx, "WC2!", 4);
	mock_rx_len = 4;
	fake_now += 2000;
	assert(mac030_serial_poll(fake_now));
	SerialInterrupt();
	assert(dt_install_count == 1);
	assert(ReadMacInt32(PB + ioActCount) == 4);
	assert(memcmp(fake_ram + BUF, "WC2!", 4) == 0);
	assert(ReadMacInt32(last_dt_installed + serdtResult) == noErr);
	assert(ReadMacInt32(last_dt_installed + serdtDCE) == DCE_IN);

	/* KillIO cancels a pending read */
	WriteMacInt32(PB + ioBuffer, BUF);
	WriteMacInt32(PB + ioReqCount, 8);
	assert(SerialPrime(PB, DCE_IN, 0) == ioInProgress);
	WriteMacInt16(PB + csCode, 1);	// KillIO
	assert(SerialControl(PB, DCE_IN, 0) == noErr);
	WriteMacInt16(PB + csCode, kSERDStatus);
	assert(SerialStatus(PB, DCE_IN, 0) == noErr);
	assert(ReadMacInt8(PB + csParam + staRdPend) == 0);

	/* Negate DTR hangs up call and drops DCD */
	WriteMacInt16(PB + csCode, kSERDNegateDTR);
	assert(SerialControl(PB, DCE_OUT, 1) == noErr);
	WriteMacInt16(PB + csCode, kSERDGetDCD);
	assert(SerialStatus(PB, DCE_IN, 0) == noErr);
	assert(ReadMacInt8(PB + csParam) == 0);

	/* Close both drivers disposes both DT blocks */
	assert(SerialClose(PB, DCE_IN, 0) == noErr);
	assert(SerialClose(PB, DCE_OUT, 1) == noErr);
	assert(dispose_count == 2);

	printf("serial_test: ok\n");
	return 0;
}
