// Shanghai: Triple Threat for the Casio Loopy
// Copyright (C) 2026 Derek Quenneville
// SPDX-License-Identifier: GPL-2.0-or-later
//
// The Great Wall mode task (Greatwall 0x06041CA4, registration
// sub_06041AD0) as a second rule set over the Classic game record
// (sh_classic_t): the same states, HUD hooks, boxes and events, on a
// one-layer brick wall of 8 rows whose tiles fall and slide when the
// tiles under them go.
// Single player. Nothing here draws; the platform composes the wall
// from the cells and the tile records.
//

#ifndef SH_GREATWALL_H
#define SH_GREATWALL_H

#include "classic.h"

// The cell grid (work +0x5B): 9 rows (8 is the hidden floor of walls) of
// 35 cells (0..31 playable, the rest padding) with 3 padding cells before
// the first row, so a tile's neighbour lookups at c - 3 .. c + 3 stay
// inside the array as they do in the original. A tile occupies two cells
// and is recorded in the left one; the right one stays empty.
#define GW_ROWS 9
#define GW_COLS 32
#define GW_STRIDE 35
#define GW_PAD 3
#define GW_CELL(row, col) (GW_PAD + (row) * GW_STRIDE + (col))
#define GW_CELLS (GW_PAD + GW_ROWS * GW_STRIDE + GW_PAD)
#define GW_ROW(c) (((c) - GW_PAD) / GW_STRIDE)
#define GW_COL(c) (((c) - GW_PAD) % GW_STRIDE)
#define GW_WALL 0x93           // the fixed wall tiles' face (record 147, the back)
#define GW_LAYOUT_WORDS 8      // one u32 bit stream per row

// Cell states beyond Classic's (bits 3..5): falling 0x28, sliding left
// 0x30, sliding right 0x38, each with the sub-step in bits 0..1 (four a
// cell; the move happens when it would reach 4).
#define GW_ST_FALL 0x28
#define GW_ST_SLIDE_L 0x30
#define GW_ST_SLIDE_R 0x38

// GameMain's origins for mode 1: the stage game (0x28, 0x2B), the free
// mode (0x28, 0x2F) (0x06032C3E / 0x06032C8E).
void sh_greatwall_start(sh_classic_t *g, const uint32_t layout[GW_LAYOUT_WORDS],
                        sh_rng_t *rng, unsigned shuffle_option, int free_mode);
// sub_06042FC4 at the registration: the deal (Classic's reverse removal
// with gravity run to rest after every pair), then the build-up from the
// floor up, one tile a frame.
void sh_greatwall_register(sh_classic_t *g);
void sh_greatwall_go(sh_classic_t *g);
void sh_greatwall_board_result(sh_classic_t *g, int result);
void sh_greatwall_frame(sh_classic_t *g, const sh_cursor_in_t *in, uint32_t game_frame);
void sh_greatwall_debug_clear(sh_classic_t *g);

// The free-mode menu's restarts, 0x06044B80 (the same deal, sub_06043294)
// and 0x06044B18 (a new deal, sub_06042FC4): the deal and state 0; the
// shared part (the tint, the cursor, the flags) is sh_free_state's.
void sh_greatwall_restart(sh_classic_t *g, int same);
static inline void sh_greatwall_faces(sh_classic_t *g, const sh_face_info_t *faces) { g->faces = faces; }
// sub_060434FC on the board as it rests (the free mode's menu closing):
// 0 no free tile, 1 no pair among the free tiles, -1 moves remain (or
// something still falls or dies).
int sh_greatwall_status(sh_classic_t *g);
// sub_060432B6's test for one cell.
int sh_greatwall_is_free(const sh_classic_t *g, unsigned c);
void sh_greatwall_debug_stuck(sh_classic_t *g);

// A tile in the middle of a fall (state 0x28 with a sub-step), which the
// drawer paints one step later in its order.
static inline int gw_falling_moving(uint8_t state)
{
	return (state & 0x38) == GW_ST_FALL && (state & 0x3F) != GW_ST_FALL;
}

#endif
