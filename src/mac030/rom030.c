/* The patched ROM's header; see rom030.h. */
#include <stdio.h>
#include <string.h>
#include "rom030.h"

uint32_t rom030_crc32(const uint8_t *p, size_t n)
{
	uint32_t crc = 0xFFFFFFFFu;
	while (n--) {
		crc ^= *p++;
		for (int k = 0; k < 8; k++)
			crc = (crc >> 1) ^ (0xEDB88320u & (0u - (crc & 1)));
	}
	return ~crc;
}

rom030_err_t rom030_check(const rom030_header_t *h, const uint8_t *rom, uint32_t ram_size)
{
	if (memcmp(h->magic, ROM030_MAGIC, 8) != 0)
		return ROM030_NO_HEADER;
	if (h->version != ROM030_VERSION)
		return ROM030_BAD_VERSION;
	if (rom030_crc32(rom, ROM030_ROM_SIZE) != h->rom_crc32)
		return ROM030_BAD_CRC;
	if (h->ram_size != ram_size)
		return ROM030_WRONG_RAM;
	return ROM030_OK;
}

const char *rom030_message(rom030_err_t e)
{
	switch (e) {
	case ROM030_OK:          return "ROM: ok";
	case ROM030_NO_HEADER:   return "ROM: no patched ROM in flash; run tools/prep030.sh with your IIsi ROM and flash rom030.uf2";
	case ROM030_BAD_VERSION: return "ROM: patched ROM is from another firmware version; re-run tools/prep030.sh and flash rom030.uf2";
	case ROM030_BAD_CRC:     return "ROM: patched ROM in flash is damaged; re-run tools/prep030.sh and flash rom030.uf2";
	case ROM030_WRONG_RAM:   return "ROM: patched ROM is for a different RAM size; re-run tools/prep030.sh with --ram-mb and flash rom030.uf2";
	}
	return "ROM: unknown error";
}

const char *rom030_check_message(const rom030_header_t *h, uint32_t ram_size)
{
	static char buf[200];
	if (memcmp(h->magic, ROM030_MAGIC, 8) != 0)
		return rom030_message(ROM030_NO_HEADER);
	if (h->version != ROM030_VERSION)
		return rom030_message(ROM030_BAD_VERSION);
	if (h->ram_size != ram_size) {
		snprintf(buf, sizeof buf,
			 "ROM: patched ROM is for %u MB of RAM but this firmware has %u MB; "
			 "re-run tools/prep030.sh with --ram-mb %u and flash rom030.uf2",
			 (unsigned)(h->ram_size >> 20), (unsigned)(ram_size >> 20), (unsigned)(ram_size >> 20));
		return buf;
	}
	return NULL;
}
