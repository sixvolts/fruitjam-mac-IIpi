/* USB keyboard and mouse into Basilisk's ADB, on the board (core 1, 60Hz). */
#ifndef MAC030_INPUT_H
#define MAC030_INPUT_H
#ifdef __cplusplus
extern "C" {
#endif
void mac030_input_poll(void);
/* Once a second: HID reports per interface and the mouse, while chasing the
 * mouse stall (a line only when something moved or a count changed) */
void mac030_input_report(void);
#ifdef __cplusplus
}
#endif
#endif
