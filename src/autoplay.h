// Shanghai: Triple Threat for the Casio Loopy
// Copyright (C) 2026 Derek Quenneville
// SPDX-License-Identifier: GPL-2.0-or-later
//
// The autopilot's board play (AUTOPILOT=1, and the host's autoplay test):
// what a player would do this frame on a Classic, Great Wall or Beijing
// board. The hand moves by the cursor's own slide command; the buttons
// come back as what to hold, for the platform's pad (or the host) to
// press, so every pick goes through the game's own input.
//
// Classic and Great Wall: the deal took free pairs off the full layout
// one at a time (Great Wall running its gravity to rest after each) and
// gave each the next two faces of its face list; that order is a solution
// -- the pairs are taken in it, each tile located by its face. Beijing: a
// plan from src/bjplan.c, searched a little each frame, then played move
// by move -- a pair two clicks, a push the button held on the tile and the
// pad held the push's way until the block has moved its cells -- the board
// checked against the plan after each, and planned again when they part.

#ifndef SH_AUTOPLAY_H
#define SH_AUTOPLAY_H

#include <stdint.h>
#include "classic.h"
#include "bjplan.h"

typedef struct {
	uint8_t pick;          // hold the pick button
	int8_t dir;            // hold the pad: -1 none, 0 up, 1 right, 2 down, 3 left
} sh_auto_out_t;

typedef struct {
	uint8_t phase, wait;
	int16_t k;             // Classic / Great Wall: the next pair of the deal
	int16_t x1, y1;        // a pair's second tile, chosen with the first
	uint8_t face1;         // Great Wall: the first tile's face
	int8_t plan;           // Beijing: 0 to plan, 1 planning, 2 playing, 3 playing unplanned
	uint8_t nmoves, at;
	uint8_t held;          // frames the button has been held on a push
	uint8_t start_col, start_row;
	sh_bjmove_t move[SH_BJPLAN_MAX];
	sh_bjmove_t cur;
} sh_auto_t;

// Positions Beijing's planner searches a frame, and in all before it plays
// on without a plan.
#ifndef SH_AUTO_PLAN_QUOTA
#define SH_AUTO_PLAN_QUOTA 60
#endif
#define SH_AUTO_PLAN_BUDGET 200000ul

void sh_auto_reset(sh_auto_t *a);

// The frame's play, before the frame runs (the board as the last frame
// left it): the hand's slides started here, the buttons into `o`.
void sh_auto_board(sh_auto_t *a, sh_classic_t *g, sh_auto_out_t *o);

#endif
