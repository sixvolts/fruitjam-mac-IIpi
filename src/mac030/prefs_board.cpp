// SPDX-License-Identifier: GPL-2.0-or-later
/* Fixed settings for the 030 machine (no prefs file).  Replaces
 * SDL/prefs_sdl.cpp.  MAC030_RAM_MB is the build's RAM size. */
#include "sysdeps.h"
#include "prefs.h"
#include "files.h"
#include "disks.h"
#include <string>
#include <vector>
using std::string;
using std::vector;

#ifndef MAC030_RAM_MB
#define MAC030_RAM_MB 8
#endif

prefs_desc platform_prefs_items[] = {
	{"idlewait", TYPE_BOOLEAN, false, "sleep when idle"},
	{NULL, TYPE_END, false, NULL}
};

/* The disks: mac030/hd.img, then the other .img files in mac030 (disks.h) */
static void collect(const char *name, void *ctx)
{
	vector<string> *names = (vector<string> *)ctx;
	if (mac030_is_disk(name) && names->size() < 16)
		names->push_back(name);
}

static void add_disks(void)
{
	vector<string> names;
	mf_list("mac030", collect, &names);
	vector<const char *> p;
	for (size_t i = 0; i < names.size(); i++)
		p.push_back(names[i].c_str());
	const char *disks[MAC030_MAX_DISKS];
	int n = mac030_disk_pick(p.data(), (int)p.size(), disks, MAC030_MAX_DISKS);
	for (int i = 0; i < n; i++) {
		string path = string("mac030/") + disks[i];
		printf("mac030: disk %d: %s\n", i + 1, path.c_str());
		PrefsAddString("disk", path.c_str());
	}
}

void AddPlatformPrefsDefaults(void)
{
	PrefsReplaceInt32("ramsize", MAC030_RAM_MB * 1024 * 1024);
	PrefsReplaceInt32("modelid", 12);	// Mac IIsi
	PrefsReplaceInt32("cpu", 3);		// 68030
	PrefsReplaceBool("fpu", false);
	PrefsReplaceBool("nocdrom", true);
	PrefsReplaceBool("idlewait", false);
	PrefsReplaceInt32("keyboardtype", 5);
	add_disks();
}

void LoadPrefs(const char *) {}
void SavePrefs(void) {}
