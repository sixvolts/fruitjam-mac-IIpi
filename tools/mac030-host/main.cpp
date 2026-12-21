// SPDX-License-Identifier: GPL-2.0-or-later
/* mac030-host: the 030 machine's board layer as a macOS program (plan
 * Task 8).  Same code as the firmware (src/mac030, external/basilisk) with
 * files on stdio and the screen written to a PNG.  The ROM is read-only, as
 * flash is on the board, so any write into it crashes here first.
 *
 * Usage: mac030-host ROM030.bin DIR [--until-app NAME] [--timeout SECONDS] [--png FILE]
 *                    [--return-at SECONDS] [--restart 1]
 *   DIR holds mac030/hd.img and any other mac030/NAME.img disks (and gets mac030/xpram.bin).  --return-at
 *   presses Return then (to dismiss a startup alert), and again that long
 *   after a --restart reset.  With --until-app,
 *   exits 0 once the Mac's current application is NAME (Pascal string at
 *   CurApName, 0x910), 2 at the timeout.  The PNG shows the screen in its
 *   current depth through the Mac's palette, as the board scans it out.
 *   --restart 1 (with --until-app): on reaching the app, beep, then Restart
 *   as the Special menu does (ShutDown sdRestart), and exit 0 once an
 *   application is running again.  --sound 1: a pretend sound output, drained at the board's rate,
 *   so the Sound Manager runs as it does on the board. */
#include "sysdeps.h"
#include "cpu_emulation.h"
#include "main.h"
#include "prefs.h"
#include "memmap.h"
#include "rom030.h"
#include "scan.h"
#include "clock.h"
#include "msgscreen.h"
#include "adb.h"
#include "m68k.h"
#include "audio_board.h"
#include "sound_ring.h"
#include "chime.h"
#include "serial_board.h"
#include "modem_tcp.h"
#include <string>
#include <sys/mman.h>
#include <time.h>
#include <unistd.h>

extern uint8 *ScratchMem;
extern bool mac030_rom_writable;
extern const rom_patch_state_t *mac030_rom_state;
extern "C" uint8 *mac030_video_fb(void);
extern "C" void mac030_xpram_poll(void);
extern "C" uint64_t mac030_insn_count(void);
extern bool InitAll(const char *vmdir);

#ifndef MAC030_RAM_MB
#define MAC030_RAM_MB 8
#endif

static const char *until_app;
static double timeout_s = 0;
static const char *png_path;
static const char *ophist_path;
static uint64_t ophist_buf[65536];
extern "C" uint64_t *mac030_ophist;
static modem_tcp_t host_modem_tcp;
static uint64_t start_us;

static bool parse_host_port(const char *s, char *host, size_t host_size, uint16_t *port)
{
	const char *colon = strrchr(s, ':');
	if (!colon || colon == s || (size_t)(colon - s) >= host_size)
		return false;
	memcpy(host, s, (size_t)(colon - s));
	host[colon - s] = '\0';
	unsigned long p = strtoul(colon + 1, NULL, 10);
	if (p == 0 || p > 65535)
		return false;
	*port = (uint16_t)p;
	return true;
}

extern "C" uint64_t mac030_now_us(void)
{
	struct timespec ts;
	clock_gettime(CLOCK_MONOTONIC, &ts);
	return (uint64_t)ts.tv_sec * 1000000u + ts.tv_nsec / 1000;
}

/* ---- RGB PNG of the screen (stored deflate blocks, no zlib) ---- */
static uint32 crc_table[256];
static uint32 crc(const uint8 *p, size_t n, uint32 c = 0xffffffffu)
{
	if (!crc_table[1])
		for (uint32 i = 0; i < 256; i++) {
			uint32 v = i;
			for (int k = 0; k < 8; k++)
				v = (v >> 1) ^ (0xEDB88320u & (0u - (v & 1)));
			crc_table[i] = v;
		}
	while (n--)
		c = crc_table[(c ^ *p++) & 0xff] ^ (c >> 8);
	return c;
}
static void be32(std::string &s, uint32 v) { s += (char)(v >> 24); s += (char)(v >> 16); s += (char)(v >> 8); s += (char)v; }
static void chunk(FILE *f, const char *type, const std::string &data)
{
	std::string c;
	be32(c, (uint32)data.size());
	c += type;
	c += data;
	std::string t = c.substr(4);
	be32(c, ~crc((const uint8 *)t.data(), t.size()));
	fwrite(c.data(), 1, c.size(), f);
}

