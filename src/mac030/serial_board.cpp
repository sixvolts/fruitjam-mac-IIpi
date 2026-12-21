// SPDX-License-Identifier: GPL-2.0-or-later
/* Basilisk II serial driver for the 030 machine: exposes the portable Hayes
 * virtual modem (modem.c) on Mac Modem port A (.AIn / .AOut).  Printer port B
 * (.BIn / .BOut) stays closed (openErr) so LocalTalk does not probe it. */
#include "sysdeps.h"
#include "cpu_emulation.h"
#include "main.h"
#include "macos_util.h"
#include "serial.h"
#include "serial_defs.h"
#include "memmap.h"
#include "clock.h"
#include "serial_board.h"

#include <string.h>

static mac030_modem_t modem_inst;
static bool modem_inited;

static bool in_open, out_open;
static uint32 input_dt, output_dt;

static bool read_pending;
static uint32 read_pb, read_dce, read_buf, read_req, read_got;

static bool write_pending;
static uint32 write_pb, write_dce, write_buf, write_req, write_sent;

static uint64_t last_poll_us;
static uint32 baud_rate = 57600;

extern "C" mac030_modem_t *mac030_serial_modem(void)
{
	if (!modem_inited) {
		mac030_modem_init(&modem_inst, NULL, NULL);
		modem_inited = true;
	}
	return &modem_inst;
}

static uint32 alloc_serdt(void)
{
	M68kRegisters r;
	memset(&r, 0, sizeof r);
	r.d[0] = SIZEOF_serdt;
	Execute68kTrap(0xa71e, &r);	// NewPtrSysClear
	uint32 dt = r.a[0];
	if (!dt)
		return 0;
	/* Deferred Task stub at dt + serdtCode:
	 *   move.l (a1)+, d0     ; result
	 *   move.l (a1), a1      ; dce
	 *   move.l $08fc, -(sp)  ; jIODone
	 *   rts */
	WriteMacInt16(dt + serdtCode + 0, 0x2019);
	WriteMacInt16(dt + serdtCode + 2, 0x2251);
	WriteMacInt16(dt + serdtCode + 4, 0x2f38);
	WriteMacInt16(dt + serdtCode + 6, 0x08fc);
	WriteMacInt16(dt + serdtCode + 8, 0x4e75);
	WriteMacInt16(dt + qType, dtQType);
	WriteMacInt16(dt + dtFlags, 0);
	WriteMacInt32(dt + dtAddr, dt + serdtCode);
	WriteMacInt32(dt + dtParam, dt + serdtResult);
	return dt;
}

static void free_serdt(uint32 &dt)
{
	if (!dt)
		return;
	M68kRegisters r;
	memset(&r, 0, sizeof r);
	r.a[0] = dt;
	Execute68kTrap(0xa01f, &r);	// DisposePtr
	dt = 0;
}

static void install_serdt(uint32 dt, int32 result, uint32 dce)
{
	if (!dt)
		return;
	WriteMacInt32(dt + serdtResult, (uint32)result);
	WriteMacInt32(dt + serdtDCE, dce);
	M68kRegisters r;
	memset(&r, 0, sizeof r);
	r.a[0] = dt;
	Execute68kTrap(0xa082, &r);	// DTInstall
}

static size_t copy_rx_to_mac(mac030_modem_t *m, uint32 dst_mac, size_t want)
{
	if (want == 0)
		return 0;
	uint8 *dst = memmap_mac2host(dst_mac, (uint32)want);
	if (dst)
		return mac030_modem_rx_read(m, dst, want);
	/* Fallback byte-by-byte if buffer crosses a region boundary */
	size_t total = 0;
	while (total < want) {
		uint8 tmp[64];
		size_t chunk = want - total < sizeof tmp ? want - total : sizeof tmp;
		size_t got = mac030_modem_rx_read(m, tmp, chunk);
		if (got == 0)
			break;
		for (size_t i = 0; i < got; i++)
			WriteMacInt8(dst_mac + (uint32)(total + i), tmp[i]);
		total += got;
	}
	return total;
}

static size_t copy_mac_to_tx(mac030_modem_t *m, uint32 src_mac, size_t len, uint64_t now_us)
{
	if (len == 0)
		return 0;
	const uint8 *src = memmap_mac2host(src_mac, (uint32)len);
	if (src)
		return mac030_modem_tx(m, src, len, now_us);
	size_t total = 0;
	while (total < len) {
		uint8 tmp[64];
		size_t chunk = len - total < sizeof tmp ? len - total : sizeof tmp;
		for (size_t i = 0; i < chunk; i++)
			tmp[i] = ReadMacInt8(src_mac + (uint32)(total + i));
		size_t sent = mac030_modem_tx(m, tmp, chunk, now_us);
		total += sent;
		if (sent < chunk)
			break;
	}
	return total;
}

