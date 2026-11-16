// Shanghai: Triple Threat for the Casio Loopy
// Copyright (C) 2026 Derek Quenneville
// SPDX-License-Identifier: GPL-2.0-or-later
//
// The autopilot's board play (autoplay.h).

#include <string.h>

#include "autoplay.h"
#include "board.h"
#include "cursor.h"
#include "greatwall.h"
#include "beijing.h"

// The hand's slide to a tile: frames, and the frames after it before the
// press (the mode reads the place the cursor wrote the frame before); the
// frames after a click; the frames a push holds the button before the pad
// (the slide starts from the tenth held frame).
#define SLIDE 14
#define SETTLE 3
#define AFTER 6
#define PUSH_HOLD 12

void sh_auto_reset(sh_auto_t *a)
{
	memset(a, 0, sizeof *a);
}

static void SlideTo(sh_classic_t *g, sh_auto_t *a, int x, int y)
{
	sh_cursor_t *c = &g->cursor;
	int16_t keep = c->duration;

	// the slide takes its length now; the game's own slides keep theirs
	sh_cursor_duration(c, SLIDE);
	sh_cursor_slide_to(c, x, y);
	sh_cursor_duration(c, keep);
	a->wait = SLIDE + SETTLE;
}

// --- Classic ----------------------------------------------------------------------

// A point the pick's hit test (sh_board_hit) gives the tile at cell c:
// its area is (x0 - 8 .. x0 + 7, y0 - 12 .. y0 + 7) about the cell's
// point, less what the tiles of the layers above cover -- the middle
// first, then around it.
static void ClassicPoint(const sh_classic_t *g, unsigned c, int *x, int *y)
{
	static const int8_t dx[5] = { 0, -4, 4, -7, 6 }, dy[5] = { -2, -6, 2, -10, 6 };
	unsigned i = c - SH_GRID_ORIGIN;
	int l = (int) (i / SH_GRID_LAYER), row = (int) ((i % SH_GRID_LAYER) / SH_GRID_COLS);
	int col = (int) (i % SH_GRID_COLS);
	int x0 = g->board.origin_x + col * 8 - l * 4, y0 = g->board.origin_y + row * 10 - l * 4;
	int p, q;

	for (q = 0; q < 5; ++q)
		for (p = 0; p < 5; ++p)
			if (sh_board_hit(&g->board, x0 + dx[p], y0 + dy[q]) == (int) c) {
				*x = x0 + dx[p];
				*y = y0 + dy[q];
				return;
			}
	*x = x0;
	*y = y0 - 2;
}

// The next pair of the deal still on the board: its points.
static int ClassicTarget(sh_classic_t *g, sh_auto_t *a, int *x0, int *y0, int *x1, int *y1)
{
	const sh_board_t *b = &g->board;

	if (g->animating)
		return 0;
	while (a->k + 1 < b->ntiles) {
		unsigned p = b->pairs[a->k], q = b->pairs[a->k + 1];

		if (b->cell[p].face && b->cell[q].face) {
			ClassicPoint(g, p, x0, y0);
			ClassicPoint(g, q, x1, y1);
			return 1;
		}
		a->k += 2;
	}
	return 0;
}

// --- Great Wall --------------------------------------------------------------------

static int GwCellOf(const sh_classic_t *g, uint8_t face)
{
	unsigned c;

	for (c = 0; c < GW_CELLS; ++c)
		if (g->board.cell[c].face == face)
			return (int) c;
	return -1;
}

// Over the left half of the tile recorded at cell c (its hit test:
// (x - originX + 8) / 8, (y - originY + 12) / 20).
static void GwPoint(const sh_classic_t *g, int c, int *x, int *y)
{
	*x = g->board.origin_x + GW_COL(c) * 8 - 4;
	*y = g->board.origin_y + GW_ROW(c) * 20 - 2;
}

// The wall at rest: nothing falling, sliding or dying.
static int GwRest(const sh_classic_t *g)
{
	unsigned c;

	if (g->animating || g->gw_pending || g->gw_moving || g->gw_falling)
		return 0;
	for (c = 0; c < GW_CELLS; ++c)
		if (g->board.cell[c].face && (g->board.cell[c].state & 0x38))
			return 0;
	return 1;
}

