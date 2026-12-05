// SPDX-License-Identifier: GPL-2.0-or-later
/* Basilisk's Sys_* file calls on the file interface (plan Task 5; Review Focus 5).
 * Built twice: with files_stdio.c, and with -DFAKE_FILES (a short write). */
#include "sysdeps.h"
#include "sys.h"
#include "files.h"
#include <sys/stat.h>
#include <unistd.h>
extern "C" {
#include "check.h"
}

#ifdef FAKE_FILES
static uint8_t fake[4096];
extern "C" {
void *mf_open(const char *, bool, bool *ro) { *ro = false; return fake; }
size_t mf_read(void *, void *b, uint64_t o, size_t n) { memcpy(b, fake + o, n); return n; }
size_t mf_write(void *, const void *b, uint64_t o, size_t n) { memcpy(fake + o, b, n / 2); return n / 2; }
uint64_t mf_size(void *) { return sizeof fake; }
void mf_close(void *) {}
bool mf_save(const char *, const void *, size_t) { return true; }
}

int main(void)
{
	void *fh = Sys_open("any", false);
	uint8_t buf[512] = {1};
	CHECK(fh != NULL);
	CHECK(Sys_write(fh, buf, 0, 512) == 256);	/* short count reaches the driver */
	Sys_close(fh);
	return CHECK_DONE("sys_short_test");
}
#else
int main(void)
{
	char path[] = "/tmp/mac030-sys-XXXXXX";
	int fd = mkstemp(path);
	CHECK(fd >= 0);
	CHECK(ftruncate(fd, 1048576) == 0);
	close(fd);

	void *fh = Sys_open(path, false);
	CHECK(fh != NULL);
	uint8_t out[512], in[512];
	for (int i = 0; i < 512; i++)
		out[i] = (uint8_t)(i * 7);
	CHECK(Sys_write(fh, out, 600000, 512) == 512);
	memset(in, 0, sizeof in);
	CHECK(Sys_read(fh, in, 600000, 512) == 512);
	CHECK(memcmp(in, out, 512) == 0);
	CHECK(SysGetFileSize(fh) == 1048576);
	CHECK(!SysIsReadOnly(fh));
	CHECK(SysIsFixedDisk(fh));
	CHECK(SysIsDiskInserted(fh));
	Sys_close(fh);

	CHECK(chmod(path, 0444) == 0);
	fh = Sys_open(path, false);
	CHECK(fh != NULL);
	CHECK(SysIsReadOnly(fh));
	CHECK(Sys_write(fh, out, 0, 512) == 0);
	CHECK(Sys_read(fh, in, 600000, 512) == 512 && memcmp(in, out, 512) == 0);
	Sys_close(fh);

	fh = Sys_open(path, true);	/* asked read-only */
	CHECK(fh != NULL && SysIsReadOnly(fh) && SysIsFixedDisk(fh));
	Sys_close(fh);

	/* CD-ROM open: always read-only, removable, valid TOC */
	fh = Sys_open(path, false, true);
	CHECK(fh != NULL && SysIsReadOnly(fh) && !SysIsFixedDisk(fh));
	CHECK(Sys_write(fh, out, 0, 512) == 0);
	uint8_t toc[64] = {0};
	CHECK(SysCDReadTOC(fh, toc));
	CHECK(toc[1] == 18 && toc[2] == 1 && toc[3] == 1);
	CHECK(toc[5] == 0x14 && toc[6] == 1 && toc[10] == 2);
	CHECK(toc[14] == 0xaa);
	uint8_t pos[16] = {0};
	CHECK(SysCDGetPosition(fh, pos) && pos[1] == 0x15);
	uint8_t vl = 0, vr = 0;
	SysCDSetVolume(fh, 0x80, 0x40);
	SysCDGetVolume(fh, vl, vr);
	CHECK(vl == 0x80 && vr == 0x40);
	Sys_close(fh);

	CHECK(Sys_open("/tmp/mac030-no-such-file.img", false) == NULL);
	unlink(path);
	return CHECK_DONE("sys_test");
}
#endif
