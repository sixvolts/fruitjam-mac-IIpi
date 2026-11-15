/* C entry points into the 030 machine's C++ start-up (boot030.cpp). */
#ifndef MAC030_BOOT030_H
#define MAC030_BOOT030_H
#include <stdbool.h>
#include <stdint.h>
#include "rom030.h"
#ifdef __cplusplus
extern "C" {
#endif
bool mac030_boot(uint8_t *ram, uint32_t ram_size, const rom030_header_t *hdr, const uint8_t *rom);
void mac030_run(void);	/* doesn't return */
uint8_t *mac030_video_fb(void);
#ifdef __cplusplus
}
#endif
#endif
