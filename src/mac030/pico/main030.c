/* The Mac IIpi on the Fruit Jam.
 *
 * Core 0: HSTX video (converting the Mac's frame buffer a line at a time
 *         into the scan-out ring), USB host (keyboard and mouse) and sound.
 * Core 1: SD card, ROM check, Basilisk II start-up, then the 68030 forever.
 * Every startup failure prints one line on the UART and shows a screen; a
 * crash on core 1 shows the "emulator stopped" screen (see isr_hardfault). */
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <malloc.h>
#include <unistd.h>
#include "hardware/gpio.h"
#include "hardware/irq.h"
#include "hardware/timer.h"
#include "hardware/watchdog.h"
#include "hardware/structs/xip_ctrl.h"
#include "hardware/structs/bus_ctrl.h"
#include "hardware/structs/timer.h"
#include "hardware/structs/watchdog.h"
#include "pico/multicore.h"
#include "pico/stdlib.h"
#include "pico/time.h"
#include "pio_usb.h"
#include "pio_usb_configuration.h"
#include "pio_usb_ll.h"
#include "bsp/rp2040/boards/adafruit_fruit_jam/board.h"
#include "tusb.h"
#include "f_util.h"
#include "ff.h"
#include "hw_config.h"
#include "clocking.h"
#include "psram.h"
#include "video030.h"
#if ENABLE_AUDIO
#include "sound030.h"
#endif
#include "scan.h"
#include "clock.h"
#include "msgscreen.h"
#include "disks.h"
#include "files.h"
#include "kbd.h"
#include "boot030.h"
#include "rom030.h"
#include "input.h"
#include "serial_board.h"
#include "wifi_cfg.h"
#include "esp_spi.h"
#if REMOTE_BOOTSEL
#include "remote_bootsel.h"
#endif
#if PROFILE	/* sample core 1 PCs once, PROFILE_START_S after boot; map with tools/profile.py */
#include "profile.h"
#ifndef PROFILE_START_S
#define PROFILE_START_S 90
#endif
#endif

#ifndef MAC030_RAM_MB
#define MAC030_RAM_MB 8
#endif
#define RAM_SIZE ((uint32_t)MAC030_RAM_MB << 20)
#define PSRAM_CACHED ((uint8_t *)0x11000000)

void hid_app_task(void);

void mac030_xpram_poll(void);
uint8_t *mac030_video_fb(void);

/* Set by core 1 once the Mac's frame buffer and palette are set up; core 0
 * scans out black until then */
static volatile bool mac030_video_live;

static unsigned heap_free_kb(void)
{
	extern char __StackLimit;
	struct mallinfo mi = mallinfo();
	return (unsigned)(((uint32_t)(&__StackLimit - (char *)sbrk(0)) + mi.fordblks) >> 10);
}

/* ---- hooks the CPU glue calls (src/mac030/clock.h, platform.cpp) ---- */
uint64_t __not_in_flash_func(mac030_now_us)(void) { return time_us_64(); }
void mac030_on_60hz(void)
{
#if REMOTE_BOOTSEL
	if (remote_bootsel_pending()) {
		mac030_xpram_poll();
		mac030_rtc_flush();
		remote_bootsel_reboot_now();
	}
#endif
	mac030_input_poll();
}

extern volatile uint32_t sd_retries, sd_failures;	/* the SD card's glue.c */

void mac030_on_1hz(void)
{
	mac030_xpram_poll();
	mac030_rtc_poll();
	/* A marginal card or socket shows here before it loses anything */
	static uint32_t sd_seen;
	if (sd_retries + sd_failures != sd_seen) {
		sd_seen = sd_retries + sd_failures;
		printf("mac030: SD card errors: %u retried, %u failed\n",
		       (unsigned)sd_retries, (unsigned)sd_failures);
	}
#if PROFILE
	static bool profiling;
	if (!profiling && time_us_64() >= (uint64_t)PROFILE_START_S * 1000000u) {
		profile_start();
		profiling = true;
	}
	profile_poll();
#endif
#if PERF_STATS
	uint32_t hit = xip_ctrl_hw->ctr_hit, acc = xip_ctrl_hw->ctr_acc;
	xip_ctrl_hw->ctr_hit = 0;
	xip_ctrl_hw->ctr_acc = 0;
	printf("perf xip_hit=%u.%02u%% xip_acc=%u late=%u\n", acc ? (unsigned)(hit * 100ull / acc) : 0,
	       acc ? (unsigned)(hit * 10000ull / acc % 100) : 0, (unsigned)acc, (unsigned)video030_late);

#endif
}

