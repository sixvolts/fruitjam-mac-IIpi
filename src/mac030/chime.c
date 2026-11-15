/* See chime.h.  Core 1 bumps a counter; core 0's player notices the change
 * and starts over, so a trigger never waits on the sound output. */
#include "chime.h"

static volatile uint32_t triggers;

void mac030_chime_trigger(void)
{
	triggers = triggers + 1;
}

void mac030_chime_init(mac030_chime_t *c)
{
	c->seen = triggers;
	c->pos = UINT32_MAX;	/* not playing */
}

void mac030_chime_mix(mac030_chime_t *c, int16_t *buf, uint32_t n, const int16_t *pcm, uint32_t frames)
{
	uint32_t t = triggers;
	if (t != c->seen) {
		c->seen = t;
		c->pos = 0;
	}
	for (uint32_t i = 0; i < n && c->pos < frames; i++, c->pos++) {
		int32_t v = (int32_t)buf[i] + pcm[c->pos];
		buf[i] = (int16_t)(v > 32767 ? 32767 : v < -32768 ? -32768 : v);
	}
}
