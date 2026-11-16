// Shanghai: Triple Threat for the Casio Loopy
// Copyright (C) 2026 Derek Quenneville
// SPDX-License-Identifier: GPL-2.0-or-later
//
// A plan that clears a Beijing board, for the autopilot (AUTOPILOT=1) and
// the host's tests: Beijing's rules (src/beijing.c, docs in the notes'
// beijing.md) over a compact grid of kinds, searched depth first. Two
// moves: a pair of free tiles of one kind (a left or right neighbour cell
// open, the border counting as open), and a push -- a tile and the tiles
// ahead of it to the first empty cell slid a number of cells, gathering
// the tiles they meet, then released: every pushed tile touching its kind
// takes that group away; a push that meets nothing returns, so only pushes
// that end in a match are moves. After either, a tile left the last of its
// kind goes too.

#ifndef SH_BJPLAN_H
#define SH_BJPLAN_H

#include <stdint.h>
#include "classic.h"

typedef struct {
	uint8_t cell;          // the tile picked (a full-grid cell, BJ_CELL)
	uint8_t other;         // a pair: the second tile's cell; a push: 0
	int8_t dir;            // a pair -1; a push 0 up, 1 right, 2 down, 3 left
	uint8_t dist;          // a push: the cells it moves
} sh_bjmove_t;

#define SH_BJPLAN_MAX 80

// The board as play has it (resting tiles; none dying or sliding): the
// moves that clear it into `moves`, their count; -1 when the search spent
// `budget` positions without finding one.
int sh_bjplan(const sh_classic_t *g, sh_bjmove_t moves[SH_BJPLAN_MAX], unsigned long budget);

// The same spread over frames: begin, then run with a quota of positions
// a frame: the moves' count once planned, -1 failed, -2 still searching.
void sh_bjplan_begin(const sh_classic_t *g, sh_bjmove_t moves[SH_BJPLAN_MAX], unsigned long budget);
int sh_bjplan_run(unsigned quota);

// The positions the last search visited.
unsigned long sh_bjplan_visited(void);

// After a plan: 1 when the board's resting tiles are the ones the plan
// expects after its first `done` moves (0 = the board it started from).
int sh_bjplan_expect(const sh_classic_t *g, int done);

// The best move the search would try first on this board (none: 0), for
// play to go on when no plan was found.
int sh_bjplan_first(const sh_classic_t *g, sh_bjmove_t *m);

#endif