extern volatile int cursor_button;	/* hid.c */

static void core0_service(void);

/* Show text in an alert with a button, then restart the board on a key press
 * or a click anywhere.  UART: say, every 5 s.  On core 1, core 0 keeps
 * scanning the screen out and reading USB; on core 0 (core 1 crashed) the
 * wait loop does that itself. */
static void __attribute__((noreturn)) show_and_wait(const char *text, const char *button, const char *say)
{
	bool on_core0 = get_core_num() == 0;
	mac030_msg_show(mac030_video_fb(), text, button);
	__dmb();
	mac030_video_live = true;
	while (!kbd_queue_empty())
		kbd_queue_pop();
	int was_down = cursor_button;
	uint64_t next_say = 0;
	/* Keys and clicks in the first second are ignored: someone typing when
	 * the screen appears doesn't restart before reading it */
	uint64_t ready = time_us_64() + 1000000;
	for (;;) {
		bool go = false;
		while (!kbd_queue_empty())
			go |= (kbd_queue_pop() & 0x8000) != 0;
		int down = cursor_button;
		go |= down && !was_down;
		go &= time_us_64() >= ready;
		was_down = down;
		if (go)
			break;
		if (say && time_us_64() >= next_say) {
			printf("mac030: %s\n", say);
			next_say = time_us_64() + 5000000;
		}
		if (on_core0)
			core0_service();
		else
			sleep_ms(10);
	}
	printf("mac030: restarting\n");
	sleep_ms(100);
	watchdog_reboot(0, 0, 0);
	for (;;)
		tight_loop_contents();
}

/* After the Mac's Shut Down, or a fatal error (platform.cpp) */
void mac030_quit(int why)
{
	show_and_wait(why == MAC030_STOP_SHUT_DOWN ? mac030_msg_shut_down : mac030_msg_stopped, "Restart", NULL);
}

/* The machine can't start: why, on the screen and the UART */
static void __attribute__((noreturn)) stop(const char *why)
{
	static char text[400];
	snprintf(text, sizeof text, "This Mac IIpi can't start.\n\n%s", why);
	printf("mac030: stopped: %s\n", why);
	show_and_wait(text, "Try Again", why);
}

static void count_disk(const char *name, void *ctx)
{
	*(int *)ctx += mac030_is_disk(name);
}

static bool mount_sd(void)
{
	set_spi_dma_irq_channel(true, false);
	sd_card_t *sd = sd_get_by_num(0);
	FRESULT fr = f_mount(&sd->fatfs, sd->pcName, 1);
	if (fr != FR_OK) {
		printf("mac030: no SD card (%s)\n", FRESULT_str(fr));
		return false;
	}
	return true;	/* prefs_board.cpp lists the disks it finds */
}

/* The modem's link to the ESP32, and mac030/wifi.txt if there is one.  The
 * settings are over 1KB, so they are on the heap and freed here: core 1's
 * stack is 4KB, and core1_main's frame stays on it for as long as the Mac runs. */
