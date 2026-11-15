# Host-side tests for the portable routines: make -C tests

CFLAGS ?= -std=c11 -O2 -Wall -Wextra -Werror
TESTS = remote_bootsel_test

run: $(TESTS)
	@for t in $(TESTS); do echo "$$t:"; ./$$t || exit 1; done

remote_bootsel_test: remote_bootsel_test.c ../src/remote_bootsel.c ../include/remote_bootsel.h
	$(CC) $(CFLAGS) -I../include -o $@ remote_bootsel_test.c ../src/remote_bootsel.c

clean:
	rm -f $(TESTS)

.PHONY: run clean
