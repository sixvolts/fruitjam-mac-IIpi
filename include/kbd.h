/*
 * The USB keyboard queue (HID codes), from pico-mac
 *
 * Copyright 2024 Matt Evans
 *
 * Permission is hereby granted, free of charge, to any person
 * obtaining a copy of this software and associated documentation files
 * (the "Software"), to deal in the Software without restriction,
 * including without limitation the rights to use, copy, modify, merge,
 * publish, distribute, sublicense, and/or sell copies of the Software,
 * and to permit persons to whom the Software is furnished to do so,
 * subject to the following conditions:
 *
 * The above copyright notice and this permission notice shall be
 * included in all copies or substantial portions of the Software.
 *
 * THE SOFTWARE IS PROVIDED "AS IS", WITHOUT WARRANTY OF ANY KIND,
 * EXPRESS OR IMPLIED, INCLUDING BUT NOT LIMITED TO THE WARRANTIES OF
 * MERCHANTABILITY, FITNESS FOR A PARTICULAR PURPOSE AND
 * NONINFRINGEMENT. IN NO EVENT SHALL THE AUTHORS OR COPYRIGHT HOLDERS
 * BE LIABLE FOR ANY CLAIM, DAMAGES OR OTHER LIABILITY, WHETHER IN AN
 * ACTION OF CONTRACT, TORT OR OTHERWISE, ARISING FROM, OUT OF OR IN
 * CONNECTION WITH THE SOFTWARE OR THE USE OR OTHER DEALINGS IN THE
 * SOFTWARE.
 */

#ifndef KBD_H
#define KBD_H

#include <inttypes.h>
#include <stdbool.h>

/* A queue of USB HID key codes from core 0 (USB) to core 1 (the Mac): one
 * producer, one consumer. */
bool            kbd_queue_empty(void);
/* If empty, return 0, else a HID code in [7:0] and [15] set if a press (else release) */
uint16_t        kbd_queue_pop(void);
bool            kbd_queue_push(uint8_t hid_keycode, bool pressed);

/* One keyboard's last boot report, to turn reports into presses and
 * releases.  Modifier bit i is queued as HID code 0xE0 + i. */
typedef struct {
        uint8_t modifier;
        uint8_t keys[6];
} kbd_report_state_t;
/* Queue what changed since this keyboard's last report.  ErrorRollOver
 * reports (too many keys at once) are ignored. */
void            kbd_report(kbd_report_state_t *s, uint8_t modifier, const uint8_t keys[6]);
/* Release everything this keyboard holds (it was unplugged). */
void            kbd_report_release_all(kbd_report_state_t *s);

#endif
