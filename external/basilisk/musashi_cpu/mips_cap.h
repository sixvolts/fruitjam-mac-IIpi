/* Instruction-rate cap for the Musashi CPU thread (pico-mac milestone 1).
 *
 * Limits the emulated CPU to a number of instructions per 60Hz period of
 * real time, so the desktop can imitate the board's speed.  Pure logic: the
 * caller supplies the time and does the sleeping.
 */

#ifndef MIPS_CAP_H
#define MIPS_CAP_H

#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

typedef struct {
	uint64_t per_period;      /* instructions allowed per period; 0 = no cap */
	uint64_t period_ns;       /* 1e9 / 60, rounded down: 16666666 */
	uint64_t period_start_ns;
	uint64_t used;            /* instructions run in the current period */
} mips_cap_t;

/* mips <= 0 disables the cap. */
void     mips_cap_init(mips_cap_t *c, double mips, uint64_t now_ns);
/* Parse BII_MIPS_CAP's value; NULL, empty or unparsable gives 0. */
double   mips_cap_parse(const char *s);
/* Account insns just run; return how long to sleep now (0 = keep going). */
uint64_t mips_cap_account(mips_cap_t *c, uint64_t insns, uint64_t now_ns);

#ifdef __cplusplus
}
#endif

#endif
