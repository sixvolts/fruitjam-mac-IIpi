// SPDX-License-Identifier: GPL-2.0-or-later
/* rom030_dump: checks for prep030's output (tests/prep030_test.sh).
 *   rom030_dump check FILE.bin RAM_MB     header valid for that RAM size
 *   rom030_dump uf2 FILE.uf2 FILE.bin     UF2 holds exactly FILE.bin at 0x1017F000
 *   rom030_dump compare FILE.bin DUMP     ROM equals desktop Basilisk's patched
 *                                         ROM (BII_ROMDUMP), except the slot ROM */
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "rom030.h"

static unsigned char *load(const char *path, size_t *n)
{
	FILE *f = fopen(path, "rb");
	if (!f) { fprintf(stderr, "rom030_dump: can't open %s\n", path); exit(1); }
	fseek(f, 0, SEEK_END);
	*n = (size_t)ftell(f);
	fseek(f, 0, SEEK_SET);
	unsigned char *p = malloc(*n ? *n : 1);
	if (fread(p, 1, *n, f) != *n) { fprintf(stderr, "rom030_dump: can't read %s\n", path); exit(1); }
	fclose(f);
	return p;
}

int main(int argc, char **argv)
{
	if (argc != 4) {
		fprintf(stderr, "usage: rom030_dump check|uf2|compare ...\n");
		return 2;
	}
	size_t n;
	if (strcmp(argv[1], "check") == 0) {
		unsigned char *bin = load(argv[2], &n);
		if (n != ROM030_FILE_SIZE) { fprintf(stderr, "size %zu\n", n); return 1; }
		const rom030_header_t *h = (const rom030_header_t *)bin;
		uint32_t ram = (uint32_t)atoi(argv[3]) << 20;
		rom030_err_t e = rom030_check(h, bin + ROM030_HEADER_AREA, ram);
		if (e != ROM030_OK) { fprintf(stderr, "%s\n", rom030_message(e)); return 1; }
		if (h->rom_checksum != ROM030_IISI_CHECKSUM || h->model_id != 12 || h->cpu != 3 || h->fpu != 0 ||
		    h->state.slot_rom_size == 0 || h->state.rom_version == 0) {
			fprintf(stderr, "header fields wrong\n");
			return 1;
		}
		printf("check: ok (ROM version %04x, slot ROM %u bytes)\n", h->state.rom_version, h->state.slot_rom_size);
		return 0;
	}
	if (strcmp(argv[1], "uf2") == 0) {
		size_t bn;
		unsigned char *uf2 = load(argv[2], &n), *bin = load(argv[3], &bn);
		unsigned char *got = calloc(1, bn);
		size_t covered = 0;
		for (size_t off = 0; off + 512 <= n; off += 512) {
			uint32_t w[8];
			memcpy(w, uf2 + off, sizeof w);
			if (w[0] != 0x0A324655u || w[1] != 0x9E5D5157u || w[7] != 0xe48bff57u) { fprintf(stderr, "bad block\n"); return 1; }
			uint32_t addr = w[3], len = w[4];
			if (addr < ROM030_HEADER_XIP || addr + len > 0x10200000u || len != 256) { fprintf(stderr, "block at %08x\n", addr); return 1; }
			size_t at = addr - ROM030_HEADER_XIP;
			size_t take = at + len <= bn ? len : (at < bn ? bn - at : 0);
			memcpy(got + at, uf2 + off + 32, take);
			covered += take;
		}
		if (covered != bn || memcmp(got, bin, bn) != 0) { fprintf(stderr, "UF2 does not match the .bin\n"); return 1; }
		printf("uf2: ok (%zu blocks)\n", n / 512);
		return 0;
	}
	if (strcmp(argv[1], "compare") == 0) {
		size_t dn;
		unsigned char *bin = load(argv[2], &n), *dump = load(argv[3], &dn);
		const rom030_header_t *h = (const rom030_header_t *)bin;
		const unsigned char *rom = bin + ROM030_HEADER_AREA;
		if (dn < ROM030_ROM_SIZE) { fprintf(stderr, "dump is %zu bytes\n", dn); return 1; }
		/* Each slot ROM's length is in its format block, 16 bytes from the ROM's
		 * end; the desktop's lists more video modes, so skip the larger one. */
		const unsigned char *lp = dump + ROM030_ROM_SIZE - 16;
		size_t desk_slot = ((size_t)lp[0] << 24) | (lp[1] << 16) | (lp[2] << 8) | lp[3];
		size_t slot = h->state.slot_rom_size > desk_slot ? h->state.slot_rom_size : desk_slot;
		if (slot > 0x10000) { fprintf(stderr, "desktop slot ROM length %zu looks wrong\n", desk_slot); return 1; }
		size_t limit = ROM030_ROM_SIZE - slot, diffs = 0;
		for (size_t i = 0; i < limit; i++)
			if (rom[i] != dump[i] && diffs++ < 10)
				fprintf(stderr, "differs at %06zx: %02x vs %02x\n", i, rom[i], dump[i]);
		if (diffs) { fprintf(stderr, "%zu bytes differ outside the slot ROM\n", diffs); return 1; }
		printf("compare: ok (first %zu bytes identical; slot ROMs of %u and %zu bytes excluded)\n", limit, h->state.slot_rom_size, desk_slot);
		return 0;
	}
	return 2;
}
