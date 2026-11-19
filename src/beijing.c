// Shanghai: Triple Threat for the Casio Loopy
// Copyright (C) 2026 Derek Quenneville
// SPDX-License-Identifier: GPL-2.0-or-later
//
// Beijing (mode 2): the task 0x06044E68 / sub_06044C88 over the Classic
// record. The states, the HUD hooks, the boxes and
// the events are Classic's (src/greatwall.c is the model); the whole-tile
// grid, its deal, the spiral build-up, the block slides, the collision
// chains and the hint table are here.

#include <string.h>
#include "beijing.h"

#define WALL BJ_WALL
#define CELL BJ_CELL
#define SEL 0x80               // the player's selection bits (P1)
#define OTHER 0xC0             // the other player's (never present: single player)

const sh_bj_dir_t sh_bj_dir[4] = {
	{ -BJ_STRIDE, 0, -1, BJ_ST_UP },
	{ 1, 1, 0, BJ_ST_RIGHT },
	{ BJ_STRIDE, 0, 1, BJ_ST_DOWN },
	{ -1, -1, 0, BJ_ST_LEFT },
};

static void Event(sh_classic_t *g, int type, int arg, int cell)
{
	if (g->nevents < SH_EVENTS_MAX) {
		sh_event_t *e = &g->events[g->nevents++];

		e->type = (uint8_t) type;
		e->arg = (uint8_t) arg;
		e->cell = (int16_t) cell;
		e->a = e->b = 0;
	}
}

static void ScoreFx(sh_classic_t *g, unsigned tens, unsigned a, unsigned b, int cell)
{
	if (g->nevents < SH_EVENTS_MAX) {
		sh_event_t *e = &g->events[g->nevents++];

		e->type = SH_EV_SCOREFX10;
		e->arg = (uint8_t) tens;
		e->cell = (int16_t) cell;
		e->a = (uint8_t) a;
		e->b = (uint8_t) b;
	}
}

static unsigned Draw(sh_rng_t *rng, unsigned n)
{
	return (sh_rng_next(rng) * n) >> 16;
}

// sub_0603E924(x, y, dir & 1) and SFX 0x3C: the Hit mark where a block
// meets a wall.
static void HitMark(sh_classic_t *g, int x, int y, int flag)
{
	if (g->nevents < SH_EVENTS_MAX) {
		sh_event_t *e = &g->events[g->nevents++];

		e->type = SH_EV_HITMARK;
		e->arg = (uint8_t) flag;
		e->cell = (int16_t) x;
		e->a = (uint8_t) y;
		e->b = 0;
	}
	Event(g, SH_EV_SE, 0x3C, -1);
}

// The record's home cell (+10 / +11 = column, row), the ScoreEffect's
// multipliers (+13 / +14), kept in the record's spare bytes.
#define HOME(t) ((t)->unused[0])
#define MULT_A(t) ((t)->unused[1])
#define MULT_B(t) ((t)->unused[2])

static int IsWall(const sh_classic_t *g, int c)
{
	return g->board.cell[c].pface == WALL;
}

static int Kind(unsigned face)      // (face - 1) >> 2 as the original computes it: -1 for an empty cell, 36 for a wall
{
	return ((int) face - 1) >> 2;
}

static void RecordReset(sh_tile_t *t)
{
	t->death = 0;
	t->playing = 0;
	t->points = 0;
	MULT_A(t) = 0;
	MULT_B(t) = 0;
}

// --- the grid -----------------------------------------------------------------------

// sub_06046674: every cell cleared with the face copy 0x93 (a wall to
// the walks), the playable 8 x 16 copies cleared.
static void ClearCells(sh_classic_t *g)
{
	unsigned i, row, col;

	for (i = 0; i < BJ_GRID; ++i) {
		sh_cell_t *k = &g->board.cell[i];

		k->state = 0;
		k->face = 0;
		k->pstate = 0;
		k->pface = WALL;
		g->bj_sub[i] = 0;
	}
	for (row = 0; row < BJ_ROWS; ++row)
		for (col = 0; col < BJ_COLS; ++col)
			g->board.cell[CELL(row, col)].pface = 0;
}

// sub_060466E0: the records off the board, the hint table cleared.
static void ResetRecords(sh_classic_t *g)
{
	unsigned i;

	for (i = 0; i < SH_TILES; ++i) {
		sh_tile_t *t = &g->board.tile[i];

		t->cell = -1;
		HOME(t) = 0;
		RecordReset(t);
	}
	memset(g->bj_hint, 0, sizeof g->bj_hint);
}

static void ScanReset(sh_classic_t *g)
{
	g->build_col = 0;
	g->build_row = 0;
	g->build_layer = 0;
	g->gw_build_count = 0;
	g->board.left = 0;
}

// sub_06046836: the stage's 8 x 16 bytes: 0 empty, 1 a tile (its id
// counts from 1), 0xFF a wall. Returns the tile count.
static unsigned Layout(sh_classic_t *g, const uint8_t *layout)
{
	unsigned n = 0, row, col;

	for (row = 0; row < BJ_ROWS; ++row)
		for (col = 0; col < BJ_COLS; ++col) {
			uint8_t v = layout[row * BJ_COLS + col];

			g->board.cell[CELL(row, col)].face = (uint8_t) (v == 0 ? 0 : v == 1 ? ++n : WALL);
		}
	return n;
}

// sub_06046724: the deal. No reverse removal: the face list of
// sub_060396F0 for the layout's n tiles, then 30 * option + 75 single
// swaps over it, then the faces written to the face grid in the grid's
// order (walls stay walls).
static void Deal(sh_classic_t *g)
{
	sh_board_t *b = &g->board;
	unsigned n, i, next = 0;

	ClearCells(g);
	ResetRecords(g);
	ScanReset(g);
	n = Layout(g, (const uint8_t *) (const void *) g->layout);
	sh_board_facelist(b->facelist, n, g->rng, g->shuffle_option);
	for (i = 0; i < 30u * g->shuffle_option + 75u; ++i) {
		unsigned a = Draw(g->rng, n), c = Draw(g->rng, n - 1);
		uint8_t t;

		if (a == c)
			++c;
		t = b->facelist[a];
		b->facelist[a] = b->facelist[c];
		b->facelist[c] = t;
	}
	for (i = 0; i < BJ_GRID; ++i) {
		uint8_t f = b->cell[i].face;

		b->facegrid[i] = 0;
		if (f)
			b->facegrid[i] = f == WALL ? WALL : b->facelist[next++];
		b->cell[i].state = 0;
		b->cell[i].face = 0;
		g->bj_sub[i] = 0;
	}
	b->ntiles = (uint8_t) n;
}

// sub_060468D2: the cells and records cleared, the face grid kept (the
// same deal again).
static void SameDeal(sh_classic_t *g)
{
	ClearCells(g);
	ResetRecords(g);
	ScanReset(g);
}

// --- the build-up (sub_060469B4) and the clear (sub_06046B18) --------------------

// One face-grid tile a call along a clockwise spiral from (0, 0): leg
// 0 runs right along a row, 1 down a column, 2 left, 3 up, each leg
// shorter by the ring number (leg / 4); walls too. SFX 0x2D on the
// first placement and every fourth after. Returns the face placed, 0
// when the spiral is done (leg 15).
static unsigned BuildOne(sh_classic_t *g)
{
	sh_board_t *b = &g->board;
	int col = g->build_col, row = g->build_row, leg = g->build_layer;
	unsigned f = 0;

	while (f == 0 && leg < 15) {
		unsigned c = (unsigned) CELL(row, col);
		int ring = leg >> 2;

		f = b->facegrid[c];
		if (f) {
			sh_tile_t *t = &b->tile[f - 1];

			b->cell[c].state = 0;
			b->cell[c].face = (uint8_t) f;
			g->bj_sub[c] = 0;
			t->cell = (int16_t) c;
			HOME(t) = (uint8_t) c;
			RecordReset(t);
			if (f != WALL)
				++b->left;
			if ((g->gw_build_count & 3) == 0)
				Event(g, SH_EV_SE, 0x2D, (int) c);
			++g->gw_build_count;
		}
		switch (leg & 3) {
		case 0:
			if (++col == 16 - ring) {
				++leg;
				--col;
				++row;
			}
			break;
		case 1:
			if (++row == 8 - ring) {
				++leg;
				--row;
				--col;
			}
			break;
		case 2:
			if (--col < ring) {
				++leg;
				++col;
				--row;
			}
			break;
		default:
			if (--row < ring + 1) {
				++leg;
				++row;
				++col;
			}
			break;
		}
	}
	g->build_col = (int16_t) col;
	g->build_row = (int16_t) row;
	g->build_layer = (int16_t) leg;
	return f;
}