static bool write_png(const char *path)
{
	const int w = MAC030_SCAN_W, h = 480;
	const uint8 *fb = mac030_video_fb();
	std::string raw;
	uint16_t line[MAC030_SCAN_W];
	for (int y = 0; y < h; y++) {
		mac030_scan_line(line, fb + y * mac030_scan.row_bytes, mac030_scan.depth, mac030_scan.lut);
		raw += (char)0;	// filter: none
		for (int x = 0; x < w; x++) {
			uint16_t v = line[x];
			raw += (char)((v >> 11) << 3);
			raw += (char)(((v >> 5) & 0x3f) << 2);
			raw += (char)((v & 0x1f) << 3);
		}
	}
	std::string z = "\x78\x01";
	uint32 a = 1, b = 0;
	for (unsigned char ch : raw) { a = (a + ch) % 65521; b = (b + a) % 65521; }
	for (size_t off = 0; off < raw.size(); off += 65535) {
		size_t n = raw.size() - off < 65535 ? raw.size() - off : 65535;
		z += (char)(off + n == raw.size());
		z += (char)n; z += (char)(n >> 8); z += (char)~n; z += (char)(~n >> 8);
		z += raw.substr(off, n);
	}
	be32(z, (b << 16) | a);
	std::string ihdr;
	be32(ihdr, w); be32(ihdr, h);
	ihdr += (char)8; ihdr += (char)2; ihdr += (char)0; ihdr += (char)0; ihdr += (char)0;
	FILE *f = fopen(path, "wb");
	if (!f)
		return false;
	fwrite("\x89PNG\r\n\x1a\n", 1, 8, f);
	chunk(f, "IHDR", ihdr);
	chunk(f, "IDAT", z);
	chunk(f, "IEND", "");
	return fclose(f) == 0;
}

/* ---- hooks the CPU glue calls ---- */
static std::string current_app(void)
{
	uint8 len = ReadMacInt8(0x910);
	std::string s;
	for (int i = 0; i < len && i < 31; i++)
		s += (char)ReadMacInt8(0x911 + i);
	return s;
}

static void finish(int code, const char *why)
{
	double secs = (mac030_now_us() - start_us) / 1e6;
	fprintf(stderr, "mac030-host: %s after %.1f s, %llu instructions; app \"%s\"\n", why, secs,
		(unsigned long long)mac030_insn_count(), current_app().c_str());
	if (png_path)
		fprintf(stderr, "mac030-host: screen (%u-bit) %s %s\n", (unsigned)mac030_scan.depth,
			write_png(png_path) ? "written to" : "NOT written to", png_path);
	if (ophist_path) {
		FILE *hf = fopen(ophist_path, "w");
		if (hf) {
			for (unsigned op = 0; op < 65536; op++)
				if (ophist_buf[op])
					fprintf(hf, "%04x %llu\n", op, (unsigned long long)ophist_buf[op]);
			fclose(hf);
			fprintf(stderr, "mac030-host: opcode histogram written to %s\n", ophist_path);
		}
	}
	exit(code);
}

static int restart;	/* --restart: 0 off, 1 armed, 2 restarting, 3 reset done */
static mac030_chime_t resets;	/* a chime player notices each Mac reset */

// Restart as Special > Restart does: _ShutDown with sdRestart, run from a
// stub just below the BootGlobs page at the top of RAM
static void start_restart(void)
{
	uint32 stub = RAMSize - 0x2000;
	static const uint16 code[] = {
		0x3f3c, 0x0001, 0xa9c8,	/* move.w #1,-(sp); _SysBeep */
		0x3f3c, 0x0002, 0xa895,	/* move.w #2,-(sp); _ShutDown (sdRestart) */
		0x60fe };		/* bra * */
	for (unsigned i = 0; i < sizeof code / sizeof code[0]; i++)
		WriteMacInt16(stub + 2 * i, code[i]);
	mac030_chime_init(&resets);
	m68k_set_reg(M68K_REG_SR, 0x2000);	/* supervisor, interrupts on */
	m68k_set_reg(M68K_REG_PC, stub);
	fprintf(stderr, "mac030-host: restarting from %s\n", current_app().c_str());
}

static double return_at = -1;	/* --return-at: press Return once, then */

