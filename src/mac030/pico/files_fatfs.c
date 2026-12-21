/* File operations on FatFS for the board; see ../files.h.  Paths are
 * relative to the SD card's root.  Writes are synced at once, so a power
 * cycle doesn't lose them. */
#include <stdlib.h>
#include <string.h>
#include <stdio.h>
#include <malloc.h>
#include <unistd.h>
#include "ff.h"
#include "diskio.h"
#include "pico.h"
#include "files.h"

/* Reserve at least 4 KB of heap before allocating optional fast-seek maps */
static size_t heap_free_bytes(void)
{
	extern char __StackLimit;
	struct mallinfo mi = mallinfo();
	ptrdiff_t unmapped = &__StackLimit - (char *)sbrk(0);
	return (unmapped > 0 ? (size_t)unmapped : 0) + (size_t)mi.fordblks;
}

/* An open file with FatFs's cluster link map: with it, f_lseek finds a
 * cluster from the map instead of walking the FAT chain, which for a seek
 * deep into a large disk image is up to a hundred single-sector reads.
 * Exact table size is allocated dynamically so small files use almost no heap
 * while fragmented large images still get fast seek (up to CLMT_MAX words). */
#define CLMT_PROBE 64
#define CLMT_MAX   1024	/* enough for 511 fragments (4 KB max) */
typedef struct {
	FIL f;	/* first, so mf_close can free the FIL pointer */
	DWORD *clmt;
	FSIZE_t size;		/* never changes, and nor do its clusters */
	DWORD sclust;
	bool rw;
	char path[];
} open_file_t;

/* FatFs refuses every later call on a file that had a disk error, so open it
 * again.  Not if the card has gone: FatFs would set up whatever card is there
 * now, which may not be the one it was. */
static bool reopen(open_file_t *o)
{
	if (disk_status(0) & (STA_NOINIT | STA_NODISK))
		return false;
	FRESULT fr = f_close(&o->f);
	if (fr != FR_OK && fr != FR_INVALID_OBJECT)	/* the latter: closed by a try before */
		return false;
	if (f_open(&o->f, o->path, FA_READ | (o->rw ? FA_WRITE : 0)) != FR_OK)
		return false;
	if (f_size(&o->f) != o->size || o->f.obj.sclust != o->sclust) {
		f_close(&o->f);
		return false;
	}
	o->f.cltbl = o->clmt;
	return true;
}

void *mf_open(const char *path, bool want_write, bool *read_only)
{
	FILINFO fi;
	if (f_stat(path, &fi) != FR_OK)
		return NULL;
	bool rw = want_write && !(fi.fattrib & AM_RDO);
	open_file_t *o = calloc(1, sizeof *o + strlen(path) + 1);
	if (!o)
		return NULL;
	FIL *f = &o->f;
	FRESULT ofr = f_open(f, path, FA_READ | (rw ? FA_WRITE : 0));
	if (ofr != FR_OK && rw && (ofr == FR_WRITE_PROTECTED || ofr == FR_DENIED)) {
		rw = false;
		ofr = f_open(f, path, FA_READ);
	}
	if (ofr != FR_OK) {
		free(o);
		return NULL;
	}
	DWORD probe[CLMT_PROBE];
	probe[0] = CLMT_PROBE;
	f->cltbl = probe;
	FRESULT fr = f_lseek(f, CREATE_LINKMAP);
	DWORD need = probe[0];
	f->cltbl = NULL;
	size_t bytes = (size_t)need * sizeof(DWORD);
	if (fr == FR_OK && need >= 2 && heap_free_bytes() >= bytes + 4096u) {
		o->clmt = malloc(bytes);
		if (o->clmt) {
			memcpy(o->clmt, probe, bytes);
			f->cltbl = o->clmt;
			printf("mac030: %s: fast seek (%u fragments)\n", path, (unsigned)((need - 1) / 2));
		}
	} else if (fr == FR_NOT_ENOUGH_CORE && need >= 2 && need <= CLMT_MAX &&
		   heap_free_bytes() >= bytes + 4096u) {
		o->clmt = malloc(bytes);
		if (o->clmt) {
			o->clmt[0] = need;
			f->cltbl = o->clmt;
			if (f_lseek(f, CREATE_LINKMAP) == FR_OK) {
				printf("mac030: %s: fast seek (%u fragments)\n", path, (unsigned)((o->clmt[0] - 1) / 2));
			} else {
				free(o->clmt);
				o->clmt = NULL;
				f->cltbl = NULL;
			}
		}
	}
	strcpy(o->path, path);
	o->size = f_size(f);
	o->sclust = f->obj.sclust;
	o->rw = rw;
	if (!f->cltbl)
		printf("mac030: %s: too fragmented for fast seek (%u words needed)\n", path, (unsigned)need);
	if (read_only)
		*read_only = !rw;
	return f;
}

bool mf_list(const char *dir, void (*cb)(const char *name, void *ctx), void *ctx)
{
	DIR d;
	FILINFO fi;
	if (f_opendir(&d, dir) != FR_OK)
		return false;
	while (f_readdir(&d, &fi) == FR_OK && fi.fname[0])
		if (!(fi.fattrib & AM_DIR))
			cb(fi.fname, ctx);
	f_closedir(&d);
	return true;
}

/* SD reads clock out SPI_FILL_CHAR, which the driver's spi_transfer DMAs
 * from a const byte in flash: through XIP, a read that can stall the DMA
 * past HSTX's FIFO slack.  Linked with --wrap=spi_transfer, reads get the
 * fill bytes from SRAM instead. */
