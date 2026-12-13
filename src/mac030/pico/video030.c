/* The 030 machine's HSTX scan-out (see video030.h).  Timing, pins, sync
 * words and the command-list layout follow src/video_hstx.c (from the
 * pico-examples-rp2350 DVI encoder, Scott Shawcroft for Adafruit, MIT); the
 * pixels are RGB565, two per 32-bit word, first pixel in the low half, and
 * active line r reads ring buffer r % MAC030_SCAN_RING. */
#include <math.h>
#include <stdlib.h>
#include <string.h>
#include "pico/stdlib.h"
#include "hardware/dma.h"
#include "hardware/gpio.h"
#include "hardware/irq.h"
#include "hardware/structs/bus_ctrl.h"
#include "hardware/structs/hstx_ctrl.h"
#include "hardware/structs/hstx_fifo.h"
#include "clocking.h"
#include "gtf.h"
#include "scan.h"
#include "video030.h"

#define W MAC030_SCAN_W
#define H 480
#define RING MAC030_SCAN_RING
#define FRAME_WRAP (1u << 22)	/* frames * H stays below 2^31 */

#define TMDS_CTRL_00 0x354u
#define TMDS_CTRL_01 0x0abu
#define TMDS_CTRL_10 0x154u
#define TMDS_CTRL_11 0x2abu
#define SYNC_V0_H0 (TMDS_CTRL_00 | (TMDS_CTRL_00 << 10) | (TMDS_CTRL_00 << 20))
#define SYNC_V0_H1 (TMDS_CTRL_01 | (TMDS_CTRL_00 << 10) | (TMDS_CTRL_00 << 20))
#define SYNC_V1_H0 (TMDS_CTRL_10 | (TMDS_CTRL_00 << 10) | (TMDS_CTRL_00 << 20))
#define SYNC_V1_H1 (TMDS_CTRL_11 | (TMDS_CTRL_00 << 10) | (TMDS_CTRL_00 << 20))

#define HSTX_CMD_RAW_REPEAT  (0x1u << 12)
#define HSTX_CMD_TMDS        (0x2u << 12)
#define HSTX_CMD_NOP         (0xfu << 12)

/* One DMA channel carries both the command words and the pixels with one
 * fixed ctrl, so neither is byte-swapped (video_hstx.c swaps both) */
static uint32_t vblank_vsync_off[] = {
	HSTX_CMD_RAW_REPEAT, SYNC_V1_H1, HSTX_CMD_RAW_REPEAT, SYNC_V1_H0, HSTX_CMD_RAW_REPEAT, SYNC_V1_H1,
};
static uint32_t vblank_vsync_on[] = {
	HSTX_CMD_RAW_REPEAT, SYNC_V0_H1, HSTX_CMD_RAW_REPEAT, SYNC_V0_H0, HSTX_CMD_RAW_REPEAT, SYNC_V0_H1,
};
/* A line's horizontal blanking (front porch, sync, back porch) */
#define HBLANK_WORDS 8
static const uint32_t hblank[HBLANK_WORDS] = {
	HSTX_CMD_RAW_REPEAT, SYNC_V1_H1, HSTX_CMD_NOP,
	HSTX_CMD_RAW_REPEAT, SYNC_V1_H0, HSTX_CMD_NOP,
	HSTX_CMD_RAW_REPEAT, SYNC_V1_H1,
};
/* The last back-porch line, then line 0's blanking */
static uint32_t vblank_then_hblank[6 + HBLANK_WORDS];
/* The first front-porch line, whose blanking line 479's buffer carried */
static uint32_t blank_active[] = {HSTX_CMD_RAW_REPEAT, SYNC_V1_H1};

/* Each active line is one DMA transfer from its ring buffer: the pixel
 * command, 320 words of pixels, then the next line's blanking.  A transfer
 * never ends with only pixels queued: HSTX's 8-word FIFO holds 16 RGB565
 * pixels (0.7us), but 160 pixels of blanking (6.7us) cover the DMA's chain
 * to the next transfer. */
#define LINE_WORDS (1 + W / 2 + HBLANK_WORDS)
static uint32_t ring[RING][LINE_WORDS];
static uint32_t *commands;
static uint32_t active_pair;	/* command pair index of line 0 */
static uint8_t pixel_ch, command_ch;
static volatile uint32_t frames;
volatile uint32_t video030_late;

uint16_t *video030_line(uint32_t i) { return (uint16_t *)&ring[i % RING][1]; }

static void __not_in_flash_func(frame_irq)(void)
{
	dma_hw->intr = 1u << pixel_ch;
	frames = (frames + 1) % FRAME_WRAP;
	dma_hw->ch[command_ch].al3_read_addr_trig = (uintptr_t)commands;
}

