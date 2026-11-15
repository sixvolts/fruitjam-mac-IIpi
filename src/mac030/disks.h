/* Which disk images in mac030/ on the SD card the machine mounts: hd.img
 * first (the usual startup disk), then every other .img by name. */
#ifndef MAC030_DISKS_H
#define MAC030_DISKS_H
#ifdef __cplusplus
extern "C" {
#endif

#define MAC030_MAX_DISKS 4	/* each open image holds about 1KB of SRAM */

/* From the n file names in names, the disks to mount, in order, into out
 * (at most max; pointers into names).  A disk is a name ending in .img,
 * ignoring case, that doesn't start with "." (macOS leaves ._ files on FAT
 * cards).  hd.img first, then the rest by name ignoring case.  Returns
 * how many. */
/* Whether a file name is a disk image by that rule */
int mac030_is_disk(const char *name);

int mac030_disk_pick(const char *const *names, int n, const char **out, int max);

#ifdef __cplusplus
}
#endif
#endif
