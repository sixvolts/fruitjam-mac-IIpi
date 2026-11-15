/* Tiny assertion helper for the 030 machine's host tests. */
#ifndef MAC030_CHECK_H
#define MAC030_CHECK_H
#include <stdio.h>
static int check_failures;
#define CHECK(cond) do { if (!(cond)) { \
	printf("FAIL %s:%d: %s\n", __FILE__, __LINE__, #cond); check_failures++; } } while (0)
#define CHECK_DONE(name) (printf("%s: %s\n", name, check_failures ? "FAILED" : "ok"), check_failures != 0)
#endif
