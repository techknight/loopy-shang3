// Shanghai: Triple Threat for the Casio Loopy
// Copyright (C) 2026 Derek Quenneville
// SPDX-License-Identifier: GPL-2.0-or-later
//
// Great Wall (mode 1): the task 0x06041CA4 / sub_06041AD0 over the Classic
// record. The states, the HUD hooks, the boxes and
// the events are Classic's (src/classic.c is the model; the two bodies
// differ in the board they run); the wall, its deal with gravity, the
// collapse and the slides are here.

#include <string.h>
#include "greatwall.h"

#define WALL GW_WALL
#define CELL GW_CELL

static void Event(sh_classic_t *g, int type, int arg, int cell)
{
	if (g->nevents < SH_EVENTS_MAX) {
		g->events[g->nevents].type = (uint8_t) type;
		g->events[g->nevents].arg = (uint8_t) arg;
		g->events[g->nevents].cell = (int16_t) cell;
		++g->nevents;
	}
}

static unsigned Draw(sh_rng_t *rng, unsigned n)
{
	return (sh_rng_next(rng) * n) >> 16;
}

// --- the grid ----------------------------------------------------------------------

// sub_06042F32: every cell zeroed, the landing count too.
static void ClearCells(sh_classic_t *g)
{
	memset(g->board.cell, 0, sizeof(sh_cell_t) * GW_CELLS);
	g->gw_landings = 0;
}

// sub_06042F90: the records' cells -1, points 0.
static void ResetRecords(sh_classic_t *g)
{
	unsigned i;

	for (i = 0; i < SH_TILES; ++i) {
		g->board.tile[i].cell = -1;
		g->board.tile[i].points = 0;
		g->board.tile[i].death = 0;
		g->board.tile[i].playing = 0;
	}
}

// sub_06042FC4's floor: sixteen walls on row 8, one every two cells.
static void Floor(sh_classic_t *g)
{
	unsigned k;

	for (k = 0; k < 16; ++k) {
		sh_cell_t *c = &g->board.cell[CELL(8, 2 * k)];

		c->state = 0;
		c->face = WALL;
	}
}

// sub_060431E8: the stage's rows, MSB first, as a bit stream over the 32
// cells: 0 = an empty cell, 10 = a tile (its id counts from 1), 11 = a
// wall. Returns the tile count.
static unsigned Layout(sh_classic_t *g, const uint32_t *layout)
{
	unsigned n = 0, row;

	for (row = 0; row < 8; ++row) {
		uint32_t bits = layout[row];
		unsigned col = 0;

		while (col < 32) {
			sh_cell_t *c = &g->board.cell[CELL(row, col)];

			if (!(bits & 0x80000000u)) {
				bits <<= 1;
				c->face = 0;
				col += 1;
			} else {
				c->face = (uint8_t) ((bits & 0x40000000u) ? WALL : ++n);
				bits <<= 2;
				c[1].face = 0;
				col += 2;
			}
		}
	}
	return n;
}

// sub_060432B6: the free tiles (any state but dying, not a wall) whose
// left neighbour cell c - 2 or right neighbour cell c + 2 is empty; the
// list terminated by 0xFFFF. Returns the count.
static unsigned FreeList(sh_classic_t *g)
{
	sh_board_t *b = &g->board;
	unsigned row, col, n = 0;

	for (row = 0; row < 8; ++row)
		for (col = 0; col < 32; ++col) {
			unsigned c = CELL(row, col);
			const sh_cell_t *k = &b->cell[c];

			if (k->face && k->face != WALL && k->state != 0x88 && k->state != 0xC8 &&
			    (b->cell[c - 2].face == 0 || b->cell[c + 2].face == 0))
				b->freelist[n++] = (uint16_t) c;
		}
	b->freelist[n] = 0xFFFF;
	return n;
}

int sh_greatwall_is_free(const sh_classic_t *g, unsigned c)
{
	const sh_board_t *b = &g->board;
	const sh_cell_t *k = &b->cell[c];

	return k->face && k->face != WALL && k->state != 0x88 && k->state != 0xC8 &&
	       (b->cell[c - 2].face == 0 || b->cell[c + 2].face == 0);
}

