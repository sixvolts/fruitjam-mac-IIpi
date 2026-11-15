/* The Fruit Jam's audio DAC: see fruitjam_dac.c */
#ifndef FRUITJAM_DAC_H
#define FRUITJAM_DAC_H
#include <stdbool.h>

/* Reset and configure the DAC (takes about a second); panics if it does not
 * answer on I2C */
void fruitjam_dac_init(void);
/* Unmute (true) or mute (false) the headphone and speaker outputs.  Leaves
 * the DAC on register page 1. */
void fruitjam_dac_outputs(bool on);

#endif
