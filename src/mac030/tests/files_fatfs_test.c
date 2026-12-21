/* The board's file layer (pico/files_fatfs.c, FatFs and its SD glue) on a RAM
 * card that can fail: a passing SD error must not cost the Mac its disk. */
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "ff.h"
#include "diskio.h"
#include "sd_card.h"
#include "spi.h"
#include "files.h"
#include "check.h"

#define SECTORS 131072u
#define IMG "mac030/hd.img"
#define IMG_SIZE (4u << 20)

static uint8_t *card;
static int fail_reads, fail_writes;	/* fail this many calls */
static int fail_code = SD_BLOCK_DEVICE_ERROR_NO_RESPONSE;
static unsigned fail_cost_us;		/* time each failure takes */
static unsigned reads, writes, inits;
static uint64_t now_us;

uint64_t time_us_64(void) { return now_us; }
DWORD get_fattime(void) { return 0x58210000; }
char __StackLimit;
bool __real_spi_transfer(spi_t *s, const uint8_t *t, uint8_t *r, size_t n) { return false; }
int spi_write_read_blocking(void *s, const uint8_t *t, uint8_t *r, size_t n) { return 0; }

static int card_init(sd_card_t *c) { inits++; return c->m_Status = 0; }
static int card_read(sd_card_t *c, uint8_t *b, uint64_t s, uint32_t n)
{
	reads++;
	if (fail_reads) {
		fail_reads--;
		now_us += fail_cost_us;
		memset(b, 0xEE, 512);	/* a bad block leaves junk behind */
		return fail_code;
	}
	memcpy(b, card + s * 512, n * 512u);
	return 0;
}
static int card_write(sd_card_t *c, const uint8_t *b, uint64_t s, uint32_t n)
{
	writes++;
	if (fail_writes) {
		fail_writes--;
		now_us += fail_cost_us;
		return fail_code;
	}
	memcpy(card + s * 512, b, n * 512u);
	return 0;
}
static sd_card_t sd = { 1 /* STA_NOINIT */, card_init, card_read, card_write };
sd_card_t *sd_get_by_num(size_t n) { return n ? NULL : &sd; }
bool sd_init_driver(void) { return true; }
bool sd_card_detect(sd_card_t *c) { return true; }
uint64_t sd_sectors(sd_card_t *c) { return SECTORS; }

static uint8_t want[IMG_SIZE], got[65536];

static bool reads_ok(void *f, uint32_t off, uint32_t len)
{
	memset(got, 0, sizeof got);
	return mf_read(f, got, off, len) == len && !memcmp(got, want + off, len);
}

static void set_up(void)
{
	static FATFS fs;
	static uint8_t work[65536];
	MKFS_PARM p = { FM_FAT32 | FM_SFD, 0, 0, 0, 512 };
	card = calloc(SECTORS, 512);
	CHECK(f_mkfs("", &p, work, sizeof work) == FR_OK);
	CHECK(f_mount(&fs, "", 1) == FR_OK);
	CHECK(f_mkdir("mac030") == FR_OK);
	for (uint32_t i = 0; i < IMG_SIZE; i++)
		want[i] = (uint8_t)(i * 7 + (i >> 9));
	/* Two files grown in turn, so the image is in many fragments */
	static FIL a, b;
	UINT n;
	CHECK(f_open(&a, IMG, FA_CREATE_NEW | FA_WRITE) == FR_OK);
	CHECK(f_open(&b, "mac030/other.img", FA_CREATE_NEW | FA_WRITE) == FR_OK);
	for (uint32_t off = 0; off < IMG_SIZE; off += 65536) {
		CHECK(f_write(&a, want + off, 65536, &n) == FR_OK && n == 65536);
		CHECK(f_write(&b, work, 512, &n) == FR_OK && n == 512);
	}
	CHECK(f_close(&a) == FR_OK && f_close(&b) == FR_OK);
}