// After the clear: the next tile (walls too) in row order from the
// scan's place, cleared; 0 once the scan is past row 7.
static int ClearOne(sh_classic_t *g)
{
	sh_board_t *b = &g->board;
	int col = g->build_col, row = g->build_row;
	unsigned f;

	if (row >= 9)
		return 0;
	for (;;) {
		unsigned c = (unsigned) CELL(row, col);

		f = b->cell[c].face;
		if (f) {
			b->cell[c].state = 0;
			g->bj_sub[c] = 0;
			b->cell[c].face = 0;
			if (f != WALL)
				b->tile[f - 1].cell = -1;
		}
		if (++col == 16) {
			col = 0;
			if (++row > 8)
				break;
		}
		if (f)
			break;
	}
	g->build_col = (int16_t) col;
	g->build_row = (int16_t) row;
	return f != 0;
}

// --- the collision chains (sub_06046CEC / sub_06046E40) -------------------------

// sub_06046E40: a same-kind neighbour joins the chain (marked 0x10 with
// the player's bits, its record reset) and, while fewer than three
// have been counted, looks for more in the three directions other than
// back. Returns how many were the other player's selection (none here).
static unsigned ChainFrom(sh_classic_t *g, int c, unsigned dir, int *count)
{
	sh_board_t *b = &g->board;
	sh_cell_t *k = &b->cell[c];
	unsigned foreign = 0, d;

	if ((k->state & 0xC0) != OTHER) {
		k->state = SEL | BJ_ST_MARK;
		RecordReset(&b->tile[k->face - 1]);
	} else {
		foreign = 1;
	}
	if (*count < 3) {
		int kind = Kind(k->face);

		for (d = 0; d < 4; ++d) {
			int n = c + sh_bj_dir[d].step;
			const sh_cell_t *m = &b->cell[n];

			if (d == (dir ^ 2))
				continue;
			if (Kind(m->face) == kind && (m->state & 0x38) != SH_ST_DYING && (m->state & 0xC0) != OTHER) {
				++*count;
				foreign += ChainFrom(g, n, d, count);
			}
		}
	}
	return foreign;
}

// sub_06046CEC: the tile's same-kind orthogonal neighbours (not dying)
// start chains; a non-empty chain marks the tile too. Returns the
// count (0 for a dying tile; negative when the other player's
// selection took part).
static int Chain(sh_classic_t *g, int c)
{
	sh_board_t *b = &g->board;
	sh_cell_t *k = &b->cell[c];
	int count = 0, kind, d;
	unsigned foreign = 0;

	if ((k->state & 0x38) == SH_ST_DYING)
		return 0;
	kind = Kind(k->face);
	for (d = 0; d < 4; ++d) {
		int n = c + sh_bj_dir[d].step;
		const sh_cell_t *m = &b->cell[n];

		if (Kind(m->face) == kind && (m->state & 0x38) != SH_ST_DYING && (m->state & 0xC0) != OTHER) {
			++count;
			foreign += ChainFrom(g, n, (unsigned) d, &count);
		}
		if (count > 2)
			break;
	}
	if (count && (k->state & 0xC0) != OTHER) {
		k->state = SEL | BJ_ST_MARK;
		RecordReset(&b->tile[k->face - 1]);
	}
	return foreign ? -count : count;
}

// sub_0604714E: the kinds' counts over the tiles neither dying nor
// marked.
static void KindCounts(const sh_classic_t *g, uint8_t counts[SH_KINDS])
{
	unsigned row, col;

	memset(counts, 0, SH_KINDS);
	for (row = 0; row < BJ_ROWS; ++row)
		for (col = 0; col < BJ_COLS; ++col) {
			const sh_cell_t *k = &g->board.cell[CELL(row, col)];

			if (k->face && k->face != WALL && (k->state & 0x38) != SH_ST_DYING && (k->state & 0x38) != BJ_ST_MARK)
				counts[Kind(k->face)]++;
		}
}

// sub_06046F80: every marked tile, and every tile that is the last of
// its kind, starts dying (0x88 with the player's bits). Returns the count.
static int Orphans(sh_classic_t *g)
{
	uint8_t counts[SH_KINDS];
	unsigned row, col;
	int n = 0;

	KindCounts(g, counts);
	for (row = 0; row < BJ_ROWS; ++row)
		for (col = 0; col < BJ_COLS; ++col) {
			sh_cell_t *k = &g->board.cell[CELL(row, col)];

			if (k->face && k->face != WALL && (k->state & 0xC0) != OTHER && (k->state & 0x38) != SH_ST_DYING &&
			    ((k->state & 0x38) == BJ_ST_MARK || counts[Kind(k->face)] == 1)) {
				k->state = SEL | SH_ST_DYING;
				g->board.tile[k->face - 1].death = 0;
				g->board.tile[k->face - 1].playing = 0;
				++n;
			}
		}
	return n;
}

// sub_06046B9E, every eleventh frame of state 1: from the scan's place
// in row order, the first resting tile with a chain (2 counts as 3),
// the orphan pass after every tile looked at; the chain's tile scores
// points * ((chain + 1) / 2) tens. Returns the chain count (0 = the
// scan reached the end).
static int AutoRemove(sh_classic_t *g)
{
	sh_board_t *b = &g->board;
	int col = g->build_col, row = g->build_row, r = 0;

	if (row == 8)
		return 0;
	do {
		unsigned c = (unsigned) CELL(row, col);
		sh_cell_t *k = &b->cell[c];

		if (k->face && k->face != WALL && (k->state & 0x38) == 0) {
			r = Chain(g, (int) c);
			if (r == 2)
				r = 3;
			Orphans(g);
			if (r) {
				unsigned pts = g->faces ? g->faces[k->face].points : 1;
				unsigned base = pts * (unsigned) ((r + 1) / 2);

				b->tile[k->face - 1].points = (uint8_t) base;
				if (g->score)
					sh_score_op(g->score, 2, (int32_t) base * 10);
			}
		}
		if (++col == 16) {
			col = 0;
			if (++row == 8) {
				r = 0;
				break;
			}
		}
	} while (r == 0);
	g->build_col = (int16_t) col;
	g->build_row = (int16_t) row;
	return r;
}

// --- the tests: pairs, slides, the hint table (sub_0604723A) ----------------------

// sub_06047BDC: from the cell in a direction, the run of empty cells
// before the first tile (*lead) and the empty cells up to the wall.
static int Walk(const sh_classic_t *g, int c, unsigned dir, int *lead)
{
	int step = sh_bj_dir[dir].step, n = 0, total;

	for (c += step; g->board.cell[c].face == 0 && !IsWall(g, c); c += step)
		++n;
	total = n;
	for (; !IsWall(g, c); c += step)
		if (g->board.cell[c].face == 0)
			++total;
	*lead = n;
	return total;
}

// The cell at a tile's home (the record's column and row).
static int Home(const sh_classic_t *g, unsigned t)
{
	return HOME(&g->board.tile[t]);
}

// sub_060472C0: for every kind, the pairs of its tiles both free (a
// left or right neighbour cell without a face, the border included)
// get 0x10 in each other's hint bytes. 0 no tile on the board, 1 tiles
// but no pair, -1 a pair.
static int DirectTest(sh_classic_t *g)
{
	unsigned kind, i, j, r = 0;

	for (kind = 0; kind < SH_KINDS; ++kind)
		for (i = 0; i < 4; ++i) {
			unsigned t = kind * 4 + i;
			int c;

			if (g->board.tile[t].cell < 0)
				continue;
			r |= 1;
			c = Home(g, t);
			if (g->board.cell[c - 1].face && g->board.cell[c + 1].face)
				continue;
			for (j = i + 1; j < 4; ++j) {
				unsigned u = kind * 4 + j;
				int d;

				if (g->board.tile[u].cell < 0)
					continue;
				d = Home(g, u);
				if (g->board.cell[d - 1].face && g->board.cell[d + 1].face)
					continue;
				g->bj_hint[t][j] |= 0x10;
				g->bj_hint[u][i] |= 0x10;
				r |= 2;
			}
		}
	return r == 3 ? -1 : (int) r;
}