// The drawer's copies (sub_0604288C / sub_06042A58: +2 / +3 = the frame's
// state and face, a dying tile's state copy 0 while it counts, an emptied
// cell's 0 / 0 the same frame), read by the collapse the next frame.
static void Shadow(sh_classic_t *g)
{
	unsigned i;

	for (i = 0; i < GW_CELLS; ++i) {
		sh_cell_t *k = &g->board.cell[i];
		uint8_t s = k->state;

		if ((s & 0x38) == SH_ST_DYING && k->face && k->face != WALL && !g->board.tile[k->face - 1].playing)
			s = 0;               // 0x06042BB0: the copy is 0 while the tile counts
		k->pstate = s;
		k->pface = k->face;
	}
}

// --- the collapse (sub_0604402E) ------------------------------------------------

// One cell's step. Returns nonzero when the tile moved or changed state
// (the pass's +0x63A5).
static int CollapseCell(sh_classic_t *g, unsigned c, int col, int row)
{
	sh_cell_t *p = &g->board.cell[c];
	unsigned face = p->face;
	unsigned s;

	for (;;) {
		s = p->state & 0xF8;
		if (s == 0)
			break;
		if (s == GW_ST_FALL) {
			unsigned sub = (p->state & 3) + 1;

			if (sub == 1)
				break;               // sub-step 0: the rest test below
			if (sub == 4) {
				// down one row: the cell below takes it at sub-step 0
				sh_cell_t *d = p + GW_STRIDE;

				p->face = 0;
				p->state = 0;
				d->face = (uint8_t) face;
				d->state = GW_ST_FALL;
				g->board.tile[face - 1].cell = (int16_t) (c + GW_STRIDE);
				return 1;
			}
			p->state = (uint8_t) (GW_ST_FALL | sub);
			return 1;
		}
		if (s == GW_ST_SLIDE_L) {
			unsigned sub = (p->state & 3) + 1;

			if (sub == 4) {
				sh_cell_t *d = p - 1;

				p->face = 0;
				p->state = 0;
				d->face = (uint8_t) face;
				d->state = 0;
				g->board.tile[face - 1].cell = (int16_t) (c - 1);
				return 1;
			}
			p->state = (uint8_t) (GW_ST_SLIDE_L | sub);
			return 1;
		}
		if (s == GW_ST_SLIDE_R) {
			unsigned sub = (p->state & 3) + 1;

			if (sub == 4) {
				sh_cell_t *d = p + 1;

				p->face = 0;
				p->state = 0;
				d->face = (uint8_t) face;
				d->state = 0;
				g->board.tile[face - 1].cell = (int16_t) (c + 1);
			} else {
				p->state = (uint8_t) (GW_ST_SLIDE_R | sub);
			}
			return 1;
		}
		if (s == SH_ST_SEL_P1 || s == SH_ST_SEL_P2) {
			// a selected tile: supported (a previous-frame face in one of
			// the three cells under it) -> it stays selected unless both
			// sides are now blocked by tiles at rest; unsupported -> the
			// selection drops and it falls
			const sh_cell_t *dl = p + GW_STRIDE - 1, *dm = p + GW_STRIDE, *dr = p + GW_STRIDE + 1;

			if (dl->pface || dm->pface || dr->pface) {
				unsigned blocked = 0;

				if (p[-2].pface && (p[-2].pstate & 0x38) != GW_ST_FALL && (p[-2].pstate & 0x38) != SH_ST_DYING)
					blocked = 1;
				if (p[2].pface && (p[2].pstate & 0x38) != GW_ST_FALL && (p[2].pstate & 0x38) != SH_ST_DYING)
					blocked |= 2;
				if (blocked != 3)
					return 0;
			}
			p->state = 0;
			g->board.player[0].selected = 0;
			if (dl->pface || dm->pface || dr->pface)
				return 0;
			continue;                // unsupported: the rest test
		}
		return 0;                    // dying, hint-lit and the rest keep still
	}
	// at rest (or a fall's sub-step 0): nothing under it, and no tile
	// sliding into the space -> it starts falling
	{
		const sh_cell_t *dl = p + GW_STRIDE - 1, *dm = p + GW_STRIDE, *dr = p + GW_STRIDE + 1;

		if (dm->pface == 0 && dl->pface == 0 && dr->pface == 0 &&
		    ((p + GW_STRIDE - 2)->pstate & 0x38) != GW_ST_SLIDE_R &&
		    ((p + GW_STRIDE + 2)->pstate & 0x38) != GW_ST_SLIDE_L) {
			p->state = GW_ST_FALL | 1;
			return 1;
		}
	}
	// landed (or resting): a fall that ends counts a landing; the drawer
	// puts the Hit mark at the tile's draw point 6 px down
	if ((p->state & 0x38) == GW_ST_FALL) {
		g->gw_landings++;
		if (g->nevents < SH_EVENTS_MAX) {
			sh_event_t *e = &g->events[g->nevents++];

			e->type = SH_EV_HITMARK;
			e->arg = 1;
			e->cell = (int16_t) (g->board.origin_x + col * 8);
			e->a = (uint8_t) (g->board.origin_y + row * 20 + 6);
			e->b = 0;
		}
	}
	if (((row ^ col) & 1) == 0) {
		p->state = 0;                // on the brick pattern
		return 0;
	}
	{
		// off the pattern: slide half a tile toward the side with exactly
		// one neighbour at rest three cells away; with none or both, walk
		// along the row over tiles at rest -- a gap on the walk's side
		// slides that way, the wall's end slides the other way unless the
		// tile there blocks it
		unsigned side = 0, r;

		if (p[-3].pface && (p[-3].pstate & 0x38) != GW_ST_FALL)
			side = 1;
		if (p[3].pface && (p[3].pstate & 0x38) != GW_ST_FALL)
			side |= 2;
		if (side == 0 || side == 3) {
			if (col < 16) {
				const sh_cell_t *q = p;
				int cc = col;

				side = 1;
				for (;;) {
					cc -= 2;
					if (cc < -1 || q[-2].pface == 0)
						break;
					if ((q[-2].pstate & 0x38) == GW_ST_FALL && (q[-2].pstate & 0x3F) != GW_ST_FALL) {
						side = 3;
						break;
					}
					q -= 2;
				}
				if (cc < -1)
					side = (p[2].pface == 0 || (p[2].pstate & 0x38) == GW_ST_SLIDE_R) ? 2 : 3;
			} else {
				const sh_cell_t *q = p;
				int cc = col;

				side = 2;
				for (;;) {
					cc += 2;
					if (cc > 31 || q[2].pface == 0)
						break;
					if ((q[2].pstate & 0x38) == GW_ST_FALL && (q[2].pstate & 0x3F) != GW_ST_FALL) {
						side = 3;
						break;
					}
					q += 2;
				}
				if (cc > 31)
					side = (p[-2].pface == 0 || (p[-2].pstate & 0x38) == GW_ST_SLIDE_L) ? 1 : 3;
			}
		}
		if (side == 1)
			r = GW_ST_SLIDE_L | 1;
		else if (side == 2)
			r = GW_ST_SLIDE_R | 1;
		else if (side == 3)
			r = 0;
		else {
			p->state = 0;
			return 0;
		}
		p->state = (uint8_t) r;
		return 1;
	}
}

