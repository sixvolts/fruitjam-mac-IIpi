/* A screen for when the Mac isn't running: Shut Down's "safe to switch off",
 * and why the machine stopped or couldn't start.  A Mac-style alert window
 * on black, drawn into the 640x480 8-bit frame buffer with a small built-in
 * font. */
#ifndef MAC030_MSGSCREEN_H
#define MAC030_MSGSCREEN_H
#include <stdint.h>
#ifdef __cplusplus
extern "C" {
#endif

#define MAC030_MSG_MARGIN 20	/* the window stays this far from the sides */

/* Clear the 640x480 pixels of fb (rows row_bytes apart) to 0 (black) and,
 * unless text is empty, draw a window in 1 (white) around it, with a
 * default button labelled button unless that is NULL.  Lines split at '\n'
 * and wrap at spaces; characters outside printable ASCII draw as '?'. */
void mac030_msg_draw(uint8_t *fb, uint32_t row_bytes, const char *text, const char *button);

/* As mac030_msg_draw with 640-byte rows, and point the scan-out at it:
 * 8-bit, 0 black and 1 white */
void mac030_msg_show(uint8_t *fb, const char *text, const char *button);

/* Why the Mac stopped (mac030_quit's argument), and what the screen says */
enum { MAC030_STOP_ERROR, MAC030_STOP_SHUT_DOWN };
extern const char mac030_msg_shut_down[], mac030_msg_stopped[];

#ifdef __cplusplus
}
#endif
#endif
