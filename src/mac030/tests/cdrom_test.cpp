// SPDX-License-Identifier: GPL-2.0-or-later
/* Multi-CD .AppleCD unit test: verifies InsertNewDriverUnit(), drive-number
 * and driver-refNum lookup (including Warcraft II's ioVRefNum = 1 convention),
 * ReadTOC, VerifyTheDisc, CDROMPrime, and WhoIsThere with two CD images. */
#include "sysdeps.h"
#include "cpu_emulation.h"
#include "main.h"
#include "macos_util.h"
#include "prefs.h"
#include "sys.h"
#include "cdrom.h"
#include <string.h>
extern "C" {
#include "check.h"
}

static uint8_t ram[65536];
static uint32_t heap_bump = 0x4000;

/* Two fake CDs with distinct lead-out MSF and distinct block 0 payloads */
struct FakeCD {
	uint8_t tag;
	uint8_t lead_m, lead_s, lead_f;
};
static FakeCD fake_cds[2] = {
	{ 0xA1, 12, 34, 56 },
	{ 0xB2, 55, 22, 11 },
};

/* Minimal Prefs stubs */
bool PrefsFindBool(const char *name) { return strcmp(name, "nocdrom") == 0 ? false : false; }
const char *PrefsFindString(const char *name, int index)
{
	if (strcmp(name, "cdrom") != 0)
		return NULL;
	if (index == 0) return "cd1.toast";
	if (index == 1) return "cd2.toast";
	return NULL;
}

/* Minimal Sys_* stubs */
void SysAddCDROMPrefs(void) {}
void *Sys_open(const char *name, bool, bool)
{
	if (!strcmp(name, "cd1.toast")) return &fake_cds[0];
	if (!strcmp(name, "cd2.toast")) return &fake_cds[1];
	return NULL;
}
void Sys_close(void *) {}
size_t Sys_read(void *arg, void *buffer, loff_t offset, size_t length)
{
	FakeCD *cd = (FakeCD *)arg;
	if (!cd || offset < 0) return 0;
	memset(buffer, cd->tag, length);
	return length;
}
size_t Sys_write(void *, void *, loff_t, size_t) { return 0; }
loff_t SysGetFileSize(void *) { return 64 * 2048; }
void SysEject(void *) {}
bool SysFormat(void *) { return false; }
bool SysIsReadOnly(void *) { return true; }
bool SysIsFixedDisk(void *) { return false; }
bool SysIsDiskInserted(void *arg) { return arg != NULL; }
void SysPreventRemoval(void *) {}
void SysAllowRemoval(void *) {}
bool SysCDReadTOC(void *arg, uint8 *toc)
{
	FakeCD *cd = (FakeCD *)arg;
	if (!cd || !toc) return false;
	memset(toc, 0, 804);
	toc[1] = 18;
	toc[2] = 1; toc[3] = 1;
	toc[5] = 0x14; toc[6] = 1; toc[10] = 2;
	toc[13] = 0x14; toc[14] = 0xaa;
	toc[17] = cd->lead_m; toc[18] = cd->lead_s; toc[19] = cd->lead_f;
	return true;
}
bool SysCDGetPosition(void *, uint8 *) { return false; }
bool SysCDPlay(void *, uint8, uint8, uint8, uint8, uint8, uint8) { return false; }
bool SysCDPause(void *) { return false; }
bool SysCDResume(void *) { return false; }
bool SysCDStop(void *, uint8, uint8, uint8) { return true; }
bool SysCDScan(void *, uint8, uint8, uint8, bool) { return false; }
void SysCDSetVolume(void *, uint8, uint8) {}
void SysCDGetVolume(void *, uint8 &l, uint8 &r) { l = r = 0xff; }

/* Minimal Mac OS trap stubs for CDROMOpen / InsertNewDriverUnit */
static int next_drive_num = 2; /* simulate drive 1 already occupied by hd.img */
static uint16_t added_drv[4];
static int16_t added_ref[4];
static int n_added;

int FindFreeDriveNumber(int) { return next_drive_num++; }
void CDROMOpenDone(void) {}
void Execute68kTrap(uint16 trap, M68kRegisters *r)
{
	switch (trap) {
		case 0xa71e: { /* NewPtrSysClear */
			uint32_t sz = (r->d[0] + 3u) & ~3u;
			uint32_t ptr = heap_bump;
			heap_bump += sz;
			memset(ram + ptr, 0, sz);
			r->a[0] = ptr;
			break;
		}
		case 0xa01f: /* DisposePtr */
			break;
		case 0xa04e: /* AddDrive */
			if (n_added < 4) {
				added_drv[n_added] = (uint16_t)(r->d[0] >> 16);
				added_ref[n_added] = (int16_t)(r->d[0] & 0xffff);
				n_added++;
			}
			break;
		default:
			break;
	}
}

static int16 call_read_toc_leadout(int16 vref, int16 ref, uint8_t &m, uint8_t &s, uint8_t &f)
{
	const uint32 pb = 0x2000;
	const uint32 dce = 0x2200;
	memset(ram + pb, 0, 128);
	WriteMacInt16(pb + ioVRefNum, (uint16)vref);
	WriteMacInt16(pb + ioRefNum, (uint16)ref);
	WriteMacInt16(pb + csCode, 100);
	WriteMacInt16(pb + csParam, 2); /* action 2: lead-out MSF in BCD */
	int16 err = CDROMControl(pb, dce);
	m = ReadMacInt8(pb + csParam);
	s = ReadMacInt8(pb + csParam + 1);
	f = ReadMacInt8(pb + csParam + 2);
	return err;
}

