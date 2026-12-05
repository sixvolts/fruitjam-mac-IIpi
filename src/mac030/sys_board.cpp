// SPDX-License-Identifier: GPL-2.0-or-later
/* Basilisk II's Sys_* disk calls on the file interface (files.h).  The 030
 * machine supports fixed disk images (.img) and read-only CD-ROM images
 * (.iso/.toast) through .AppleCD. */
#include "sysdeps.h"
#include "sys.h"
#include "files.h"

struct mac030_fh {
	void *f;
	bool read_only;
	bool is_cdrom;
	uint8 cd_vol_l, cd_vol_r;
};

void SysInit(void) {}
void SysExit(void) {}
void SysAddFloppyPrefs(void) {}
void SysAddDiskPrefs(void) {}
void SysAddCDROMPrefs(void) {}
void SysAddSerialPrefs(void) {}

void *Sys_open(const char *name, bool read_only, bool is_cdrom)
{
	if (!name)
		return NULL;
	bool ro;
	void *f = mf_open(name, !(read_only || is_cdrom), &ro);
	if (!f)
		return NULL;
	mac030_fh *fh = new mac030_fh;
	fh->f = f;
	fh->read_only = ro || is_cdrom;
	fh->is_cdrom = is_cdrom;
	fh->cd_vol_l = fh->cd_vol_r = 0xff;
	return fh;
}

void Sys_close(void *arg)
{
	mac030_fh *fh = (mac030_fh *)arg;
	if (!fh)
		return;
	mf_close(fh->f);
	delete fh;
}

size_t Sys_read(void *arg, void *buffer, loff_t offset, size_t length)
{
	mac030_fh *fh = (mac030_fh *)arg;
	return fh && offset >= 0 ? mf_read(fh->f, buffer, (uint64_t)offset, length) : 0;
}

size_t Sys_write(void *arg, void *buffer, loff_t offset, size_t length)
{
	mac030_fh *fh = (mac030_fh *)arg;
	if (!fh || fh->read_only || offset < 0)
		return 0;
	return mf_write(fh->f, buffer, (uint64_t)offset, length);
}

loff_t SysGetFileSize(void *arg)
{
	mac030_fh *fh = (mac030_fh *)arg;
	return fh ? (loff_t)mf_size(fh->f) : 0;
}

void SysEject(void *) {}
bool SysFormat(void *) { return false; }
bool SysIsReadOnly(void *arg) { mac030_fh *fh = (mac030_fh *)arg; return !fh || fh->read_only; }
bool SysIsFixedDisk(void *arg) { mac030_fh *fh = (mac030_fh *)arg; return !fh || !fh->is_cdrom; }
bool SysIsDiskInserted(void *arg) { return arg != NULL; }
void SysPreventRemoval(void *) {}
void SysAllowRemoval(void *) {}

bool SysCDReadTOC(void *arg, uint8 *toc)
{
	mac030_fh *fh = (mac030_fh *)arg;
	if (!fh || !fh->is_cdrom || !toc)
		return false;
	/* Synthesize a valid single-data-track + lead-out TOC in MSF format */
	uint64_t sectors = (mf_size(fh->f) + 2047u) / 2048u;
	uint64_t lba = sectors + 150u;	/* 00:02:00 pregap */
	if (lba > 99u * 60u * 75u - 1u)
		lba = 99u * 60u * 75u - 1u;
	uint8 *p = toc;
	*p++ = 0; *p++ = 18;		/* length: 2 header bytes + 2 * 8 track entries */
	*p++ = 1; *p++ = 1;		/* first track = 1, last track = 1 */
	/* Track 1: data (adr=1, ctrl=4 -> 0x14), MSF 00:02:00 */
	*p++ = 0; *p++ = 0x14; *p++ = 1; *p++ = 0;
	*p++ = 0; *p++ = 0;    *p++ = 2; *p++ = 0;
	/* Lead-out (0xAA): data, MSF of disc end */
	*p++ = 0; *p++ = 0x14; *p++ = 0xaa; *p++ = 0;
	*p++ = 0;
	*p++ = (uint8)(lba / (60u * 75u));
	*p++ = (uint8)((lba / 75u) % 60u);
	*p++ = (uint8)(lba % 75u);
	return true;
}

bool SysCDGetPosition(void *arg, uint8 *pos)
{
	mac030_fh *fh = (mac030_fh *)arg;
	if (!fh || !fh->is_cdrom || !pos)
		return false;
	memset(pos, 0, 16);
	pos[1] = 0x15;	/* no current audio status */
	return true;
}

bool SysCDPlay(void *, uint8, uint8, uint8, uint8, uint8, uint8) { return false; }
bool SysCDPause(void *) { return false; }
bool SysCDResume(void *) { return false; }
bool SysCDStop(void *arg, uint8, uint8, uint8) { return arg != NULL; }
bool SysCDScan(void *, uint8, uint8, uint8, bool) { return false; }

void SysCDSetVolume(void *arg, uint8 left, uint8 right)
{
	mac030_fh *fh = (mac030_fh *)arg;
	if (fh) { fh->cd_vol_l = left; fh->cd_vol_r = right; }
}

void SysCDGetVolume(void *arg, uint8 &left, uint8 &right)
{
	mac030_fh *fh = (mac030_fh *)arg;
	left = fh ? fh->cd_vol_l : 0xff;
	right = fh ? fh->cd_vol_r : 0xff;
}
