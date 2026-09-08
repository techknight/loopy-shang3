//
// Shanghai: Triple Threat for the Casio Loopy
//
// Entry point and the platform boundary.
//
// The hardware-free core (src/) will run the game; this file brings the
// backend up and runs the frame loop. For now (M0) it is a bring-up ROM:
// a palette ramp across the top of the framebuffer proves BM0 and the
// palette path, a row of boxes shows the pad's twelve buttons, a cursor
// follows the XN-110 mouse when one is plugged in, and Start plays a note
// through loopy-soundlib -- which proves the SCI1 transmitter, the ITU1
// tick and the vector table in one go.
//

#include <string.h>

#include "loopy.h"

#include "lp_platform.h"
#include "lp_clock.h"
#include "lp_input.h"
#include "lp_video.h"

#include "lps.h"

int LP_SoundUp(void);
void LP_SceneGallery(void);
void LP_SceneClassic(void);

// Palette: 0 black; 1..15 a grey ramp for the top band; 16.. a few solid
// colours for the boxes.
#define C_DARK   16
#define C_HELD   17
#define C_FRAME  18
#define C_CURSOR 19
#define C_MOUSEL 20
#define C_MOUSER 21

static void FbBox(int x, int y, int w, int h, uint8_t c)
{
	uint8_t *fb = LP_Fb();
	int r;

	if (x < 0) { w += x; x = 0; }
	if (y < 0) { h += y; y = 0; }
	if (x + w > LP_FB_W) w = LP_FB_W - x;
	if (y + h > LP_FB_H) h = LP_FB_H - y;
	if (w <= 0 || h <= 0)
		return;
	for (r = 0; r < h; ++r)
		memset(fb + (y + r) * LP_FB_W + x, c, (size_t) w);
	LP_FbTouch(x, y, w, h);
}

static void FbFrame(int x, int y, int w, int h, uint8_t c)
{
	FbBox(x, y, w, 1, c);
	FbBox(x, y + h - 1, w, 1, c);
	FbBox(x, y, 1, h, c);
	FbBox(x + w - 1, y, 1, h, c);
}

int main(void)
{
	static const uint16_t pad_bits[12] = {
		GAMEPAD_BTN_UP, GAMEPAD_BTN_DOWN, GAMEPAD_BTN_LEFT, GAMEPAD_BTN_RIGHT,
		GAMEPAD_BTN_A, GAMEPAD_BTN_B, GAMEPAD_BTN_C, GAMEPAD_BTN_D,
		GAMEPAD_BTN_LTRIG, GAMEPAD_BTN_RTRIG, GAMEPAD_BTN_START,
		GAMEPAD_BTN_DETECT
	};
	int mx = LP_FB_W / 2, my = LP_FB_H / 2;
	unsigned note_left = 0;
	unsigned i;

	LP_TRACE(1);
	LP_VideoInit();
	LP_TRACE(2);
	LP_InputInit();
	LP_SoundInit();
	LP_ClockInit();
	LP_TRACE(3);

#ifdef LP_SCENE_gallery
	LP_SceneGallery();
#endif
#ifdef LP_SCENE_classic
	LP_SceneClassic();
#endif

	for (i = 1; i < 16; ++i)
		LP_PalSet(i, RGB555(i * 2, i * 2, i * 2));
	LP_PalSet(C_DARK, RGB555(4, 4, 10));
	LP_PalSet(C_HELD, RGB555(4, 28, 8));
	LP_PalSet(C_FRAME, RGB555(31, 31, 31));
	LP_PalSet(C_CURSOR, RGB555(31, 31, 0));
	LP_PalSet(C_MOUSEL, RGB555(31, 8, 8));
	LP_PalSet(C_MOUSER, RGB555(8, 8, 31));

	if (LP_SoundUp())
		LPS_Program(0, 0);

	for (;;) {
		uint16_t held = LP_PadHeld();
		uint16_t edges = LP_PadEdges();
		int x;

		LP_FbClear();

		// The ramp: 16 grey steps, 16 px each, across the top.
		for (x = 0; x < 16; ++x)
			FbBox(x * 16, 0, 16, 24, (uint8_t) x);

		// The pad: twelve boxes, lit while held.
		for (i = 0; i < 12; ++i)
			FbBox(16 + (int) i * 18, 48, 14, 14,
			      (held & pad_bits[i]) ? C_HELD : C_DARK);

		// The mouse: a frame while one is present, the cursor inside
		// it, and two boxes for the buttons.
		if (LP_MousePresent()) {
			int32_t dx, dy;
			uint16_t medges, mheld;

			LP_MouseTake(&dx, &dy, &medges);
			mheld = LP_MouseHeld();
			mx += (int) dx;
			my -= (int) dy;
			if (mx < 0) mx = 0;
			if (my < 80) my = 80;
			if (mx > LP_FB_W - 1) mx = LP_FB_W - 1;
			if (my > LP_FB_H - 1) my = LP_FB_H - 1;
			FbFrame(0, 80, LP_FB_W, LP_FB_H - 80, C_FRAME);
			FbBox(mx - 2, my - 2, 5, 5, C_CURSOR);
			FbBox(16, 88, 14, 14,
			      (mheld & MOUSE_BTN_LEFT) ? C_MOUSEL : C_DARK);
			FbBox(34, 88, 14, 14,
			      (mheld & MOUSE_BTN_RIGHT) ? C_MOUSER : C_DARK);
			if (medges & MOUSE_BTN_LEFT)
				edges |= GAMEPAD_BTN_START;
		}

		// Start (or a mouse click): one note, held ten frames.
		if ((edges & GAMEPAD_BTN_START) && LP_SoundUp()) {
			if (note_left)
				LPS_NoteOff(0, 60);
			LPS_NoteOn(0, 60);
			note_left = 10;
		}
		if (note_left && --note_left == 0)
			LPS_NoteOff(0, 60);

		LP_VideoPresent();
	}
}