// sub_06047412 (one player): for every kind, each pair of its tiles is
// tested for a slide that brings them together -- along a shared row or
// column when nothing but empty cells lies between them; on adjacent
// rows (or columns) when one can slide along its own line as far as
// the other's column (or row), tiles in the way pushed. The hint bytes
// record, under the tile met, the mover's direction; a mover on an
// adjacent line marks itself 0xF. 1 no slide, -1 one exists.
static int SlideTest(sh_classic_t *g)
{
	unsigned kind, i, j;
	int found = 0;

	for (kind = 0; kind < SH_KINDS; ++kind)
		for (i = 0; i < 4; ++i) {
			unsigned t = kind * 4 + i;
			int ci, coli, rowi;

			if (g->board.tile[t].cell < 0)
				continue;
			ci = Home(g, t);
			coli = BJ_COL(ci);
			rowi = BJ_ROW(ci);
			for (j = i + 1; j < 4; ++j) {
				unsigned u = kind * 4 + j;
				int cj, dx, dy, adx, ady, lead, h = -1, v = -1;

				if (g->board.tile[u].cell < 0)
					continue;
				cj = Home(g, u);
				dx = coli - BJ_COL(cj);
				dy = rowi - BJ_ROW(cj);
				if (dx)
					h = dx < 0 ? 1 : 3;          // from i toward j: right / left
				if (dy)
					v = dy < 0 ? 0 : 2;          // from j toward i: up / down
				adx = dx < 0 ? -dx : dx;
				ady = dy < 0 ? -dy : dy;
				if (v < 0) {
					Walk(g, ci, (unsigned) h, &lead);
					if (lead >= adx - 1) {
						found = 1;
						g->bj_hint[t][j] |= (uint8_t) (1 << ((h + 2) & 3));
						g->bj_hint[u][i] |= (uint8_t) (1 << h);
					}
				} else if (h < 0) {
					Walk(g, cj, (unsigned) v, &lead);
					if (lead >= ady - 1) {
						found = 1;
						g->bj_hint[t][j] |= (uint8_t) (1 << v);
						g->bj_hint[u][i] |= (uint8_t) (1 << ((v + 2) & 3));
					}
				} else {
					if (ady == 1) {
						int ti = Walk(g, ci, (unsigned) h, &lead);
						int tj = Walk(g, cj, (unsigned) ((h + 2) & 3), &lead);

						if (ti >= adx) {
							found = 1;
							g->bj_hint[t][i] = 0xF;
							g->bj_hint[u][i] |= (uint8_t) (1 << h);
						}
						if (tj >= adx) {
							found = 1;
							g->bj_hint[t][j] |= (uint8_t) (1 << ((h + 2) & 3));
							g->bj_hint[u][j] = 0xF;
						}
					}
					if (adx == 1) {
						unsigned vi = (unsigned) ((v + 2) & 3);
						int ti = Walk(g, ci, vi, &lead);
						int tj = Walk(g, cj, (unsigned) v, &lead);

						if (ti >= ady) {
							found = 1;
							g->bj_hint[t][i] = 0xF;
							g->bj_hint[u][i] |= (uint8_t) (1 << vi);
						}
						if (tj >= ady) {
							found = 1;
							g->bj_hint[t][j] |= (uint8_t) (1 << v);
							g->bj_hint[u][j] = 0xF;
						}
					}
				}
			}
		}
	return found ? -1 : 1;
}

// sub_0604723A: the hint table rebuilt; -2 a slide match exists, -1 a
// direct pair (and no slide), 0 the board is empty, 1 no move at all.
static int Tests(sh_classic_t *g)
{
	int slide, r;

	memset(g->bj_hint, 0, sizeof g->bj_hint);
	slide = SlideTest(g);
	r = DirectTest(g);
	if (slide < 0)
		r = -2;
	return r;
}

// sub_060471E0: when nothing dies or slides and the board changed.
// -3 = nothing to report.
static int Status(sh_classic_t *g)
{
	if (g->gw_pending || g->bj.dir)
		return -3;
	if (!g->changed)
		return -3;
	g->changed = 0;
	return Tests(g);
}

int sh_beijing_status(sh_classic_t *g)
{
	g->changed = 1;
	return Status(g);
}

// --- hints (sub_06047C5E) -----------------------------------------------------------

static unsigned HintAny(const sh_classic_t *g, unsigned t, unsigned mask)
{
	return (g->bj_hint[t][0] | g->bj_hint[t][1] | g->bj_hint[t][2] | g->bj_hint[t][3]) & mask;
}

// sub_06047D1E: the tests, then every tile with a hint byte (the slide
// bits when a slide exists, else the pair bit) lights at its home: 0x40,
// or +4 under a selection.
static void HintLight(sh_classic_t *g)
{
	int r = Tests(g);
	unsigned m, t;

	if (r >= 0)
		return;
	m = (unsigned) -r;
	for (t = 0; t < SH_TILES; ++t) {
		sh_cell_t *k;

		if (g->board.tile[t].cell < 0)
			continue;
		if (!HintAny(g, t, m == 2 ? 0x0F : 0x10))
			continue;
		k = &g->board.cell[Home(g, t)];
		if (!(k->state & SEL))
			k->state = SH_ST_HINT;
		else
			k->state |= SH_ST_HINT_UNDER;
	}
	g->hint_lit = (uint8_t) m;
}

// sub_06047EA8: with the hints lit, every unselected tile relit or
// unlit by its bytes, at its cell.
static void HintRelight(sh_classic_t *g)
{
	unsigned t, mask = g->hint_lit == 2 ? 0x0F : 0x10;

	for (t = 0; t < SH_TILES; ++t) {
		int16_t c = g->board.tile[t].cell;
		sh_cell_t *k;

		if (c < 0)
			continue;
		k = &g->board.cell[c];
		if (k->state & SEL)
			continue;
		k->state = HintAny(g, t, mask) ? SH_ST_HINT : 0;
	}
}

// sub_06047FC0: against the player's selection (its block, while it
// slides), the lit tiles that pair with it directly (or by the slide's
// direction) go 0x44; a plain tile pairing directly too.
static void HintForSel(sh_classic_t *g)
{
	unsigned t;

	for (t = 0; t < SH_TILES; ++t) {
		int16_t c = g->board.tile[t].cell;
		sh_cell_t *k;
		unsigned kind = t >> 2, i = t & 3, j, hit = 0;

		if (c < 0)
			continue;
		k = &g->board.cell[c];
		if (k->state & SEL)
			continue;
		if ((k->state & 0xC0) == SH_ST_HINT) {
			for (j = 0; j < 4; ++j) {
				unsigned u = kind * 4 + j;
				const sh_cell_t *ku;

				if (j == i || g->board.tile[u].cell < 0)
					continue;
				ku = &g->board.cell[g->board.tile[u].cell];
				if ((ku->state & 0xC0) != SEL || (ku->state & 0x38) == SH_ST_DYING)
					continue;
				if (g->bj.dir == 0) {
					if (g->bj_hint[t][j] & 0x10)
						hit = 1;
				} else if (g->bj_hint[t][j] & (1 << (g->bj.dir - 1))) {
					hit = 1;
				}
			}
		} else if ((k->state & 0xC0) == 0) {
			for (j = 0; j < 4; ++j) {
				unsigned u = kind * 4 + j;
				const sh_cell_t *ku;

				if (j == i || g->board.tile[u].cell < 0)
					continue;
				ku = &g->board.cell[g->board.tile[u].cell];
				if ((ku->state & 0xC0) != SEL || (ku->state & 0x38) == SH_ST_DYING)
					continue;
				if (g->bj.sel && (g->bj_hint[t][j] & 0x10))
					hit = 1;
			}
		} else {
			continue;
		}
		if (hit)
			k->state = SH_ST_HINT | SH_ST_HINT_UNDER;
	}
}

// sub_06047E34: 0x40 / 0x44 -> 0, 0x84 -> 0x80, 0xC4 -> 0xC0.
static void HintClear(sh_classic_t *g)
{
	unsigned t;

	for (t = 0; t < SH_TILES; ++t) {
		int16_t c = g->board.tile[t].cell;
		sh_cell_t *k;

		if (c < 0)
			continue;
		k = &g->board.cell[c];
		if (k->state == 0x40 || k->state == 0x44)
			k->state = 0;
		else if (k->state == 0x84)
			k->state = 0x80;
		else if (k->state == 0xC4)
			k->state = 0xC0;
	}
	g->hint_lit = 0;
}