/* --sound: the board's sink, here a drain at 22050Hz */
static bool sound;
extern "C" bool mac030_sound_out_ready(void) { return sound; }
static void drain_sound(void)
{
	static uint64_t last_us;
	uint64_t now = mac030_now_us();
	uint32_t n = last_us ? (uint32_t)((now - last_us) * 22050 / 1000000) : 0;
	static int16_t buf[4096];
	if (n > 4096)
		n = 4096;
	if (n) {
		sound_ring_get(&mac030_sound_ring, buf, n);
		last_us = now;
	} else if (!last_us)
		last_us = now;
}

static int return_state;	/* 0 waiting, 1 down, 2 done */

/* --png-every: a numbered screenshot (FILE-0001.png, ...) every N ticks */
static int png_every;
static void timed_png(void)
{
	static int ticks, n;
	if (!png_every || !png_path || ++ticks % png_every)
		return;
	char path[1024];
	snprintf(path, sizeof path, "%s-%04d.png", png_path, ++n);
	write_png(path);
}

extern "C" void mac030_on_60hz(void)
{
	int &state = return_state;
	timed_png();
	if (sound)
		drain_sound();
	if (return_at < 0 || state == 2)
		return;
	if (state == 1) {
		ADBKeyUp(0x24);
		state = 2;
	} else if ((mac030_now_us() - start_us) / 1e6 >= return_at) {
		ADBKeyDown(0x24);	/* ADB Return */
		state = 1;
	}
}

extern "C" void mac030_on_1hz(void)
{
	mac030_xpram_poll();
	mac030_rtc_poll();
	if (restart == 2) {
		mac030_chime_mix(&resets, NULL, 0, NULL, 0);	/* pos 0 once the Mac reset */
		if (resets.pos == 0) {
			restart = 3;
			fprintf(stderr, "mac030-host: the Mac reset\n");
			WriteMacInt8(0x910, 0);	/* CurApName survives a reset: wait for the new Finder */
			if (return_at >= 0) {	/* and press Return again for its startup alert */
				return_at = (mac030_now_us() - start_us) / 1e6 + return_at;
				return_state = 0;
			}
		}
	}
	if (restart == 3 && !current_app().empty())
		finish(0, "an app is running after Restart");
	if (until_app && current_app() == until_app) {
		if (restart == 1) {
			restart = 2;
			start_restart();
			return;
		}
		if (restart == 0)
			finish(0, restart ? "reached the app after Restart" : "reached the app");
	}
	if (timeout_s > 0 && (mac030_now_us() - start_us) / 1e6 >= timeout_s)
		finish(until_app ? 2 : 0, "timed out");
}

// The PNG shows the board's message screen
extern "C" void mac030_quit(int why)
{
	bool shut_down = why == MAC030_STOP_SHUT_DOWN;
	mac030_msg_show(mac030_video_fb(), shut_down ? mac030_msg_shut_down : mac030_msg_stopped, "Restart");
	finish(shut_down ? 0 : 3, shut_down ? "the Mac shut down" : "the emulator stopped");
}