extern "C" void mac030_serial_reset(void)
{
	in_open = out_open = false;
	input_dt = output_dt = 0;
	read_pending = write_pending = false;
	last_poll_us = 0;
	if (modem_inited)
		mac030_modem_reset(&modem_inst);
}

void SerialInit(void)
{
	(void)mac030_serial_modem();
	in_open = out_open = false;
	input_dt = output_dt = 0;
	read_pending = write_pending = false;
	last_poll_us = 0;
}

void SerialExit(void)
{
	mac030_serial_reset();
}

int16 SerialOpen(uint32 pb, uint32 dce, int port)
{
	(void)pb;
	(void)dce;
	if (port != 0 && port != 1)
		return openErr;
	mac030_modem_t *m = mac030_serial_modem();
	if (port == 0) {
		if (!input_dt)
			input_dt = alloc_serdt();
		in_open = true;
	} else {
		if (!output_dt)
			output_dt = alloc_serdt();
		out_open = true;
	}
	mac030_modem_set_dtr(m, true, mac030_now_us());
	return noErr;
}

int16 SerialPrime(uint32 pb, uint32 dce, int port)
{
	if (port != 0 && port != 1)
		return notOpenErr;
	mac030_modem_t *m = mac030_serial_modem();
	uint32 buf_mac = ReadMacInt32(pb + ioBuffer);
	uint32 req = ReadMacInt32(pb + ioReqCount);
	bool immediate = (ReadMacInt16(pb + ioTrap) & (1u << noQueueBit)) != 0;
	WriteMacInt32(pb + ioActCount, 0);
	if (req == 0)
		return noErr;

	uint64_t now = mac030_now_us();

	if (port == 0) {
		if (!in_open)
			return notOpenErr;
		mac030_modem_poll(m, now);
		size_t got = copy_rx_to_mac(m, buf_mac, req);
		if (got >= req || immediate) {
			WriteMacInt32(pb + ioActCount, (uint32)got);
			return noErr;
		}
		read_pending = true;
		read_pb = pb;
		read_dce = dce;
		read_buf = buf_mac;
		read_req = req;
		read_got = (uint32)got;
		return ioInProgress;
	}

	if (!out_open)
		return notOpenErr;
	size_t sent = copy_mac_to_tx(m, buf_mac, req, now);
	if (read_pending && mac030_modem_rx_avail(m) > 0)
		SetInterruptFlag(INTFLAG_SERIAL);
	if (sent >= req || immediate) {
		WriteMacInt32(pb + ioActCount, (uint32)sent);
		return noErr;
	}
	write_pending = true;
	write_pb = pb;
	write_dce = dce;
	write_buf = buf_mac;
	write_req = req;
	write_sent = (uint32)sent;
	return ioInProgress;
}

int16 SerialControl(uint32 pb, uint32 dce, int port)
{
	(void)dce;
	if (port != 0 && port != 1)
		return notOpenErr;
	mac030_modem_t *m = mac030_serial_modem();
	uint16 code = ReadMacInt16(pb + csCode);
	uint64_t now = mac030_now_us();

	switch (code) {
	case 1:		// KillIO
		if (port == 0)
			read_pending = false;
		else
			write_pending = false;
		return noErr;

	case kSERDConfiguration:
	case kSERDInputBuffer:
	case kSERDSerHShake:
	case kSERDClearBreak:
	case kSERDSetBreak:
	case kSERDHandshake:
	case kSERDClockMIDI:
	case kSERDMiscOptions:
	case kSERDSetPEChar:
	case kSERDSetPEAltChar:
	case kSERDSetXOffFlag:
	case kSERDClearXOffFlag:
	case kSERDSendXOn:
	case kSERDSendXOnOut:
	case kSERDSendXOff:
	case kSERDSendXOffOut:
	case kSERDHandshakeRS232:
	case kSERDStickParity:
	case kSERDAssertRTS:
	case kSERDNegateRTS:
	case kSERDSetHighSpeed:
	case kSERDSetPollWrite:
		return noErr;

	case kSERDBaudRate: {
		uint16 req_baud = ReadMacInt16(pb + csParam);
		if (req_baud)
			baud_rate = req_baud;
		WriteMacInt16(pb + csParam, (uint16)baud_rate);
		return noErr;
	}
	case kSERD115KBaud:
		baud_rate = 115200;
		return noErr;
	case kSERD230KBaud:
		baud_rate = 230400;
		return noErr;

	case kSERDAssertDTR:
		mac030_modem_set_dtr(m, true, now);
		return noErr;
	case kSERDNegateDTR:
		mac030_modem_set_dtr(m, false, now);
		if (read_pending && mac030_modem_rx_avail(m) > 0)
			SetInterruptFlag(INTFLAG_SERIAL);
		return noErr;
	case kSERDResetChannel:
		mac030_modem_rx_clear(m);
		return noErr;

	case (uint16)goodbye:
		return noErr;

	default:
		return controlErr;
	}
}

