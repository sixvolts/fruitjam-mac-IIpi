/* See sound_ring.h.  head and tail count frames forever (wrapping at 2^32);
 * the acquire/release pairs order the samples against the index that
 * publishes them, across the two cores. */
#include <string.h>
#include "config.h"
#include "sound_ring.h"

#define MASK (SOUND_RING_FRAMES - 1)

void sound_ring_init(sound_ring_t *r)
{
	memset(r, 0, sizeof(*r));
}

uint32_t MAC030_FAST(sound_ring_level)(const sound_ring_t *r)
{
	return __atomic_load_n(&r->head, __ATOMIC_ACQUIRE) - __atomic_load_n(&r->tail, __ATOMIC_ACQUIRE);
}

uint32_t MAC030_FAST(sound_ring_space)(const sound_ring_t *r)
{
	return SOUND_RING_FRAMES - sound_ring_level(r);
}

static int32_t mac_sample(const uint8_t *p, int bits)
{
	if (bits == 8)
		return ((int32_t)p[0] - 0x80) * 256;
	return (int16_t)(p[0] << 8 | p[1]);
}

uint32_t sound_ring_put_mac(sound_ring_t *r, const uint8_t *src, uint32_t frames,
			    int bits, int channels, int volume)
{
	uint32_t head = r->head;
	uint32_t space = SOUND_RING_FRAMES - (head - __atomic_load_n(&r->tail, __ATOMIC_ACQUIRE));
	if (frames > space)
		frames = space;
	int step = bits / 8;
	for (uint32_t i = 0; i < frames; i++) {
		int32_t v = mac_sample(src, bits);
		if (channels == 2) {
			v = (v + mac_sample(src + step, bits)) >> 1;
			src += 2 * step;
		} else {
			src += step;
		}
		r->buf[(head + i) & MASK] = (int16_t)((v * volume) >> 8);
	}
	__atomic_store_n(&r->head, head + frames, __ATOMIC_RELEASE);
	return frames;
}

uint32_t sound_ring_put_silence(sound_ring_t *r, uint32_t frames)
{
	uint32_t head = r->head;
	uint32_t space = SOUND_RING_FRAMES - (head - __atomic_load_n(&r->tail, __ATOMIC_ACQUIRE));
	if (frames > space)
		frames = space;
	for (uint32_t i = 0; i < frames; i++)
		r->buf[(head + i) & MASK] = 0;
	__atomic_store_n(&r->head, head + frames, __ATOMIC_RELEASE);
	return frames;
}

uint32_t sound_ring_get(sound_ring_t *r, int16_t *out, uint32_t n)
{
	uint32_t tail = r->tail;
	uint32_t level = __atomic_load_n(&r->head, __ATOMIC_ACQUIRE) - tail;
	uint32_t take = n < level ? n : level;
	for (uint32_t i = 0; i < take; i++)
		out[i] = r->buf[(tail + i) & MASK];
	memset(out + take, 0, (n - take) * sizeof(*out));
	__atomic_store_n(&r->tail, tail + take, __ATOMIC_RELEASE);
	return take;
}