int main(void)
{
	memmap_t m = { ram, NULL, NULL, NULL, sizeof ram, 0 };
	memmap_init(&m);

	/* Seed a 64-entry Unit Table at 0x1000 with .AppleCD's DCE handle at slot ~CDROMRefNum (61) */
	const uint32 utbl = 0x1000;
	const uint32 dce_handle = 0x1800;
	WriteMacInt32(0x11c, utbl);
	WriteMacInt16(0x1d2, 64);
	WriteMacInt32(utbl + (~CDROMRefNum) * 4, dce_handle);

	CDROMInit();
	CHECK(CDROMOpen(0x2000, 0x2200) == noErr);
	CHECK(n_added == 2);
	CHECK(added_drv[0] == 2 && added_ref[0] == CDROMRefNum);
	CHECK(added_drv[1] == 3 && added_ref[1] != CDROMRefNum && added_ref[1] != 0);

	int16 ref1 = added_ref[0];
	int16 ref2 = added_ref[1];
	/* Both unit table slots must carry .AppleCD's DCE handle */
	uint32 cur_utbl = ReadMacInt32(0x11c);
	CHECK(ReadMacInt32(cur_utbl + (~ref1) * 4) == dce_handle);
	CHECK(ReadMacInt32(cur_utbl + (~ref2) * 4) == dce_handle);

	/* VerifyTheDisc (csCode 5) with Warcraft II's ioVRefNum = 1 convention */
	const uint32 pb = 0x2000, dce = 0x2200;
	for (int i = 0; i < 2; i++) {
		memset(ram + pb, 0, 128);
		WriteMacInt16(pb + ioVRefNum, 1);
		WriteMacInt16(pb + ioRefNum, (uint16)(i == 0 ? ref1 : ref2));
		WriteMacInt16(pb + csCode, 5);
		CHECK(CDROMControl(pb, dce) == noErr);
	}

	/* ReadTOC lead-out (BCD) distinguishes CD1 (12:34:56) vs CD2 (55:22:11) */
	uint8_t bm, bs, bf;
	CHECK(call_read_toc_leadout(2, ref1, bm, bs, bf) == noErr);
	CHECK(bm == 0x12 && bs == 0x34 && bf == 0x56);
	CHECK(call_read_toc_leadout(3, ref2, bm, bs, bf) == noErr);
	CHECK(bm == 0x55 && bs == 0x22 && bf == 0x11);
	/* Warcraft II convention: ioVRefNum = 1 + volume's ioVDRefNum routes to the right CD */
	CHECK(call_read_toc_leadout(1, ref1, bm, bs, bf) == noErr);
	CHECK(bm == 0x12 && bs == 0x34 && bf == 0x56);
	CHECK(call_read_toc_leadout(1, ref2, bm, bs, bf) == noErr);
	CHECK(bm == 0x55 && bs == 0x22 && bf == 0x11);
	/* ioVRefNum = 0 + ref2 also routes to CD2 */
	CHECK(call_read_toc_leadout(0, ref2, bm, bs, bf) == noErr);
	CHECK(bm == 0x55 && bs == 0x22 && bf == 0x11);
	/* Unknown drive + unknown refNum fails with nsDrvErr */
	CHECK(call_read_toc_leadout(9, -99, bm, bs, bf) == nsDrvErr);

	/* CDROMPrime reads distinct payloads from CD1 and CD2 */
	const uint32 buf = 0x3000;
	for (int i = 0; i < 2; i++) {
		memset(ram + pb, 0, 128);
		memset(ram + buf, 0, 512);
		WriteMacInt16(pb + ioTrap, aRdCmd);
		WriteMacInt16(pb + ioVRefNum, (uint16)(i == 0 ? 2 : 3));
		WriteMacInt16(pb + ioRefNum, (uint16)(i == 0 ? ref1 : ref2));
		WriteMacInt32(pb + ioBuffer, buf);
		WriteMacInt32(pb + ioReqCount, 512);
		WriteMacInt32(dce + dCtlPosition, 0);
		CHECK(CDROMPrime(pb, dce) == noErr);
		CHECK(ReadMacInt32(pb + ioActCount) == 512);
		CHECK(ram[buf] == fake_cds[i].tag && ram[buf + 511] == fake_cds[i].tag);
	}

	/* WhoIsThere (csCode 97) reports both drive 2 and drive 3 */
	memset(ram + pb, 0, 128);
	WriteMacInt16(pb + ioVRefNum, 1);
	WriteMacInt16(pb + ioRefNum, (uint16)ref1);
	WriteMacInt16(pb + csCode, 97);
	CHECK(CDROMStatus(pb, dce) == noErr);
	CHECK(ReadMacInt8(pb + csParam + 1) == ((1 << 2) | (1 << 3)));

	CDROMExit();
	printf("cdrom_test: ok\n");
	return 0;
}