// sub_06043F74: rows 7..0, columns 15..0 then 16..31, every tile but the
// walls. Returns whether anything moved (+0x63A6); +0x63A5 too.
static int Collapse(sh_classic_t *g)
{
	int row, col, moved = 0;

	g->gw_falling = 0;
	for (row = 7; row >= 0; --row) {
		for (col = 15; col >= 0; --col) {
			unsigned c = CELL(row, col);
			uint8_t f = g->board.cell[c].face;

			if (f && f != WALL && CollapseCell(g, c, col, row))
				g->gw_falling = 1;
		}
		for (col = 16; col < 32; ++col) {
			unsigned c = CELL(row, col);
			uint8_t f = g->board.cell[c].face;

			if (f && f != WALL && CollapseCell(g, c, col, row))
				g->gw_falling = 1;
		}
		if (g->gw_falling)
			moved = 1;
	}
	g->gw_moving = (uint8_t) moved;
	return moved;
}

// --- the deal (sub_06042FC4) --------------------------------------------------------

static void ScanReset(sh_classic_t *g)
{
	g->build_col = 0;
	g->build_row = 8;
	g->board.left = 0;
}

static void Deal(sh_classic_t *g)
{
	sh_board_t *b = &g->board;
	unsigned n, i;

	memset(b->facegrid, 0, GW_CELLS);
	ClearCells(g);
	Floor(g);
	ResetRecords(g);
	ScanReset(g);
	g->gw_build_count = 0;
	for (;;) {
		unsigned pairs, k;

		n = Layout(g, g->layout);
		pairs = n / 2;
		for (k = 0; k < pairs; ++k) {
			unsigned nf = FreeList(g), a, c;

			if (nf < 2)
				break;                   // the wall jammed: dealt again from the layout
			a = Draw(g->rng, nf);
			c = Draw(g->rng, nf - 1);
			if (c == a)
				++c;
			b->pairs[2 * k] = b->cell[b->freelist[a]].face;
			b->pairs[2 * k + 1] = b->cell[b->freelist[c]].face;
			b->cell[b->freelist[a]].face = 0;
			b->cell[b->freelist[c]].face = 0;
			// gravity to rest, the drawer's copies refreshed before each step
			do {
				for (i = 0; i < GW_CELLS; ++i) {
					b->cell[i].pstate = b->cell[i].state;
					b->cell[i].pface = b->cell[i].face;
				}
			} while (Collapse(g));
		}
		if (k == pairs)
			break;
	}
	sh_board_facelist(b->facelist, n, g->rng, g->shuffle_option);
	Layout(g, g->layout);
	{
		uint8_t map[SH_TILES + 1];

		for (i = 0; i < n; ++i)
			map[b->pairs[i]] = b->facelist[i];
		for (i = 0; i < GW_CELLS; ++i) {
			uint8_t f = b->cell[i].face;

			if (f)
				b->facegrid[i] = f == WALL ? WALL : map[f];
		}
	}
	ClearCells(g);
	Floor(g);
	b->ntiles = (uint8_t) n;
}

