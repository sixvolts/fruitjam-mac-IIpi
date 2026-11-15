/* USB HID keyboard usage codes to Apple ADB key codes (US layout). */
#ifndef MAC030_ADB_KEYMAP_H
#define MAC030_ADB_KEYMAP_H

#include <stdbool.h>
#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

/* ADB key code, or -1 if the key has none. */
int adb_keymap_from_hid(uint8_t hid);

/* Which keys are down, for turning USB presses and releases into ADB ones */
typedef struct {
	uint8_t held[256];		/* per USB key: down */
	uint8_t adb_count[128];		/* per ADB key: USB keys down on it */
	bool caps;			/* Caps Lock on */
} adb_keystate_t;

/* A USB key went down (pressed) or up.  True with *adb and *down set when
 * ADB should see an event: an ADB key goes up only when every USB key
 * mapped to it is up (left and right Shift, say), and Caps Lock latches,
 * as on an Apple keyboard: down on one press, up on the next. */
bool adb_key_event(adb_keystate_t *s, uint8_t hid, bool pressed, int *adb, bool *down);

/* The part of a pending mouse movement one ADB packet can carry (at most 63
 * counts either way: a 7-bit field, which a bigger sum would wrap), taken
 * out of *pending */
int adb_mouse_take(int *pending);

#ifdef __cplusplus
}
#endif

#endif
