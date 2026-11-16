// Shanghai: Triple Threat for the Casio Loopy
// Copyright (C) 2026 Derek Quenneville
// SPDX-License-Identifier: GPL-2.0-or-later
//
// The hold counters of sub_0602374C over the Loopy's pad, and the mouse
// delta the cursor reads (0x060A2348). The Loopy pad has A B C D, L, R,
// Start and the d-pad; the Saturn's X/Y/Z stay released. Mapping
// (the original's configuration 0 = pick with A or C,
// cancel with B): Loopy A -> A, B -> B, C -> C, D -> unused (X), L -> L,
// R -> R, Start -> Start.
//
// The mouse: the original's SMPC mouse delta is per poll (once a frame);
// the XN-110's counters are read at 100 Hz by lp_input.c and summed
// here per frame. The counts-per-pixel relation between the two mice is
// not known; LP_MOUSE_GAIN scales the Loopy's delta before the cursor's
// own / 3 -- a declared addition, 1 until measured.
//

#include "loopy.h"

#include "lp_platform.h"
#include "lp_input.h"
#include "lp_pad.h"
#include "lp_game.h"
#include "sh_assets.h"
#include "sh_conf.h"

#ifndef LP_MOUSE_GAIN
#define LP_MOUSE_GAIN 1
#endif

static int16_t hold[LP_HOLD_COUNT];
static int16_t mouse_hold[2];   // the XN-110's left and right buttons, counted as hold[]
static int32_t mouse_dx, mouse_dy;
static uint16_t mouse_held;
static int mouse_present;

void LP_PadHoldInit(void)
{
	int i;

	for (i = 0; i < LP_HOLD_COUNT; ++i)
		hold[i] = -0x8000;
	mouse_hold[0] = mouse_hold[1] = -0x8000;
	mouse_dx = mouse_dy = 0;
	mouse_held = 0;
	mouse_present = 0;
}

// The Saturn raw word's bit for each counter, from the Loopy's buttons.
static uint16_t RawFromLoopy(uint16_t pad, uint16_t mouse)
{
	uint16_t down = 0;   // active high here; the original's word is active low

	if (pad & GAMEPAD_BTN_RIGHT) down |= 1u << 15;
	if (pad & GAMEPAD_BTN_LEFT)  down |= 1u << 14;
	if (pad & GAMEPAD_BTN_DOWN)  down |= 1u << 13;
	if (pad & GAMEPAD_BTN_UP)    down |= 1u << 12;
	if (pad & GAMEPAD_BTN_START) down |= 1u << 11;
	if (pad & GAMEPAD_BTN_A)     down |= 1u << 10;
	if (pad & GAMEPAD_BTN_C)     down |= 1u << 9;
	if (pad & GAMEPAD_BTN_B)     down |= 1u << 8;
	if (pad & GAMEPAD_BTN_RTRIG) down |= 1u << 7;
	if (pad & GAMEPAD_BTN_D)     down |= 1u << 6;   // the Saturn's X: the options screen's reset gesture
	if (pad & GAMEPAD_BTN_LTRIG) down |= 1u << 3;
	// The XN-110's buttons are not the Saturn mouse's (A left, C right,
	// B middle, Start): they keep counters of their own (mouse_hold),
	// read as the pick and the cancel whatever the key configuration --
	// the right button was C, a second pick, and nothing could cancel a
	// selection by mouse (2026-11-15 console report).
	(void) mouse;
	return down;
}


static void HoldStep(int16_t *h, int pressed)
{
	if (!pressed) {
		if (*h < 0) {
			if (*h > -0x8000)
				*h -= 1;
		} else {
			*h = -1;
		}
	} else if (*h < 0) {
		*h = 0;
	} else if (*h < 0x7FFF) {
		*h += 1;
	}
}

#ifdef LP_AUTOPILOT
uint16_t lp_auto_pad;
uint8_t lp_auto_run;
static uint16_t auto_tick;

uint16_t LP_AutoPulse(uint16_t bits)
{
	return (auto_tick & 15) < 2 ? bits : 0;
}

void LP_AutoNext(void)
{
	if (lp_auto_run >= LP_AUTO_RUNS)
		return;
	++lp_auto_run;
	LP_TRACE(lp_auto_run < LP_AUTO_RUNS ? LP_AUTO_PART + lp_auto_run : LP_AUTO_END);
}
#endif

