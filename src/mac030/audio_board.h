/* The 030 machine's sound output: see audio_board.cpp */
#ifndef AUDIO_BOARD_H
#define AUDIO_BOARD_H
#include "sound_ring.h"

#ifdef __cplusplus
extern "C" {
#endif

/* Mac sound for the DAC: filled by the audio interrupt (core 1), drained by
 * the board (core 0) */
extern sound_ring_t mac030_sound_ring;
/* The board's sink: true once the DAC and I2S are running (before core 1
 * starts).  A weak default returns false. */
bool mac030_sound_out_ready(void);

#ifdef __cplusplus
}
/* Called every CPU slice: true when the Mac should mix another block now */
bool mac030_audio_want_block(void);
#endif
#endif
