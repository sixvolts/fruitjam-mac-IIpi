/* Which disk images in mac030/ the machine mounts, and in what order */
#include <string.h>
#include "disks.h"
#include "check.h"

static int pick(const char *const *names, int n, const char **out)
{
	return mac030_disk_pick(names, n, NULL, out, MAC030_MAX_DISKS);
}

int main(void)
{
	const char *out[MAC030_MAX_DISKS];

	/* hd.img first, then the rest by name, ignoring case */
	const char *a[] = { "c.img", "hd.img", "B.IMG", "a.Img" };
	CHECK(pick(a, 4, out) == 4);
	CHECK(!strcmp(out[0], "hd.img") && !strcmp(out[1], "a.Img") &&
	      !strcmp(out[2], "B.IMG") && !strcmp(out[3], "c.img"));

	/* Not disks: other files, macOS's ._ files and hidden names */
	const char *b[] = { "._hd.img", "xpram.bin", "notes.txt", ".Trashes", "img", ".img", "dott.img", "HD.IMG" };
	CHECK(pick(b, 8, out) == 2);
	CHECK(!strcmp(out[0], "HD.IMG") && !strcmp(out[1], "dott.img"));

	/* No hd.img: the others still mount */
	const char *c[] = { "games.img" };
	CHECK(pick(c, 1, out) == 1 && !strcmp(out[0], "games.img"));

	/* At most MAC030_MAX_DISKS, hd.img kept */
	const char *d[] = { "f.img", "e.img", "d.img", "c.img", "b.img", "hd.img" };
	CHECK(pick(d, 6, out) == MAC030_MAX_DISKS);
	CHECK(!strcmp(out[0], "hd.img") && !strcmp(out[1], "b.img") && !strcmp(out[3], "d.img"));

	CHECK(pick(NULL, 0, out) == 0);

	/* startup.txt's disk first instead of hd.img, matched ignoring case */
	const char *e[] = { "hd.img", "sys71.img", "dott.img" };
	CHECK(mac030_disk_pick(e, 3, "SYS71.img", out, MAC030_MAX_DISKS) == 3);
	CHECK(!strcmp(out[0], "sys71.img") && !strcmp(out[1], "dott.img") && !strcmp(out[2], "hd.img"));
	/* ... and kept when there are too many disks */
	CHECK(mac030_disk_pick(d, 6, "f.img", out, MAC030_MAX_DISKS) == MAC030_MAX_DISKS);
	CHECK(!strcmp(out[0], "f.img") && !strcmp(out[1], "b.img") && !strcmp(out[3], "d.img"));
	/* A startup name that isn't on the card: the usual order */
	CHECK(mac030_disk_pick(e, 3, "gone.img", out, MAC030_MAX_DISKS) == 3 && !strcmp(out[0], "hd.img"));

	/* startup.txt's text: the first line, without spaces, a mac030/ prefix or a BOM */
	char name[32];
	CHECK(mac030_startup_name("sys71.img\n", 10, name, sizeof name) && !strcmp(name, "sys71.img"));
	CHECK(mac030_startup_name("\xef\xbb\xbf  mac030/sys71.img \r\nhd.img\r\n", 32, name, sizeof name) && !strcmp(name, "sys71.img"));
	CHECK(mac030_startup_name("\n\nsys71.img", 11, name, sizeof name) && !strcmp(name, "sys71.img"));
	CHECK(mac030_startup_name("sys71.img", 9, name, sizeof name) && !strcmp(name, "sys71.img"));
	CHECK(!mac030_startup_name("", 0, name, sizeof name));
	CHECK(!mac030_startup_name(" \r\n", 3, name, sizeof name));
	CHECK(!mac030_startup_name("notes.txt", 9, name, sizeof name));	/* not a disk */
	CHECK(!mac030_startup_name("a-very-long-name-that-does-not-fit.img", 38, name, sizeof name));
	CHECK(mac030_is_disk("hd.img") && mac030_is_disk("X.IMG"));
	CHECK(!mac030_is_disk("._hd.img") && !mac030_is_disk("clock.bin") && !mac030_is_disk(".img"));
	CHECK(mac030_is_cdrom("warcraft2.iso") && mac030_is_cdrom("GAME.TOAST") && mac030_is_cdrom("a.Iso"));
	CHECK(!mac030_is_cdrom("._cd.iso") && !mac030_is_cdrom(".iso") && !mac030_is_cdrom(".toast") && !mac030_is_cdrom("hd.img"));
	const char *cds[] = { "z.toast", "._a.iso", "hd.img", "B.ISO", "a.toast" };
	const char *cd_out[MAC030_MAX_CDROMS];
	CHECK(mac030_cdrom_pick(cds, 5, cd_out, MAC030_MAX_CDROMS) == MAC030_MAX_CDROMS);
	CHECK(!strcmp(cd_out[0], "a.toast") && !strcmp(cd_out[1], "B.ISO"));
	return CHECK_DONE("disks_test");
}
