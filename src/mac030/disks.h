/* Which disk images in mac030/ on the SD card the machine mounts: the
 * startup disk first (hd.img, or the disk named in mac030/startup.txt),
 * then every other .img by name.  The Mac starts from the first disk. */
#ifndef MAC030_DISKS_H
#define MAC030_DISKS_H
#ifdef __cplusplus
extern "C" {
#endif

#define MAC030_MAX_DISKS  4	/* each open image holds about 1KB of SRAM */
#define MAC030_MAX_CDROMS 2	/* .iso / .toast images mounted via .AppleCD */

/* Whether a file name is a disk image: a name ending in .img, ignoring
 * case, that doesn't start with "." (macOS leaves ._ files on FAT cards) */
int mac030_is_disk(const char *name);

/* Whether a file name is a CD-ROM image (.iso or .toast, ignoring case,
 * not starting with ".") */
int mac030_is_cdrom(const char *name);

/* From the n file names in names, the disks to mount, in order, into out
 * (at most max; pointers into names).  first (or hd.img if first is NULL
 * or not among names) comes first, then the rest by name, ignoring case.
 * Returns how many. */
int mac030_disk_pick(const char *const *names, int n, const char *first,
		     const char **out, int max);

/* From the n file names in names, the CD-ROM images to mount via .AppleCD,
 * sorted by name ignoring case (at most max).  Returns how many. */
int mac030_cdrom_pick(const char *const *names, int n, const char **out, int max);

/* The startup disk named in startup.txt's text (len bytes): its first
 * non-blank line, trimmed, without a UTF-8 BOM or a "mac030/" in front.
 * Into out (size outlen); false if there is none, it isn't a disk name or
 * it doesn't fit. */
int mac030_startup_name(const char *text, int len, char *out, int outlen);

/* prefs_board.cpp: the startup disk's file name (the first disk mounted),
 * and choosing another, which rewrites mac030/startup.txt.  The next
 * Restart starts from it. */
const char *mac030_startup_disk(void);
void mac030_set_startup_disk(const char *name);

#ifdef __cplusplus
}
#endif
#endif