static void Hints(sh_classic_t *g)
{
	if (g->hint_req == 1) {
		if (g->gw_pending)
			return;
		if (!g->hint_lit) {
			HintLight(g);
		} else {
			HintRelight(g);
			HintForSel(g);
		}
		g->hint_req = 0;
		return;
	}
	if (g->hint_req == 2 && g->hint_lit)
		HintClear(g);
	g->hint_req = 0;
}

// --- undo (sub_060481C8 / sub_060482FC) ------------------------------------------

// The snapshot: every tile on the board and not dying, at its home;
// the scores.
static void Snapshot(sh_classic_t *g)
{
	sh_snapshot_t *s;
	unsigned i, row, col;

	if (g->snapshots >= 72)
		return;
	s = &g->snap[g->snapshots++];
	for (i = 0; i < SH_TILES; ++i)
		s->cell[i] = -1;
	for (row = 0; row < BJ_ROWS; ++row)
		for (col = 0; col < BJ_COLS; ++col) {
			const sh_cell_t *k = &g->board.cell[CELL(row, col)];

			if (k->face && k->face != WALL && (k->state & 0x38) != SH_ST_DYING)
				s->cell[k->face - 1] = (int16_t) Home(g, k->face - 1u);
		}
	s->score = g->score ? g->score->value : 0;
	s->score2 = 0;
	s->top = g->top ? g->top->value : 0;
}

static void PlayerReset(sh_classic_t *g)
{
	g->bj.sel = 0;
	g->bj.picked = -1;
	g->bj.col = 0;
	g->bj.row = 0;
	g->bj.dir = 0;
	g->bj.req = 0;
	g->bj.phase = 0;
	g->bj.moved = 0;
	g->cursor.in.picking = 0;
}

static void Undo(sh_classic_t *g)
{
	sh_board_t *b = &g->board;
	const sh_snapshot_t *s;
	unsigned i, n = 0;

	if (g->undo_req == 0)
		return;
	g->undo_req--;
	if (g->snapshots == 0) {
		g->undo_req = 0;
		return;
	}
	s = &g->snap[--g->snapshots];
	for (i = 0; i < BJ_GRID; ++i)
		if (b->cell[i].face != WALL) {
			b->cell[i].state = 0;
			b->cell[i].face = 0;
			g->bj_sub[i] = 0;
		}
	for (i = 0; i < SH_TILES; ++i) {
		int16_t c = s->cell[i];
		sh_tile_t *t = &b->tile[i];

		if (c < 0)
			continue;
		b->cell[c].state = 0;
		b->cell[c].face = (uint8_t) (i + 1);
		b->cell[c].pstate = 0;
		b->cell[c].pface = (uint8_t) (i + 1);
		g->bj_sub[c] = 0;
		t->cell = c;
		HOME(t) = (uint8_t) c;
		RecordReset(t);
		++n;
	}
	b->left = (uint8_t) n;
	if (g->score && g->score->value > s->score)
		sh_score_op(g->score, 1, s->score);
	if (g->top)
		sh_topscore_op(g->top, 1, s->top);
	g->hint_lit = 0;
	g->changed = 1;
	PlayerReset(g);
}

// --- the drawer's part: dying tiles (sub_06045EDC) ---------------------------------

static int SeqStep(sh_tile_t *t, const uint8_t (*seq)[2])
{
	if (t->death + 1 == seq[t->seq_index][1]) {
		t->seq_index += 1;
		t->death = (int16_t) (seq[t->seq_index][1] ? 0 : -1);
	} else {
		t->death = (int16_t) ((t->death + 1) & 0x7FFF);
	}
	return t->death >= 0;
}

// The drawer runs after the body, along the anti-diagonals: a dying
// tile counts eleven frames, plays its kind's sequence with the
// option, then goes: the cell cleared, the board changed, the burst,
// and ScoreEffect(player, points * 10, a, b) for a tile with points.
static void Animate(sh_classic_t *g)
{
	sh_board_t *b = &g->board;
	int d, row;

	g->gw_pending = 0;
	for (d = 22; d >= 0; --d)
		for (row = 0; row < BJ_ROWS && d - row >= 0; ++row) {
			int col = d - row;
			unsigned c;
			sh_cell_t *k;
			sh_tile_t *t;
			const sh_face_info_t *fi;

			if (col >= BJ_COLS)
				continue;
			c = (unsigned) CELL(row, col);
			k = &b->cell[c];
			if (!k->face || k->face == WALL || (k->state & 0x38) != SH_ST_DYING || (k->state >> 6) < 2)
				continue;
			t = &b->tile[k->face - 1];
			fi = g->faces ? &g->faces[k->face] : 0;
			g->gw_pending = 1;
			if (!t->playing && t->death < 11) {
				t->death += 1;
			} else if (!t->playing && g->anim_on && fi && fi->seq) {
				t->playing = 1;
				t->seq_index = 0;
				t->death = 0x7FFF;
				if (fi->se >= 0)
					Event(g, SH_EV_SE, fi->se, (int) c);
			} else if (t->playing && SeqStep(t, fi->seq)) {
				/* the sequence goes on */
			} else {
				unsigned player = (k->state >> 6) - 2u;

				t->playing = 0;
				k->state = 0;
				k->face = 0;
				g->bj_sub[c] = 0;
				t->cell = -1;
				t->death = -1;
				g->changed = 1;
				--b->left;
				Event(g, SH_EV_DELFX, (int) (player & 1), (int) c);
				if (!g->free_mode && t->points)
					ScoreFx(g, t->points, MULT_A(t), MULT_B(t), (int) c);
			}
		}
}

// The drawer's copies: the face (a counting tile's state copy is its
// selection bits); the border keeps its wall copy.
static void Shadow(sh_classic_t *g)
{
	unsigned row, col;

	for (row = 0; row < BJ_ROWS; ++row)
		for (col = 0; col < BJ_COLS; ++col) {
			sh_cell_t *k = &g->board.cell[CELL(row, col)];
			uint8_t s = k->state;

			if ((s & 0x38) == SH_ST_DYING && k->face && k->face != WALL && !g->board.tile[k->face - 1].playing)
				s &= 0xC0;
			k->pstate = s;
			k->pface = k->face;
		}
}

// --- the picks and slides (sub_0604850E ..) -------------------------------------------

static int Over(const sh_rect_t *r, int x, int y)
{
	return x >= r->x0 && x < r->x1 && y >= r->y0 && y < r->y1;
}

// sub_06048D56: rx = x - originX + 8, ry = y - originY + 12 within
// 256 x 160 -> the cell (ry / 20, rx / 16).
static int Hit(const sh_classic_t *g, int x, int y, int *col, int *row)
{
	int rx = x - g->board.origin_x + 8, ry = y - g->board.origin_y + 12;

	if (rx < 0 || rx > 255 || ry < 0 || ry > 159)
		return -1;
	*col = rx / 16;
	*row = ry / 20;
	return CELL(*row, *col);
}

// sub_06048DD8: a tile (not a wall) at rest or hint-lit whose left or
// right neighbour cell is open: no tile there that is not dying, and
// no slide's reservation.
static int Free(const sh_classic_t *g, int c)
{
	const sh_cell_t *k = &g->board.cell[c];
	const sh_cell_t *l = &g->board.cell[c - 1], *r = &g->board.cell[c + 1];
	unsigned blocked = 0;

	if (!k->face || k->face == WALL)
		return 0;
	if (k->state != 0 && (k->state & 0xF8) != SH_ST_HINT)
		return 0;
	if (l->face == 0 ? l->state != 0 : !(l->state & SH_ST_DYING))
		blocked |= 1;
	if (r->face == 0 ? r->state != 0 : !(r->state & SH_ST_DYING))
		blocked |= 2;
	return blocked != 3;
}

// sub_06048E8E: the directions a tile can slide in (bit 1 << dir): over
// the tiles in its way to an empty cell, not through a wall, a dying
// tile or the other player's selection.
static unsigned Slidable(const sh_classic_t *g, int c)
{
	const sh_cell_t *k = &g->board.cell[c];
	unsigned mask = 0, d;

	if (!k->face || k->face == WALL || (k->state & 0x38) == SH_ST_DYING || (k->state & 0xC0) == OTHER)
		return 0;
	for (d = 0; d < 4; ++d) {
		int p = c;

		for (;;) {
			const sh_cell_t *m;

			p += sh_bj_dir[d].step;
			m = &g->board.cell[p];
			if (IsWall(g, p) || (m->state & 0x38) == SH_ST_DYING || (m->state & 0xC0) == OTHER)
				break;
			if (m->face == 0) {
				mask |= 1u << d;
				break;
			}
		}
	}
	return mask;
}

