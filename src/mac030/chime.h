/* The startup chime: a recording played when the Mac starts or restarts,
 * as a real Mac's ROM plays its chime.  The build converts the .wav that
 * CMake MAC030_CHIME names (by default StartupMacII.wav, the Mac II chime)
 * into mac030_chime_pcm, 16-bit mono at 22050Hz; with it empty, none. */
#ifndef MAC030_CHIME_H
#define MAC030_CHIME_H
#include <stdint.h>
#ifdef __cplusplus
extern "C" {
#endif

extern const int16_t mac030_chime_pcm[];
extern const uint32_t mac030_chime_frames;	/* 0: no chime in this build */

/* Start the chime from the beginning (core 1, at the Mac's reset) */
void mac030_chime_trigger(void);

typedef struct { uint32_t pos, seen; } mac030_chime_t;	/* the player (core 0) */
void mac030_chime_init(mac030_chime_t *c);
/* Add the chime's next n samples to buf, clipped, if it's playing */
void mac030_chime_mix(mac030_chime_t *c, int16_t *buf, uint32_t n, const int16_t *pcm, uint32_t frames);

#ifdef __cplusplus
}
#endif
#endif
