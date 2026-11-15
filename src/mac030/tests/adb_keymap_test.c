/* USB HID usage codes to ADB key codes (plan Task 6; Review Focus 4). */
#include "adb_keymap.h"
#include "check.h"

int main(void)
{
	CHECK(adb_keymap_from_hid(0x04) == 0x00);	/* A */
	CHECK(adb_keymap_from_hid(0x1D) == 0x06);	/* Z */
	CHECK(adb_keymap_from_hid(0x28) == 0x24);	/* Return */
	CHECK(adb_keymap_from_hid(0x2C) == 0x31);	/* Space */
	CHECK(adb_keymap_from_hid(0x29) == 0x35);	/* Escape */
	CHECK(adb_keymap_from_hid(0x2A) == 0x33);	/* Backspace = Delete */
	CHECK(adb_keymap_from_hid(0x2B) == 0x30);	/* Tab */
	CHECK(adb_keymap_from_hid(0x4F) == 0x3C);	/* Right */
	CHECK(adb_keymap_from_hid(0x50) == 0x3B);	/* Left */
	CHECK(adb_keymap_from_hid(0x51) == 0x3D);	/* Down */
	CHECK(adb_keymap_from_hid(0x52) == 0x3E);	/* Up */
	CHECK(adb_keymap_from_hid(0xE0) == 0x36);	/* Left Control */
	CHECK(adb_keymap_from_hid(0xE1) == 0x38);	/* Left Shift */
	CHECK(adb_keymap_from_hid(0xE2) == 0x37);	/* Left Alt = Command, beside the space bar */
	CHECK(adb_keymap_from_hid(0xE3) == 0x3A);	/* Left GUI = Option */
	CHECK(adb_keymap_from_hid(0xE6) == 0x37);	/* Right Alt = Command */
	CHECK(adb_keymap_from_hid(0xE7) == 0x3A);	/* Right GUI = Option */
	CHECK(adb_keymap_from_hid(0x64) == 0x0A);	/* ISO key left of Z */
	CHECK(adb_keymap_from_hid(0x32) == 0x2A);	/* ISO # beside Return */
	CHECK(adb_keymap_from_hid(0x00) == -1);
	CHECK(adb_keymap_from_hid(0xA5) == -1);

	/* Key events, as USB press/release become ADB down/up */
	adb_keystate_t ks = {0};
	int adb;
	bool down;
	CHECK(adb_key_event(&ks, 0x04, true, &adb, &down) && adb == 0x00 && down);
	CHECK(!adb_key_event(&ks, 0x04, true, &adb, &down));	/* already down */
	CHECK(adb_key_event(&ks, 0x04, false, &adb, &down) && adb == 0x00 && !down);
	CHECK(!adb_key_event(&ks, 0x04, false, &adb, &down));	/* already up */
	CHECK(!adb_key_event(&ks, 0x00, true, &adb, &down));	/* no ADB key */

	/* Caps Lock latches: down on the first press, up on the second */
	CHECK(adb_key_event(&ks, 0x39, true, &adb, &down) && adb == 0x39 && down);
	CHECK(!adb_key_event(&ks, 0x39, false, &adb, &down));
	CHECK(adb_key_event(&ks, 0x39, true, &adb, &down) && adb == 0x39 && !down);
	CHECK(!adb_key_event(&ks, 0x39, false, &adb, &down));

	/* Two USB keys on one ADB key: up only when both are up */
	CHECK(adb_key_event(&ks, 0xE1, true, &adb, &down) && adb == 0x38 && down);
	CHECK(!adb_key_event(&ks, 0xE5, true, &adb, &down));
	CHECK(!adb_key_event(&ks, 0xE1, false, &adb, &down));
	CHECK(adb_key_event(&ks, 0xE5, false, &adb, &down) && adb == 0x38 && !down);

	/* Mouse movement goes to the Mac at most 63 counts a packet (ADB's
	 * 7-bit field), the rest kept for the next packet */
	int pending = 70;
	CHECK(adb_mouse_take(&pending) == 63 && pending == 7);
	CHECK(adb_mouse_take(&pending) == 7 && pending == 0);
	pending = -200;
	CHECK(adb_mouse_take(&pending) == -63 && pending == -137);
	pending = -5;
	CHECK(adb_mouse_take(&pending) == -5 && pending == 0);
	return CHECK_DONE("adb_keymap_test");
}
