/* XPRAM saved to the SD card only when it changes (plan Task 5). */
#include "sysdeps.h"
#include "xpram.h"
#include "files.h"
extern "C" {
#include "check.h"
}
extern "C" void mac030_xpram_poll(void);

static int saves;
static uint8_t saved[256];
extern "C" {
void *mf_open(const char *, bool, bool *) { return NULL; }	/* no xpram.bin yet */
size_t mf_read(void *, void *, uint64_t, size_t) { return 0; }
size_t mf_write(void *, const void *, uint64_t, size_t) { return 0; }
uint64_t mf_size(void *) { return 0; }
void mf_close(void *) {}
bool mf_save(const char *path, const void *b, size_t n)
{
	CHECK(strcmp(path, "mac030/xpram.bin") == 0);
	CHECK(n == 256);
	memcpy(saved, b, 256);
	saves++;
	return true;
}
}

int main(void)
{
	memset(XPRAM, 0xaa, sizeof XPRAM);
	LoadXPRAM(NULL);
	int zeros = 1;
	for (int i = 0; i < 256; i++)
		zeros &= XPRAM[i] == 0;
	CHECK(zeros);

	mac030_xpram_poll();
	CHECK(saves == 0);
	XPRAM[0x10] = 0x42;
	mac030_xpram_poll();
	mac030_xpram_poll();
	CHECK(saves == 1);
	CHECK(saved[0x10] == 0x42);
	return CHECK_DONE("xpram_test");
}
