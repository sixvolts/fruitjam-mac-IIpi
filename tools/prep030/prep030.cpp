// SPDX-License-Identifier: GPL-2.0-or-later
/* prep030: patch the user's own Mac IIsi ROM for the 030 machine, once, on
 * their Mac (spec: the prep step).  Runs Basilisk II's CheckROM and
 * PatchROM with the board's memory map and settings, then writes
 *   OUT_BASE.bin  the 4KB header (rom030.h) and the 512KB patched ROM
 *   OUT_BASE.uf2  the same bytes for flash at 0x1017F000
 * Neither file may be committed or shared: they are derived from Apple's ROM.
 *
 * Usage: prep030 [--ram-mb N] IN.rom OUT_BASE */
#include "sysdeps.h"
#include "cpu_emulation.h"
#include "main.h"
#include "prefs.h"
#include "rom_patches.h"
#include "video.h"
#include "memmap.h"
#include "rom030.h"
#include <string>
#include <sys/time.h>

extern uint8 *ScratchMem;
extern bool mac030_rom_writable;
extern "C" uint8 *mac030_video_fb(void);

/* Hooks the CPU glue needs; prep030 never runs the CPU */
extern "C" uint64_t mac030_now_us(void)
{
	struct timeval tv;
	gettimeofday(&tv, NULL);
	return (uint64_t)tv.tv_sec * 1000000u + tv.tv_usec;
}
extern "C" void mac030_on_60hz(void) {}
extern "C" void mac030_on_1hz(void) {}
extern "C" void mac030_quit(int) { exit(1); }

static int die(const char *fmt, const char *arg = "")
{
	fprintf(stderr, "prep030: ");
	fprintf(stderr, fmt, arg);
	fprintf(stderr, "\n");
	return 1;
}

static bool inside_git_tree(const std::string &out_base)
{
	std::string dir = out_base;
	size_t slash = dir.rfind('/');
	dir = slash == std::string::npos ? "." : dir.substr(0, slash ? slash : 1);
	std::string qdir;
	qdir.reserve(dir.size() + 2);
	qdir.push_back('\'');
	for (char c : dir) {
		if (c == '\'')
			qdir += "'\\''";
		else
			qdir.push_back(c);
	}
	qdir.push_back('\'');
	std::string cmd = "git -C " + qdir + " rev-parse --is-inside-work-tree >/dev/null 2>&1";
	return system(cmd.c_str()) == 0;
}

static bool write_file(const std::string &path, const uint8 *p, size_t n)
{
	FILE *f = fopen(path.c_str(), "wb");
	if (!f)
		return false;
	bool ok = fwrite(p, 1, n, f) == n;
	return fclose(f) == 0 && ok;
}

/* UF2 (https://github.com/microsoft/uf2), family "absolute", 256-byte payloads */
static bool write_uf2(const std::string &path, const uint8 *p, size_t n, uint32 addr)
{
	FILE *f = fopen(path.c_str(), "wb");
	if (!f)
		return false;
	uint32 blocks = (uint32)((n + 255) / 256);
	bool ok = true;
	for (uint32 b = 0; b < blocks && ok; b++) {
		uint32 hdr[8] = {0x0A324655u, 0x9E5D5157u, 0x00002000u, addr + b * 256, 256, b, blocks, 0xe48bff57u};
		uint8 block[512] = {0};
		memcpy(block, hdr, sizeof hdr);
		size_t len = n - b * 256 < 256 ? n - b * 256 : 256;
		memcpy(block + 32, p + b * 256, len);
		uint32 end = 0x0AB16F30u;
		memcpy(block + 508, &end, 4);
		ok = fwrite(block, 1, 512, f) == 512;
	}
	return fclose(f) == 0 && ok;
}

