/* Which disk images in mac030/ the machine mounts, and in what order */
#include <string.h>
#include "disks.h"
#include "check.h"

static int pick(const char *const *names, int n, const char **out)
{
	return mac030_disk_pick(names, n, out, MAC030_MAX_DISKS);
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
	CHECK(mac030_is_disk("hd.img") && mac030_is_disk("X.IMG"));
	CHECK(!mac030_is_disk("._hd.img") && !mac030_is_disk("clock.bin") && !mac030_is_disk(".img"));
	return CHECK_DONE("disks_test");
}
