// SPDX-License-Identifier: GPL-2.0-or-later
/* Fixed settings for the 030 machine (no prefs file).  Replaces
 * SDL/prefs_sdl.cpp.  MAC030_RAM_MB is the build's RAM size. */
#include "sysdeps.h"
#include "prefs.h"
#include "files.h"
#include "disks.h"
#include <string>
#include <strings.h>
#include <vector>
using std::string;
using std::vector;

#ifndef MAC030_RAM_MB
#define MAC030_RAM_MB 8
#endif

const prefs_desc platform_prefs_items[] = {
	{"idlewait", TYPE_BOOLEAN, false, "sleep when idle"},
	{NULL, TYPE_END, false, NULL}
};

/* The disks: the startup disk (mac030/hd.img, or the one mac030/startup.txt
 * names), then the other .img files in mac030 (disks.h).  The IIsi's
 * Startup Disk control panel only knows SCSI disks and floppies, so it
 * can't choose between these. */
static void collect(const char *name, void *ctx)
{
	vector<string> *names = (vector<string> *)ctx;
	if ((mac030_is_disk(name) || mac030_is_cdrom(name)) && names->size() < 64)
		names->push_back(name);
}

/* The disk named in mac030/startup.txt, or "" */
static string startup_name(void)
{
	bool ro;
	void *f = mf_open("mac030/startup.txt", false, &ro);
	if (!f)
		return "";
	char text[256], name[128];
	int len = (int)mf_read(f, text, 0, sizeof text);
	mf_close(f);
	if (!mac030_startup_name(text, len, name, sizeof name)) {
		printf("mac030: startup.txt doesn't name a disk image; starting from hd.img\n");
		return "";
	}
	return name;
}

static string startup_disk;	/* the first disk mounted */

const char *mac030_startup_disk(void)
{
	return startup_disk.c_str();
}

void mac030_set_startup_disk(const char *name)
{
	if (!strcasecmp(name, startup_disk.c_str()))
		return;
	startup_disk = name;
	string text = startup_disk + "\n";
	if (mf_save("mac030/startup.txt", text.data(), text.size()))
		printf("mac030: startup disk is now %s (saved in startup.txt)\n", name);
	else
		printf("mac030: startup disk is now %s, but startup.txt can't be saved\n", name);
}

static void add_disks(void)
{
	vector<string> names;
	mf_list("mac030", collect, &names);
	vector<const char *> p;
	for (size_t i = 0; i < names.size(); i++)
		p.push_back(names[i].c_str());
	string first = startup_name();
	const char *disks[MAC030_MAX_DISKS];
	int n = mac030_disk_pick(p.data(), (int)p.size(), first.empty() ? NULL : first.c_str(),
				 disks, MAC030_MAX_DISKS);
	if (!first.empty() && (n == 0 || strcasecmp(disks[0], first.c_str())))
		printf("mac030: startup.txt names %s, which isn't in mac030; starting from hd.img\n", first.c_str());
	if (n > 0)
		startup_disk = disks[0];
	for (int i = 0; i < n; i++) {
		string path = string("mac030/") + disks[i];
		printf("mac030: disk %d: %s\n", i + 1, path.c_str());
		PrefsAddString("disk", path.c_str());
	}
	const char *cds[MAC030_MAX_CDROMS];
	int ncd = mac030_cdrom_pick(p.data(), (int)p.size(), cds, MAC030_MAX_CDROMS);
	PrefsReplaceBool("nocdrom", ncd == 0);
	for (int i = 0; i < ncd; i++) {
		string path = string("mac030/") + cds[i];
		printf("mac030: cdrom %d: %s\n", i + 1, path.c_str());
		PrefsAddString("cdrom", path.c_str());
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
