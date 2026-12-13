/* The 030 machine's sound sink: the Fruit Jam's DAC over I2S (PIO 1, GPIO
 * 24-27), fed on core 0 from mac030_sound_ring (audio_board.cpp).  The I2S
 * DMA's clock is what paces the Mac's Sound Manager: each buffer taken here
 * makes room in the ring, and the ring's room is what makes core 1 ask the
 * Mac for the next block. */
#include <stdio.h>
#include "pico/stdlib.h"
#include "pico/audio_i2s.h"
#include "hardware/dma.h"
#include "hardware/irq.h"
#include "hardware/pio.h"
#include "fruitjam_dac.h"
#include "audio_board.h"
#include "chime.h"
#include "sound030.h"

/* 256 frames is 11.6ms; three of them sit between the ring and the DAC */
enum { FRAMES_PER_BUFFER = 256, BUFFERS = 3 };

static audio_format_t format = {
	.format = AUDIO_BUFFER_FORMAT_PCM_S16,
	.sample_freq = 22050,
	.channel_count = 1,
};
static struct audio_buffer_format producer_format = {
	.format = &format,
	.sample_stride = 2,
};
static struct audio_buffer_pool *pool;
static bool running;

static mac030_chime_t chime;	/* the startup chime, mixed over the Mac's sound */

bool mac030_sound_out_ready(void)
{
	return running;
}

void sound030_init(void)
{
	if (!fruitjam_dac_init()) {
		printf("mac030: DAC init failed, sound off\n");
		return;
	}

	/* audio_i2s_setup claims the channel and state machine it is given:
	 * find free ones (USB has DMA 2, video 0 and 1; core 1's SD card
	 * claims its own later) */
	int dma = dma_claim_unused_channel(true);
	dma_channel_unclaim(dma);
	int sm = pio_claim_unused_sm(pio1, true);
	pio_sm_unclaim(pio1, sm);
	struct audio_i2s_config config = {
		.data_pin = PICO_AUDIO_I2S_DATA_PIN,
		.clock_pin_base = PICO_AUDIO_I2S_CLOCK_PIN_BASE,
		.dma_channel = (uint8_t)dma,
		.pio_sm = (uint8_t)sm,
	};
	if (!audio_i2s_setup(&format, &config)) {
		printf("mac030: I2S setup failed, sound off\n");
		return;
	}
	pool = audio_new_producer_pool(&producer_format, BUFFERS, FRAMES_PER_BUFFER);
	if (!pool || !audio_i2s_connect(pool)) {
		printf("mac030: I2S connect failed, sound off\n");
		return;
	}
	audio_i2s_set_enabled(true);
	/* Keep audio DMA ISR below PIO-USB's 1 ms SOF timer (0x80) so XIP cache
	 * misses in pico_audio_i2s's Flash callback never add USB SOF jitter. */
	irq_set_priority(DMA_IRQ_0, 0xC0);
	mac030_chime_init(&chime);
	running = true;
	printf("mac030: I2S on PIO1 SM%d, DMA %d\n", sm, dma);
}

void sound030_poll(void)
{
	if (!running)
		return;
	audio_buffer_t *b;
	while ((b = take_audio_buffer(pool, false)) != NULL) {
		int16_t *s = (int16_t *)b->buffer->bytes;
		sound_ring_get(&mac030_sound_ring, s, FRAMES_PER_BUFFER);
		mac030_chime_mix(&chime, s, FRAMES_PER_BUFFER, mac030_chime_pcm, mac030_chime_frames);
		b->sample_count = FRAMES_PER_BUFFER;
		give_audio_buffer(pool, b);
	}
}