unsigned sh_beijing_slidable(const sh_classic_t *g, int c)
{
	return Slidable(g, c);
}

static void Drop(sh_classic_t *g)
{
	g->cursor.in.picking = 0;
	g->bj.picked = -1;
	g->bj.col = 0;
	g->bj.row = 0;
}

static void Refuse(sh_classic_t *g, int cell)
{
	Event(g, SH_EV_MESSAGE, 0, 2);
	Event(g, SH_EV_SE, 0x2E, cell);
}

// sub_06048708, on the pick button's press frame.
static void Pick(sh_classic_t *g)
{
	sh_board_t *b = &g->board;
	sh_input_t *ci = &g->cursor.in;
	int x = ci->x >> 16, y = ci->y >> 16;
	int cell, col, row;
	sh_cell_t *k;

	if (!g->gw_pending && !g->bj.dir && g->boxes_on) {
		if (!g->hint_lit && Over(&g->help_rect, x, y)) {
			if (g->help == 0) {
				Event(g, SH_EV_SE, 0x2E, -1);
				Drop(g);
				return;
			}
			g->help--;
			Event(g, SH_EV_SE, 0xB, -1);
			g->hint_req = 1;
			g->bj.picked = -1;
			g->bj.col = 0;
			g->bj.row = 0;
			Event(g, SH_EV_MESSAGE, (uint8_t) -1, 0);
			ci->picking = 1;
			return;
		}
		if (g->snapshots > 0) {
			if (Over(&g->back_rect, x, y)) {
				if (g->back == 0) {
					Event(g, SH_EV_SE, 0x2E, -1);
					Drop(g);
					return;
				}
				g->back--;
				Event(g, SH_EV_SE, 0xE, -1);
				g->undo_req = 1;
				g->bj.picked = -1;
				g->bj.col = 0;
				g->bj.row = 0;
				Event(g, SH_EV_MESSAGE, (uint8_t) -1, 0);
				ci->picking = 1;
				return;
			}
			if (Over(&g->lamp_rect, x, y)) {
				if (g->timer)
					sh_timer_op(g->timer, 5, 0);
				g->state = SH_CL_RESET;
				g->face_down = 1;
				Event(g, SH_EV_RESET, 0, -1);
				ci->picking = 0;
				g->bj.picked = -1;
				g->bj.col = 0;
				g->bj.row = 0;
				return;
			}
		}
	}
	cell = Hit(g, x, y, &col, &row);
	if (cell < 0 || b->cell[cell].face == 0) {
		ci->picking = 0;
		g->bj.picked = -1;
		return;
	}
	k = &b->cell[cell];
	if (g->bj.sel == 0) {
		if (Free(g, cell) || Slidable(g, cell)) {
			g->bj.picked = (int16_t) cell;
			g->bj.dir = 0;
			g->bj.col = (uint8_t) col;
			g->bj.row = (uint8_t) row;
			g->bj.drag_x = 0;
			g->bj.drag_y = 0;
			Event(g, SH_EV_SE, SH_SE_SELECT, cell);
			Event(g, SH_EV_MESSAGE, (uint8_t) -1, 0);
			ci->picking = 1;
			return;
		}
		if ((k->state & 0x38) == SH_ST_DYING) {
			ci->picking = 0;
			g->bj.picked = -1;
			return;
		}
	} else if (Free(g, cell) && sh_kind(k->face) == sh_kind(g->bj.sel)) {
		// the match: the snapshot, both dying (0x88), the picked tile's
		// points and time from the face table
		const sh_face_info_t *f = g->faces ? &g->faces[k->face] : 0;
		sh_tile_t *t2 = &b->tile[k->face - 1], *t1 = &b->tile[g->bj.sel - 1];

		Snapshot(g);
		k->state = SEL | SH_ST_DYING;
		RecordReset(t2);
		t2->points = f ? f->points : 0;
		b->cell[t1->cell].state = SEL | SH_ST_DYING;
		RecordReset(t1);
		if (f) {
			if (g->score)
				sh_score_op(g->score, 2, (int32_t) f->points * 10);
			if (g->timer)
				sh_timer_op(g->timer, 3, (int) f->time * 10);
		}
		g->bj.sel = 0;
		g->hint_req = 2;
		g->gw_pending = 1;
		Event(g, SH_EV_SE, 0x13, cell);
		Event(g, SH_EV_MESSAGE, (uint8_t) -1, 0);
		ci->picking = 1;
		return;
	}
	Refuse(g, cell);
	ci->picking = 0;
	g->bj.picked = -1;
}

// sub_06048A44, while the pick button is held: past ten frames, the
// cursor's travel in an allowed direction (2 px or more) starts or
// continues a slide at the travel's speed (up to 6 sub-steps a frame).
static void SlideStart(sh_classic_t *g, const sh_cursor_in_t *in)
{
	sh_input_t *ci = &g->cursor.in;
	int cell, col, row, dx, dy, len;
	unsigned allowed, hb = 0;

	if (g->bj.sel) {
		Drop(g);
		return;
	}
	cell = Hit(g, ci->x >> 16, ci->y >> 16, &col, &row);
	if (cell >= 0) {
		g->bj.col = (uint8_t) col;
		g->bj.row = (uint8_t) row;
	}
	allowed = cell >= 0 ? Slidable(g, cell) : 0;
	if (allowed == 0 && (g->bj.picked < 0 || cell < 0 || !Free(g, cell))) {
		Drop(g);
		return;
	}
	if (in->pick < 10)
		return;
	if (g->bj.dir == 1 || g->bj.dir == 3)
		allowed &= 5;
	else if (g->bj.dir == 2 || g->bj.dir == 4)
		allowed &= 10;
	g->bj.drag_x += ci->dx;
	g->bj.drag_y += ci->dy;
	dx = g->bj.drag_x >> 16;
	dy = g->bj.drag_y >> 16;
	if (dx < 0) {
		if (!(allowed & 8))
			g->bj.drag_x = 0;
		else
			hb = 8;
	}
	if (dx > 0) {
		if (!(allowed & 2))
			g->bj.drag_x = 0;
		else
			hb |= 2;
	}
	if (dy < 0 && !(allowed & 1))
		g->bj.drag_y = 0;
	if (dy > 0 && !(allowed & 4))
		g->bj.drag_y = 0;
	if (hb == 0) {
		if (dy > -2 && dy < 2)
			return;
		if (dy < 0) {
			if (!(allowed & 1))
				goto clear;
			g->bj.req = 1;
			len = -dy;
		} else {
			if (!(allowed & 4))
				goto clear;
			g->bj.req = 3;
			len = dy;
		}
	} else {
		if (dx > -2 && dx < 2)
			return;
		if (dx < 0) {
			if (!(allowed & 8))
				goto clear;
			g->bj.req = 4;
			len = -dx;
		} else {
			if (!(allowed & 2))
				goto clear;
			g->bj.req = 2;
			len = dx;
		}
	}
	g->bj.speed = (uint8_t) (len > 6 ? 6 : len);
	g->bj.picked = -1;
	g->bj.drag_x = 0;
	g->bj.drag_y = 0;
	if (g->hint_lit)
		g->hint_req = 1;
	return;
clear:
	g->bj.drag_x = 0;
	g->bj.drag_y = 0;
}

// sub_06048C5E, on the release: with no slide begun, a free picked
// tile is selected (its home the cell under the cursor); a slide in
// progress goes to its collision test.
static void Release(sh_classic_t *g)
{
	sh_input_t *ci = &g->cursor.in;

	if (g->bj.dir == 0) {
		int c = g->bj.picked;

		if (c >= 0 && Free(g, c)) {
			sh_cell_t *k = &g->board.cell[c];

			g->bj.sel = k->face;
			k->state = (uint8_t) (SEL | ((k->state & 0xC0) == SH_ST_HINT ? SH_ST_HINT_UNDER : 0));
			HOME(&g->board.tile[k->face - 1]) = (uint8_t) CELL(g->bj.row, g->bj.col);
			if (g->hint_lit)
				g->hint_req = 1;
		}
		ci->picking = 0;
		return;
	}
	g->bj.phase = 1;
}

