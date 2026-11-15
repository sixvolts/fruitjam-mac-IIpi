/* See disks.h. */
#include <string.h>
#include <strings.h>
#include "disks.h"

int mac030_is_disk(const char *name)
{
	size_t len = strlen(name);
	return name[0] != '.' && len > 4 && !strcasecmp(name + len - 4, ".img");
}

/* hd.img before everything, then by name */
static int before(const char *a, const char *b)
{
	int ha = !strcasecmp(a, "hd.img"), hb = !strcasecmp(b, "hd.img");
	if (ha != hb)
		return ha;
	return strcasecmp(a, b) < 0;
}

int mac030_disk_pick(const char *const *names, int n, const char **out, int max)
{
	int count = 0;
	for (int i = 0; i < n; i++) {
		if (!mac030_is_disk(names[i]))
			continue;
		/* Insertion into the sorted list, dropping what falls off the end */
		int at = count;
		while (at > 0 && before(names[i], out[at - 1]))
			at--;
		if (at >= max)
			continue;
		if (count < max)
			count++;
		memmove(out + at + 1, out + at, (size_t)(count - 1 - at) * sizeof(*out));
		out[at] = names[i];
	}
	return count;
}
