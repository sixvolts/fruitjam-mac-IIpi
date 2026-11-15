/* The message screen: a Mac-style alert on black.  Pixel value 0 is black
 * (the screen, the frame, the text), 1 white (the window). */
#include <stdlib.h>
#include <string.h>
#include "msgscreen.h"
#include "check.h"

enum { W = 640, H = 480 };
static uint8_t fb[W * H];

typedef struct { int x0, y0, x1, y1; } box_t;	/* x1, y1 exclusive */

static box_t white_box(void)
{
	box_t b = { W, H, 0, 0 };
	for (int y = 0; y < H; y++)
		for (int x = 0; x < W; x++)
			if (fb[y * W + x] == 1) {
				if (x < b.x0) b.x0 = x;
				if (y < b.y0) b.y0 = y;
				if (x >= b.x1) b.x1 = x + 1;
				if (y >= b.y1) b.y1 = y + 1;
			}
	return b;
}

static int count(int v, box_t b)
{
	int n = 0;
	for (int y = b.y0; y < b.y1; y++)
		for (int x = b.x0; x < b.x1; x++)
			n += fb[y * W + x] == v;
	return n;
}

static int only_0_and_1(void)
{
	for (int i = 0; i < W * H; i++)
		if (fb[i] > 1)
			return 0;
	return 1;
}

int main(void)
{
	box_t all = { 0, 0, W, H };

	/* Nothing to say: a black screen */
	memset(fb, 0x55, sizeof fb);
	mac030_msg_draw(fb, W, "", NULL);
	CHECK(count(0, all) == W * H);

	/* A window on black, centred across, with the text in black inside */
	mac030_msg_draw(fb, W, "It is now safe to switch off your Mac IIpi.", "Restart");
	CHECK(only_0_and_1());
	box_t b = white_box();
	CHECK(b.x0 > 0 && b.y0 > 0 && b.x1 < W && b.y1 < H);
	CHECK(abs(b.x0 - (W - b.x1)) <= 1);
	CHECK(fb[0] == 0 && fb[W * H - 1] == 0);
	box_t in = { b.x0 + 12, b.y0 + 12, b.x1 - 12, b.y1 - 12 };
	CHECK(count(0, in) > 200);		/* text and button */
	CHECK(count(1, in) > count(0, in));	/* mostly white */
	box_t outside = { 0, 0, W, b.y0 };
	CHECK(count(1, outside) == 0);

	/* The window's frame: a black ring inside its white edge */
	int mid = (b.y0 + b.y1) / 2;
	CHECK(fb[mid * W + b.x0] == 1);
	int ring = 0;
	for (int x = b.x0; x < b.x0 + 8; x++)
		ring += fb[mid * W + x] == 0;
	CHECK(ring >= 2);

	/* No button: a shorter window */
	int with_button = b.y1 - b.y0;
	mac030_msg_draw(fb, W, "It is now safe to switch off your Mac IIpi.", NULL);
	box_t nb = white_box();
	CHECK(nb.y1 - nb.y0 < with_button);

	/* More lines: a taller window; long text wraps inside the screen */
	mac030_msg_draw(fb, W, "One\nTwo\nThree", NULL);
	box_t three = white_box();
	CHECK(three.y1 - three.y0 > nb.y1 - nb.y0);
	char longer[400] = "";
	for (int i = 0; i < 30; i++)
		strcat(longer, "wrapping ");
	mac030_msg_draw(fb, W, longer, "OK");
	box_t lb = white_box();
	CHECK(lb.x0 >= MAC030_MSG_MARGIN && lb.x1 <= W - MAC030_MSG_MARGIN);
	CHECK(lb.y0 > 0 && lb.y1 < H);

	/* A character the font doesn't have draws as ? */
	static uint8_t q[W * H];
	mac030_msg_draw(fb, W, "?", NULL);
	memcpy(q, fb, sizeof q);
	mac030_msg_draw(fb, W, "\x7f", NULL);
	CHECK(!memcmp(q, fb, sizeof q));
	return CHECK_DONE("msgscreen_test");
}
