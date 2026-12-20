/* The 030 machine's HSTX scan-out (see video030.h).  Timing, pins, sync
 * words and the command-list layout follow src/video_hstx.c (from the
 * pico-examples-rp2350 DVI encoder, Scott Shawcroft for Adafruit, MIT); the
 * pixels are RGB565, two per 32-bit word, first pixel in the low half, and
 * active line r reads ring buffer r % MAC030_SCAN_RING. */
#include <stdlib.h>
#include <string.h>
#include "pico/stdlib.h"
#include "hardware/dma.h"
#include "hardware/gpio.h"
#include "hardware/irq.h"
#include "hardware/structs/bus_ctrl.h"
#include "hardware/structs/hstx_ctrl.h"
#include "hardware/structs/hstx_fifo.h"
#include "hardware/structs/timer.h"
#include "clocking.h"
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
typedef struct {
	uint32_t read_addr;
	uint32_t write_addr;
	uint32_t transfer_count;
	uint32_t ctrl_trig;
} video_cmd_t;
static video_cmd_t *commands;
static uintptr_t commands_addr;
static uint32_t active_pair;	/* command entry index of active line 0 */
static uint8_t pixel_ch, command_ch, wrap_ch;
static volatile uint32_t frames;
volatile uint32_t video030_late;
volatile uint32_t video030_fifo_empty;
volatile uint32_t video030_frame_jitter_max_us;

uint16_t *video030_line(uint32_t i) { return (uint16_t *)&ring[i % RING][1]; }

/* The command list self-loops via wrap_ch -> command_ch with no CPU deadline;
 * frame_irq only fires once per frame when wrap_ch reloads command_ch. */
static void __not_in_flash_func(frame_irq)(void)
{
	dma_hw->intr = 1u << wrap_ch;
	if (hstx_fifo_hw->stat & HSTX_FIFO_STAT_EMPTY_BITS)
		video030_fifo_empty++;
	uint32_t now = timer_hw->timerawl;
	static uint32_t last_frame_us;
	if (last_frame_us) {
		int32_t dev = (int32_t)(now - last_frame_us) - 16667;
		uint32_t adev = dev < 0 ? (uint32_t)(-dev) : (uint32_t)dev;
		if (adev > video030_frame_jitter_max_us)
			video030_frame_jitter_max_us = adev;
	}
	last_frame_us = now;
	frames = (frames + 1) % FRAME_WRAP;
}