// sub_06048688: the cancel drops the selection (a lit hint stays lit).
static void Cancel(sh_classic_t *g)
{
	sh_cell_t *k;

	if (g->bj.sel == 0)
		return;
	k = &g->board.cell[g->board.tile[g->bj.sel - 1].cell];
	k->state = (uint8_t) ((k->state & SH_ST_HINT_UNDER) ? SH_ST_HINT : 0);
	g->bj.sel = 0;
	if (g->hint_lit)
		g->hint_req = 1;
	Event(g, SH_EV_MESSAGE, (uint8_t) -1, 0);
	Event(g, SH_EV_SE, SH_SE_DESELECT, -1);
}

// sub_06048D1C: a returning block asks for the way back each frame
// until the slide ends.
static void Phase(sh_classic_t *g)
{
	if (g->bj.phase != 2)
		return;
	if (g->bj.dir == 0) {
		g->bj.phase = 0;
		g->cursor.in.picking = 0;
	} else {
		g->bj.req = (uint8_t) (((g->bj.dir - 1) ^ 2) + 1);
	}
}

// The cells of a block copied (the drawer's copies too).
static void CopyCell(sh_classic_t *g, int to, int from)
{
	g->board.cell[to] = g->board.cell[from];
	g->bj_sub[to] = g->bj_sub[from];
}

static void RecordCell(sh_classic_t *g, int c)
{
	uint8_t f = g->board.cell[c].face;

	if (f && f != WALL)
		g->board.tile[f - 1].cell = (int16_t) c;
}

// sub_06048F94, each frame a direction is asked: the picked tile and
// every tile ahead of it move as a block, twelve sub-steps a cell.
static void Slide(sh_classic_t *g)
{
	sh_board_t *b = &g->board;
	int p = CELL(g->bj.row, g->bj.col), d, step, sub;
	uint8_t bits;

	g->bj.drag_x = 0;
	g->bj.drag_y = 0;
	if (g->bj.dir == 0)
		g->bj.dir = g->bj.req;
	d = g->bj.dir - 1;
	step = sh_bj_dir[d].step;
	bits = sh_bj_dir[d].bits;
	if (g->bj.req == g->bj.dir) {
		// forward
		sub = g->bj_sub[p];
		if (g->bj.speed + sub > 12)
			g->bj.speed = (uint8_t) (12 - sub);
		g->bj.off_x += (sh_bj_dir[d].dx * 16 * (int) g->bj.speed * 0x10000) / 12;
		g->bj.off_y += (sh_bj_dir[d].dy * 20 * (int) g->bj.speed * 0x10000) / 12;
		g->bj.moved = 1;
		if (sub == 0) {
			// the block marked from the picked tile to the first empty
			// cell, which is reserved; a tile new to the block takes its
			// cell as its home and remembers a lit hint in bit 2
			int q = p;

			while (b->cell[q].face) {
				sh_cell_t *k = &b->cell[q];

				if ((k->state & 0xC0) != SEL && k->face != WALL) {
					HOME(&b->tile[k->face - 1]) = (uint8_t) q;
					if ((k->state & 0xC0) == SH_ST_HINT)
						k->state = SH_ST_HINT_UNDER;
				}
				k->state = (uint8_t) ((k->state & SH_ST_HINT_UNDER) | SEL | bits);
				g->bj_sub[q] = g->bj.speed;
				q += step;
			}
			b->cell[q].state = SEL;
			return;
		}
		if (sub + g->bj.speed < 12) {
			int q = p, ns = sub + g->bj.speed;

			for (; b->cell[q].face; q += step) {
				b->cell[q].state = (uint8_t) ((b->cell[q].state & 0xC4) | bits);
				g->bj_sub[q] = (uint8_t) ns;
			}
			return;
		}
		{
			// a cell boundary: the block moves one cell into its
			// reservation; a wall past whatever lies beyond it sounds
			// the hit; the vacated cell behind stays reserved
			int q = p, r;

			while (b->cell[q].face)
				q += step;
			if (b->cell[q + step].face) {
				int w = q;

				do {
					w += step;
					if (IsWall(g, w)) {
						// at the reservation's cell, half a cell on
						HitMark(g, b->origin_x + BJ_COL(q) * 16 + sh_bj_dir[d].dx * 16 / 2,
						        b->origin_y + BJ_ROW(q) * 20 - 2 + sh_bj_dir[d].dy * 20 / 2, g->bj.dir & 1);
						break;
					}
				} while (b->cell[w].face);
			}
			r = q - step;
			for (;;) {
				if ((b->cell[r].state & 0x38) == SH_ST_DYING)
					break;
				CopyCell(g, q, r);
				b->cell[q].state &= 0xC4;
				g->bj_sub[q] = 0;
				RecordCell(g, q);
				q = r;
				r -= step;
				if ((b->cell[r].state & 0xC0) != SEL)
					break;
			}
			b->cell[q].state = SEL;
			b->cell[q].face = 0;
			g->bj.col = (uint8_t) (g->bj.col + sh_bj_dir[d].dx);
			g->bj.row = (uint8_t) (g->bj.row + sh_bj_dir[d].dy);
			g->bj.req = 0;
			return;
		}
	}
	// backward (the way back asked)
	sub = g->bj_sub[p];
	if (sub == 0)
		sub = 12;
	if (sub - g->bj.speed < 0)
		g->bj.speed = (uint8_t) sub;
	g->bj.off_x -= (sh_bj_dir[d].dx * 16 * (int) g->bj.speed * 0x10000) / 12;
	g->bj.off_y -= (sh_bj_dir[d].dy * 20 * (int) g->bj.speed * 0x10000) / 12;
	g->bj.moved = 1;
	if (sub == 12) {
		// aligned: the whole block, its front reservation included, one
		// cell back at sub-step 12 - speed
		int ns = 12 - g->bj.speed, q = p - step, r = p, next;

		g->bj.col = (uint8_t) (g->bj.col - sh_bj_dir[d].dx);
		g->bj.row = (uint8_t) (g->bj.row - sh_bj_dir[d].dy);
		for (;;) {
			if ((b->cell[r].state & 0x38) == SH_ST_DYING)
				break;
			CopyCell(g, q, r);
			b->cell[q].state = (uint8_t) ((b->cell[r].state & 0xC4) | bits);
			g->bj_sub[q] = (uint8_t) ns;
			RecordCell(g, q);
			next = r + step;
			q = r;
			r = next;
			if ((b->cell[next].state & 0xC0) != SEL)
				break;
		}
		b->cell[q].state = SEL;
		b->cell[q].face = 0;
		return;
	}
	{
		int ns = sub - g->bj.speed;

		if (ns < 1) {
			// home: the block settles where its tiles started from
			// (tiles pushed off their homes keep the selection and the
			// slide goes on), the reservation ahead cleared
			int q = p, away = 0;

			if (b->cell[p - step].face) {
				int hx = b->origin_x + g->bj.col * 16 - sh_bj_dir[d].dx * 16 / 2;
				int hy = b->origin_y + g->bj.row * 20 - 2 - sh_bj_dir[d].dy * 20 / 2;

				if (g->bj.phase == 2) {
					HitMark(g, hx, hy, g->bj.dir & 1);
				} else {
					int w = p;

					do {
						w -= step;
						if (IsWall(g, w)) {
							HitMark(g, hx, hy, g->bj.dir & 1);
							break;
						}
					} while (b->cell[w].face);
				}
			}
			for (; b->cell[q].face && (b->cell[q].state & 0xC0) == SEL; q += step) {
				sh_cell_t *k = &b->cell[q];
				sh_tile_t *t = &b->tile[k->face - 1];

				k->state &= 0xC4;
				g->bj_sub[q] = 0;
				if (HOME(t) == q)
					k->state = (uint8_t) (((k->state & SH_ST_HINT_UNDER) && g->hint_lit) ? SH_ST_HINT : 0);
				else
					++away;
			}
			b->cell[q].state = 0;
			b->cell[q].face = 0;
			g->bj.req = 0;
			if (away == 0) {
				g->bj.dir = 0;
				Orphans(g);
			}
			if (g->hint_lit)
				g->hint_req = 1;
			return;
		}
		{
			int q = p;

			for (; b->cell[q].face; q += step) {
				if ((b->cell[q].state & 0xC0) != SEL)
					return;
				b->cell[q].state = (uint8_t) ((b->cell[q].state & 0xC4) | bits);
				g->bj_sub[q] = (uint8_t) ns;
			}
		}
	}
}

