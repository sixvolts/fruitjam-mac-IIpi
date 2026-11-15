/* The startup chime, mixed into the sound output after each trigger */
#include <string.h>
#include "chime.h"
#include "check.h"

static const int16_t pcm[5] = { 100, -200, 30000, -30000, 7 };

int main(void)
{
	mac030_chime_t c;
	mac030_chime_init(&c);
	int16_t buf[8];

	/* Nothing until it's triggered */
	memset(buf, 0, sizeof buf);
	mac030_chime_mix(&c, buf, 8, pcm, 5);
	CHECK(buf[0] == 0 && buf[7] == 0);

	/* Triggered: added to what's there, clipped, then silent again */
	mac030_chime_trigger();
	for (int i = 0; i < 8; i++)
		buf[i] = 10000;
	mac030_chime_mix(&c, buf, 3, pcm, 5);
	CHECK(buf[0] == 10100 && buf[1] == 9800 && buf[2] == 32767);
	mac030_chime_mix(&c, buf + 3, 5, pcm, 5);
	CHECK(buf[3] == -20000 && buf[4] == 10007);
	CHECK(buf[5] == 10000 && buf[7] == 10000);

	/* A second trigger (Restart) starts it again from the beginning, even
	 * part way through */
	mac030_chime_trigger();
	memset(buf, 0, sizeof buf);
	mac030_chime_mix(&c, buf, 2, pcm, 5);
	mac030_chime_trigger();
	mac030_chime_mix(&c, buf + 2, 2, pcm, 5);
	CHECK(buf[0] == 100 && buf[1] == -200 && buf[2] == 100 && buf[3] == -200);

	/* No chime in the build: nothing happens */
	mac030_chime_trigger();
	memset(buf, 0, sizeof buf);
	mac030_chime_mix(&c, buf, 8, NULL, 0);
	CHECK(buf[0] == 0);
	return CHECK_DONE("chime_test");
}