void LP_PadHoldFrame(void)
{
	uint16_t pad = 0, mouse = 0, down;
	int i;

#ifdef LP_AUTOPILOT
	// the autopilot's presses stand in for the pad; no mouse
	pad = lp_auto_run >= LP_AUTO_RUNS ? 0 : lp_auto_pad;
	lp_auto_pad = 0;
	++auto_tick;
	mouse_present = 0;
	mouse_dx = mouse_dy = 0;
#else
	mouse_present = LP_MousePresent();
	if (mouse_present) {
		int32_t dx, dy;
		uint16_t edges;

		LP_MouseTake(&dx, &dy, &edges);
		mouse_dx = dx * LP_MOUSE_GAIN;
		mouse_dy = -dy * LP_MOUSE_GAIN;   // the XN-110 counts up as positive; the Saturn's y is negated
		// a click shorter than the sampler's 10 ms lives only in the
		// edges: counted as held for this frame
		mouse = (uint16_t) (LP_MouseHeld() | edges);
	} else {
		pad = LP_PadHeld();
		mouse_dx = mouse_dy = 0;
	}
#endif
	down = RawFromLoopy(pad, mouse);
	// sub_0602374C: counters over bits 15..3.
	for (i = 0; i < LP_HOLD_COUNT; ++i)
		HoldStep(&hold[i], (down >> (15 - i)) & 1);
	HoldStep(&mouse_hold[0], (mouse & MOUSE_BTN_LEFT) != 0);
	HoldStep(&mouse_hold[1], (mouse & MOUSE_BTN_RIGHT) != 0);
}

int LP_PadActive(void)
{
	int i;

	if (mouse_dx || mouse_dy || mouse_hold[0] >= 0 || mouse_hold[1] >= 0)
		return 1;
	for (i = 0; i < LP_HOLD_COUNT; ++i)
		if (hold[i] >= 0)
			return 1;
	return 0;
}

int16_t LP_PadMouseButton(int right)
{
	return mouse_hold[right ? 1 : 0];
}

// The pointer's motion this frame (screen pixels' worth of counts, y
// down), for the screens without the board's hand (lp_ptr.c).
void LP_PadMouseDelta(int32_t *dx, int32_t *dy)
{
	*dx = mouse_dx;
	*dy = mouse_dy;
}

int16_t LP_PadHold(int button)
{
	return hold[button];
}

int LP_PadMouse(void)
{
	return mouse_present;
}

void LP_PadCursorIn(sh_cursor_in_t *in)
{
	// The key configuration 0x060A0DA0 (the options screen)
	// picks the counters the pick and cancel tests read (0x06065E4C:
	// {pick1, pick2, alt1, alt2}; configuration 0 = A / C and B).
	const uint8_t *fn = sh_conf_keyfn[lp_game.option[LP_OPT_KEYS_P1] < 6 ? lp_game.option[LP_OPT_KEYS_P1] : 0];
	int16_t a = hold[fn[0]], c = hold[fn[1]];
	int16_t b1 = hold[fn[2]], b2 = hold[fn[3]];

	in->up = hold[LP_HOLD_UP];
	in->down = hold[LP_HOLD_DOWN];
	in->left = hold[LP_HOLD_LEFT];
	in->right = hold[LP_HOLD_RIGHT];
	in->l = hold[LP_HOLD_L];
	in->r = hold[LP_HOLD_R];
	in->mouse_dx = (int16_t) mouse_dx;
	in->mouse_dy = (int16_t) mouse_dy;
	// sub_06023BE6(player, 0): the larger of the two pick counters;
	// sub_06023F22 the same over the alternates.
	in->pick = a > c ? a : c;
	in->start = hold[LP_HOLD_START];
	in->cancel = b1 > b2 ? b1 : b2;
	// the XN-110: left picks, right cancels, whatever the configuration
	if (mouse_present) {
		if (mouse_hold[0] > in->pick || mouse_hold[0] == 0)
			in->pick = mouse_hold[0];
		if (mouse_hold[1] > in->cancel || mouse_hold[1] == 0)
			in->cancel = mouse_hold[1];
	}
}