// sub_0604850E, per frame.
static void Pad(sh_classic_t *g, const sh_cursor_in_t *in)
{
	sh_input_t *ci = &g->cursor.in;

	if (g->undo_req)
		return;
	if (g->bj.req == 0) {
		// the carried place = the cursor's pixel and a half
		g->bj.off_x = (int32_t) ((ci->x & (int32_t) 0xFFFF0000) + 0x8000);
		g->bj.off_y = (int32_t) ((ci->y & (int32_t) 0xFFFF0000) + 0x8000);
		if (g->bj.phase == 0) {
			int held = in->pick;

			if (g->bj.dir == 0 && held == 0) {
				Pick(g);
			} else {
				int done = 0;

				if (ci->picking) {
					if (held > 0) {
						SlideStart(g, in);
						done = 1;
					} else if (held < 0) {
						Release(g);
						done = 1;
					}
				}
				if (!done && held < 0 && in->cancel == 0)
					Cancel(g);
			}
		} else {
			Phase(g);
		}
	}
	if (g->bj.req)
		Slide(g);
}

// sub_06049764: along the block, every tile that is not dying or marked
// starts a chain; the n-th match of the block scores |chain| * n *
// ((points + 1) / 2) * 30 tens and adds time * |chain| * n tens.
static int Matches(sh_classic_t *g)
{
	sh_board_t *b = &g->board;
	int p = CELL(g->bj.row, g->bj.col), step = sh_bj_dir[g->bj.dir - 1].step, n = 0, neg = 0;

	for (; (b->cell[p].state & 0xC0) == SEL; p += step) {
		sh_cell_t *k = &b->cell[p];
		int r;

		if ((k->state & 0x38) == SH_ST_DYING || (k->state & 0x38) == BJ_ST_MARK)
			continue;
		r = Chain(g, p);
		if (r) {
			unsigned pts = g->faces ? g->faces[k->face].points : 1;
			unsigned tm = g->faces ? g->faces[k->face].time : 0;
			unsigned base = ((pts + 1) / 2) * 30, ar = (unsigned) (r < 0 ? -r : r);
			sh_tile_t *t = &b->tile[k->face - 1];

			++n;
			if (g->score)
				sh_score_op(g->score, 2, (int32_t) (ar * (unsigned) n * base * 10));
			if (g->timer)
				sh_timer_op(g->timer, 3, (int) (tm * ar * (unsigned) n * 10));
			t->points = (uint8_t) base;
			if (ar < 2) {
				MULT_A(t) = (uint8_t) n;
				MULT_B(t) = 0;
			} else {
				MULT_A(t) = (uint8_t) ar;
				MULT_B(t) = (uint8_t) n;
			}
		}
		if (r < 0)
			neg = 1;
	}
	return neg ? -n : n;
}

// sub_0604993C: after a match the block settles: every tile not dying
// or marked at rest with its cell as its home; the slide ends.
static void Settle(sh_classic_t *g)
{
	sh_board_t *b = &g->board;
	int step = sh_bj_dir[g->bj.dir - 1].step, p = CELL(g->bj.row, g->bj.col);

	while ((b->cell[p].state & 0xC0) == SEL)
		p += step;
	for (p -= step; (b->cell[p].state & 0xC0) == SEL; p -= step) {
		sh_cell_t *k = &b->cell[p];

		if ((k->state & 0x38) != SH_ST_DYING && (k->state & 0x38) != BJ_ST_MARK) {
			k->state = 0;
			if (k->face && k->face != WALL)
				HOME(&b->tile[k->face - 1]) = (uint8_t) p;
		}
	}
	g->bj.dir = 0;
	g->bj.phase = 0;
	g->cursor.in.picking = 0;
	g->bj.sel = 0;
}

// sub_06049632: a released slide is tested once it rests: no match ->
// the block returns at speed 6 (the snapshot taken back); a match ->
// the marked tiles and the orphans die, the block settles, the hints
// clear.
static void Collision(sh_classic_t *g)
{
	int n;

	if (g->bj.req != 0 || g->bj.phase != 1)
		return;
	Snapshot(g);
	n = Matches(g);
	if (n == 0) {
		g->bj.phase = 2;
		g->bj.speed = 6;
		g->snapshots--;
		return;
	}
	g->bj.phase = 3;
	Orphans(g);
	Settle(g);
	g->hint_req = 2;
}

// --- the restarts ---------------------------------------------------------------------

static void RestartHud(sh_classic_t *g)
{
	g->rate = 1;
	if (g->timer) {
		sh_timer_op(g->timer, 1, g->rate);
		sh_timer_op(g->timer, 2, 0);
		sh_timer_op(g->timer, 5, 0);
	}
	if (g->boxes_on) {
		g->help = g->box_max;
		g->back = g->box_max;
	}
	Event(g, SH_EV_MESSAGE, (uint8_t) -1, 0);
	Event(g, SH_EV_STAGE_BGM, 0, -1);
	if (g->score)
		sh_score_op(g->score, 1, 0);
	if (g->top)
		sh_topscore_op(g->top, 1, g->top_start);
	g->face_down = 0;
}

// The build-up done: the pre-adjacent removals (state 1) for eleven
// frames at a time.
static void BuildDone(sh_classic_t *g)
{
	g->state = SH_CL_BUILDUP;      // stays: the removal phase is the port's `bj_phase1`
	g->countdown = 10;
	g->build_col = 0;
	g->build_row = 0;
	g->hint_req = 0;
	g->hint_lit = 0;
	g->snapshots = 0;
	g->bj.removing = 1;
}

static void PlayStart(sh_classic_t *g)
{
	g->state = SH_CL_PLAY;
	g->changed = 1;
	PlayerReset(g);
	if (g->go == 1) {
		g->go = 2;
		sh_cursor_slide_home(&g->cursor);
	}
	if (g->timer)
		sh_timer_op(g->timer, 4, 0);
}

// --- the interface ----------------------------------------------------------------

void sh_beijing_start(sh_classic_t *g, const uint8_t layout[BJ_LAYOUT_BYTES],
                      sh_rng_t *rng, unsigned shuffle_option, int free_mode)
{
	memset(g, 0, sizeof *g);
	g->mode = 2;
	g->free_mode = (uint8_t) free_mode;
	g->layout = (const uint32_t *) (const void *) layout;
	g->rng = rng;
	g->shuffle_option = (uint8_t) shuffle_option;
	g->board.origin_x = 0x23;
	g->board.origin_y = 0x2C;
	g->board.player[0].index = 0;
	g->help = 2;
	g->back = 2;
	g->boxes_on = (uint8_t) (!g->free_mode);
	g->bj.picked = -1;
	ClearCells(g);
	ResetRecords(g);
	sh_cursor_init(&g->cursor, 0, 1);
}

void sh_beijing_register(sh_classic_t *g)
{
	Deal(g);
	g->rate = 1;
	g->registered = 1;
	g->state = SH_CL_BUILDUP;
	g->bj.removing = 0;
	if (g->timer) {
		sh_timer_op(g->timer, 1, g->rate);
		sh_timer_op(g->timer, 5, 0);
	}
	if (g->top)
		g->top_start = g->top->value;
	if (g->boxes_on) {
		g->box_max = 3;
		g->help = g->box_max;
		g->back = g->box_max;
	}
}

void sh_beijing_go(sh_classic_t *g)
{
	if (g->timer)
		sh_timer_op(g->timer, 2, 0);
	if (g->go == 0)
		g->go = 1;
}

