/* Instruction-rate cap for the Musashi CPU thread; see mips_cap.h. */

#include <stdlib.h>

#include "mips_cap.h"

void mips_cap_init(mips_cap_t *c, double mips, uint64_t now_ns)
{
	c->period_ns = 1000000000ull / 60;
	c->per_period = mips > 0 ? (uint64_t)(mips * 1e6 / 60 + 0.5) : 0;
	c->period_start_ns = now_ns;
	c->used = 0;
}

double mips_cap_parse(const char *s)
{
	if (s == NULL || *s == '\0')
		return 0;
	char *end;
	double v = strtod(s, &end);
	if (*end != '\0' || !(v > 0))
		return 0;
	return v;
}

uint64_t mips_cap_account(mips_cap_t *c, uint64_t insns, uint64_t now_ns)
{
	if (c->per_period == 0)
		return 0;
	uint64_t next = c->period_start_ns + c->period_ns;
	if (now_ns >= next) {
		/* Follow on from the last period while we're keeping up; after a
		 * lag, start afresh rather than running flat out to catch up. */
		c->period_start_ns = now_ns - next < c->period_ns ? next : now_ns;
		c->used = 0;
	}
	c->used += insns;
	if (c->used < c->per_period)
		return 0;
	return c->period_start_ns + c->period_ns - now_ns;
}
