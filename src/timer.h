// Shanghai: Triple Threat for the Casio Loopy
// Copyright (C) 2026 Derek Quenneville
// SPDX-License-Identifier: GPL-2.0-or-later
//
// The stage clock: the Timer task (registration sub_060340A0, body
// sub_060342BA, API sub_0603443A) as a hardware-free record.
// The platform draws the bar from the fields here.
//

#ifndef SH_TIMER_H
#define SH_TIMER_H

#include <stdint.h>

typedef struct {
	int16_t max;        // +0x4A: (option 0x060A0D96 + 1) * 3600
	int16_t rem;        // +0x4C: remaining frames
	int16_t disp;       // +0x4E: displayed frames, chasing rem at `step` a frame
	int16_t step;       // +0x50: max / 80
	uint16_t rate;      // +0x52: frames per frame
	uint16_t barw;      // +0x54: 144
	uint8_t running;    // +0x56
	int16_t tone;       // +0x58: warning-tone countdown
	uint8_t option;     // 0x060A0D96 (5 = never counts)
	uint8_t frozen;     // picture stage cleared: nothing drawn
	// The frame's output for the platform:
	int16_t bar_w;      // -1 = no bar, else the bar spans x .. x + bar_w (inclusive)
	uint8_t bar_on;     // 0 while blinking off
	int16_t beep;       // -1 = none, else sub_060AB910(7, beep)'s argument this frame
} sh_timer_t;

// sub_060340A0: option 0x060A0D96 (0..5).
void sh_timer_init(sh_timer_t *t, unsigned option);

// sub_0603443A's ops (0 get, 1 rate, 2 refill, 3 add, 4 start, 5 stop);
// returns rem.
int sh_timer_op(sh_timer_t *t, int op, int v);

// The task's frame: `game_frame` is GameMain's counter 0x0609E414 (the
// blink's clock). Fills bar_w / bar_on / beep.
void sh_timer_frame(sh_timer_t *t, uint32_t game_frame);

#endif