// --- the build-up (sub_0604336C), the clear's removal (sub_06043482) -----------

// One face-grid tile a call, the floor row first and each row the
// other way (row 8 left to right, 7 right to left, ...); the walls too;
// SFX 0x2D on the first placement and every fourth after. Returns 0
// when the scan is past row 0 (LeftPai(3, left) then).
static int BuildOne(sh_classic_t *g)
{
	sh_board_t *b = &g->board;
	int col = g->build_col, row = g->build_row;

	for (;;) {
		unsigned c = CELL(row, col);
		uint8_t f = b->facegrid[c];

		if (f) {
			b->cell[c].state = 0;
			b->cell[c].face = f;
			if (f != WALL) {
				b->tile[f - 1].cell = (int16_t) c;
				b->tile[f - 1].points = 0;
				b->tile[f - 1].death = 0;
				b->tile[f - 1].playing = 0;
				++b->left;
			}
			if ((g->gw_build_count & 3) == 0)
				Event(g, SH_EV_SE, 0x2D, (int) c);
			++g->gw_build_count;
		}
		// the serpentine: an even row runs right and hands column 31 to the
		// row above, an odd row runs left and hands column 0 up
		if ((row & 1) == 0) {
			if (++col == 32) {
				col = 31;
				--row;
			}
		} else if (--col < 0) {
			col = 0;
			--row;
		}
		if (row < 0) {
			g->build_col = (int16_t) col;
			g->build_row = -1;
			return 0;
		}
		g->build_col = (int16_t) col;
		g->build_row = (int16_t) row;
		if (f)
			return 1;
	}
}

// After the clear: the next tile (walls too) from the scan's place, row
// by row left to right, cleared; 0 once the scan is past row 8.
static int ClearOne(sh_classic_t *g)
{
	sh_board_t *b = &g->board;
	int col = g->build_col, row = g->build_row;

	if (row > 8)
		return 0;
	for (;;) {
		unsigned c = CELL(row, col);
		uint8_t f = b->cell[c].face;

		if (f) {
			b->cell[c].state = 0;
			b->cell[c].face = 0;
			if (f != WALL)
				b->tile[f - 1].cell = -1;
		}
		if (++col == 32) {
			col = 0;
			if (++row > 8)
				break;
		}
		if (f)
			break;
	}
	g->build_col = (int16_t) col;
	g->build_row = (int16_t) row;
	return 1;
}

// --- hints, undo, the status ----------------------------------------------------

// sub_06043616: over the free list, the kinds with two or more free
// tiles light (0x40; +4 for the selection's kind; a selected tile keeps
// its bits and gains 4).
static void HintLight(sh_classic_t *g)
{
	sh_board_t *b = &g->board;
	uint8_t count[SH_TILES / 4 + 1];
	unsigned n = FreeList(g), i;
	unsigned selkind = b->player[0].selected ? sh_kind(b->player[0].selected) : 0xFFFF;

	memset(count, 0, sizeof count);
	for (i = 0; i < n; ++i)
		count[sh_kind(b->cell[b->freelist[i]].face)]++;
	for (i = 0; i < n; ++i) {
		sh_cell_t *k = &b->cell[b->freelist[i]];
		unsigned kind = sh_kind(k->face);

		if (count[kind] < 2)
			continue;
		if (!(k->state & SH_ST_SEL)) {
			k->state = SH_ST_HINT;
			if (kind == selkind)
				k->state |= SH_ST_HINT_UNDER;
		} else {
			k->state |= SH_ST_HINT_UNDER;
		}
	}
	g->hint_lit = 1;
}