// The deal's pairs in its order, the first whose two tiles play finds
// free (play's gravity runs a frame at a time and can settle the wall
// otherwise than the deal's ran it, so the next pair is not always free);
// failing every one, any two free tiles of a kind.
static int GwTarget(sh_classic_t *g, sh_auto_t *a, int *x0, int *y0, int *x1, int *y1)
{
	const sh_board_t *b = &g->board;
	int k, p = -1, q = -1;

	if (!GwRest(g))
		return 0;
	while (a->k + 1 < b->ntiles && GwCellOf(g, b->facelist[a->k]) < 0 && GwCellOf(g, b->facelist[a->k + 1]) < 0)
		a->k += 2;
	for (k = a->k; k + 1 < b->ntiles; k += 2) {
		p = GwCellOf(g, b->facelist[k]);
		q = GwCellOf(g, b->facelist[k + 1]);
		if (p >= 0 && q >= 0 && sh_greatwall_is_free(g, (unsigned) p) && sh_greatwall_is_free(g, (unsigned) q))
			break;
	}
	if (k + 1 >= b->ntiles) {
		unsigned c, e;

		p = q = -1;
		for (c = 0; c < GW_CELLS && q < 0; ++c) {
			uint8_t f = b->cell[c].face;

			if (!f || f == GW_WALL || !sh_greatwall_is_free(g, c))
				continue;
			for (e = c + 1; e < GW_CELLS; ++e) {
				uint8_t h = b->cell[e].face;

				if (h && h != GW_WALL && sh_kind(h) == sh_kind(f) && sh_greatwall_is_free(g, e)) {
					p = (int) c;
					q = (int) e;
					break;
				}
			}
		}
		if (q < 0)
			return 0;
	}
	a->face1 = b->cell[p].face;
	GwPoint(g, p, x0, y0);
	GwPoint(g, q, x1, y1);
	return 1;
}

// Classic and Great Wall: slide to the first, click, slide to the second
// (unless the first did not take), click.
static void Pairs(sh_auto_t *a, sh_classic_t *g, sh_auto_out_t *o)
{
	sh_input_t *ci = &g->cursor.in;
	int x0, y0, x1, y1;

	if (ci->picking)
		return;
	switch (a->phase) {
	case 0:
		if (!(g->mode == 1 ? GwTarget(g, a, &x0, &y0, &x1, &y1) : ClassicTarget(g, a, &x0, &y0, &x1, &y1)))
			return;
		a->x1 = (int16_t) x1;
		a->y1 = (int16_t) y1;
		SlideTo(g, a, x0, y0);
		a->phase = 1;
		return;
	case 2:
		if (!g->board.player[0].selected) {
			a->phase = 0;
			return;
		}
		SlideTo(g, a, a->x1, a->y1);
		a->phase = 3;
		return;
	default:
		o->pick = 1;                   // the hand arrived: the click
		a->phase = (uint8_t) (a->phase == 1 ? 2 : 0);
		a->wait = AFTER;
		return;
	}
}

// --- Beijing -----------------------------------------------------------------------

static void BjPoint(const sh_classic_t *g, int c, int *x, int *y)
{
	*x = g->board.origin_x + BJ_COL(c) * 16;
	*y = g->board.origin_y + BJ_ROW(c) * 20;
}

// The board at rest: no slide, nothing dying or marked, no removal due.
static int BjRest(const sh_classic_t *g)
{
	unsigned c;

	if (g->animating || g->gw_pending || g->bj.dir || g->bj.phase || g->bj.req || g->cursor.in.picking)
		return 0;
	for (c = 0; c < BJ_GRID; ++c)
		if (g->board.cell[c].face && g->board.cell[c].face != BJ_WALL && (g->board.cell[c].state & 0x38))
			return 0;
	return 1;
}

// The cells the block has moved since the pick.
static int Pushed(const sh_classic_t *g, const sh_auto_t *a)
{
	int dc = (int) g->bj.col - a->start_col, dr = (int) g->bj.row - a->start_row;

	return (dc < 0 ? -dc : dc) + (dr < 0 ? -dr : dr);
}