static void __attribute__((noinline)) start_modem(void)
{
	mac030_wifi_cfg_t *cfg = malloc(sizeof *cfg);
	bool have_cfg = cfg && mac030_wifi_cfg_load(cfg, "mac030/wifi.txt");
	mac030_modem_t *m = mac030_serial_modem();
	if (esp_spi_init()) {
		mac030_modem_set_transport(m, esp_spi_transport(), NULL);
		if (have_cfg)
			esp_spi_configure(cfg);
	}
	if (have_cfg) {
		mac030_wifi_cfg_apply_modem(cfg, m);
		printf("mac030: loaded mac030/wifi.txt (wifi=%d ts=%d listen=%u book=%u)\n",
		       cfg->has_wifi, cfg->has_tailscale, (unsigned)cfg->listen_port,
		       (unsigned)cfg->phonebook_count);
	}
	free(cfg);
}

static void core1_main(void)
{
	/* Trap Core 1 stack overflow cleanly via Cortex-M33 MSPLIM */
	extern char __StackOneBottom;
	__asm volatile("msr msplim, %0" :: "r"(&__StackOneBottom));

	printf("mac030: 68030 with %u MB of RAM (PSRAM %u MB)\n", (unsigned)MAC030_RAM_MB,
	       (unsigned)(_psram_size >> 20));
	if (_psram_size < RAM_SIZE)
		stop("this firmware needs more PSRAM than the board has; rebuild with a smaller MAC030_RAM_MB");

	const rom030_header_t *hdr = (const rom030_header_t *)ROM030_HEADER_XIP;
	const uint8_t *rom = (const uint8_t *)ROM030_ROM_XIP;
	rom030_err_t e = rom030_check(hdr, rom, RAM_SIZE);
	if (e != ROM030_OK) {
		const char *m = e == ROM030_WRONG_RAM ? rom030_check_message(hdr, RAM_SIZE) : rom030_message(e);
		stop(m);
	}
	printf("mac030: patched ROM in flash ok\n");

	if (!mount_sd())
		stop("No SD card. Put in a FAT card with your disk images in a folder called mac030.");
	start_modem();
	int disks = 0;
	mf_list("mac030", count_disk, &disks);
	if (!disks)
		stop("No disk images. Put hd.img, a System 7.5.3 disk, in the mac030 folder on the SD card.");
	if (!mac030_boot(PSRAM_CACHED, RAM_SIZE, hdr, rom))
		stop("The emulator's start-up failed; its debug output (pin A4, 115200 baud) says why.");
	__dmb();
	mac030_video_live = true;
	printf("mac030: heap free %u KB\n", heap_free_kb());
	/* Leave bus_ctrl_hw->priority at DMA_W | DMA_R | PROC0 (set by video030_init)
	 * so real-time HSTX DMA and Core 0 scan-out always beat Core 1 PSRAM bursts. */
	printf("mac030: starting the 68030\n");
	mac030_run();
}

/* TinyUSB's no-OS delay spins for up to 450ms inside tuh_task (attach
 * debounce, enumeration retries), which starved the scan-out ring and
 * garbled the picture on every plug-in.  Keep the ring and the DAC fed
 * meanwhile.
 * Only reached from tuh_task in core 0's main loop, never from an IRQ. */
void tusb_time_delay_ms_api(uint32_t ms)
{
	absolute_time_t until = make_timeout_time_ms(ms);
	do {
		if (mac030_video_live)
			video030_fill(mac030_video_fb());
#if ENABLE_AUDIO
		sound030_poll();
#endif
		__wfe();
	} while (!time_reached(until));
}

#define CORE0_FAULT_MAGIC 0xFA017C00u

/* A fault on core 1 (a bad pointer in the emulator, a stack overflow) would
 * otherwise freeze the picture: record where and stop core 1; core 0 notices
 * and shows the "emulator stopped" screen.  A fault on core 0 records the
 * crash frame + SCB fault registers in watchdog scratch before rebooting. */
static volatile uint32_t core1_fault_pc;	/* 0: none */