int main(void)
{
	set_up();
	bool ro = true;
	void *f = mf_open(IMG, true, &ro);
	CHECK(f && !ro && mf_size(f) == IMG_SIZE);
	CHECK(reads_ok(f, 0, 65536));

	/* One bad read or write is retried and the Mac never sees it */
	fail_reads = 1;
	CHECK(reads_ok(f, 1 << 20, 65536));
	fail_writes = 1;
	memset(want + 8192, 0x5A, 8192);
	CHECK(mf_write(f, want + 8192, 8192, 8192) == 8192);
	CHECK(reads_ok(f, 0, 32768));

	/* A longer outage is an error, but only while it lasts */
	fail_reads = 1000;
	CHECK(mf_read(f, got, 2 << 20, 4096) < 4096);
	fail_reads = 0;
	CHECK(mf_size(f) == IMG_SIZE);
	CHECK(reads_ok(f, 0, 4096));
	CHECK(reads_ok(f, IMG_SIZE - 65536, 65536));	/* deep: the link map survives */
	fail_writes = 1000;
	CHECK(mf_write(f, want, 0, 4096) < 4096);
	fail_writes = 0;
	memset(want + IMG_SIZE - 4096, 0xA5, 4096);
	CHECK(mf_write(f, want + IMG_SIZE - 4096, IMG_SIZE - 4096, 4096) == 4096);
	CHECK(reads_ok(f, IMG_SIZE - 65536, 65536));

	/* Parts of sectors go through FatFs's own buffer: no junk may stay there */
	CHECK(reads_ok(f, 100, 50));
	fail_reads = 1000;
	CHECK(mf_read(f, got, 5000, 50) < 50);
	fail_reads = 0;
	CHECK(reads_ok(f, 100, 50));
	want[700] ^= 0xFF;
	fail_reads = fail_writes = 1000;
	CHECK(mf_write(f, want + 700, 700, 1) == 0);
	fail_reads = fail_writes = 0;
	CHECK(mf_write(f, want + 700, 700, 1) == 1);
	CHECK(reads_ok(f, 0, 4096));

	/* A card that hangs 2s a try doesn't hold the Mac for every retry */
	uint64_t t0 = now_us;
	fail_cost_us = 2000000;
	fail_reads = 1000;
	CHECK(mf_read(f, got, 0, 4096) < 4096);
	CHECK(now_us - t0 <= 10000000);
	fail_reads = 0;
	fail_cost_us = 0;
	CHECK(reads_ok(f, 0, 4096));

	/* What can't succeed isn't retried */
	fail_code = SD_BLOCK_DEVICE_ERROR_WRITE_PROTECTED;
	uint8_t sector[512];
	fail_writes = 1000;
	writes = 0;
	CHECK(disk_write(0, sector, SECTORS - 1, 1) == RES_WRPRT && writes == 1);
	fail_writes = 0;
	fail_code = SD_BLOCK_DEVICE_ERROR_NO_RESPONSE;

	/* A removed card is never set up again: it might be another one, and
	 * this one's directory and FAT are cached */
	inits = 0;
	sd.m_Status = STA_NOINIT;
	CHECK(mf_read(f, got, 0, 4096) == 0);
	CHECK(mf_write(f, want, 0, 4096) == 0);
	CHECK(inits == 0);
	sd.m_Status = 0;
	CHECK(reads_ok(f, 0, 4096));

	/* Saving settings recovers too */
	CHECK(mf_save("mac030/clock.bin", want, 8));
	fail_writes = 1000;
	CHECK(!mf_save("mac030/clock.bin", want + 100, 8));
	fail_writes = 0;
	CHECK(mf_save("mac030/clock.bin", want + 200, 8));

	mf_close(f);
	f = mf_open(IMG, false, NULL);	/* read_only is optional */
	CHECK(f && reads_ok(f, 0, 4096));
	mf_close(f);
	CHECK(!mf_open("mac030/none.img", false, NULL));
	return CHECK_DONE("files_fatfs");
}
