// SPDX-License-Identifier: GPL-2.0-or-later
/* Basilisk II's audio platform layer for the 030 machine, in place of
 * SDL/audio_sdl.cpp.  One output format: 22050Hz (Day of the Tentacle's own
 * rate, so Apple Mixer need not resample), mono, 16-bit, in blocks of
 * AUDIO_BLOCK_FRAMES.
 *
 * The Mac's audio interrupt (core 1) has Apple Mixer mix one block and
 * appends it to mac030_sound_ring; the board drains the ring into the DAC at
 * its sample rate (core 0, pico/sound030.c).  A new block is asked for
 * whenever the ring has room for one, so the drain paces the Sound Manager
 * and its buffer completions arrive at the real playback rate.  If the Mac
 * falls behind, the DAC plays silence instead and nothing waits.
 *
 * Without a sink (the host build, or a board whose DAC did not start)
 * audio_open stays false and the Sound Manager finds no output device, as
 * before. */
#include "sysdeps.h"
#include "cpu_emulation.h"
#include "main.h"
#include "audio.h"
#include "audio_defs.h"
#include "memmap.h"
#include "sound_ring.h"
#include "audio_board.h"

enum {
	AUDIO_BLOCK_FRAMES = 512,	/* 23ms; a quarter of the ring */
	MAC_MAX_VOLUME = 0x0100,	/* 8.8 fixed point, as SDL/audio_sdl.cpp */
};

sound_ring_t mac030_sound_ring;

static int main_volume = MAC_MAX_VOLUME, speaker_volume = MAC_MAX_VOLUME;
static bool main_mute, speaker_mute;
static bool block_requested;	/* INTFLAG_AUDIO raised, AudioInterrupt not run yet */

/* The board's sink says whether it is running; none on the host */
extern "C" __attribute__((weak)) bool mac030_sound_out_ready(void) { return false; }

void AudioInit(void)
{
	AudioStatus.sample_rate = 22050u << 16;
	AudioStatus.sample_size = 16;
	AudioStatus.channels = 1;
	AudioStatus.mixer = 0;
	AudioStatus.num_sources = 0;
	audio_component_flags = cmpWantsRegisterMessage | k16BitOut;
	audio_sample_rates.assign(1, AudioStatus.sample_rate);
	audio_sample_sizes.assign(1, AudioStatus.sample_size);
	audio_channel_counts.assign(1, AudioStatus.channels);
	audio_frames_per_block = AUDIO_BLOCK_FRAMES;
	sound_ring_init(&mac030_sound_ring);
	block_requested = false;
	audio_open = mac030_sound_out_ready();
	printf("mac030: sound %s\n", audio_open ? "22050Hz mono 16-bit" : "off (no output)");
}

void AudioExit(void)
{
	audio_open = false;
}

/* At a Mac reset: the old System's request (and INTFLAG_AUDIO) are dropped */
void mac030_audio_reset(void)
{
	block_requested = false;
}

/* Called every CPU slice (basilisk_glue.cpp): whether to raise INTFLAG_AUDIO */
bool MAC030_FAST(mac030_audio_want_block)(void)
{
	if (block_requested || !AudioStatus.num_sources ||
	    sound_ring_space(&mac030_sound_ring) < AUDIO_BLOCK_FRAMES)
		return false;
	block_requested = true;
	return true;
}

static int ring_volume(void)
{
	if (main_mute || speaker_mute)
		return 0;
	return main_volume * speaker_volume * SOUND_VOLUME_FULL / (MAC_MAX_VOLUME * MAC_MAX_VOLUME);
}

static void queue_block(void);

/* MacOS audio interrupt: mix the next block and queue it for the DAC.
 * The request stays pending until the block is in the ring: Apple Mixer
 * runs as 68k code here, and the CPU loop asks mac030_audio_want_block on
 * every slice of it, so clearing it first asked for a second block before
 * the first was queued (every other block was dropped: sound twice as
 * fast, and choppy). */
void AudioInterrupt(void)
{
	queue_block();
	block_requested = false;
}

static void queue_block(void)
{
	/* A request raised just before a Restart: the new System has no
	 * sound globals yet, and audio_data is 0 */
	if (!audio_data) {
		sound_ring_put_silence(&mac030_sound_ring, AUDIO_BLOCK_FRAMES);
		return;
	}
	if (AudioStatus.mixer) {
		M68kRegisters r;
		r.a[0] = audio_data + adatStreamInfo;
		r.a[1] = AudioStatus.mixer;
		Execute68k(audio_data + adatGetSourceData, &r);
	} else {
		WriteMacInt32(audio_data + adatStreamInfo, 0);
	}

	/* Nothing mixed still takes a block's time, or the next request would
	 * come at once and the Mac would spend its time asking */
	uint32 info = ReadMacInt32(audio_data + adatStreamInfo);
	uint32 frames = info ? ReadMacInt32(info + scd_sampleCount) : 0;
	int bits = info ? ReadMacInt16(info + scd_sampleSize) : 0;
	int channels = info ? ReadMacInt16(info + scd_numChannels) : 0;
	if (!frames || frames > AUDIO_BLOCK_FRAMES * 4u || (bits != 8 && bits != 16) || (channels != 1 && channels != 2)) {
		sound_ring_put_silence(&mac030_sound_ring, AUDIO_BLOCK_FRAMES);
		return;
	}
	uint32 byte_len = frames * (uint32)channels * (uint32)(bits >> 3);
	const uint8 *src = memmap_mac2host(ReadMacInt32(info + scd_buffer), byte_len);
	if (!src) {
		sound_ring_put_silence(&mac030_sound_ring, AUDIO_BLOCK_FRAMES);
		return;
	}
	sound_ring_put_mac(&mac030_sound_ring, src, frames, bits, channels, ring_volume());
}

/* SDL locks its audio thread out around source changes.  Here only core 1
 * touches the Sound Manager's state; core 0 sees nothing but the ring. */
void audio_enter_stream(void) {}
void audio_exit_stream(void) {}

/* One format each, so Basilisk only ever asks for index 0 */
bool audio_set_sample_rate(int index) { return index == 0; }
bool audio_set_sample_size(int index) { return index == 0; }
bool audio_set_channels(int index) { return index == 0; }

/* Volumes: left in the upper 16 bits, right in the lower, 8.8 fixed point
 * with 0x0100 full; kept as one channel, as the SDL driver does */
static int one_channel(uint32 vol)
{
	int v = ((vol >> 16) + (vol & 0xffff)) / 2;
	return v > MAC_MAX_VOLUME ? MAC_MAX_VOLUME : v;
}
bool audio_get_main_mute(void) { return main_mute; }
uint32 audio_get_main_volume(void) { return ((uint32)main_volume << 16) + main_volume; }
bool audio_get_speaker_mute(void) { return speaker_mute; }
uint32 audio_get_speaker_volume(void) { return ((uint32)speaker_volume << 16) + speaker_volume; }
void audio_set_main_mute(bool mute) { main_mute = mute; }
void audio_set_main_volume(uint32 vol) { main_volume = one_channel(vol); }
void audio_set_speaker_mute(bool mute) { speaker_mute = mute; }
void audio_set_speaker_volume(uint32 vol) { speaker_volume = one_channel(vol); }
