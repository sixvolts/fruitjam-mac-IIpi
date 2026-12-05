/* See disks.h. */
#include <string.h>
#include <strings.h>
#include "disks.h"

int mac030_is_disk(const char *name)
{
	size_t len = strlen(name);
	return name[0] != '.' && len > 4 && !strcasecmp(name + len - 4, ".img");
}

int mac030_is_cdrom(const char *name)
{
	size_t len = strlen(name);
	if (name[0] == '.')
		return 0;
	return (len > 4 && !strcasecmp(name + len - 4, ".iso")) ||
	       (len > 6 && !strcasecmp(name + len - 6, ".toast"));
}

/* first before everything, then by name */
static int before(const char *a, const char *b, const char *first)
{
	int ha = !strcasecmp(a, first), hb = !strcasecmp(b, first);
	if (ha != hb)
		return ha;
	return strcasecmp(a, b) < 0;
}

int mac030_disk_pick(const char *const *names, int n, const char *first,
		     const char **out, int max)
{
	int count = 0, found = 0;
	for (int i = 0; first && i < n && !found; i++)
		found = mac030_is_disk(names[i]) && !strcasecmp(names[i], first);
	if (!found)
		first = "hd.img";
	for (int i = 0; i < n; i++) {
		if (!mac030_is_disk(names[i]))
			continue;
		/* Insertion into the sorted list, dropping what falls off the end */
		int at = count;
		while (at > 0 && before(names[i], out[at - 1], first))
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

int mac030_cdrom_pick(const char *const *names, int n, const char **out, int max)
{
	int count = 0;
	for (int i = 0; i < n; i++) {
		if (!mac030_is_cdrom(names[i]))
			continue;
		int at = count;
		while (at > 0 && strcasecmp(names[i], out[at - 1]) < 0)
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

static int blank(char c)
{
	return c == ' ' || c == '\t' || c == '\r' || c == '\n';
}

int mac030_startup_name(const char *text, int len, char *out, int outlen)
{
	int i = 0;
	if (len >= 3 && !memcmp(text, "\xef\xbb\xbf", 3))
		i = 3;
	while (i < len && blank(text[i]))
		i++;
	int end = i;
	while (end < len && text[end] != '\r' && text[end] != '\n')
		end++;
	while (end > i && blank(text[end - 1]))
		end--;
	if (end - i > 7 && !strncasecmp(text + i, "mac030/", 7))
		i += 7;
	if (end - i <= 0 || end - i >= outlen)
		return 0;
	memcpy(out, text + i, (size_t)(end - i));
	out[end - i] = 0;
	return mac030_is_disk(out);
}
