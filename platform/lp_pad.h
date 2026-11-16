// Shanghai: Triple Threat for the Casio Loopy
// Copyright (C) 2026 Derek Quenneville
// SPDX-License-Identifier: GPL-2.0-or-later
//
// The original's per-button hold counters, kept from the Loopy pad and
// the XN-110 mouse once a game frame (sub_0602374C's
// counters, 0 = pressed this frame, n = held n frames beyond, -1 =
// released this frame, -n = released n frames ago).
//

#ifndef __LP_PAD_H__
#define __LP_PAD_H__

#include <stdint.h>
#include "cursor.h"

// The Saturn buttons in the hold-counter order (bit 15 down to bit 3 of
// the raw word).
enum {
	LP_HOLD_RIGHT, LP_HOLD_LEFT, LP_HOLD_DOWN, LP_HOLD_UP, LP_HOLD_START,
	LP_HOLD_A, LP_HOLD_C, LP_HOLD_B, LP_HOLD_R, LP_HOLD_X, LP_HOLD_Y, LP_HOLD_Z, LP_HOLD_L,
	LP_HOLD_COUNT
};

void LP_PadHoldInit(void);

// Advance the counters from this frame's pad state (call once a game
// frame, right after the frame sync, as the original does).
void LP_PadHoldFrame(void);

// The counters.
int16_t LP_PadHold(int button);

// The cursor's sampling for this frame (the direction and
// shoulder counters, the raw mouse delta, the pick button = the better of
// A and C, configuration 0 of sub_06023BE6).
void LP_PadCursorIn(sh_cursor_in_t *in);

// 1 while an XN-110 mouse is present (the cursor's device kind).
int LP_PadMouse(void);

// The XN-110's left (0) or right (1) button as a hold counter. In
// LP_PadCursorIn the left is also a pick and the right a cancel.
int16_t LP_PadMouseButton(int right);

// Anything held or moved this frame, pad or mouse (the profile's count).
int LP_PadActive(void);

// The mouse's motion this frame, screen counts, y down.
void LP_PadMouseDelta(int32_t *dx, int32_t *dy);

#ifdef LP_AUTOPILOT
// AUTOPILOT=1: the cartridge plays by itself from power-on, with no pad or
// mouse: a board of each of ORIGINAL MODE's three games in the default
// tile set (the menu changing the game between), then ARCADE MODE's Classic,
// Great Wall and Beijing, each through its 30 stages, bonus games, ending
// and name entry. Each scene's hook sets lp_auto_pad (Loopy GAMEPAD_BTN_*
// bits) before its LP_PadHoldFrame, which reads it in place of the pad, so
// every screen takes the presses through its own input code -- on the
// console as under LoopyMSE. lp_auto_run is the part under way (below);
// once it reaches LP_AUTO_RUNS nothing is pressed. The trace marks the run
// for scripts/record_run.ps1: LP_AUTO_STAGE + n as a stage-game stage n
// begins, LP_AUTO_PART + part as a part begins, LP_AUTO_END at the end.
extern uint16_t lp_auto_pad;
extern uint8_t lp_auto_run;
#define LP_AUTO_ORIGINAL 3      // parts 0..2: the free mode's game, in tile set 0
#define LP_AUTO_RUNS 6          // parts 3..5: the arcade's game part - 3
#define LP_AUTO_STAGE 0x40
#define LP_AUTO_PART 0x70
#define LP_AUTO_END 0xE5

// The next part (the trace marks it; the end after the last).
void LP_AutoNext(void);

// `bits` on two ticks of every sixteen, else 0: a press the screens see as
// a fresh one each time.
uint16_t LP_AutoPulse(uint16_t bits);
#endif

#endif