void sh_beijing_board_result(sh_classic_t *g, int result)
{
	if (result == 0)
		return;
	switch (g->state) {
	case SH_CL_PAUSED:
		if (result == 1 || result == -1) {
			g->state = SH_CL_PLAY;
			g->face_down = 0;
		} else {
			if (result == 2) {
				Event(g, SH_EV_BGM, 0x17, -1);
				Event(g, SH_EV_GAMEOVER, 0, -1);
			}
			g->state = SH_CL_DONE;
		}
		break;
	case SH_CL_RESET:
		g->state = SH_CL_PLAY;
		g->face_down = 0;
		if (result == 1) {
			g->undo_req = 0x48;
			if (++g->rate > 16)
				g->rate = 16;
			if (g->timer) {
				sh_timer_op(g->timer, 1, g->rate);
				sh_timer_op(g->timer, 2, 0);
				sh_timer_op(g->timer, 5, 0);
			}
		}
		break;
	case SH_CL_CONTINUE:
		if (result == 1) {
			if (g->timer && sh_timer_op(g->timer, 0, 0) == 0) {
				g->state = SH_CL_PLAY;
				RestartHud(g);
				if (g->bj.dir) {           // a slide caught by the time-up returns
					g->bj.phase = 2;
					g->bj.speed = 6;
				}
			} else {
				g->state = SH_CL_TRYAGAIN;
				g->face_down = 1;
				Event(g, SH_EV_TRYAGAIN, 0, -1);
			}
		} else if (result == 2) {
			Event(g, SH_EV_BGM, 0x17, -1);
			Event(g, SH_EV_GAMEOVER, 0, -1);
			g->state = SH_CL_DONE;
		}
		break;
	case SH_CL_TRYAGAIN:
		if (result == -1) {
			g->state = SH_CL_CONTINUE;
			Event(g, SH_EV_BGM, 0x1A, -1);
			Event(g, SH_EV_CONTINUE, 0, -1);
		} else if (result == 1 || result == 2) {
			g->state = SH_CL_BUILDUP;
			g->bj.removing = 0;
			if (result == 1)
				SameDeal(g);
			else
				Deal(g);
			g->hint_req = 0;
			g->hint_lit = 0;
			g->undo_req = 0;
			g->snapshots = 0;
			PlayerReset(g);
			RestartHud(g);
			Event(g, SH_EV_RESTART, result, -1);
		}
		break;
	default:
		break;
	}
}

void sh_beijing_debug_clear(sh_classic_t *g)
{
	unsigned f;

	for (f = 0; f < SH_TILES; ++f) {
		int16_t c = g->board.tile[f].cell;

		if (c >= 0 && !(g->board.cell[c].state & SH_ST_DYING)) {
			g->board.cell[c].state = SEL | SH_ST_DYING;
			g->board.tile[f].death = 0;
			g->board.tile[f].playing = 0;
		}
	}
	g->bj.sel = 0;
	g->bj.dir = 0;
	g->bj.req = 0;
	g->bj.phase = 0;
	g->gw_pending = 1;
	g->changed = 1;
}

void sh_beijing_debug_stuck(sh_classic_t *g)
{
	unsigned f, kept = 0;

	for (f = 0; f < SH_TILES; ++f) {
		int16_t c = g->board.tile[f].cell;

		if (c >= 0 && !kept) {
			kept = 1;
			continue;
		}
		if (c >= 0) {
			g->board.cell[c].face = 0;
			g->board.cell[c].state = 0;
			g->board.tile[f].cell = -1;
			g->board.tile[f].death = -1;
		}
	}
	g->board.left = 1;
	g->bj.sel = 0;
	g->changed = 1;
}

// The frame: the stage body sub_06044F5E.
void sh_beijing_frame(sh_classic_t *g, const sh_cursor_in_t *in, uint32_t game_frame)
{
	g->nevents = 0;
	// The task entry 0x06044E68, before the body: a block that moved last
	// frame carries the cursor along (sub_0604FFEC(player, 1, x, y): the
	// teleport to the carried place's pixel).
	if (g->bj.moved && g->go) {
		sh_cursor_teleport(&g->cursor, g->bj.off_x >> 16, g->bj.off_y >> 16);
		g->bj.moved = 0;
	}
	switch (g->state) {
	case SH_CL_BUILDUP:
		if (!g->registered)
			break;
		if (!g->bj.removing) {
			// state 0: the spiral
			if (BuildOne(g) == 0)
				BuildDone(g);
			break;
		}
		// state 1: the pre-adjacent removals, one chain every eleventh
		// frame; play once the scan is through and nothing dies
		if (g->countdown-- >= 0)
			break;
		if (AutoRemove(g)) {
			g->countdown = 10;
			break;
		}
		if (g->gw_pending)
			break;
		PlayStart(g);
		break;
	case SH_CL_PLAY:
		// state 2: the timer runs while nothing dies; Start opens the
		// pause board only while nothing dies or slides
		if (g->timer)
			sh_timer_op(g->timer, g->gw_pending ? 5 : 4, 0);
		if (!g->free_mode && in->start == 0 && !g->gw_pending && !g->bj.dir) {
			if (g->timer)
				sh_timer_op(g->timer, 5, 0);
			g->state = SH_CL_PAUSED;
			g->face_down = 1;
			Event(g, SH_EV_PAUSE, 0, -1);
			break;
		}
		// the free body (0x06045742): Start with nothing dying or sliding
		// and tiles on the board opens WinBox(2)
		if (g->free_mode && in->start == 0 && !g->gw_pending && !g->bj.dir && g->board.left != 0) {
			g->state = SH_CL_MENU;
			g->menu_open = 1;
			PlayerReset(g);
			Event(g, SH_EV_MENU, 0, -1);
			break;
		}
		Pad(g, in);
		Collision(g);
		Hints(g);
		Undo(g);
		if (g->state == SH_CL_PLAY) {
			int st = Status(g);

			if (st == -2) {
				g->bj_border = 0;      // sub_0603948A(0): the plain frame
			} else if (st == -1) {
				g->bj_border = 1;      // sub_0603948A(1): lit, direct pairs only remain
			} else if (st == 0) {
				g->state = SH_CL_CLEARED;
				g->countdown = (int16_t) (g->free_mode ? 0x78 : 0x5A);
				Event(g, SH_EV_MESSAGE, 5, 2);
				Event(g, SH_EV_BGM, 0x14, -1);
				g->cursor.in.picking = 0;
				g->build_col = 0;
				g->build_row = 0;
			} else if (st == 1) {
				g->state = SH_CL_NOMOVES;
				g->countdown = (int16_t) (g->free_mode ? 0x78 : 300);
				if (g->timer)
					sh_timer_op(g->timer, 5, 0);
				Event(g, SH_EV_MESSAGE, 3, -1);
				if (!g->free_mode)
					Event(g, SH_EV_BGM, 0x17, -1);
				g->cursor.in.picking = 0;
			}
			if (g->state == SH_CL_PLAY && g->timer && sh_timer_op(g->timer, 0, 0) == 0) {
				g->state = SH_CL_NOMOVES;
				g->countdown = 300;
				sh_timer_op(g->timer, 5, 0);
				Event(g, SH_EV_MESSAGE, 2, -1);
				Event(g, SH_EV_BGM, 0x17, -1);
				g->cursor.in.picking = 0;
			}
		}
		break;
	case SH_CL_CLEARED:
		if (g->countdown-- >= 0)
			break;
		if (!ClearOne(g)) {
			Event(g, SH_EV_REVEAL, 0x32, -1);
			if (g->free_mode) {
				Event(g, SH_EV_MESSAGE, 6, -1);
				g->state = SH_CL_WAIT;       // the free body waits for Start
			} else
				g->state = SH_CL_DONE;
		}
		break;
	case SH_CL_NOMOVES:
		if (g->countdown-- == 0) {
			if (g->free_mode) {
				g->state = SH_CL_WAIT;
				break;
			}
			Event(g, SH_EV_BGM, 0x1A, -1);
			Event(g, SH_EV_CONTINUE, 0, -1);
			g->state = SH_CL_CONTINUE;
		}
		break;
	default:
		sh_free_state(g, in);            // the menu wait and the flights
		break;
	}
	sh_free_tail(g);
	// the drawer, after the body: the dying counts and removals, then
	// its copies
	Animate(g);
	Shadow(g);
	sh_cursor_frame(&g->cursor, in, game_frame);
}

void sh_beijing_restart(sh_classic_t *g, int same)
{
	g->bj.removing = 0;
	if (same)
		SameDeal(g);
	else
		Deal(g);
	PlayerReset(g);
	g->bj_border = 0;                        // sub_0603948A(0)
	g->gw_pending = 0;
	g->state = SH_CL_BUILDUP;
}

void sh_beijing_snapshot(sh_classic_t *g)
{
	Snapshot(g);
}

int sh_beijing_scatter_end(sh_classic_t *g)
{
	g->build_col = 0;                        // +0x662C / +0x662E: the scan from the top
	g->build_row = 0;
	if (AutoRemove(g)) {
		g->bj.removing = 1;                  // its state 1: the removal pass, 10 frames a chain
		g->countdown = 10;
		g->state = SH_CL_BUILDUP;
		return 1;
	}
	if (g->snapshots)
		g->snapshots--;                      // nothing to remove: the scatter's snapshot dropped
	return 0;
}
