/* HID to Mac keyboard scancode mapping
 *
 * FIXME: This doesn't do capslock (needs to track toggle), and arrow
 * keys don't work.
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

#include <stdio.h>
#include "kbd.h"


#define KQ_SIZE         32
#define KQ_MASK         (KQ_SIZE-1)

static uint16_t kbd_queue[KQ_SIZE];
static unsigned int kbd_queue_prod = 0;
static unsigned int kbd_queue_cons = 0;

static bool     kbd_queue_full()
{
        return ((kbd_queue_prod + 1) & KQ_MASK) == kbd_queue_cons;
}


bool            kbd_queue_empty()
{
        return kbd_queue_prod == kbd_queue_cons;
}

/* If empty, return 0, else return a mac keycode in [7:0] and [15] set if a press (else release) */
uint16_t        kbd_queue_pop()
{
        if (kbd_queue_empty())
                return 0;
        uint16_t v = kbd_queue[kbd_queue_cons];
        kbd_queue_cons = (kbd_queue_cons + 1) & KQ_MASK;
        return v;
}

/* The 030 machine queues USB HID codes; src/mac030/adb_keymap.c maps them to ADB. */
static bool     kbd_map(uint8_t hid_keycode, bool pressed, uint16_t *key_out)
{
        if (!hid_keycode)
                return false;
        *key_out = hid_keycode | (pressed ? 0x8000 : 0);
        return true;
}

bool            kbd_queue_push(uint8_t hid_keycode, bool pressed)
{
        if (kbd_queue_full())
                return false;

        uint16_t v;
        if (!kbd_map(hid_keycode, pressed, &v))
                return false;

        kbd_queue[kbd_queue_prod] = v;
        kbd_queue_prod = (kbd_queue_prod + 1) & KQ_MASK;
        return true;
}
