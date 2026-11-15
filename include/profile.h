/* Sampling PC profiler for the emulator core (development builds only).
 *
 * profile_start() arms core 1's SysTick at about 2kHz; each tick records
 * the interrupted PC.  Once PROFILE_SAMPLES are taken, profile_poll() (from
 * the core 1 loop) prints them as "prof" lines on the UART for
 * tools/profile.py to map onto symbols.
 */
#ifndef PROFILE_H
#define PROFILE_H

#define PROFILE_SAMPLES 16384

void profile_start(void);
void profile_poll(void);

#endif
