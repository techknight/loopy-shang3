// Shanghai: Triple Threat for the Casio Loopy
// Copyright (C) 2026 Derek Quenneville
// SPDX-License-Identifier: GPL-2.0-or-later
//
// Entry point and the platform boundary.
//
// The hardware-free core (src/) will run the game; this file brings the
// backend up and runs the frame loop. For now (M0) it is a bring-up ROM:
// a palette ramp across the top of the framebuffer proves BM0 and the
// palette path, a row of boxes shows the pad's twelve buttons, a cursor
// follows the XN-110 mouse when one is plugged in, and Start plays a note
// through the sound driver -- which proves the SCI1 transmitter, the ITU1
// tick and the vector table in one go.
//

#include <string.h>

#include "loopy.h"

#include "lp_platform.h"
#include "lp_pad.h"
#include "lp_clock.h"
#include "lp_input.h"
#include "lp_prof.h"
#include "lp_splash.h"
#include "lp_video.h"

#include "lps.h"

#include "lp_game.h"
#include "sh_assets.h"
#include "sh_game.h"
int LP_SoundUp(void);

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
	LP_ClockCalibrate();                 // console: ITU2's time, two MIDI bytes a tick
	LP_TRACE(3);
	LP_ProfInit();                       // PROFILE=1: the frame-time log in SRAM

	// The Sticker Shock splash, before anything of the game's
	// (platform/lp_splash.c). A SCENE= test build boots straight into its
	// scene; SPLASH=0 leaves the splash out of the normal boot.
#if !defined(LP_SCENE_gallery) && !defined(LP_SCENE_classic)
	if (LP_SPLASH)
		LP_Splash();
#endif

	{
		// The scene chain (sub_06033270's transitions). The
		// build's SCENE= picks the first; LP_STAGE the stage; the RNG is
		// seeded once, as main does, advanced LP_SCENE_FROM draws (376
		// reproduces the board verified under BizHawk).
		int next = LP_NEXT_HALT;
		int n;

		// no SCENE=: power-on goes to the title, as main does after the
		// backup-RAM message (the message scene is not
		// ported -- the Loopy has one save device)
		next = LP_NEXT_TITLE;
#ifdef LP_SCENE_gallery
		next = LP_NEXT_GALLERY;
#endif
#ifdef LP_SCENE_classic
		next = LP_NEXT_CLASSIC;
#endif
#ifdef LP_SCENE_end
		next = LP_NEXT_END;                  // the ending (its timing checks)
#endif
		lp_game.mode = LP_GAME;
		lp_game.stage = LP_STAGE;
#ifdef LP_MODE_stage
		lp_game.free_mode = 0;
#else
		lp_game.free_mode = 1;
#endif
		sh_rng_seed(&lp_game.rng, 0);
		// sub_0602299C: the defaults, then the cartridge's record
		//
		LP_GameSaveLoad();
		for (n = 0; n < LP_SCENE_FROM; ++n)
			(void) sh_rng_next(&lp_game.rng);
#ifdef LP_AUTOPILOT
		LP_TRACE(LP_AUTO_PART);              // the run's first part begins
#endif
		while (next != LP_NEXT_HALT) {
#ifdef LP_PROFILE
			switch (next) {
			case LP_NEXT_CLASSIC:
				LP_ProfScene(lp_game.mode == 1 ? LP_PS_GREATWALL :
				             lp_game.mode == 2 ? LP_PS_BEIJING : LP_PS_CLASSIC);
				break;
			case LP_NEXT_MAP: LP_ProfScene(LP_PS_MAP); break;
			case LP_NEXT_TITLE: LP_ProfScene(LP_PS_TITLE); break;
			case LP_NEXT_RANK: LP_ProfScene(LP_PS_RANK); break;
			case LP_NEXT_END: LP_ProfScene(LP_PS_END); break;
			case LP_NEXT_DEMO: LP_ProfScene(LP_PS_DEMO); break;
			case LP_NEXT_SELECT: LP_ProfScene(LP_PS_SELECT); break;
			case LP_NEXT_CONFIG: LP_ProfScene(LP_PS_CONFIG); break;
			default: LP_ProfScene(LP_PS_GALLERY); break;
			}
#endif
			LP_SceneWipe();
			switch (next) {
			case LP_NEXT_CLASSIC: next = LP_SceneClassic(); break;
			case LP_NEXT_MAP: next = LP_SceneMap(); break;
			case LP_NEXT_TITLE: next = LP_SceneTitle(); break;
			case LP_NEXT_RANK: next = LP_SceneRank(); break;
			case LP_NEXT_END: next = LP_SceneEnd(); break;
			// DemoMain_reg (sub_0602D4BC): the free mode off,
			// the demo flag, the stage RNG * 9 >> 16, GameMain
			case LP_NEXT_DEMO:
				lp_game.free_mode = 0;
				lp_game.demo = 1;
				lp_game.stage = (uint16_t) (((sh_rng_next(&lp_game.rng) & 0xFFFFu) * 9u) >> 16);
				next = LP_SceneClassic();
				break;
			case LP_NEXT_SELECT: next = LP_SceneSelect(); break;
			case LP_NEXT_CONFIG: next = LP_SceneConfig(); break;
#ifdef LP_SCENE_gallery
			case LP_NEXT_GALLERY: next = LP_SceneGallery(); break;
#endif
			default: next = LP_NEXT_HALT; break;
			}
		}
		// A scene not ported yet: hold its last frame.
		for (;;)
			LP_VideoPresent();
	}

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
