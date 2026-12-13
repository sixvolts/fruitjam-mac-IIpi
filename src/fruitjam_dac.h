/* The Fruit Jam's audio DAC: see fruitjam_dac.c */
#ifndef FRUITJAM_DAC_H
#define FRUITJAM_DAC_H
#include <stdbool.h>

/* Reset and configure the DAC for 22,050 Hz I2S; returns false on I2C error */
bool fruitjam_dac_init(void);
/* Unmute (true) or mute (false) the headphone and speaker outputs. */
void fruitjam_dac_outputs(bool on);

#endif
