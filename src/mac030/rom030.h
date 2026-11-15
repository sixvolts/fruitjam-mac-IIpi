/* The patched ROM's header, written by prep030 and checked by the firmware
 * and mac030-host.  Flash layout (XIP addresses):
 *   0x1017F000  header (ROM030_HEADER_AREA bytes)
 *   0x10180000  patched ROM (512KB, ending at 2MB)
 * The same bytes, header then ROM, are prep030's .bin file.  All fields are
 * 32-bit so the layout is the same on the host and the board. */
#ifndef MAC030_ROM030_H
#define MAC030_ROM030_H

#include <stddef.h>
#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

#define ROM030_MAGIC          "MAC030R1"
#define ROM030_VERSION        3u	/* 3: the slot ROM lists a 16-colour mode */
#define ROM030_IISI_CHECKSUM  0x36B7FB6Cu
#define ROM030_ROM_SIZE       0x80000u
#define ROM030_HEADER_AREA    0x1000u
#define ROM030_HEADER_XIP     0x1017F000u
#define ROM030_ROM_XIP        0x10180000u
#define ROM030_FILE_SIZE      (ROM030_HEADER_AREA + ROM030_ROM_SIZE)	/* 528,384 */

/* Values PatchROM computes that the drivers use later (rom_patches.cpp,
 * sony.cpp, disk.cpp, cdrom, slot_rom.cpp). */
typedef struct {
	uint32_t rom_version, universal_info, put_scrap_patch, get_scrap_patch;
	uint32_t sony_offset, serd_offset, microseconds_offset, debugutil_offset;
	uint32_t sony_disk_icon, sony_drive_icon, disk_icon, cdrom_icon;
	uint32_t slot_rom_size;
} rom_patch_state_t;

typedef struct {
	char     magic[8];
	uint32_t version;
	uint32_t rom_checksum;	/* the original ROM's Apple checksum */
	uint32_t rom_crc32;	/* CRC-32 of the 512KB patched ROM */
	uint32_t ram_size;	/* bytes; the ROM fits only this RAM size */
	uint32_t model_id, cpu, fpu;
	uint32_t screen_w, screen_h, screen_depth;
	rom_patch_state_t state;
} rom030_header_t;

typedef enum {
	ROM030_OK,
	ROM030_NO_HEADER,
	ROM030_BAD_VERSION,
	ROM030_BAD_CRC,
	ROM030_WRONG_RAM
} rom030_err_t;

rom030_err_t rom030_check(const rom030_header_t *h, const uint8_t *rom, uint32_t ram_size);
/* One line naming the problem and the fix. */
const char  *rom030_message(rom030_err_t e);
/* rom030_message for rom030_check's result, with the RAM sizes filled in;
 * NULL if the header is fine.  Uses a static buffer. */
const char  *rom030_check_message(const rom030_header_t *h, uint32_t ram_size);
uint32_t     rom030_crc32(const uint8_t *p, size_t n);	/* IEEE 802.3 */

#ifdef __cplusplus
}
#endif

#endif
