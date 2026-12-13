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

/* The producer (core 0) publishes a slot by storing prod with release
 * order after writing it; the consumer (core 1) loads prod with acquire
 * order before reading the slot, and frees it the same way through cons. */
static uint16_t kbd_queue[KQ_SIZE];
static unsigned int kbd_queue_prod = 0;
static unsigned int kbd_queue_cons = 0;

static bool     kbd_queue_full(void)
{
        unsigned int cons = __atomic_load_n(&kbd_queue_cons, __ATOMIC_ACQUIRE);
        return ((kbd_queue_prod + 1) & KQ_MASK) == cons;
}


bool            kbd_queue_empty(void)
{
        return __atomic_load_n(&kbd_queue_prod, __ATOMIC_ACQUIRE) ==
               __atomic_load_n(&kbd_queue_cons, __ATOMIC_RELAXED);
}

uint16_t        kbd_queue_pop(void)
{
        if (kbd_queue_empty())
                return 0;
        uint16_t v = kbd_queue[kbd_queue_cons];
        __atomic_store_n(&kbd_queue_cons, (kbd_queue_cons + 1) & KQ_MASK, __ATOMIC_RELEASE);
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
        __atomic_store_n(&kbd_queue_prod, (kbd_queue_prod + 1) & KQ_MASK, __ATOMIC_RELEASE);
        return true;
}

static bool     key_in(const uint8_t keys[6], uint8_t k)
{
        for (int i = 0; i < 6; i++)
                if (keys[i] == k)
                        return true;
        return false;
}

void            kbd_report(kbd_report_state_t *s, uint8_t modifier, const uint8_t keys[6])
{
        /* ErrorRollOver, POSTFail, ErrorUndefined: not a key state */
        if (keys[0] >= 0x01 && keys[0] <= 0x03)
                return;

        /* 1. Modifier presses before keydowns so Cmd+Q / Shift+A in the same
         *    USB report arrives in order; only record events that fit in the queue. */
        uint8_t mod_down = modifier & (uint8_t)~s->modifier;
        for (int i = 0; i < 8; i++)
                if (mod_down & (1u << i))
                        if (kbd_queue_push((uint8_t)(0xE0 + i), true))
                                s->modifier |= (uint8_t)(1u << i);

        /* 2. Key releases: keep any unreleased key in s->keys if the queue is full */
        for (int i = 0; i < 6; i++) {
                if (s->keys[i] && !key_in(keys, s->keys[i])) {
                        if (kbd_queue_push(s->keys[i], false))
                                s->keys[i] = 0;
                }
        }

        /* 3. Key presses: insert into free slots in s->keys only when pushed */
        for (int i = 0; i < 6; i++) {
                if (keys[i] && !key_in(s->keys, keys[i])) {
                        int free_slot = -1;
                        for (int j = 0; j < 6; j++)
                                if (s->keys[j] == 0) { free_slot = j; break; }
                        if (free_slot >= 0 && kbd_queue_push(keys[i], true))
                                s->keys[free_slot] = keys[i];
                }
        }

        /* 4. Modifier releases after keyups */
        uint8_t mod_up = s->modifier & (uint8_t)~modifier;
        for (int i = 0; i < 8; i++)
                if (mod_up & (1u << i))
                        if (kbd_queue_push((uint8_t)(0xE0 + i), false))
                                s->modifier &= (uint8_t)~(1u << i);
}

void            kbd_report_release_all(kbd_report_state_t *s)
{
        static const uint8_t none[6];
        kbd_report(s, 0, none);
}
