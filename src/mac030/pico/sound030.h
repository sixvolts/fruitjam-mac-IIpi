/* The 030 machine's DAC output: see sound030.c */
#ifndef SOUND030_H
#define SOUND030_H

/* Start the DAC and I2S (about a second, for the DAC) on core 0, before
 * core 1 runs the Mac */
void sound030_init(void);
/* Core 0's loop: move queued Mac sound into free I2S buffers */
void sound030_poll(void);

#endif
