/* File operations for the 030 machine: one implementation per build
 * (files_stdio.c on the host, pico/files_fatfs.c on the board).  Paths are
 * relative to the SD card's root (or mac030-host's DIR). */
#ifndef MAC030_FILES_H
#define MAC030_FILES_H

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

/* NULL if missing.  *read_only is true if the file is read-only or
 * want_write is false; a read-only file still opens.  read_only may be NULL. */
void    *mf_open(const char *path, bool want_write, bool *read_only);
size_t   mf_read(void *f, void *buf, uint64_t off, size_t len);	/* bytes read */
size_t   mf_write(void *f, const void *buf, uint64_t off, size_t len);	/* bytes written */
uint64_t mf_size(void *f);
void     mf_close(void *f);
bool     mf_save(const char *path, const void *buf, size_t len);	/* create or replace */
/* Calls cb with each file name (no directory part) in dir; false if dir
 * can't be read */
bool     mf_list(const char *dir, void (*cb)(const char *name, void *ctx), void *ctx);

#ifdef __cplusplus
}
#endif

#endif
