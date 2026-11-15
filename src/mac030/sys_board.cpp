// SPDX-License-Identifier: GPL-2.0-or-later
/* Basilisk II's Sys_* disk calls on the file interface (files.h).  The 030
 * machine has fixed disk images (prefs_board.cpp) and no floppies or
 * CD-ROMs. */
#include "sysdeps.h"
#include "sys.h"
#include "files.h"

struct mac030_fh {
	void *f;
	bool read_only;
};

void SysInit(void) {}
void SysExit(void) {}
void SysAddFloppyPrefs(void) {}
void SysAddDiskPrefs(void) {}
void SysAddCDROMPrefs(void) {}
void SysAddSerialPrefs(void) {}

void *Sys_open(const char *name, bool read_only, bool is_cdrom)
{
	if (is_cdrom || !name)
		return NULL;
	bool ro;
	void *f = mf_open(name, !read_only, &ro);
	if (!f)
		return NULL;
	mac030_fh *fh = new mac030_fh;
	fh->f = f;
	fh->read_only = ro;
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
bool SysIsFixedDisk(void *) { return true; }
bool SysIsDiskInserted(void *arg) { return arg != NULL; }
void SysPreventRemoval(void *) {}
void SysAllowRemoval(void *) {}
