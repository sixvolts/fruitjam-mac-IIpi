/* src/kbd.c's key queue in the 030 build: HID codes pass through (plan Task 6). */
#include "kbd.h"
#include "check.h"

int main(void)
{
	CHECK(kbd_queue_empty());
	for (int i = 0; i < 31; i++)
		CHECK(kbd_queue_push((uint8_t)(0x04 + i), i % 2 == 0));
	CHECK(!kbd_queue_push(0x40, true));	/* full: 32 slots, one kept free */
	for (int i = 0; i < 31; i++) {
		uint16_t v = kbd_queue_pop();
		CHECK((v & 0xff) == 0x04 + i);
		CHECK(((v & 0x8000) != 0) == (i % 2 == 0));
	}
	CHECK(kbd_queue_empty());
	CHECK(kbd_queue_push(0, true) == false);	/* no key */

	/* Boot keyboard reports become presses and releases */
	kbd_report_state_t a = { 0 }, b = { 0 };
	const uint8_t none[6] = { 0 }, key_a[6] = { 0x04 }, key_ab[6] = { 0x04, 0x05 };
	const uint8_t rollover[6] = { 1, 1, 1, 1, 1, 1 };
	kbd_report(&a, 0, key_a);
	CHECK(kbd_queue_pop() == (0x04 | 0x8000));
	CHECK(kbd_queue_empty());
	kbd_report(&a, 0x02, key_ab);			/* left Shift, then B */
	CHECK(kbd_queue_pop() == (0xE1 | 0x8000));
	CHECK(kbd_queue_pop() == (0x05 | 0x8000));
	CHECK(kbd_queue_empty());

	/* Rolling over the keyboard's limit (every slot ErrorRollOver) changes
	 * nothing: no releases, no bogus presses, held keys stay held */
	kbd_report(&a, 0x02, rollover);
	CHECK(kbd_queue_empty());
	kbd_report(&a, 0x02, key_ab);
	CHECK(kbd_queue_empty());

	/* A second keyboard has its own state: its empty report doesn't release
	 * the first one's keys */
	kbd_report(&b, 0, none);
	CHECK(kbd_queue_empty());
	kbd_report(&b, 0, key_a);
	CHECK(kbd_queue_pop() == (0x04 | 0x8000));

	/* Unplugging a keyboard releases what it held */
	kbd_report_release_all(&a);
	int released = 0;
	while (!kbd_queue_empty()) {
		uint16_t v = kbd_queue_pop();
		CHECK(!(v & 0x8000));
		released++;
	}
	CHECK(released == 3);				/* A, B, left Shift */
	kbd_report(&a, 0, none);
	CHECK(kbd_queue_empty());

	/* Queue full: state only advances for events that actually fit, so keys
	 * aren't left stuck once the queue drains */
	kbd_report_state_t c = { 0 };
	kbd_report(&c, 0x08, key_a);			/* Cmd + A */
	CHECK(kbd_queue_pop() == (0xE3 | 0x8000));	/* Cmd before A */
	CHECK(kbd_queue_pop() == (0x04 | 0x8000));
	for (int i = 0; i < 31; i++)
		CHECK(kbd_queue_push((uint8_t)(0x10 + i), true));
	kbd_report(&c, 0, none);			/* release while full: must stay held */
	CHECK(c.modifier == 0x08 && c.keys[0] == 0x04);
	while (!kbd_queue_empty())
		kbd_queue_pop();
	kbd_report(&c, 0, none);			/* retries cleanly once space exists */
	CHECK(kbd_queue_pop() == 0x04);			/* keyup before mod release */
	CHECK(kbd_queue_pop() == 0xE3);
	CHECK(kbd_queue_empty());
	return CHECK_DONE("kbd_queue_test");
}