int32_t __not_in_flash_func(video030_pos)(void)
{
	uint32_t f, a;
	do {
		f = frames;
		a = dma_hw->ch[command_ch].read_addr;
	} while (f != frames);
	/* The command channel has loaded pairs 0..p-1, so pair p-1 is running;
	 * active line r is pair active_pair + r, so the first line not yet
	 * being fetched is p - active_pair */
	int32_t row = (int32_t)((a - (uintptr_t)commands) / 8) - (int32_t)active_pair;
	row = row < 0 ? 0 : row > H ? H : row;
	return (int32_t)f * H + row;
}

void __not_in_flash_func(video030_fill)(const uint8_t *fb)
{
	static int32_t next;
	static bool started;
	if (!commands)
		return;
	int32_t pos = video030_pos();
	/* Start at the DMA, and after the frame counter wraps */
	if (!started || next > pos + RING) {
		next = pos;
		started = true;
	}
	for (;;) {
		int32_t l = mac030_scan_next(next, pos, RING);
		if (l < 0)
			break;
		video030_late += (uint32_t)(l - next);
		mac030_scan_line(video030_line(l), fb + (uint32_t)(l % H) * mac030_scan.row_bytes,
				 mac030_scan.depth, mac030_scan.lut);
		next = l + 1;
		pos = video030_pos();
	}
}

