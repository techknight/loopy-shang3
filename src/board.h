// Shanghai: Triple Threat for the Casio Loopy
// Copyright (C) 2026 Derek Quenneville
// SPDX-License-Identifier: GPL-2.0-or-later
//
// The Classic board: the original's cell grid, face grid and tile records,
// its deal and its rules. Layout and indexing are
// the original's own so the extracted tables and the verification dumps
// drop in without translation.
//

#ifndef SH_BOARD_H
#define SH_BOARD_H

#include <stdint.h>
#include "rng.h"

// The layout bit grid: 5 layers x 15 rows x 32 columns of
// half-cells, 8 x 10 px each; a tile is 2 x 2 cells.
#define SH_LAYERS 5
#define SH_LAYOUT_ROWS 15
#define SH_LAYOUT_COLS 32
#define SH_LAYOUT_WORDS (SH_LAYERS * SH_LAYOUT_ROWS)

// The guarded cell grid: 34 cells x 17 rows x 5 layers plus one guard row,
// index = layer*0x242 + row*0x22 + col, origin cell 36 (row 1, col 2).
#define SH_GRID_COLS 0x22
#define SH_GRID_LAYER 0x242
#define SH_GRID_CELLS 0xB6C
#define SH_GRID_ORIGIN 36
#define SH_CELL(layer, row, col) \
	(SH_GRID_ORIGIN + (layer) * SH_GRID_LAYER + (row) * SH_GRID_COLS + (col))

#define SH_TILES 144
// Records for faces 1..147: the tiles, Qingdao's two goals and the wall.
// The Beijing and Great Wall build-ups write the wall's (face 147) as any
// tile's; the original has the room past its 144 records (Beijing's end at
// +0xD58, its snapshots begin at +0xD88: three more).
#define SH_TILE_RECS 147
#define SH_KINDS 36

// Cell state bits (cell +0).
#define SH_ST_SEL_P1 0x80
#define SH_ST_SEL_P2 0xC0
#define SH_ST_SEL 0x80        // bit 7: selected by someone
#define SH_ST_HINT 0x40
#define SH_ST_HINT_UNDER 0x04
#define SH_ST_DYING 0x08

typedef struct {
	uint8_t state;
	uint8_t face;     // 1..144, 0 = empty (a sequential id during the deal)
	uint8_t pstate;   // previous state / face, for the drawer's dying animation
	uint8_t pface;
} sh_cell_t;

// Tile record (+0x3DF8, 12 bytes per face-1).
typedef struct {
	int16_t death;    // +0: the death count 0..11, then the removal sequence's counter (-1 = removed)
	int16_t seq_index;   // +2: the sequence's entry while playing
	uint8_t playing;  // the port: the special tile's sequence is running (death is its counter)
	uint8_t unused[3];
	int16_t cell;     // cell index, -1 = off board
	uint8_t vis;      // visibility bits (0x10 top, 0x08/0x04 right edge halves, 0x02/0x01 bottom edge halves)
	uint8_t points;   // 1 or 3 once matched
} sh_tile_t;

// A player's view of the board (the 12-byte player block, +9).
typedef struct {
	uint8_t index;        // 0 or 1
	uint8_t selected;     // selected face, 0 = none
	uint8_t selected_last; // the face the last completed pair started with (for the match's records)
} sh_player_t;

typedef struct {
	sh_cell_t cell[SH_GRID_CELLS];   // +0x5B
	uint8_t facegrid[SH_GRID_CELLS]; // +0x2E0B: the dealt board (survives a restart)
	sh_tile_t tile[SH_TILE_RECS];    // +0x3DF8 (indexed by face - 1)
	uint16_t freelist[SH_TILES + 1]; // +0x9918, terminated by 0xFFFF
	uint8_t facelist[SH_TILES];      // +0x9A38
	uint16_t pairs[SH_TILES];        // the removal order, +0x44B8 during the deal
	uint8_t left;                    // +0x5A: tiles on the board
	uint8_t ntiles;                  // the layout's tile count (144)
	int16_t origin_x, origin_y;      // +0x4C/+0x4E
	sh_player_t player[2];
} sh_board_t;

// Deal a stage's layout with the given RNG (the original's sub_0604026C:
// reverse removal, then the face list of sub_060396F0). `shuffle_option`
// is the setting 0x060A0D95 (pair swaps = 25 * option).
void sh_board_deal(sh_board_t *b, const uint32_t layout[SH_LAYOUT_WORDS],
                   sh_rng_t *rng, unsigned shuffle_option);

// Place every dealt face on the board at once (what the build-up state
// reaches after its one-tile-per-frame walk).
void sh_board_place_all(sh_board_t *b);

// sub_060396F0(buf, N) on its own, for the other modes' deals.
void sh_board_facelist(uint8_t *list, unsigned n, sh_rng_t *rng, unsigned option);

// The generation-time / no-move free test (sub_06040480): fills the free
// list, returns its length.
unsigned sh_board_free_list(sh_board_t *b);

// The play-time free test for the tile whose top-left cell is `cell`
// (sub_06040D5C's arms: a dying tile does not block a side).
int sh_board_is_free(const sh_board_t *b, unsigned cell);

// The hit test (sub_06040D5C 0x06040E60..): cursor pixel position ->
// the top-left cell of the tile under it, or -1.
int sh_board_hit(const sh_board_t *b, int x, int y);

// One pick by a player at a cell.
typedef enum {
	SH_PICK_NONE,       // no tile there
	SH_PICK_REJECT,     // not free, already selected, or dying: the mismatch message
	SH_PICK_SELECT,     // first selection made
	SH_PICK_MATCH,      // a pair completed: both cells now dying
	SH_PICK_MISMATCH    // kinds differ: the first selection stays
} sh_pick_t;
sh_pick_t sh_board_pick(sh_board_t *b, sh_player_t *p, int cell);
void sh_board_cancel(sh_board_t *b, sh_player_t *p);

// Finish the removal of every dying tile at once (the drawer's 12-frame
// animation ended): clears the cells, marks the records, updates `left`.
void sh_board_remove_dying(sh_board_t *b);

// sub_0603FF8C: recompute every tile's visibility bits (record +10), or
// only those a change at cell `c` can have touched.
void sh_board_visibility(sh_board_t *b);
void sh_board_visibility_near(sh_board_t *b, unsigned c);

// sub_06040786: 0 = cleared, -1 = playable, 1 = no moves.
int sh_board_status(sh_board_t *b);

// Hints. sub_060408A0: every free tile of a kind
// with two or more free tiles gets state 0x40 (0x44 when the kind matches
// a player's selection; a selected tile keeps its own bits plus 0x04).
// sub_060409BC: 0x40/0x44 -> 0, 0x84 -> 0x80, 0xC4 -> 0xC0.
void sh_board_hint_light(sh_board_t *b);
void sh_board_hint_clear(sh_board_t *b);

// The undo snapshot: per face its cell, or -1
// when absent or dying; the scores travel with it in the core.
typedef struct {
	int16_t cell[SH_TILES];
	int32_t score, score2, top;
} sh_snapshot_t;
void sh_board_snapshot(const sh_board_t *b, sh_snapshot_t *s);
// sub_06040AF4's board part: every snapped tile back in place with state
// 0 (nothing is cleared), records +8 / +11, `left` recounted, both
// selections dropped. Returns the tile count.
unsigned sh_board_restore(sh_board_t *b, const sh_snapshot_t *s);

static inline unsigned sh_kind(unsigned face)
{
	return (face - 1u) >> 2;
}

#endif
