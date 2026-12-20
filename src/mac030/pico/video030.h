/* The 030 machine's HSTX scan-out: 640x480 60Hz RGB565 from a ring of
 * MAC030_SCAN_RING line buffers that core 0 fills ahead of the DMA
 * (docs/PERF.md has the measurements). */
#ifndef VIDEO030_H
#define VIDEO030_H
#include <stdint.h>

/* Set up HSTX, the DMA command list and the frame IRQ on the calling core
 * (core 0).  The ring starts black. */
void video030_init(void);
/* The absolute line the DMA fetches next: frames * 480 + row, row 0 before
 * the active area and 480 after it.  Wraps every 2^22 frames (19 hours). */
int32_t video030_pos(void);
/* Ring buffer i % MAC030_SCAN_RING: 640 RGB565 pixels */
uint16_t *video030_line(uint32_t i);
/* Convert every line mac030_scan_next allows from the Mac's frame buffer */
void video030_fill(const uint8_t *fb);
/* Lines the DMA reached before core 0 converted them */
extern volatile uint32_t video030_late;
/* Diagnostics: HSTX FIFO empty seen in frame_irq, max frame-interval jitter (us) */
extern volatile uint32_t video030_fifo_empty;
extern volatile uint32_t video030_frame_jitter_max_us;

#endif