void __not_in_flash_func(mac030_hardfault)(uint32_t *frame) __attribute__((used));
void __not_in_flash_func(mac030_hardfault)(uint32_t *frame)
{
	if (get_core_num() == 1) {
		core1_fault_pc = frame[6] ? frame[6] : 1u;	/* stacked PC; never 0 */
		__dmb();
		__sev();
		for (;;)
			__wfe();
	}
	watchdog_hw->scratch[0] = CORE0_FAULT_MAGIC;
	watchdog_hw->scratch[1] = frame[6];	/* PC */
	watchdog_hw->scratch[2] = frame[5];	/* LR */
	watchdog_hw->scratch[3] = frame[7];	/* xPSR */
	watchdog_hw->scratch[4] = (uint32_t)(uintptr_t)frame;	/* SP */
	watchdog_hw->scratch[5] = *(volatile uint32_t *)0xE000ED28u;	/* CFSR */
	watchdog_hw->scratch[6] = *(volatile uint32_t *)0xE000ED2Cu;	/* HFSR */
	watchdog_hw->scratch[7] = *(volatile uint32_t *)0xE000ED38u;	/* BFAR */
	watchdog_reboot(0, 0, 0);
	for (;;)
		;
}

void __attribute__((naked, section(".time_critical.isr_hardfault"))) isr_hardfault(void)
{
	__asm volatile(
		"tst lr, #4\n"
		"ite eq\n"
		"mrseq r0, msp\n"
		"mrsne r0, psp\n"
		"b mac030_hardfault\n");
}

volatile uint32_t usb_soft_resets;
volatile uint32_t usb_vbus_cycles;

static bool usb_any_mounted(void)
{
	for (uint8_t d = 1; d <= CFG_TUH_DEVICE_MAX + CFG_TUH_HUB; d++) {
		if (tuh_mounted(d))
			return true;
	}
	return false;
}

static void usb_vbus_cycle(void)
{
#ifdef PICO_DEFAULT_PIO_USB_VBUSEN_PIN
	usb_vbus_cycles++;
	gpio_put(PICO_DEFAULT_PIO_USB_VBUSEN_PIN, !PICO_DEFAULT_PIO_USB_VBUSEN_STATE);
	tusb_time_delay_ms_api(250);
	tuh_task();
	gpio_put(PICO_DEFAULT_PIO_USB_VBUSEN_PIN, PICO_DEFAULT_PIO_USB_VBUSEN_STATE);
#endif
}

/* Flash-resident peripherals polled at ~1kHz, split across two 128us video
 * wakes so core 0 never blocks long enough to let the 16-line HSTX ring run
 * dry even while core 1 streams large PSRAM->SRAM blits. */
static void __attribute__((noinline)) core0_poll_usb(void)
{
	tuh_task();
	hid_app_task();
	/* If the hub/devices stop replying without an SE0 detach, try a soft
	 * 20ms SE0 bus reset first (triggers clean disconnect + re-enumeration
	 * without dropping 5V VBUS or causing cap inrush); escalate to a VBUS
	 * cycle if the soft reset fails to re-mount the hub within 3s or if
	 * errors recur.  No blocking printf here. */
	static uint32_t usb_last_recover_ms;
	static uint8_t usb_soft_tried;
	uint32_t now = to_ms_since_boot(get_absolute_time());
	if (pio_usb_diag.in_fail_streak == 0) {
		if (usb_soft_tried && (uint32_t)(now - usb_last_recover_ms) >= 3000u) {
			usb_soft_tried = 0;
			if (!usb_any_mounted()) {
				usb_last_recover_ms = now;
				usb_vbus_cycle();
			}
		}
		return;
	}
	if (pio_usb_diag.in_fail_streak >= 1000u) {
		if ((uint32_t)(now - usb_last_recover_ms) < 5000u)
			return;
		usb_last_recover_ms = now;
		pio_usb_diag.in_fail_streak = 0;
		if (!usb_soft_tried) {
			usb_soft_tried = 1;
			usb_soft_resets++;
			/* Drive SE0 on DP/DM for 20ms so connection_check() raises
			 * DISCONNECT and resets the hub without dropping 5V. */
			gpio_set_outover(PIN_USB_HOST_DP, GPIO_OVERRIDE_LOW);
			gpio_set_outover(PIN_USB_HOST_DM, GPIO_OVERRIDE_LOW);
			gpio_set_oeover(PIN_USB_HOST_DP, GPIO_OVERRIDE_HIGH);
			gpio_set_oeover(PIN_USB_HOST_DM, GPIO_OVERRIDE_HIGH);
			tusb_time_delay_ms_api(20);
			tuh_task();
			gpio_set_oeover(PIN_USB_HOST_DP, GPIO_OVERRIDE_NORMAL);
			gpio_set_oeover(PIN_USB_HOST_DM, GPIO_OVERRIDE_NORMAL);
			gpio_set_outover(PIN_USB_HOST_DP, GPIO_OVERRIDE_NORMAL);
			gpio_set_outover(PIN_USB_HOST_DM, GPIO_OVERRIDE_NORMAL);
		} else {
			usb_soft_tried = 0;
			usb_vbus_cycle();
		}
	}
}