#include "spi.h"
#include "hardware/spi.h"
bool __real_spi_transfer(spi_t *spi, const uint8_t *tx, uint8_t *rx, size_t length);
#define FILL_BYTES 512
#define SHORT_XFER 16
static uint8_t fill[FILL_BYTES];

bool __not_in_flash_func(__wrap_spi_transfer)(spi_t *spi, const uint8_t *tx, uint8_t *rx, size_t length)
{
	if (fill[0] != SPI_FILL_CHAR)
		memset(fill, SPI_FILL_CHAR, sizeof fill);
	/* Command bytes, response polls and CRCs come one or a few at a time;
	 * the driver gives each its own pair of DMA transfers, an interrupt and
	 * a semaphore wait.  The CPU moves them faster, and with no DMA. */
	if (length <= SHORT_XFER) {
		uint8_t junk[SHORT_XFER];
		spi_write_read_blocking(spi->hw_inst, tx ? tx : fill, rx ? rx : junk, length);
		return true;
	}
	if (tx)
		return __real_spi_transfer(spi, tx, rx, length);
	while (length) {
		size_t n = length < FILL_BYTES ? length : FILL_BYTES;
		if (!__real_spi_transfer(spi, fill, rx, n))
			return false;
		if (rx)
			rx += n;
		length -= n;
	}
	return true;
}

/* The SD card's DMA only ever touches this SRAM buffer.  Disk data for the
 * Mac's RAM (PSRAM) is copied by the CPU: a DMA write into PSRAM can wait
 * microseconds behind core 1's PSRAM traffic, and while it waits the video
 * DMA's writes to HSTX queue behind it and the monitor loses sync. */
#define BOUNCE 4096
static uint8_t bounce[BOUNCE] __attribute__((aligned(4)));

/* Add to *DONE the bytes read, up to LEN or the end of the file */
static FRESULT read_some(FIL *f, uint8_t *buf, uint64_t off, size_t len, size_t *done)
{
	FRESULT fr = f_lseek(f, (FSIZE_t)(off + *done));
	while (fr == FR_OK && *done < len) {
		UINT want = len - *done < BOUNCE ? (UINT)(len - *done) : BOUNCE, n = 0;
		fr = f_read(f, bounce, want, &n);
		if (fr != FR_OK)
			break;
		memcpy(buf + *done, bounce, n);
		*done += n;
		if (n < want)
			break;
	}
	return fr;
}

size_t mf_read(void *f, void *buf, uint64_t off, size_t len)
{
	open_file_t *o = (open_file_t *)f;
	size_t done = 0;
	if (read_some(&o->f, buf, off, len, &done) != FR_OK && reopen(o))
		read_some(&o->f, buf, off, len, &done);
	return done;
}

static FRESULT write_all(FIL *f, const uint8_t *buf, uint64_t off, size_t len, size_t *done)
{
	*done = 0;
	FRESULT fr = f_lseek(f, (FSIZE_t)off);
	while (fr == FR_OK && *done < len) {
		UINT want = len - *done < BOUNCE ? (UINT)(len - *done) : BOUNCE, n = 0;
		memcpy(bounce, buf + *done, want);
		fr = f_write(f, bounce, want, &n);
		if (fr != FR_OK)
			break;
		*done += n;
		if (n < want)
			break;
	}
	/* Whole sectors go straight to the card, leaving nothing buffered: then
	 * f_sync would only rewrite the directory entry (the image never grows),
	 * costing an extra card write per Mac write.  A partial sector stays in
	 * FatFs's buffer until synced, so sync those at once. */
	if (fr == FR_OK && (off | *done) % 512 != 0) {
		fr = f_sync(f);
		if (fr != FR_OK)
			*done = 0;
	}
	return fr;
}

size_t mf_write(void *f, const void *buf, uint64_t off, size_t len)
{
	open_file_t *o = (open_file_t *)f;
	/* Never extend image files or allow fast-seek f_lseek to clamp past EOF */
	if (off > o->size || len > o->size - off)
		return 0;
	size_t done;
	if (write_all(&o->f, buf, off, len, &done) != FR_OK && reopen(o))
		write_all(&o->f, buf, off, len, &done);
	return done;
}

uint64_t mf_size(void *f)
{
	return ((open_file_t *)f)->size;
}

void mf_close(void *f)
{
	open_file_t *o = (open_file_t *)f;
	f_close(&o->f);
	free(o->clmt);
	free(o);
}

bool mf_save(const char *path, const void *buf, size_t len)
{
	static FIL f;	/* not on core 1's stack: a FIL is over 500 bytes */
	static bool unclosed;	/* a failed close leaves FatFs's lock on the file */
	if (unclosed && f_close(&f) == FR_DISK_ERR)
		return false;
	unclosed = false;
	UINT n = 0;
	/* Overwrite in place: FA_CREATE_ALWAYS frees and reallocates the file's
	 * cluster every save, several card writes for a 256-byte XPRAM */
	if (f_open(&f, path, FA_OPEN_ALWAYS | FA_WRITE) != FR_OK)
		return false;
	FRESULT fr = f_write(&f, buf, (UINT)len, &n);
	if (fr == FR_OK)
		fr = f_truncate(&f);	/* in case the file was longer */
	unclosed = f_close(&f) != FR_OK;
	return !unclosed && fr == FR_OK && n == len;
}