void video030_init(void)
{
	gtf_mode_t mode;
	gtf_calculate(&mode, W, H, 60);
	hstx_clock_hz(rint(mode.pclk * 1000 * 1000 * 10));

	int v_total = mode.vfl, v_front = mode.vss - mode.vr;
	int v_back = mode.vfl - mode.vse, v_sync = mode.vse - mode.vss;
	int h_front = mode.hss - mode.hr, h_back = mode.hfl - mode.hse, h_sync = mode.hse - mode.hss;

	vblank_vsync_off[0] |= h_front;
	vblank_vsync_off[2] |= h_sync;
	vblank_vsync_off[4] |= h_back + W;
	vblank_vsync_on[0] |= h_front;
	vblank_vsync_on[2] |= h_sync;
	vblank_vsync_on[4] |= h_back + W;
	uint32_t hb[HBLANK_WORDS];
	memcpy(hb, hblank, sizeof hb);
	hb[0] |= h_front;
	hb[3] |= h_sync;
	hb[6] |= h_back;
	memcpy(vblank_then_hblank, vblank_vsync_off, sizeof vblank_vsync_off);
	memcpy(vblank_then_hblank + 6, hb, sizeof hb);
	blank_active[0] |= W;
	for (int i = 0; i < RING; i++) {
		memset(ring[i], 0, sizeof ring[i]);
		ring[i][0] = HSTX_CMD_TMDS | W;
		memcpy(&ring[i][1 + W / 2], hb, sizeof hb);
	}

	/* Each pair is (transfer count, read address), one per line; a final
	 * null pair raises the frame IRQ.  Line order: vsync, back porch,
	 * active, front porch, as video_hstx.c. */
	size_t words = (size_t)(v_total + 1) * 2;
	commands = (uint32_t *)malloc(words * sizeof(uint32_t));
	if (!commands)
		return;
	pixel_ch = dma_claim_unused_channel(true);
	command_ch = dma_claim_unused_channel(true);

	size_t w = 0;
	active_pair = v_sync + v_back;
	for (int line = 0; line < v_total; line++) {
		const uint32_t *list;
		uint32_t n;
		if (line < v_sync) {
			list = vblank_vsync_on, n = count_of(vblank_vsync_on);
		} else if (line == (int)active_pair - 1) {
			list = vblank_then_hblank, n = count_of(vblank_then_hblank);
		} else if (line < (int)active_pair) {
			list = vblank_vsync_off, n = count_of(vblank_vsync_off);
		} else if (line < (int)active_pair + H) {
			list = ring[(line - active_pair) % RING], n = LINE_WORDS;
		} else if (line == (int)active_pair + H) {
			list = blank_active, n = count_of(blank_active);
		} else {
			list = vblank_vsync_off, n = count_of(vblank_vsync_off);
		}
		commands[w++] = n;
		commands[w++] = (uintptr_t)list;
	}
	commands[w++] = 0;
	commands[w++] = 0;

	dma_channel_hw_addr(pixel_ch)->al1_ctrl =
		(command_ch << DMA_CH0_CTRL_TRIG_CHAIN_TO_LSB) |
		(DREQ_HSTX << DMA_CH0_CTRL_TRIG_TREQ_SEL_LSB) |
		DMA_CH0_CTRL_TRIG_IRQ_QUIET_BITS | DMA_CH0_CTRL_TRIG_INCR_READ_BITS |
		DMA_CH0_CTRL_TRIG_EN_BITS | (DMA_SIZE_32 << DMA_CH0_CTRL_TRIG_DATA_SIZE_LSB) |
		/* HSTX's FIFO holds only 16 RGB565 pixels (0.7us): serve video
		 * before the other channels */
		DMA_CH0_CTRL_TRIG_HIGH_PRIORITY_BITS;
	dma_channel_hw_addr(pixel_ch)->al1_write_addr = (uintptr_t)&hstx_fifo_hw->fifo;

	/* RGB565: red 5 bits, green 6, blue 5; two pixels per word */
	hstx_ctrl_hw->expand_tmds =
		4 << HSTX_CTRL_EXPAND_TMDS_L2_NBITS_LSB | 8 << HSTX_CTRL_EXPAND_TMDS_L2_ROT_LSB |
		5 << HSTX_CTRL_EXPAND_TMDS_L1_NBITS_LSB | 3 << HSTX_CTRL_EXPAND_TMDS_L1_ROT_LSB |
		4 << HSTX_CTRL_EXPAND_TMDS_L0_NBITS_LSB | 29 << HSTX_CTRL_EXPAND_TMDS_L0_ROT_LSB;
	hstx_ctrl_hw->expand_shift =
		2 << HSTX_CTRL_EXPAND_SHIFT_ENC_N_SHIFTS_LSB | 16 << HSTX_CTRL_EXPAND_SHIFT_ENC_SHIFT_LSB |
		1 << HSTX_CTRL_EXPAND_SHIFT_RAW_N_SHIFTS_LSB | 0 << HSTX_CTRL_EXPAND_SHIFT_RAW_SHIFT_LSB;
	hstx_ctrl_hw->csr = 0;
	hstx_ctrl_hw->csr = HSTX_CTRL_CSR_EXPAND_EN_BITS | (5u << HSTX_CTRL_CSR_CLKDIV_LSB) |
		(5u << HSTX_CTRL_CSR_N_SHIFTS_LSB) | (2u << HSTX_CTRL_CSR_SHIFT_LSB) | HSTX_CTRL_CSR_EN_BITS;

#define HSTX_FIRST_PIN 12
	hstx_ctrl_hw->bit[HSTX_CKP - HSTX_FIRST_PIN] = HSTX_CTRL_BIT0_CLK_BITS;
	hstx_ctrl_hw->bit[(HSTX_CKP ^ 1) - HSTX_FIRST_PIN] = HSTX_CTRL_BIT0_CLK_BITS | HSTX_CTRL_BIT0_INV_BITS;
	const int pinout[] = {HSTX_D0P, HSTX_D1P, HSTX_D2P};
	for (uint lane = 0; lane < 3; lane++) {
		uint32_t sel = (lane * 10) << HSTX_CTRL_BIT0_SEL_P_LSB | (lane * 10 + 1) << HSTX_CTRL_BIT0_SEL_N_LSB;
		hstx_ctrl_hw->bit[pinout[lane] - HSTX_FIRST_PIN] = sel;
		hstx_ctrl_hw->bit[(pinout[lane] ^ 1) - HSTX_FIRST_PIN] = sel | HSTX_CTRL_BIT0_INV_BITS;
	}
	for (int i = 12; i <= 19; ++i)
		gpio_set_function(i, 0);	/* HSTX */

	/* The command channel writes a pair into the pixel channel's count and
	 * read-address-and-trigger registers (an 8-byte write ring) */
	dma_channel_config c = dma_channel_get_default_config(command_ch);
	channel_config_set_transfer_data_size(&c, DMA_SIZE_32);
	channel_config_set_read_increment(&c, true);
	channel_config_set_write_increment(&c, true);
	channel_config_set_ring(&c, true, 3);
	channel_config_set_high_priority(&c, true);
	dma_channel_configure(command_ch, &c, &dma_hw->ch[pixel_ch].al3_transfer_count, commands, 2, false);

	dma_hw->ints2 = 1u << pixel_ch;
	dma_hw->inte2 = 1u << pixel_ch;
	irq_set_exclusive_handler(DMA_IRQ_2, frame_irq);
	/* Above PIO USB's 1ms timer IRQ, which runs whole USB transactions:
	 * the restart must come before HSTX's FIFO drains, or the monitor
	 * loses sync */
	irq_set_priority(DMA_IRQ_2, PICO_HIGHEST_IRQ_PRIORITY);
	irq_set_enabled(DMA_IRQ_2, true);
	bus_ctrl_hw->priority = BUSCTRL_BUS_PRIORITY_DMA_W_BITS | BUSCTRL_BUS_PRIORITY_DMA_R_BITS |
				BUSCTRL_BUS_PRIORITY_PROC0_BITS;

	dma_hw->ch[command_ch].al3_read_addr_trig = (uintptr_t)commands;
}
