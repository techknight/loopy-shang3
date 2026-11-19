// Shanghai: Triple Threat for the Casio Loopy
// Copyright (C) 2026 Derek Quenneville
// SPDX-License-Identifier: GPL-2.0-or-later
//
// The Beijing mode task (Beijing 0x06044E68, registration sub_06044C88)
// as a third rule set over the Classic game record (sh_classic_t): the
// same states, HUD hooks, boxes and events, on a single layer of 8 x 16
// whole tiles that slide as blocks and match by collision. Single player.
// Nothing here
// draws; the platform composes the board from the cells, the sub-steps
// and the tile records.
//

#ifndef SH_BEIJING_H
#define SH_BEIJING_H

#include "classic.h"

// The cell grid (work +0x5B): 10 rows of 17 cells, the playable 8 x 16
// inside a border whose cells keep face 0 and the drawer's face copy
// 0x93 (a wall for the walks, an empty cell for the free test). A cell
// index here is the full grid's (row * 17 + col); the original's
// interior index (from +0xB5) is that less 18.
#define BJ_ROWS 8
#define BJ_COLS 16
#define BJ_STRIDE 17
#define BJ_GRID (10 * BJ_STRIDE)
#define BJ_ORIGIN 18
#define BJ_CELL(row, col) (BJ_ORIGIN + (row) * BJ_STRIDE + (col))
#define BJ_ROW(c) ((int) ((c) / BJ_STRIDE) - 1)
#define BJ_COL(c) ((int) ((c) % BJ_STRIDE) - 1)
#define BJ_WALL 0x93
#define BJ_LAYOUT_BYTES 128    // 8 rows x 16: 0 empty, 1 tile, 0xFF wall

// Cell states beyond Classic's: bits 3..5 0x20 sliding up, 0x38 right,
// 0x28 down, 0x30 left (the direction table 0x06068DB0's order), 0x10 a
// tile marked for removal by a collision chain, 0x08 dying; bits 7..6
// the selection (0x80 the player's, 0x40 hint-lit), bit 2 the hint
// under a selection. An empty cell with the selection bits is reserved
// by a slide. The sub-step of a sliding tile (0..11 twelfths of a cell,
// forward) lives beside the cell (sh_classic_t.bj_sub).
#define BJ_ST_UP 0x20
#define BJ_ST_RIGHT 0x38
#define BJ_ST_DOWN 0x28
#define BJ_ST_LEFT 0x30
#define BJ_ST_MARK 0x10

// GameMain's origin for mode 2: (0x23, 0x2C) (bizhawk/bj_probe.lua).
void sh_beijing_start(sh_classic_t *g, const uint8_t layout[BJ_LAYOUT_BYTES],
                      sh_rng_t *rng, unsigned shuffle_option, int free_mode);
// sub_06046724 at the registration: the deal (no reverse removal), then
// the spiral build-up one tile a frame and the pre-adjacent removals.
void sh_beijing_register(sh_classic_t *g);
void sh_beijing_go(sh_classic_t *g);
void sh_beijing_board_result(sh_classic_t *g, int result);
void sh_beijing_frame(sh_classic_t *g, const sh_cursor_in_t *in, uint32_t game_frame);
void sh_beijing_debug_clear(sh_classic_t *g);

// The free-mode menu's restarts, 0x0604A1FC (the same deal, sub_060468D2)
// and 0x0604A170 (a new deal, sub_06046724), with the plain frame and the
// scores reset; the scatter's snapshot (sub_060481C8) and its end
// (0x0604A0xx): the auto-removal scan from the top -- 1 when a chain was
// removed and the removal state runs, 0 when play resumes at once (the
// snapshot dropped).
void sh_beijing_restart(sh_classic_t *g, int same);
void sh_beijing_snapshot(sh_classic_t *g);
int sh_beijing_scatter_end(sh_classic_t *g);
void sh_beijing_debug_stuck(sh_classic_t *g);
static inline void sh_beijing_faces(sh_classic_t *g, const sh_face_info_t *faces) { g->faces = faces; }
// sub_060471E0's tests on the board as it rests (the free mode's menu
// closing): -2 a slide match, -1 a direct pair, 0 empty, 1 no move, -3
// something still slides or dies.
int sh_beijing_status(sh_classic_t *g);
// sub_06048E8E for one cell: the directions it can slide in, bit 1 << dir.
unsigned sh_beijing_slidable(const sh_classic_t *g, int c);

// The direction table 0x06068DB0: {cell step, dx, dy, state bits} for
// up, right, down, left (the player block's codes 1..4 less one).
typedef struct { int8_t step, dx, dy; uint8_t bits; } sh_bj_dir_t;
extern const sh_bj_dir_t sh_bj_dir[4];

// A tile's draw offset in pixels from its cell for its sub-step: 16/12
// of a cell sideways, 20/12 up or down (the drawer 0x06046260..).
static inline void sh_beijing_offset(uint8_t state, unsigned sub, int *dx, int *dy)
{
	*dx = 0;
	*dy = 0;
	switch (state & 0x38) {
	case BJ_ST_UP: *dy = -(int) (sub * 20 / 12); break;
	case BJ_ST_DOWN: *dy = (int) (sub * 20 / 12); break;
	case BJ_ST_LEFT: *dx = -(int) (sub * 16 / 12); break;
	case BJ_ST_RIGHT: *dx = (int) (sub * 16 / 12); break;
	default: break;
	}
}

#endif
