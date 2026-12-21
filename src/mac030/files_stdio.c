/* File operations on stdio, for host builds; see files.h. */
#include <stdio.h>
#include <sys/stat.h>
#include <dirent.h>
#include "files.h"

void *mf_open(const char *path, bool want_write, bool *read_only)
{
	FILE *f = want_write ? fopen(path, "r+b") : NULL;
	if (read_only)
		*read_only = f == NULL;
	if (!f)
		f = fopen(path, "rb");
	return f;
}

size_t mf_read(void *f, void *buf, uint64_t off, size_t len)
{
	if (fseeko((FILE *)f, (off_t)off, SEEK_SET) != 0)
		return 0;
	return fread(buf, 1, len, (FILE *)f);
}

size_t mf_write(void *f, const void *buf, uint64_t off, size_t len)
{
	if (fseeko((FILE *)f, (off_t)off, SEEK_SET) != 0)
		return 0;
	size_t n = fwrite(buf, 1, len, (FILE *)f);
	fflush((FILE *)f);
	return n;
}

uint64_t mf_size(void *f)
{
	struct stat st;
	return fstat(fileno((FILE *)f), &st) == 0 ? (uint64_t)st.st_size : 0;
}

void mf_close(void *f)
{
	fclose((FILE *)f);
}

bool mf_save(const char *path, const void *buf, size_t len)
{
	FILE *f = fopen(path, "wb");
	if (!f)
		return false;
	bool ok = fwrite(buf, 1, len, f) == len;
	return fclose(f) == 0 && ok;
}

bool mf_list(const char *dir, void (*cb)(const char *name, void *ctx), void *ctx)
{
	DIR *d = opendir(dir);
	if (!d)
		return false;
	struct dirent *e;
	while ((e = readdir(d)) != NULL)
		if (e->d_type == DT_REG || e->d_type == DT_LNK || e->d_type == DT_UNKNOWN)
			cb(e->d_name, ctx);
	closedir(d);
	return true;
}
