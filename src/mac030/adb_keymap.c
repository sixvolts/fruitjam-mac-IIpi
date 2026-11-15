/* USB HID usage codes to ADB key codes (US layout); see adb_keymap.h.
 * Table entries are ADB code + 1, so 0 means no key (ADB 'A' is 0x00).
 * Right-hand modifiers send the left-hand codes. */
#include "adb_keymap.h"

static const uint8_t hid_to_adb1[256] = {
	[0x04] = 0x00 + 1,	/* A */
	[0x05] = 0x0B + 1,	/* B */
	[0x06] = 0x08 + 1,	/* C */
	[0x07] = 0x02 + 1,	/* D */
	[0x08] = 0x0E + 1,	/* E */
	[0x09] = 0x03 + 1,	/* F */
	[0x0A] = 0x05 + 1,	/* G */
	[0x0B] = 0x04 + 1,	/* H */
	[0x0C] = 0x22 + 1,	/* I */
	[0x0D] = 0x26 + 1,	/* J */
	[0x0E] = 0x28 + 1,	/* K */
	[0x0F] = 0x25 + 1,	/* L */
	[0x10] = 0x2E + 1,	/* M */
	[0x11] = 0x2D + 1,	/* N */
	[0x12] = 0x1F + 1,	/* O */
	[0x13] = 0x23 + 1,	/* P */
	[0x14] = 0x0C + 1,	/* Q */
	[0x15] = 0x0F + 1,	/* R */
	[0x16] = 0x01 + 1,	/* S */
	[0x17] = 0x11 + 1,	/* T */
	[0x18] = 0x20 + 1,	/* U */
	[0x19] = 0x09 + 1,	/* V */
	[0x1A] = 0x0D + 1,	/* W */
	[0x1B] = 0x07 + 1,	/* X */
	[0x1C] = 0x10 + 1,	/* Y */
	[0x1D] = 0x06 + 1,	/* Z */
	[0x1E] = 0x12 + 1,	/* 1 */
	[0x1F] = 0x13 + 1,	/* 2 */
	[0x20] = 0x14 + 1,	/* 3 */
	[0x21] = 0x15 + 1,	/* 4 */
	[0x22] = 0x17 + 1,	/* 5 */
	[0x23] = 0x16 + 1,	/* 6 */
	[0x24] = 0x1A + 1,	/* 7 */
	[0x25] = 0x1C + 1,	/* 8 */
	[0x26] = 0x19 + 1,	/* 9 */
	[0x27] = 0x1D + 1,	/* 0 */
	[0x28] = 0x24 + 1,	/* Return */
	[0x29] = 0x35 + 1,	/* Escape */
	[0x2A] = 0x33 + 1,	/* Backspace (Delete) */
	[0x2B] = 0x30 + 1,	/* Tab */
	[0x2C] = 0x31 + 1,	/* Space */
	[0x2D] = 0x1B + 1,	/* - */
	[0x2E] = 0x18 + 1,	/* = */
	[0x2F] = 0x21 + 1,	/* [ */
	[0x30] = 0x1E + 1,	/* ] */
	[0x31] = 0x2A + 1,	/* \\ */
	[0x32] = 0x2A + 1,	/* ISO #, beside Return */
	[0x33] = 0x29 + 1,	/* ; */
	[0x34] = 0x27 + 1,	/* ' */
	[0x35] = 0x32 + 1,	/* ` */
	[0x36] = 0x2B + 1,	/* , */
	[0x37] = 0x2F + 1,	/* . */
	[0x38] = 0x2C + 1,	/* / */
	[0x39] = 0x39 + 1,	/* Caps Lock */
	[0x3A] = 0x7A + 1,	/* F1 */
	[0x3B] = 0x78 + 1,	/* F2 */
	[0x3C] = 0x63 + 1,	/* F3 */
	[0x3D] = 0x76 + 1,	/* F4 */
	[0x3E] = 0x60 + 1,	/* F5 */
	[0x3F] = 0x61 + 1,	/* F6 */
	[0x40] = 0x62 + 1,	/* F7 */
	[0x41] = 0x64 + 1,	/* F8 */
	[0x42] = 0x65 + 1,	/* F9 */
	[0x43] = 0x6D + 1,	/* F10 */
	[0x44] = 0x67 + 1,	/* F11 */
	[0x45] = 0x6F + 1,	/* F12 */
	[0x49] = 0x72 + 1,	/* Insert (Help) */
	[0x4A] = 0x73 + 1,	/* Home */
	[0x4B] = 0x74 + 1,	/* Page Up */
	[0x4C] = 0x75 + 1,	/* Delete (forward) */
	[0x4D] = 0x77 + 1,	/* End */
	[0x4E] = 0x79 + 1,	/* Page Down */
	[0x4F] = 0x3C + 1,	/* Right */
	[0x50] = 0x3B + 1,	/* Left */
	[0x51] = 0x3D + 1,	/* Down */
	[0x52] = 0x3E + 1,	/* Up */
	[0x53] = 0x47 + 1,	/* Num Lock (Clear) */
	[0x54] = 0x4B + 1,	/* Keypad / */
	[0x55] = 0x43 + 1,	/* Keypad * */
	[0x56] = 0x4E + 1,	/* Keypad - */
	[0x57] = 0x45 + 1,	/* Keypad + */
	[0x58] = 0x4C + 1,	/* Keypad Enter */
	[0x59] = 0x53 + 1,	/* Keypad 1 */
	[0x5A] = 0x54 + 1,	/* Keypad 2 */
	[0x5B] = 0x55 + 1,	/* Keypad 3 */
	[0x5C] = 0x56 + 1,	/* Keypad 4 */
	[0x5D] = 0x57 + 1,	/* Keypad 5 */
	[0x5E] = 0x58 + 1,	/* Keypad 6 */
	[0x5F] = 0x59 + 1,	/* Keypad 7 */
	[0x60] = 0x5B + 1,	/* Keypad 8 */
	[0x61] = 0x5C + 1,	/* Keypad 9 */
	[0x62] = 0x52 + 1,	/* Keypad 0 */
	[0x63] = 0x41 + 1,	/* Keypad . */
	[0x64] = 0x0A + 1,	/* ISO: the key left of Z */
	[0x67] = 0x51 + 1,	/* Keypad = */
	[0xE0] = 0x36 + 1,	/* Left Control */
	[0xE1] = 0x38 + 1,	/* Left Shift */
	/* Alt is Command and the Windows key Option: the Mac keyboard's
	 * positions, with Command beside the space bar */
	[0xE2] = 0x37 + 1,	/* Left Alt (Command) */
	[0xE3] = 0x3A + 1,	/* Left GUI (Option) */
	[0xE4] = 0x36 + 1,	/* Right Control */
	[0xE5] = 0x38 + 1,	/* Right Shift */
	[0xE6] = 0x37 + 1,	/* Right Alt (Command) */
	[0xE7] = 0x3A + 1,	/* Right GUI (Option) */
};

int adb_keymap_from_hid(uint8_t hid)
{
	return (int)hid_to_adb1[hid] - 1;
}

enum { ADB_CAPS_LOCK = 0x39 };

bool adb_key_event(adb_keystate_t *s, uint8_t hid, bool pressed, int *adb, bool *down)
{
	int code = adb_keymap_from_hid(hid);
	if (code < 0 || s->held[hid] == pressed)
		return false;
	s->held[hid] = pressed;
	if (code == ADB_CAPS_LOCK) {
		if (!pressed)
			return false;
		s->caps = !s->caps;
		*adb = code;
		*down = s->caps;
		return true;
	}
	if (pressed ? s->adb_count[code]++ != 0 : --s->adb_count[code] != 0)
		return false;
	*adb = code;
	*down = pressed;
	return true;
}

int adb_mouse_take(int *pending)
{
	int d = *pending > 63 ? 63 : *pending < -63 ? -63 : *pending;
	*pending -= d;
	return d;
}
