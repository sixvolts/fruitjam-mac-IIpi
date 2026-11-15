/* The ring that carries the Mac's sound from core 1 (the audio interrupt) to
 * core 0 (I2S): Mac sample formats in, mono signed 16-bit out. */
#include <string.h>
#include "sound_ring.h"
#include "check.h"

static sound_ring_t ring;

int main(void)
{
	int16_t out[8];

	/* 16-bit mono is big-endian and signed */
	sound_ring_init(&ring);
	const uint8_t s16[] = { 0x12, 0x34, 0xff, 0xfe };
	CHECK(sound_ring_put_mac(&ring, s16, 2, 16, 1, SOUND_VOLUME_FULL) == 2);
	CHECK(sound_ring_level(&ring) == 2);
	CHECK(sound_ring_get(&ring, out, 2) == 2);
	CHECK(out[0] == 0x1234 && out[1] == -2);

	/* 8-bit is unsigned around 0x80 */
	const uint8_t u8[] = { 0x80, 0xff, 0x00 };
	CHECK(sound_ring_put_mac(&ring, u8, 3, 8, 1, SOUND_VOLUME_FULL) == 3);
	CHECK(sound_ring_get(&ring, out, 3) == 3);
	CHECK(out[0] == 0 && out[1] == 127 * 256 && out[2] == -128 * 256);

	/* Stereo becomes the average of left and right */
	const uint8_t st16[] = { 0x10, 0x00, 0x30, 0x00,  0x80, 0x00, 0x80, 0x00 };
	CHECK(sound_ring_put_mac(&ring, st16, 2, 16, 2, SOUND_VOLUME_FULL) == 2);
	CHECK(sound_ring_get(&ring, out, 2) == 2);
	CHECK(out[0] == 0x2000 && out[1] == -32768);
	const uint8_t st8[] = { 0x90, 0x70 };
	CHECK(sound_ring_put_mac(&ring, st8, 1, 8, 2, SOUND_VOLUME_FULL) == 1);
	CHECK(sound_ring_get(&ring, out, 1) == 1);
	CHECK(out[0] == 0);

	/* Volume scales; zero is silence */
	CHECK(sound_ring_put_mac(&ring, s16, 1, 16, 1, SOUND_VOLUME_FULL / 2) == 1);
	CHECK(sound_ring_put_mac(&ring, s16, 1, 16, 1, 0) == 1);
	CHECK(sound_ring_get(&ring, out, 2) == 2);
	CHECK(out[0] == 0x1234 / 2 && out[1] == 0);

	/* Underrun: the rest is padded with silence, and only real frames count */
	CHECK(sound_ring_put_mac(&ring, s16, 1, 16, 1, SOUND_VOLUME_FULL) == 1);
	memset(out, 0x55, sizeof(out));
	CHECK(sound_ring_get(&ring, out, 4) == 1);
	CHECK(out[0] == 0x1234 && out[1] == 0 && out[2] == 0 && out[3] == 0);
	CHECK(sound_ring_level(&ring) == 0);

	/* Silence takes room like sound, so an idle mixer still paces requests */
	CHECK(sound_ring_put_mac(&ring, s16, 1, 16, 1, SOUND_VOLUME_FULL) == 1);
	CHECK(sound_ring_put_silence(&ring, 3) == 3);
	CHECK(sound_ring_level(&ring) == 4);
	memset(out, 0x55, sizeof(out));
	CHECK(sound_ring_get(&ring, out, 4) == 4);
	CHECK(out[0] == 0x1234 && out[1] == 0 && out[2] == 0 && out[3] == 0);
	CHECK(sound_ring_put_silence(&ring, SOUND_RING_FRAMES + 1) == SOUND_RING_FRAMES);
	CHECK(sound_ring_space(&ring) == 0);
	sound_ring_init(&ring);

	/* Full: only the free space is taken, the rest is dropped */
	static uint8_t big[(SOUND_RING_FRAMES + 10) * 2];
	for (unsigned i = 0; i < sizeof(big) / 2; i++) {
		big[2 * i] = (uint8_t)(i >> 8);
		big[2 * i + 1] = (uint8_t)i;
	}
	sound_ring_init(&ring);
	CHECK(sound_ring_space(&ring) == SOUND_RING_FRAMES);
	CHECK(sound_ring_put_mac(&ring, big, SOUND_RING_FRAMES + 10, 16, 1, SOUND_VOLUME_FULL)
	      == SOUND_RING_FRAMES);
	CHECK(sound_ring_space(&ring) == 0);
	CHECK(sound_ring_put_mac(&ring, big, 1, 16, 1, SOUND_VOLUME_FULL) == 0);

	/* Wraparound keeps the order */
	CHECK(sound_ring_get(&ring, out, 3) == 3);
	CHECK(out[0] == 0 && out[1] == 1 && out[2] == 2);
	CHECK(sound_ring_put_mac(&ring, big + 2 * 5000 % sizeof(big), 3, 16, 1, SOUND_VOLUME_FULL) == 3);
	int bad = 0;
	for (unsigned i = 3; i < SOUND_RING_FRAMES; i++) {
		int16_t v;
		sound_ring_get(&ring, &v, 1);
		bad += v != (int16_t)i;
	}
	CHECK(bad == 0);
	CHECK(sound_ring_get(&ring, out, 3) == 3);
	CHECK(out[0] == (int16_t)(5000 % (sizeof(big) / 2)) && out[2] == out[0] + 2);
	CHECK(sound_ring_level(&ring) == 0);

	return CHECK_DONE("sound_ring_test");
}