int main(int argc, char **argv)
{
	if (argc < 3) {
		fprintf(stderr, "usage: mac030-host ROM030.bin DIR [--until-app NAME] [--timeout SECONDS] [--png FILE] [--png-every TICKS] [--return-at SECONDS] [--ophist FILE] [--modem-listen PORT] [--modem-peer HOST:PORT] [--modem-book NUM=HOST:PORT] [--modem-log 1]\n");
		return 1;
	}
	modem_tcp_init(&host_modem_tcp);
	mac030_modem_t *modem = mac030_serial_modem();
	mac030_modem_set_transport(modem, modem_tcp_transport(), &host_modem_tcp);
	uint16_t modem_listen_port = 0;

	for (int i = 3; i + 1 < argc; i += 2) {
		if (!strcmp(argv[i], "--until-app")) until_app = argv[i + 1];
		else if (!strcmp(argv[i], "--timeout")) timeout_s = atof(argv[i + 1]);
		else if (!strcmp(argv[i], "--png")) png_path = argv[i + 1];
		else if (!strcmp(argv[i], "--return-at")) return_at = atof(argv[i + 1]);
		else if (!strcmp(argv[i], "--restart")) restart = atoi(argv[i + 1]) ? 1 : 0;
		else if (!strcmp(argv[i], "--png-every")) png_every = atoi(argv[i + 1]);
		else if (!strcmp(argv[i], "--sound")) sound = atoi(argv[i + 1]) != 0;
		else if (!strcmp(argv[i], "--ophist")) { ophist_path = argv[i + 1]; mac030_ophist = ophist_buf; }
		else if (!strcmp(argv[i], "--modem-listen")) modem_listen_port = (uint16_t)atoi(argv[i + 1]);
		else if (!strcmp(argv[i], "--modem-log")) mac030_modem_set_log(modem, atoi(argv[i + 1]) != 0);
		else if (!strcmp(argv[i], "--modem-peer")) {
			char host[64]; uint16_t port = 0;
			if (!parse_host_port(argv[i + 1], host, sizeof host, &port)) {
				fprintf(stderr, "mac030-host: bad --modem-peer %s (want HOST:PORT)\n", argv[i + 1]);
				return 1;
			}
			mac030_modem_set_default_peer(modem, host, port);
		} else if (!strcmp(argv[i], "--modem-book")) {
			const char *eq = strchr(argv[i + 1], '=');
			char num[24], host[64]; uint16_t port = 0;
			if (!eq || eq == argv[i + 1] || (size_t)(eq - argv[i + 1]) >= sizeof num ||
			    !parse_host_port(eq + 1, host, sizeof host, &port)) {
				fprintf(stderr, "mac030-host: bad --modem-book %s (want NUM=HOST:PORT)\n", argv[i + 1]);
				return 1;
			}
			memcpy(num, argv[i + 1], (size_t)(eq - argv[i + 1]));
			num[eq - argv[i + 1]] = '\0';
			mac030_modem_add_phonebook(modem, num, host, port);
		} else { fprintf(stderr, "mac030-host: unknown option %s\n", argv[i]); return 1; }
	}
	if (modem_listen_port) {
		if (mac030_modem_listen(modem, modem_listen_port) != 0) {
			fprintf(stderr, "mac030-host: failed to listen on TCP port %u\n", (unsigned)modem_listen_port);
			return 1;
		}
		fprintf(stderr, "mac030-host: virtual modem listening on TCP port %u\n", (unsigned)modem_listen_port);
	}
	start_us = mac030_now_us();

	// The patched ROM, read-only like flash
	static uint8 image[ROM030_FILE_SIZE];
	FILE *f = fopen(argv[1], "rb");
	if (!f || fread(image, 1, sizeof image, f) != sizeof image) {
		fprintf(stderr, "mac030-host: can't read %s (want prep030's %u-byte .bin)\n", argv[1], ROM030_FILE_SIZE);
		return 1;
	}
	fclose(f);
	const rom030_header_t *hdr = (const rom030_header_t *)image;
	RAMSize = MAC030_RAM_MB << 20;
	if (rom030_check(hdr, image + ROM030_HEADER_AREA, RAMSize) != ROM030_OK) {
		const char *m = rom030_check_message(hdr, RAMSize);
		fprintf(stderr, "mac030-host: %s\n", m ? m : rom030_message(rom030_check(hdr, image + ROM030_HEADER_AREA, RAMSize)));
		return 1;
	}
	uint8 *rom = (uint8 *)mmap(NULL, ROM030_ROM_SIZE, PROT_READ | PROT_WRITE, MAP_ANON | MAP_PRIVATE, -1, 0);
	memcpy(rom, image + ROM030_HEADER_AREA, ROM030_ROM_SIZE);
	mprotect(rom, ROM030_ROM_SIZE, PROT_READ);
	mac030_rom_writable = false;
	mac030_rom_state = &hdr->state;

	// The board's memory map
	uint8 *ram = (uint8 *)calloc(1, RAMSize);
	static uint8 scratch[MEMMAP_SCRATCH_SIZE];
	memmap_t m = { ram, rom, scratch, mac030_video_fb(), RAMSize, ROM030_ROM_SIZE };
	memmap_init(&m);
	RAMBaseHost = ram;
	ROMBaseHost = rom;
	ROMSize = ROM030_ROM_SIZE;
	ScratchMem = scratch + MEMMAP_SCRATCH_SIZE / 2;

	if (chdir(argv[2]) != 0) {
		fprintf(stderr, "mac030-host: no directory %s\n", argv[2]);
		return 1;
	}
	if (access("mac030/hd.img", R_OK) != 0)
		fprintf(stderr, "mac030-host: no mac030/hd.img in %s; the Mac will show the blinking disk\n", argv[2]);

	int pargc = 1;
	char *pargv0[] = {argv[0], NULL};
	char **pargv = pargv0;
	PrefsInit(NULL, pargc, pargv);
	if (!InitAll(NULL))
		return 1;
	Start680x0();	// doesn't return
	return 0;
}