static void Beijing(sh_auto_t *a, sh_classic_t *g, sh_auto_out_t *o)
{
	int x, y;

	switch (a->phase) {
	case 0:
		// the next move: from the plan, or planned anew
		if (!BjRest(g))
			return;
		if (a->plan == 2 && (a->at >= a->nmoves || !sh_bjplan_expect(g, a->at)))
			a->plan = 0;                 // done, or the board parted from the plan
		if (a->plan == 0) {
			sh_bjplan_begin(g, a->move, SH_AUTO_PLAN_BUDGET);
			a->plan = 1;
			a->at = 0;
		}
		if (a->plan == 1) {
			int n = sh_bjplan_run(SH_AUTO_PLAN_QUOTA);

			if (n == -2)
				return;
			if (n >= 0) {
				a->nmoves = (uint8_t) n;
				a->plan = 2;
			} else {
				a->plan = 3;
			}
		}
		if (a->plan == 2) {
			if (a->at >= a->nmoves)
				return;
			a->cur = a->move[a->at];
		} else if (!sh_bjplan_first(g, &a->cur)) {
			return;                      // no move at all: the game's own end follows
		}
		BjPoint(g, a->cur.cell, &x, &y);
		SlideTo(g, a, x, y);
		a->held = 0;
		a->phase = a->cur.dir < 0 ? 10 : 20;
		return;

	// a pair: click the first (selected on the release), then the second
	case 10:
		o->pick = 1;
		a->wait = AFTER;
		a->phase = 11;
		return;
	case 11:
		if (g->cursor.in.picking)
			return;
		if (!g->bj.sel) {
			a->phase = 30;               // not selected: back to the plan's test
			return;
		}
		BjPoint(g, a->cur.other, &x, &y);
		SlideTo(g, a, x, y);
		a->phase = 12;
		return;
	case 12:
		o->pick = 1;
		a->wait = AFTER;
		a->phase = 30;
		return;

	// a push: the button held on the tile, then the pad
	case 20:
		o->pick = 1;
		if (++a->held == 2) {
			if (g->bj.picked != a->cur.cell) {
				o->pick = 0;
				a->phase = 30;           // not picked
				return;
			}
			a->start_col = g->bj.col;
			a->start_row = g->bj.row;
		}
		if (a->held >= PUSH_HOLD)
			a->phase = 21;
		return;
	case 21:
		o->pick = 1;
		if (Pushed(g, a) >= a->cur.dist)
			a->phase = 22;
		else
			o->dir = a->cur.dir;
		return;
	case 22:
		// the pad let go: the crossing under way ends by itself; then
		// the block's place is checked (back a cell if it overran)
		o->pick = 1;
		if (g->bj.req)
			return;
		if (Pushed(g, a) > a->cur.dist) {
			o->dir = (int8_t) ((a->cur.dir + 2) & 3);
			return;
		}
		if (!g->bj.dir) {
			a->phase = 30;               // the push never began
			return;
		}
		a->phase = 23;
		return;
	case 23:
		a->wait = AFTER;                 // the release: the collision
		a->phase = 30;
		return;

	// the move done (or not): once the board rests, the next
	default:
		if (!BjRest(g))
			return;
		if (a->plan == 2)
			++a->at;
		else
			a->plan = 0;                 // unplanned: plan again from here
		a->phase = 0;
		return;
	}
}

void sh_auto_board(sh_auto_t *a, sh_classic_t *g, sh_auto_out_t *o)
{
	const sh_input_t *ci = &g->cursor.in;

	// a push holds its button through everything until its release
	o->pick = (uint8_t) (g->mode == 2 && a->phase >= 21 && a->phase <= 22);
	o->dir = -1;
	if (g->state != SH_CL_PLAY)
		return;
	if (a->wait) {
		--a->wait;
		return;
	}
	if (!o->pick && (ci->sliding || !ci->enabled || !ci->active))
		return;
	if (g->mode == 2)
		Beijing(a, g, o);
	else
		Pairs(a, g, o);
}