int16 SerialStatus(uint32 pb, uint32 dce, int port)
{
	(void)dce;
	if (port != 0 && port != 1)
		return notOpenErr;
	mac030_modem_t *m = mac030_serial_modem();
	uint16 code = ReadMacInt16(pb + csCode);
	uint64_t now = mac030_now_us();

	switch (code) {
	case kSERDInputCount:
		mac030_modem_poll(m, now);
		WriteMacInt32(pb + csParam, (uint32)mac030_modem_rx_avail(m));
		return noErr;

	case kSERDStatus: {
		mac030_modem_poll(m, now);
		uint8 mstat = 0;
		if (mac030_modem_get_dcd(m)) mstat |= dcdEvent;
		if (mac030_modem_get_ri(m))  mstat |= riEvent;
		if (mac030_modem_get_cts(m)) mstat |= ctsEvent;
		if (mac030_modem_get_dsr(m)) mstat |= dsrEvent;
		WriteMacInt8(pb + csParam + staCumErrs, 0);
		WriteMacInt8(pb + csParam + staXOffSent, m->dtr ? 0 : dtrNegated);
		WriteMacInt8(pb + csParam + staRdPend, read_pending ? 1 : 0);
		WriteMacInt8(pb + csParam + staWrPend, write_pending ? 1 : 0);
		WriteMacInt8(pb + csParam + staCtsHold, 0);
		WriteMacInt8(pb + csParam + staXOffHold, 0);
		WriteMacInt8(pb + csParam + staDsrHold, 0);
		WriteMacInt8(pb + csParam + staModemStatus, mstat);
		return noErr;
	}

	case kSERDVersion:
		WriteMacInt16(pb + csParam, 2);
		return noErr;

	case kSERDGetDCD:
		mac030_modem_poll(m, now);
		WriteMacInt8(pb + csParam, mac030_modem_get_dcd(m) ? 1 : 0);
		return noErr;

	default:
		return statusErr;
	}
}

int16 SerialClose(uint32 pb, uint32 dce, int port)
{
	(void)pb;
	(void)dce;
	if (port != 0 && port != 1)
		return noErr;
	if (port == 0) {
		in_open = false;
		read_pending = false;
		free_serdt(input_dt);
	} else {
		out_open = false;
		write_pending = false;
		free_serdt(output_dt);
	}
	if (!in_open && !out_open && modem_inited)
		mac030_modem_set_dtr(&modem_inst, false, mac030_now_us());
	return noErr;
}

extern "C" bool MAC030_FAST(mac030_serial_poll)(uint64_t now_us)
{
	if (!in_open && !out_open)
		return false;
	/* Poll at ~1 kHz (every 1000 us) for low Warcraft II / SSH latency */
	if (now_us - last_poll_us < 1000u)
		return false;
	last_poll_us = now_us;
	mac030_modem_t *m = mac030_serial_modem();
	mac030_modem_poll(m, now_us);
	if (read_pending && mac030_modem_rx_avail(m) > 0)
		return true;
	if (write_pending)
		return true;
	return false;
}

void SerialInterrupt(void)
{
	mac030_modem_t *m = mac030_serial_modem();
	uint64_t now = mac030_now_us();

	if (read_pending && mac030_modem_rx_avail(m) > 0) {
		size_t got = copy_rx_to_mac(m, read_buf + read_got, read_req - read_got);
		read_got += (uint32)got;
		if (read_got >= read_req) {
			uint32 pb = read_pb;
			uint32 dce = read_dce;
			uint32 act = read_got;
			read_pending = false;
			WriteMacInt32(pb + ioActCount, act);
			install_serdt(input_dt, noErr, dce);
		}
	}

	if (write_pending) {
		size_t sent = copy_mac_to_tx(m, write_buf + write_sent, write_req - write_sent, now);
		write_sent += (uint32)sent;
		if (write_sent >= write_req) {
			uint32 pb = write_pb;
			uint32 dce = write_dce;
			uint32 act = write_sent;
			write_pending = false;
			WriteMacInt32(pb + ioActCount, act);
			install_serdt(output_dt, noErr, dce);
		}
	}
}
