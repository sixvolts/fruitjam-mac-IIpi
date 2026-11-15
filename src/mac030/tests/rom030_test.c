/* The patched ROM's header (plan Task 5; Review Focus 3). */
#include <stdlib.h>
#include <string.h>
#include "rom030.h"
#include "check.h"

static rom030_header_t good(const uint8_t *rom)
{
	rom030_header_t h;
	memset(&h, 0, sizeof h);
	memcpy(h.magic, ROM030_MAGIC, 8);
	h.version = ROM030_VERSION;
	h.rom_checksum = ROM030_IISI_CHECKSUM;
	h.rom_crc32 = rom030_crc32(rom, ROM030_ROM_SIZE);
	h.ram_size = 8u << 20;
	h.model_id = 12; h.cpu = 3; h.fpu = 0;
	h.screen_w = 640; h.screen_h = 480; h.screen_depth = 1;
	return h;
}

int main(void)
{
	CHECK(rom030_crc32((const uint8_t *)"123456789", 9) == 0xCBF43926u);

	uint8_t *rom = malloc(ROM030_ROM_SIZE);
	for (uint32_t i = 0; i < ROM030_ROM_SIZE; i++)
		rom[i] = (uint8_t)(i * 31 + 7);
	rom030_header_t h = good(rom);
	CHECK(rom030_check(&h, rom, 8u << 20) == ROM030_OK);

	h.magic[0] = 'X';
	CHECK(rom030_check(&h, rom, 8u << 20) == ROM030_NO_HEADER);
	h = good(rom); h.version = ROM030_VERSION + 1;
	CHECK(rom030_check(&h, rom, 8u << 20) == ROM030_BAD_VERSION);
	h = good(rom); h.version = 1;	/* the 1-bit-only patched ROM */
	CHECK(rom030_check(&h, rom, 8u << 20) == ROM030_BAD_VERSION);
	h = good(rom); rom[1000] ^= 1;
	CHECK(rom030_check(&h, rom, 8u << 20) == ROM030_BAD_CRC);
	rom[1000] ^= 1;
	CHECK(rom030_check(&h, rom, 16u << 20) == ROM030_WRONG_RAM);
	const char *msg = rom030_message(ROM030_WRONG_RAM);
	CHECK(strstr(msg, "prep030") != NULL);
	CHECK(rom030_check_message(&h, 16u << 20) != NULL &&
	      strstr(rom030_check_message(&h, 16u << 20), "tools/prep030.sh YOUR.rom 16") != NULL);
	CHECK(strstr(rom030_message(ROM030_NO_HEADER), "prep030") != NULL);
	CHECK(sizeof(rom030_header_t) <= ROM030_HEADER_AREA);
	return CHECK_DONE("rom030_test");
}