// sub_06043732: 0x40 / 0x44 -> 0, 0x84 -> 0x80, 0xC4 -> 0xC0.
static void HintClear(sh_classic_t *g)
{
	unsigned i;

	for (i = 0; i < SH_TILES; ++i) {
		int16_t c = g->board.tile[i].cell;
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

// sub_060435B6, per frame.
static void Hints(sh_classic_t *g)
{
	if (g->hint_req == 1) {
		if (!g->gw_pending && !g->gw_falling) {
			HintLight(g);
			g->hint_req = 0;
		}
		return;
	}
	if (g->hint_req == 2 && g->hint_lit)
		HintClear(g);
	g->hint_req = 0;
}

// sub_0604379E: the snapshot (each face's cell unless absent or dying;
// the scores) before a match.
static void Snapshot(sh_classic_t *g)
{
	sh_snapshot_t *s;
	unsigned i;

	if (g->snapshots >= 72)
		return;
	s = &g->snap[g->snapshots++];
	for (i = 0; i < SH_TILES; ++i) {
		int16_t c = g->board.tile[i].cell;

		s->cell[i] = (int16_t) ((c >= 0 && g->board.cell[c].face && !(g->board.cell[c].state & SH_ST_DYING)) ? c : -1);
	}
	s->score = g->score ? g->score->value : 0;
	s->score2 = 0;
	s->top = g->top ? g->top->value : 0;
}

// sub_0604386C, per frame: an undo request pops a snapshot: every
// non-wall cell cleared, the snapped tiles back at rest, the scores
// back if lower, the hints off, the selection dropped.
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
	for (i = 0; i < GW_CELLS; ++i)
		if (b->cell[i].face != WALL) {
			b->cell[i].state = 0;
			b->cell[i].face = 0;
			b->cell[i].pstate = 0;
			b->cell[i].pface = 0;
		}
	for (i = 0; i < SH_TILES; ++i) {
		int16_t c = s->cell[i];

		b->tile[i].cell = c;
		b->tile[i].points = 0;
		b->tile[i].death = 0;
		b->tile[i].playing = 0;
		if (c >= 0) {
			b->cell[c].state = 0;
			b->cell[c].face = (uint8_t) (i + 1);
			b->cell[c].pstate = 0;
			b->cell[c].pface = (uint8_t) (i + 1);
			++n;
		}
	}
	b->left = (uint8_t) n;
	if (g->score && g->score->value > s->score)
		sh_score_op(g->score, 1, s->score);
	if (g->top)
		sh_topscore_op(g->top, 1, s->top);
	g->hint_lit = 0;
	b->player[0].selected = 0;
	g->changed = 1;
}

// sub_060434FC: when the board changed and nothing falls or dies: 0 no
// free tile (the clear), 1 no pair among the free tiles, -1 moves remain.
static int Status(sh_classic_t *g)
{
	uint8_t count[SH_TILES / 4 + 1];
	unsigned n, i;

	if (g->gw_pending || g->gw_falling || !g->changed)
		return -1;
	g->changed = 0;
	n = FreeList(g);
	if (n == 0)
		return 0;
	memset(count, 0, sizeof count);
	for (i = 0; i < n; ++i)
		if (++count[sh_kind(g->board.cell[g->board.freelist[i]].face)] > 1)
			return -1;
	return 1;
}

int sh_greatwall_status(sh_classic_t *g)
{
	g->changed = 1;
	return Status(g);
}

// --- dying tiles (the drawer's counts, sub_06042A58) -----------------------------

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

static void Animate(sh_classic_t *g)
{
	sh_board_t *b = &g->board;
	unsigned i;

	g->gw_pending = 0;
	for (i = 0; i < SH_TILES; ++i) {
		sh_tile_t *t = &b->tile[i];
		sh_cell_t *k;
		const sh_face_info_t *fi;

		if (t->cell < 0)
			continue;
		k = &b->cell[t->cell];
		if ((k->state & 0x38) != SH_ST_DYING || (k->state >> 6) < 2)
			continue;
		fi = g->faces ? &g->faces[k->face] : 0;
		g->gw_pending = 1;
		if (!t->playing && t->death < 11) {
			t->death += 1;
		} else if (!t->playing && g->anim_on && fi && fi->seq) {
			t->playing = 1;
			t->seq_index = 0;
			t->death = 0x7FFF;
			if (fi->se >= 0)
				Event(g, SH_EV_SE, fi->se, t->cell);
		} else if (t->playing && SeqStep(t, fi->seq)) {
			/* the sequence goes on */
		} else {
			unsigned player = (k->state >> 6) - 2u;
			int c = t->cell;

			t->playing = 0;
			k->state = 0;
			k->face = 0;
			t->cell = -1;
			t->death = -1;
			--b->left;
			g->changed = 1;
			Event(g, SH_EV_DELFX, (int) (player & 1), c);
			if (!g->free_mode && t->points)
				Event(g, SH_EV_SCOREFX, t->points, c);
		}
	}
}

// --- the picks (sub_06043A04 / sub_06043B0C / sub_06043F00) ----------------------

static int Over(const sh_rect_t *r, int x, int y)
{
	return x >= r->x0 && x < r->x1 && y >= r->y0 && y < r->y1;
}

// The hit test: rx = x - originX + 8, ry = y - originY + 12 within
// 256 x 160; the cell (ry / 20, rx / 8) or the one to its left.
static int Hit(const sh_classic_t *g, int x, int y)
{
	int rx = x - g->board.origin_x + 8, ry = y - g->board.origin_y + 12;
	unsigned c;

	if (rx < 0 || rx > 255 || ry < 0 || ry > 159)
		return -1;
	c = CELL(ry / 20, rx / 8);
	if (g->board.cell[c].face == 0) {
		if (g->board.cell[c - 1].face == 0)
			return -1;
		c -= 1;
	}
	return (int) c;
}

static void Refuse(sh_classic_t *g, int cell)
{
	Event(g, SH_EV_MESSAGE, 0, 2);
	Event(g, SH_EV_SE, 0x2E, cell);
}

static void Pick(sh_classic_t *g)
{
	sh_board_t *b = &g->board;
	sh_player_t *p = &b->player[0];
	sh_input_t *ci = &g->cursor.in;
	int x = ci->x >> 16, y = ci->y >> 16;
	int cell;
	sh_cell_t *k;
	unsigned blocked = 0;

	ci->picking = 0;
	if (!g->gw_pending && !g->gw_falling && g->boxes_on) {
		if (!g->hint_lit && Over(&g->help_rect, x, y)) {
			if (g->help == 0) {
				Event(g, SH_EV_SE, 0x2E, -1);
				return;
			}
			g->help--;
			Event(g, SH_EV_SE, 0xB, -1);
			g->hint_req = 1;
			Event(g, SH_EV_MESSAGE, (uint8_t) -1, 0);
			ci->picking = 1;
			return;
		}
		if (g->snapshots > 0) {
			if (Over(&g->back_rect, x, y)) {
				if (g->back == 0) {
					Event(g, SH_EV_SE, 0x2E, -1);
					return;
				}
				g->back--;
				Event(g, SH_EV_SE, 0xE, -1);
				g->undo_req = 1;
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
				return;
			}
		}
	}
	cell = Hit(g, x, y);
	if (cell < 0)
		return;
	k = &b->cell[cell];
	if (b->cell[cell - 2].face && (b->cell[cell - 2].state & SH_ST_DYING) == 0)
		blocked = 1;
	if (b->cell[cell + 2].face && (b->cell[cell + 2].state & SH_ST_DYING) == 0)
		blocked |= 2;
	if (blocked != 3 && !(k->state & SH_ST_SEL) && k->face != WALL) {
		if (k->state & 0x38)
			return;                          // moving: nothing happens
		if (p->selected == 0) {
			// the first tile: selected (0x80; +4 under a lit hint)
			k->state = (uint8_t) (SH_ST_SEL_P1 | ((k->state & 0xC0) == SH_ST_HINT ? SH_ST_HINT_UNDER : 0));
			p->selected = k->face;
			if (g->hint_lit)
				g->hint_req = 1;
			Event(g, SH_EV_SE, SH_SE_SELECT, cell);
			Event(g, SH_EV_MESSAGE, (uint8_t) -1, 0);
			ci->picking = 1;
			return;
		}
		if (g->gw_pending || g->gw_falling)
			return;
		if (sh_kind(k->face) == sh_kind(p->selected)) {
			// the match: the snapshot, both dying (0x88), the second
			// tile's points and time from the face table
			const sh_face_info_t *f = g->faces ? &g->faces[k->face] : 0;
			sh_tile_t *t1 = &b->tile[p->selected - 1];

			Snapshot(g);
			k->state = SH_ST_SEL_P1 | SH_ST_DYING;
			b->tile[k->face - 1].death = 0;
			b->tile[k->face - 1].playing = 0;
			b->tile[k->face - 1].points = f ? f->points : 0;
			b->cell[t1->cell].state = SH_ST_SEL_P1 | SH_ST_DYING;
			t1->death = 0;
			t1->playing = 0;
			t1->points = 0;
			if (f) {
				if (g->score)
					sh_score_op(g->score, 2, (int32_t) f->points * 100);
				if (g->timer)
					sh_timer_op(g->timer, 3, (int) f->time * 10);
			}
			p->selected_last = p->selected;
			p->selected = 0;
			g->hint_req = 2;
			g->gw_pending = 1;
			Event(g, SH_EV_SE, 0x13, cell);
			Event(g, SH_EV_MESSAGE, (uint8_t) -1, 0);
			ci->picking = 1;
			return;
		}
	} else if (blocked != 3 && (k->state & SH_ST_SEL) && (k->state & 0x38) == SH_ST_DYING) {
		return;
	}
	Refuse(g, cell);
}

// sub_06043F00: the cancel drops the selection (a lit hint stays lit).
static void Cancel(sh_classic_t *g)
{
	sh_board_t *b = &g->board;
	sh_player_t *p = &b->player[0];
	sh_cell_t *k;

	if (p->selected == 0)
		return;
	k = &b->cell[b->tile[p->selected - 1].cell];
	if (k->state & SH_ST_HINT_UNDER) {
		k->state = SH_ST_HINT;
		g->hint_req = 1;
	} else {
		k->state = 0;
	}
	p->selected = 0;
	Event(g, SH_EV_MESSAGE, (uint8_t) -1, 0);
	Event(g, SH_EV_SE, SH_SE_DESELECT, -1);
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

// sub_06043294: the cells and records cleared, the floor and the scan
// back; the face grid survives for the same deal.
static void SameDeal(sh_classic_t *g)
{
	ClearCells(g);
	Floor(g);
	ResetRecords(g);
	ScanReset(g);
	g->gw_build_count = 0;
	g->board.player[0].selected = 0;
}

static void BuildDone(sh_classic_t *g)
{
	g->state = SH_CL_PLAY;
	g->changed = 1;
	g->hint_req = 0;
	g->hint_lit = 0;
	g->snapshots = 0;
	g->board.player[0].selected = 0;
	if (g->go == 1) {
		g->go = 2;
		sh_cursor_slide_home(&g->cursor);
	}
	if (g->timer)
		sh_timer_op(g->timer, 4, 0);
}

// --- the interface ----------------------------------------------------------------

void sh_greatwall_start(sh_classic_t *g, const uint32_t layout[GW_LAYOUT_WORDS],
                        sh_rng_t *rng, unsigned shuffle_option, int free_mode)
{
	memset(g, 0, sizeof *g);
	g->mode = 1;
	g->free_mode = (uint8_t) free_mode;
	g->layout = layout;
	g->rng = rng;
	g->shuffle_option = (uint8_t) shuffle_option;
	g->board.origin_x = 0x28;
	g->board.origin_y = (int16_t) (free_mode ? 0x2F : 0x2B);
	g->board.player[0].index = 0;
	g->help = 2;
	g->back = 2;
	g->boxes_on = (uint8_t) (!g->free_mode);
	ResetRecords(g);
	sh_cursor_init(&g->cursor, 0, 1);
}

void sh_greatwall_register(sh_classic_t *g)
{
	Deal(g);
	g->rate = 1;
	g->registered = 1;
	g->state = SH_CL_BUILDUP;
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

void sh_greatwall_go(sh_classic_t *g)
{
	if (g->timer)
		sh_timer_op(g->timer, 2, 0);
	if (g->go == 0)
		g->go = 1;
}

void sh_greatwall_board_result(sh_classic_t *g, int result)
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
			if (result == 1)
				SameDeal(g);
			else
				Deal(g);
			g->hint_req = 0;
			g->hint_lit = 0;
			g->undo_req = 0;
			g->snapshots = 0;
			RestartHud(g);
			Event(g, SH_EV_RESTART, result, -1);
		}
		break;
	default:
		break;
	}
}