int main(int argc, char **argv)
{
	uint32 ram_mb = 8;
	int a = 1;
	if (a + 1 < argc && strcmp(argv[a], "--ram-mb") == 0) {
		ram_mb = (uint32)atoi(argv[a + 1]);
		a += 2;
		if (ram_mb < 1 || ram_mb > 64)
			return die("--ram-mb must be 1 to 64");
	}
	if (argc - a != 2)
		return die("usage: prep030 [--ram-mb N] IN.rom OUT_BASE");
	const char *in = argv[a];
	std::string out_base = argv[a + 1];

	// The user's ROM: exactly the Mac IIsi's
	static uint8 rom[ROM030_ROM_SIZE];
	FILE *f = fopen(in, "rb");
	if (!f)
		return die("can't open %s", in);
	size_t n = fread(rom, 1, sizeof rom, f);
	int extra = fgetc(f);
	fclose(f);
	if (n != ROM030_ROM_SIZE || extra != EOF)
		return die("%s is not a 512KB ROM (want exactly 524288 bytes)", in);
	uint32 checksum = ((uint32)rom[0] << 24) | (rom[1] << 16) | (rom[2] << 8) | rom[3];
	if (checksum != ROM030_IISI_CHECKSUM) {
		char msg[120];
		snprintf(msg, sizeof msg, "checksum %08X; want the Mac IIsi ROM, 36B7FB6C", checksum);
		return die("%s", msg);
	}
	if (inside_git_tree(out_base))
		return die("%s is inside a git working tree; keep patched ROMs out of repositories", out_base.c_str());

	// The board's memory map (memmap.h): PatchROM bakes ROM and scratch addresses in
	RAMSize = ram_mb << 20;
	uint8 *ram = (uint8 *)calloc(1, RAMSize);
	static uint8 scratch[MEMMAP_SCRATCH_SIZE];
	memmap_t m = { ram, rom, scratch, mac030_video_fb(), RAMSize, ROM030_ROM_SIZE };
	memmap_init(&m);
	RAMBaseHost = ram;
	ROMBaseHost = rom;
	ROMSize = ROM030_ROM_SIZE;
	ScratchMem = scratch + MEMMAP_SCRATCH_SIZE / 2;
	RAMBaseMac = 0;
	ROMBaseMac = Host2MacAddr(ROMBaseHost);

	int pargc = 1;
	char *pargv0[] = {argv[0], NULL};
	char **pargv = pargv0;
	PrefsInit(NULL, pargc, pargv);
	PrefsReplaceInt32("ramsize", (int32)RAMSize);
	CPUType = PrefsFindInt32("cpu");
	FPUType = PrefsFindBool("fpu") ? 1 : 0;
	TwentyFourBitAddressing = false;

	if (!CheckROM())
		return die("Basilisk II does not support this ROM");
	if (!VideoInit(false))
		return die("video setup failed");
	mac030_rom_writable = true;
	if (!PatchROM())
		return die("PatchROM failed");

	// Header and files
	static uint8 image[ROM030_FILE_SIZE];
	rom030_header_t *h = (rom030_header_t *)image;
	memcpy(h->magic, ROM030_MAGIC, 8);
	h->version = ROM030_VERSION;
	h->rom_checksum = checksum;
	h->rom_crc32 = rom030_crc32(rom, ROM030_ROM_SIZE);
	h->ram_size = RAMSize;
	h->model_id = (uint32)PrefsFindInt32("modelid");
	h->cpu = (uint32)CPUType;
	h->fpu = (uint32)FPUType;
	h->screen_w = 640;
	h->screen_h = 480;
	h->screen_depth = 1;
	RomPatchStateSave(&h->state);
	memcpy(image + ROM030_HEADER_AREA, rom, ROM030_ROM_SIZE);

	std::string bin = out_base + ".bin", uf2 = out_base + ".uf2";
	if (!write_file(bin, image, sizeof image))
		return die("can't write %s", bin.c_str());
	if (!write_uf2(uf2, image, sizeof image, ROM030_HEADER_XIP))
		return die("can't write %s", uf2.c_str());
	printf("prep030: patched ROM for %u MB of RAM written to %s and %s\n", ram_mb, bin.c_str(), uf2.c_str());
	printf("prep030: flash %s once, then the firmware; never commit or share these files\n", uf2.c_str());
	return 0;
}
