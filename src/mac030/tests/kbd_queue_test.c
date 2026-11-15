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
	return CHECK_DONE("kbd_queue_test");
}