void sh_greatwall_debug_clear(sh_classic_t *g)
{
	unsigned f;

	for (f = 0; f < SH_TILES; ++f) {
		int16_t c = g->board.tile[f].cell;

		if (c >= 0 && !(g->board.cell[c].state & SH_ST_DYING)) {
			g->board.cell[c].state = (uint8_t) (SH_ST_SEL_P1 | SH_ST_DYING);
			g->board.tile[f].death = 0;
			g->board.tile[f].playing = 0;
		}
	}
	g->board.player[0].selected = 0;
	g->gw_pending = 1;
	g->changed = 1;
}

void sh_greatwall_debug_stuck(sh_classic_t *g)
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
	g->board.player[0].selected = 0;
	g->changed = 1;
}

// The frame: the stage body sub_06041D28 (the free body sub_0604240E
// differs in what the port does not reach: the WinBox items).
void sh_greatwall_frame(sh_classic_t *g, const sh_cursor_in_t *in, uint32_t game_frame)
{
	g->nevents = 0;
	switch (g->state) {
	case SH_CL_BUILDUP:
		if (g->registered && !BuildOne(g))
			BuildDone(g);
		break;
	case SH_CL_PLAY:
		// the timer runs while nothing falls or dies; Start opens the
		// pause board only then
		if (g->timer)
			sh_timer_op(g->timer, (g->gw_pending || g->gw_falling) ? 5 : 4, 0);
		if (!g->free_mode && in->start == 0 && !g->gw_pending && !g->gw_falling) {
			if (g->timer)
				sh_timer_op(g->timer, 5, 0);
			g->state = SH_CL_PAUSED;
			g->face_down = 1;
			Event(g, SH_EV_PAUSE, 0, -1);
			break;
		}
		// the free body (sub_0604240E): Start with nothing falling or dying
		// and tiles on the wall opens WinBox(2), its state 5
		if (g->free_mode && in->start == 0 && !g->gw_pending && !g->gw_falling && g->board.left != 0) {
			g->state = SH_CL_MENU;
			g->menu_open = 1;
			Event(g, SH_EV_MENU, 0, -1);
			break;
		}
		if (!g->undo_req) {
			if (in->pick == 0)
				Pick(g);
			else {
				g->cursor.in.picking = 0;
				if (in->cancel == 0)
					Cancel(g);
			}
		}
		Hints(g);
		Undo(g);
		if (g->state == SH_CL_PLAY) {
			int st = Status(g);

			if (st == 0) {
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
		Collapse(g);
		// the drawer's landing puff and the board's bounce (sub_0604288C):
		// a fresh landing sets the speed 3.0 - 2.0 / landings, decaying 2.0
		// a frame while the offset stays above zero
		if (g->gw_landings) {
			g->gw_bounce_v = 0x30000 - 0x20000 / (int32_t) g->gw_landings;
			g->gw_landings = 0;
			Event(g, SH_EV_SE, 0x3C, -1);
		}
		g->gw_bounce += g->gw_bounce_v;
		if (g->gw_bounce <= 0) {
			g->gw_bounce = 0;
			g->gw_bounce_v = 0;
		} else {
			g->gw_bounce_v -= 0x20000;
		}
		// then the drawer's dying count and removals (sub_06042A58 runs
		// after the body: the pick's frame is the first counted one)
		Animate(g);
		break;
	case SH_CL_CLEARED:
		if (--g->countdown < 0 && !ClearOne(g)) {
			Event(g, SH_EV_REVEAL, 0x32, -1);
			if (g->free_mode) {
				Event(g, SH_EV_MESSAGE, 6, -1);
				g->state = SH_CL_WAIT;       // the free body waits for Start
			} else
				g->state = SH_CL_DONE;
		}
		break;
	case SH_CL_NOMOVES:
		if (--g->countdown <= 0) {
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
	Shadow(g);
	sh_cursor_frame(&g->cursor, in, game_frame);
}

void sh_greatwall_restart(sh_classic_t *g, int same)
{
	if (same)
		SameDeal(g);
	else
		Deal(g);
	g->state = SH_CL_BUILDUP;
	g->gw_pending = 0;
	g->gw_falling = 0;
	g->gw_landings = 0;
	g->gw_bounce = 0;
	g->gw_bounce_v = 0;
}
