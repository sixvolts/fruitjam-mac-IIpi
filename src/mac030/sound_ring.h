/* The Mac's sound output on its way to I2S: core 1 (the Mac's audio
 * interrupt) converts each block the Sound Manager mixed into mono signed
 * 16-bit samples and appends them; core 0 takes them for the DAC.  One
 * producer and one consumer, no locks. */
#ifndef SOUND_RING_H
#define SOUND_RING_H
#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

enum {
	SOUND_RING_FRAMES = 2048,	/* power of two: 93ms at 22050Hz */
	SOUND_VOLUME_FULL = 256,
};

typedef struct {
	int16_t buf[SOUND_RING_FRAMES];
	uint32_t head;		/* written by the producer only */
	uint32_t tail;		/* written by the consumer only */
} sound_ring_t;

void sound_ring_init(sound_ring_t *r);
/* Frames queued, and frames that still fit */
uint32_t sound_ring_level(const sound_ring_t *r);
uint32_t sound_ring_space(const sound_ring_t *r);
/* Producer: append FRAMES frames of Mac sound (big-endian; 8-bit unsigned
 * around 0x80 or 16-bit signed; 1 or 2 channels, averaged to one) scaled by
 * VOLUME (SOUND_VOLUME_FULL is unity).  Returns the frames taken: fewer when
 * the ring fills, and the rest are dropped. */
uint32_t sound_ring_put_mac(sound_ring_t *r, const uint8_t *src, uint32_t frames,
			    int bits, int channels, int volume);
/* Producer: append FRAMES frames of silence (as many as fit) */
uint32_t sound_ring_put_silence(sound_ring_t *r, uint32_t frames);
/* Consumer: fill OUT with N frames, silence past what is queued.  Returns the
 * frames that came from the ring. */
uint32_t sound_ring_get(sound_ring_t *r, int16_t *out, uint32_t n);

#ifdef __cplusplus
}
#endif
#endif
