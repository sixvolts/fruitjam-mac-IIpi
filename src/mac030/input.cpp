// SPDX-License-Identifier: GPL-2.0-or-later
/* USB keyboard and mouse into Basilisk's ADB.  Keys come from src/kbd.c's
 * queue (HID codes) and the mouse from hid.c's cursor globals. */
#include "sysdeps.h"
#include "adb.h"
#include "input.h"
#include "adb_keymap.h"
extern "C" {
#include "../../include/kbd.h"	/* pico-mac's, not a Basilisk header */
}

extern "C" volatile uint32_t cursor_x, cursor_y;	/* hid.c, core 0 */
extern "C" volatile int cursor_button;
extern "C" bool hid_mouse_button_pop(bool *down);
extern "C" volatile uint32_t hid_reports[], hid_empty_reports[], hid_rearm_failures;
extern "C" const int hid_interfaces;
extern "C" void hid_log_drain(void);
enum { MAX_ITF = 8 };
#include <stdio.h>

static uint32_t last_x, last_y;
static adb_keystate_t keys;

void mac030_input_poll(void)
{
	hid_log_drain();	/* hid.c's queued lines, printed off core 0 */
	while (!kbd_queue_empty()) {
		uint16_t v = kbd_queue_pop();
		int code;
		bool down;
		if (!adb_key_event(&keys, v & 0xff, (v & 0x8000) != 0, &code, &down))
			continue;
		if (down)
			ADBKeyDown(code);
		else
			ADBKeyUp(code);
	}

	uint32_t x = cursor_x, y = cursor_y;
	if (x != last_x || y != last_y) {
		ADBMouseMoved((int)(int32_t)(x - last_x), (int)(int32_t)(y - last_y));
		last_x = x;
		last_y = y;
	}
	bool bdown;
	while (hid_mouse_button_pop(&bdown)) {
		if (bdown)
			ADBMouseDown(0);
		else
			ADBMouseUp(0);
	}
}

void mac030_input_report(void)
{
	static uint32_t last[MAX_ITF], last_empty[MAX_ITF], last_fail;
	static int quiet;
	char line[256];
	line[0] = '\0';
	size_t n = 0;
	int changed = 0;
	for (int i = 0; i < hid_interfaces && i < MAX_ITF; i++) {
		uint32_t r = hid_reports[i], e = hid_empty_reports[i];
		if (n + 1 < sizeof(line)) {
			int w = snprintf(line + n, sizeof(line) - n, " %d:%u", i, (unsigned)(r - last[i]));
			if (w > 0)
				n += (size_t)w < sizeof(line) - n ? (size_t)w : sizeof(line) - 1 - n;
		}
		if (e != last_empty[i] && n + 1 < sizeof(line)) {
			int w = snprintf(line + n, sizeof(line) - n, "(%u empty)", (unsigned)(e - last_empty[i]));
			if (w > 0)
				n += (size_t)w < sizeof(line) - n ? (size_t)w : sizeof(line) - 1 - n;
		}
		changed |= r != last[i] || e != last_empty[i];
		last[i] = r;
		last_empty[i] = e;
	}
	uint32_t f = hid_rearm_failures;
	changed |= f != last_fail;
	/* Every report-carrying second, and one line per 10 quiet ones */
	if (changed || ++quiet >= 10) {
		quiet = 0;
		fprintf(stderr, "input: reports%s rearm-fail %u cursor %d,%d button %d\n", line,
			(unsigned)(f - last_fail), (int)(int32_t)cursor_x, (int)(int32_t)cursor_y, cursor_button);
	}
	last_fail = f;
}