static void __attribute__((noinline)) core0_poll_aux(void)
{
#if ENABLE_AUDIO
	sound030_poll();
#endif
#if REMOTE_BOOTSEL
	remote_bootsel_poll();
#endif
}

/* Core 0's work while the Mac runs, and while a stop screen waits */
static void __not_in_flash_func(core0_service)(void)
{
	static uint8_t poll_div;
	if (mac030_video_live)
		video030_fill(mac030_video_fb());
	uint8_t slot = ++poll_div & 7u;
	if (slot == 0) {
		core0_poll_usb();
		if (mac030_video_live)
			video030_fill(mac030_video_fb());
	} else if (slot == 4) {
		core0_poll_aux();
		if (mac030_video_live)
			video030_fill(mac030_video_fb());
	}
}

/* Raw SRAM hardware timer alarms on Core 0 (avoiding Flash alarm_pool_irq_handler
 * and isolation from Core 1's SD-card alarm pool wakes):
 *   Alarm 1 (TIMER0_IRQ_1, prio 0x80): 128us video wake
 *   Alarm 2 (TIMER0_IRQ_2, prio 0x40): 1000us PIO-USB SOF frame */
#define WAKE_ALARM_NUM 1u
#define USB_ALARM_NUM  2u
static uint32_t wake_next_us;
static uint32_t usb_next_us;

static void __not_in_flash_func(video_wake_irq)(void)
{
	timer0_hw->intr = 1u << WAKE_ALARM_NUM;
	uint32_t now = timer0_hw->timerawl;
	wake_next_us += 128u;
	if ((int32_t)(wake_next_us - now) < 8)
		wake_next_us = now + 128u;
	timer0_hw->alarm[WAKE_ALARM_NUM] = wake_next_us;
}

static void __not_in_flash_func(usb_sof_irq)(void)
{
	timer0_hw->intr = 1u << USB_ALARM_NUM;
	uint32_t now = timer0_hw->timerawl;
	usb_next_us += 1000u;
	if ((int32_t)(usb_next_us - now) < 16)
		usb_next_us = now + 1000u;
	timer0_hw->alarm[USB_ALARM_NUM] = usb_next_us;
	pio_usb_host_frame();
}

static void start_raw_alarm(uint alarm_num, uint irq_num, irq_handler_t fn,
			    uint8_t prio, uint32_t period_us, uint32_t *next_out)
{
	hardware_alarm_claim(alarm_num);
	timer0_hw->intr = 1u << alarm_num;
	irq_set_exclusive_handler(irq_num, fn);
	irq_set_priority(irq_num, prio);
	hw_set_bits(&timer0_hw->inte, 1u << alarm_num);
	irq_set_enabled(irq_num, true);
	*next_out = timer0_hw->timerawl + period_us;
	timer0_hw->alarm[alarm_num] = *next_out;
}

