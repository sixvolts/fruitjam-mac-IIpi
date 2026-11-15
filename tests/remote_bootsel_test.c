/* Host tests for the !BOOTSEL! matcher in src/remote_bootsel.c.
 *
 * Build and run with: make -C tests
 */

#include <stdio.h>

#include "remote_bootsel.h"

static int failures;

/* Feed a string; return the 1-based index of the character that completed
 * the command, or 0 if it never completed. */
static int      feed(const char *s)
{
        remote_bootsel_matcher_t m = {0};
        for (int i = 0; s[i]; i++)
                if (remote_bootsel_feed(&m, s[i]))
                        return i + 1;
        return 0;
}

static void     expect(const char *name, const char *input, int want)
{
        int got = feed(input);
        if (got != want) {
                printf("FAIL %s: completed at %d, want %d\n", name, got, want);
                failures++;
        }
}

int     main(void)
{
        expect("exact command", "!BOOTSEL!", 9);
        expect("command after noise", "xyz!BOOTSEL!", 12);
        expect("false start sharing the leading '!'", "!BOO!BOOTSEL!", 13);
        expect("repeated '!' before command", "!!BOOTSEL!", 10);
        expect("near miss", "!BOOTSEX!", 0);
        expect("lowercase is not the command", "!bootsel!", 0);
        expect("truncated", "!BOOTSEL", 0);

        printf("%s: %d failure(s)\n", failures ? "FAILED" : "ok", failures);
        return failures ? 1 : 0;
}