int32_t __not_in_flash_func(video030_pos)(void)
{
	static int32_t last_pos;
	uint32_t f, a;
	do {
		f = frames;
		a = dma_hw->ch[command_ch].read_addr;
	} while (f != frames);
	/* The command channel has loaded entries 0..p-1, so entry p-1 is
	 * running; active line r is entry active_pair + r, so the first line
	 * not yet being fetched is p - active_pair. */
	int32_t row = (int32_t)((a - (uintptr_t)commands) / sizeof(video_cmd_t)) - (int32_t)active_pair;
	row = row < 0 ? 0 : row > H ? H : row;
	int32_t pos = (int32_t)f * H + row;
	/* During the ~32us between DMA wrap and line-0 frame_irq, row is 0
	 * while frames has not incremented yet; clamp monotonically. */
	if (pos < last_pos && last_pos - pos <= H)
		pos = last_pos;
	else
		last_pos = pos;
	return pos;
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
	/* Standard VESA DMT 640x480@60Hz (negative HSync/VSync):
	 *   H: 640 active + 16 fp + 96 sync + 48 bp = 800 pixels
	 *   V: 480 active + 10 fp +  2 sync + 33 bp = 525 lines
	 *   pclk = 25.175 MHz nominal -> pll_sys = 126.0 MHz -> 25.200 MHz
	 *   actual (60.00 Hz, inside DVI/HDMI >= 25.0 MHz spec). */
	hstx_clock_hz(251750000u);

	const int h_front = 16, h_sync = 96, h_back = 48;
	const int v_front = 10, v_sync = 2, v_back = 33;
	const int v_total = H + v_front + v_sync + v_back;	/* 525 */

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

	/* Each entry configures all 4 base registers of pixel_ch (read_addr,
	 * write_addr, transfer_count, ctrl_trig).  The final line chains to
	 * wrap_ch (leaving DMA channel 2 free for PIO-USB), which reloads
	 * command_ch.al3_read_addr_trig = commands and raises DMA_IRQ_2 once
	 * per frame with zero CPU restart deadline and zero self-overwrite race. */
	commands = (video_cmd_t *)malloc((size_t)v_total * sizeof(video_cmd_t));
	if (!commands)
		return;
	commands_addr = (uintptr_t)commands;
	pixel_ch = dma_claim_unused_channel(true);	/* 0 */
	command_ch = dma_claim_unused_channel(true);	/* 1 */
	wrap_ch = 3;	/* skip 2 (hardcoded PIO-USB tx_ch) */
	dma_channel_claim(wrap_ch);

	const uint32_t pixel_ctrl =
		((uint32_t)command_ch << DMA_CH0_CTRL_TRIG_CHAIN_TO_LSB) |
		(DREQ_HSTX << DMA_CH0_CTRL_TRIG_TREQ_SEL_LSB) |
		DMA_CH0_CTRL_TRIG_IRQ_QUIET_BITS | DMA_CH0_CTRL_TRIG_INCR_READ_BITS |
		DMA_CH0_CTRL_TRIG_EN_BITS | (DMA_SIZE_32 << DMA_CH0_CTRL_TRIG_DATA_SIZE_LSB) |
		/* HSTX's FIFO holds only 16 RGB565 pixels (0.63us): serve video
		 * before the other channels */
		DMA_CH0_CTRL_TRIG_HIGH_PRIORITY_BITS;
	const uint32_t pixel_ctrl_wrap =
		((uint32_t)wrap_ch << DMA_CH0_CTRL_TRIG_CHAIN_TO_LSB) |
		(DREQ_HSTX << DMA_CH0_CTRL_TRIG_TREQ_SEL_LSB) |
		DMA_CH0_CTRL_TRIG_IRQ_QUIET_BITS | DMA_CH0_CTRL_TRIG_INCR_READ_BITS |
		DMA_CH0_CTRL_TRIG_EN_BITS | (DMA_SIZE_32 << DMA_CH0_CTRL_TRIG_DATA_SIZE_LSB) |
		DMA_CH0_CTRL_TRIG_HIGH_PRIORITY_BITS;

	active_pair = (uint32_t)(v_sync + v_back);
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
		commands[line].read_addr = (uintptr_t)list;
		commands[line].write_addr = (uintptr_t)&hstx_fifo_hw->fifo;
		commands[line].transfer_count = n;
		commands[line].ctrl_trig = (line == v_total - 1) ? pixel_ctrl_wrap : pixel_ctrl;
	}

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
	for (int i = 12; i <= 19; ++i) {
		gpio_set_function(i, 0);	/* HSTX */
		gpio_set_slew_rate(i, GPIO_SLEW_RATE_FAST);
	}

	/* The command channel writes 4 words into pixel_ch's base registers
	 * (a 16-byte write ring: read_addr, write_addr, transfer_count, ctrl_trig) */
	dma_channel_config c = dma_channel_get_default_config(command_ch);
	channel_config_set_transfer_data_size(&c, DMA_SIZE_32);
	channel_config_set_read_increment(&c, true);
	channel_config_set_write_increment(&c, true);
	channel_config_set_ring(&c, true, 4);
	channel_config_set_high_priority(&c, true);
	dma_channel_configure(command_ch, &c, &dma_hw->ch[pixel_ch].read_addr, commands, 4, false);

	/* wrap_ch reloads command_ch at the end of every frame and fires DMA_IRQ_2 */
	dma_channel_config wc = dma_channel_get_default_config(wrap_ch);
	channel_config_set_transfer_data_size(&wc, DMA_SIZE_32);
	channel_config_set_read_increment(&wc, false);
	channel_config_set_write_increment(&wc, false);
	channel_config_set_high_priority(&wc, true);
	dma_channel_configure(wrap_ch, &wc, &dma_hw->ch[command_ch].al3_read_addr_trig, &commands_addr, 1, false);

	dma_hw->ints2 = 1u << wrap_ch;
	dma_hw->inte2 = 1u << wrap_ch;
	irq_set_exclusive_handler(DMA_IRQ_2, frame_irq);
	irq_set_priority(DMA_IRQ_2, PICO_HIGHEST_IRQ_PRIORITY);
	irq_set_enabled(DMA_IRQ_2, true);
	bus_ctrl_hw->priority = BUSCTRL_BUS_PRIORITY_DMA_W_BITS | BUSCTRL_BUS_PRIORITY_DMA_R_BITS |
				BUSCTRL_BUS_PRIORITY_PROC0_BITS;

	dma_hw->ch[command_ch].al3_read_addr_trig = (uintptr_t)commands;
}