int main(void)
{
	/* Trap Core 0 stack overflow cleanly via Cortex-M33 MSPLIM */
	extern char __StackBottom;
	__asm volatile("msr msplim, %0" :: "r"(&__StackBottom));

	setup_psram();
#if MAC030_288MHZ
	overclock(CLK_SYS_288MHZ);
#else
	overclock(CLK_SYS_264MHZ);
#endif
	printf("\nmac030: core 0 up, PSRAM %u KB\n", (unsigned)(_psram_size >> 10));
	if (watchdog_hw->scratch[0] == CORE0_FAULT_MAGIC) {
		printf("mac030: prev core 0 HardFault pc=%08x lr=%08x xpsr=%08x sp=%08x "
		       "cfsr=%08x hfsr=%08x bfar=%08x\n",
		       (unsigned)watchdog_hw->scratch[1], (unsigned)watchdog_hw->scratch[2],
		       (unsigned)watchdog_hw->scratch[3], (unsigned)watchdog_hw->scratch[4],
		       (unsigned)watchdog_hw->scratch[5], (unsigned)watchdog_hw->scratch[6],
		       (unsigned)watchdog_hw->scratch[7]);
		watchdog_hw->scratch[0] = 0;
	}

#ifdef PICO_DEFAULT_PIO_USB_VBUSEN_PIN
	/* As main.c: cycle USB host power before core 1 claims DMA channels */
	gpio_init(PICO_DEFAULT_PIO_USB_VBUSEN_PIN);
	gpio_set_dir(PICO_DEFAULT_PIO_USB_VBUSEN_PIN, GPIO_OUT);
	gpio_put(PICO_DEFAULT_PIO_USB_VBUSEN_PIN, !PICO_DEFAULT_PIO_USB_VBUSEN_STATE);
	sleep_ms(1000);
#endif

	/* Video's frame IRQ and DMA channels (0 and 1) belong to core 0 */
	video030_init();

	printf("mac030: core 0 starting USB\n");

	pio_usb_configuration_t pio_cfg = PIO_USB_DEFAULT_CONFIG;
	pio_cfg.tx_ch = 2;
	pio_cfg.pin_dp = PIN_USB_HOST_DP;
	pio_cfg.pinout = PIN_USB_HOST_DP + 1 == PIN_USB_HOST_DM ? PIO_USB_PINOUT_DPDM : PIO_USB_PINOUT_DMDP;
	pio_cfg.skip_alarm_pool = true;
#ifdef PICO_DEFAULT_PIO_USB_VBUSEN_PIN
	gpio_put(PICO_DEFAULT_PIO_USB_VBUSEN_PIN, PICO_DEFAULT_PIO_USB_VBUSEN_STATE);
#endif
	tuh_configure(BOARD_TUH_RHPORT, TUH_CFGID_RPI_PIO_USB_CONFIGURATION, &pio_cfg);
	tuh_init(BOARD_TUH_RHPORT);
	start_raw_alarm(USB_ALARM_NUM, TIMER0_IRQ_2, usb_sof_irq, 0x40, 1000u, &usb_next_us);
#if ENABLE_AUDIO
	/* After video and USB have their DMA channels, before core 1 asks
	 * whether there is a sound output */
	sound030_init();
#endif
	/* After USB has claimed its fixed DMA channel 2, so the SD card's
	 * dma_claim_unused_channel calls on core 1 can't take it */
	printf("mac030: starting core 1\n");
	multicore_launch_core1(core1_main);

	/* Wakes the loop's __wfe every 128us (4 lines), so the ring is never
	 * more than a few lines behind its fill point */
	start_raw_alarm(WAKE_ALARM_NUM, TIMER0_IRQ_1, video_wake_irq, 0x80, 128u, &wake_next_us);
	for (;;) {
		core0_service();
		if (core1_fault_pc) {
			printf("mac030: core 1 crashed at pc %08x\n", (unsigned)core1_fault_pc);
			show_and_wait(mac030_msg_stopped, "Restart", NULL);
		}
		/* Sleep until the next interrupt (128us wake, 1ms USB SOF, DMA)
		 * instead of spinning from flash, which competes with core 1
		 * for the XIP port and cache */
		__wfe();
	}
}
