// Shanghai: Triple Threat for the Casio Loopy
// Copyright (C) 2026 Derek Quenneville
// SPDX-License-Identifier: GPL-2.0-or-later
//
// The Classic board, transcribed from the original (addresses in the
// comments).
//

#include <string.h>

#include "board.h"

// The kind order of the face list (0x060689F8, sub_060396F0): the 15
// three-point kinds first, then the rest.
static const uint8_t kind_order[SH_KINDS] = {
	0, 8, 9, 17, 18, 26, 27, 28, 29, 30, 31, 32, 33, 34, 35,
	1, 2, 3, 4, 5, 6, 7, 10, 11, 12, 13, 14, 15, 16,
	19, 20, 21, 22, 23, 24, 25
};

// (r * n) >> 16: the original's scaling of a 16-bit draw.
static unsigned Draw(sh_rng_t *rng, unsigned n)
{
	return (sh_rng_next(rng) * n) >> 16;
}

// sub_06040480: the generation-time free test, in layer, row, col scan
// order. A cell with a face (or id), not dying, with nothing in the nine
// cells above it (or on layer 4), and with one side's three cells clear.
static int GenFree(const sh_board_t *b, unsigned c, int layer)
{
	const sh_cell_t *k = &b->cell[c];
	int left_clear = 1, right_clear = 1;
	int d;

	if (k->face == 0 || (k->state & 0x38) == SH_ST_DYING)
		return 0;
	if (layer < SH_LAYERS - 1) {
		for (d = -1; d <= 1; ++d) {
			int e;

			for (e = -1; e <= 1; ++e)
				if (b->cell[c + SH_GRID_LAYER + d * SH_GRID_COLS + e].face)
					return 0;
		}
	}
	for (d = -1; d <= 1; ++d) {
		if (b->cell[c + d * SH_GRID_COLS - 2].face)
			left_clear = 0;
		if (b->cell[c + d * SH_GRID_COLS + 2].face)
			right_clear = 0;
	}
	return left_clear || right_clear;
}

unsigned sh_board_free_list(sh_board_t *b)
{
	unsigned n = 0;
	int layer, row, col;

	for (layer = 0; layer < SH_LAYERS; ++layer)
		for (row = 0; row < SH_LAYOUT_ROWS; ++row)
			for (col = 0; col < SH_LAYOUT_COLS; ++col) {
				unsigned c = SH_CELL(layer, row, col);

				if (GenFree(b, c, layer))
					b->freelist[n++] = (uint16_t) c;
			}
	b->freelist[n] = 0xFFFF;
	return n;
}

// sub_06040D5C 0x06040F14..: the play-time test, where a dying tile does
// not block a side.
int sh_board_is_free(const sh_board_t *b, unsigned c)
{
	int layer = (int) ((c - SH_GRID_ORIGIN) / SH_GRID_LAYER);
	int left_clear = 1, right_clear = 1;
	int d, e;

	if (layer < SH_LAYERS - 1) {
		for (d = -1; d <= 1; ++d)
			for (e = -1; e <= 1; ++e)
				if (b->cell[c + SH_GRID_LAYER + d * SH_GRID_COLS + e].face)
					return 0;
	}
	for (d = -1; d <= 1; ++d) {
		const sh_cell_t *l = &b->cell[c + d * SH_GRID_COLS - 2];
		const sh_cell_t *r = &b->cell[c + d * SH_GRID_COLS + 2];

		if (l->face && !(l->state & SH_ST_DYING))
			left_clear = 0;
		if (r->face && !(r->state & SH_ST_DYING))
			right_clear = 0;
	}
	return left_clear || right_clear;
}

// sub_060396F0(buf, N): the face list -- 36 quads in kind order, 100 quad
// swaps, then 25 * option pair swaps.
void sh_board_facelist(uint8_t *list, unsigned n, sh_rng_t *rng, unsigned option)
{
	unsigned k, j, i;

	for (k = 0; k < SH_KINDS; ++k)
		for (j = 0; j < 4; ++j)
			list[4 * k + j] = (uint8_t) (kind_order[k] * 4 + j + 1);
	if (n > 3) {
		unsigned nq = n / 4;
		unsigned np = n / 2;
		unsigned swaps = 25 * option;

		for (i = 0; i < 100; ++i) {
			unsigned a = Draw(rng, nq);
			unsigned c = Draw(rng, nq - 1);
			uint8_t t[4];

			if (c == a)
				++c;
			memcpy(t, &list[a * 4], 4);
			memcpy(&list[a * 4], &list[c * 4], 4);
			memcpy(&list[c * 4], t, 4);
		}
		for (i = 0; i < swaps; ++i) {
			unsigned a = Draw(rng, np);
			unsigned c = Draw(rng, np - 1);
			uint8_t t[2];

			if (c == a)
				++c;
			memcpy(t, &list[a * 2], 2);
			memcpy(&list[a * 2], &list[c * 2], 2);
			memcpy(&list[c * 2], t, 2);
		}
	}
}

static void FaceList(sh_board_t *b, unsigned n, sh_rng_t *rng, unsigned option)
{
	sh_board_facelist(b->facelist, n, rng, option);
}

// sub_0604026C.
void sh_board_deal(sh_board_t *b, const uint32_t layout[SH_LAYOUT_WORDS],
                   sh_rng_t *rng, unsigned option)
{
	unsigned n, i, k;

	memset(b->facegrid, 0, sizeof b->facegrid);
	for (i = 0; i < SH_TILES; ++i) {
		b->tile[i].death = 0;
		b->tile[i].cell = -1;
		b->tile[i].vis = 0;
		b->tile[i].points = 0;
	}
	b->left = 0;
restart:
	memset(b->cell, 0, sizeof b->cell);
	n = 0;
	{
		int layer, row, col;

		for (layer = 0; layer < SH_LAYERS; ++layer)
			for (row = 0; row < SH_LAYOUT_ROWS; ++row) {
				uint32_t w = layout[layer * SH_LAYOUT_ROWS + row];

				for (col = 0; col < SH_LAYOUT_COLS; ++col)
					if (w & (1u << (31 - col)))
						b->cell[SH_CELL(layer, row, col)].face = (uint8_t) ++n;
			}
	}
	b->ntiles = (uint8_t) n;
	k = 0;
	{
		unsigned pairs_left = n / 2;
		// The cells the layout fills, in the free list's scan order: each
		// pair's list is the same test over these alone, not over the
		// whole grid (sub_06040480's scan visits some 2,500 cells for at
		// most 144 tiles, and the deal ran it 72 times: about a second on
		// the console). The same cells in the same order: the same list.
		uint16_t occ[SH_TILES];
		uint8_t occ_layer[SH_TILES];
		unsigned nocc = 0;
		int layer, row, col;

		for (layer = 0; layer < SH_LAYERS; ++layer)
			for (row = 0; row < SH_LAYOUT_ROWS; ++row)
				for (col = 0; col < SH_LAYOUT_COLS; ++col) {
					unsigned c = SH_CELL(layer, row, col);

					if (b->cell[c].face && nocc < SH_TILES) {
						occ[nocc] = (uint16_t) c;
						occ_layer[nocc++] = (uint8_t) layer;
					}
				}
		while (pairs_left > 0) {
			unsigned m = 0;
			unsigned a, c, j;

			for (j = 0; j < nocc; ++j)
				if (GenFree(b, occ[j], occ_layer[j]))
					b->freelist[m++] = occ[j];
			b->freelist[m] = 0xFFFF;

			if (m < 2)
				goto restart;
			a = Draw(rng, m);
			c = Draw(rng, m - 1);
			if (c == a)
				++c;
			b->pairs[k++] = b->freelist[a];
			b->cell[b->freelist[a]].face = 0;
			b->pairs[k++] = b->freelist[c];
			b->cell[b->freelist[c]].face = 0;
			--pairs_left;
		}
	}
	FaceList(b, n, rng, option);
	for (i = 0; i < n; ++i)
		b->facegrid[b->pairs[i]] = b->facelist[i];
}

void sh_board_place_all(sh_board_t *b)
{
	unsigned c;

	memset(b->cell, 0, sizeof b->cell);
	b->left = 0;
	for (c = 0; c < SH_GRID_CELLS; ++c) {
		uint8_t f = b->facegrid[c];

		if (f) {
			b->cell[c].face = f;
			b->tile[f - 1].cell = (int16_t) c;
			b->tile[f - 1].death = 0;
			++b->left;
		}
	}
}

// sub_06040D5C 0x06040E60..: cursor position -> cell, or -1.
int sh_board_hit(const sh_board_t *b, int x, int y)
{
	int rx = x - b->origin_x + 0x18;
	int ry = y - b->origin_y + 0x1C;
	int layer;

	for (layer = SH_LAYERS - 1; layer >= 0; --layer) {
		if (rx < 0 || ry < 0)
			return -1;
		if (rx < 256 && ry < 170) {
			int c = rx / 8, r = ry / 10;
			int base = SH_GRID_ORIGIN + layer * SH_GRID_LAYER + r * SH_GRID_COLS + c;
			static const int tries[4] = { 0, -1, -0x23, -0x22 };
			int t;

			for (t = 0; t < 4; ++t)
				if (b->cell[base + tries[t]].face)
					return base + tries[t];
		}
		rx -= 4;
		ry -= 4;
	}
	return -1;
}

sh_pick_t sh_board_pick(sh_board_t *b, sh_player_t *p, int c)
{
	sh_cell_t *k;
	uint8_t mine = p->index ? SH_ST_SEL_P2 : SH_ST_SEL_P1;

	if (c < 0)
		return SH_PICK_NONE;
	k = &b->cell[c];
	if ((k->state & 0x38) == SH_ST_DYING)
		return SH_PICK_NONE;          // silently ignored
	if (!sh_board_is_free(b, (unsigned) c) || (k->state & SH_ST_SEL))
		return SH_PICK_REJECT;
	if (p->selected == 0) {
		k->state = (uint8_t) (mine | (k->state & SH_ST_HINT ? SH_ST_HINT_UNDER : 0));
		p->selected = k->face;
		return SH_PICK_SELECT;
	}
	if (sh_kind(k->face) == sh_kind(p->selected)) {
		sh_tile_t *t1 = &b->tile[p->selected - 1];
		sh_cell_t *k1 = &b->cell[t1->cell];

		k1->state = (uint8_t) (mine | SH_ST_DYING);
		k->state = (uint8_t) (mine | SH_ST_DYING);
		t1->death = 0;
		b->tile[k->face - 1].death = 0;
		p->selected_last = p->selected;
		p->selected = 0;
		return SH_PICK_MATCH;
	}
	return SH_PICK_MISMATCH;
}

void sh_board_cancel(sh_board_t *b, sh_player_t *p)
{
	if (p->selected) {
		sh_cell_t *k = &b->cell[b->tile[p->selected - 1].cell];

		k->state = (k->state & SH_ST_HINT_UNDER) ? SH_ST_HINT : 0;
		p->selected = 0;
	}
}

void sh_board_remove_dying(sh_board_t *b)
{
	unsigned c;

	for (c = 0; c < SH_GRID_CELLS; ++c) {
		sh_cell_t *k = &b->cell[c];

		if (k->face && (k->state & 0x38) == SH_ST_DYING) {
			b->tile[k->face - 1].cell = -1;
			b->tile[k->face - 1].death = -1;
			k->face = 0;
			k->state = 0;
			--b->left;
		}
	}
}

// sub_06040786.
int sh_board_status(sh_board_t *b)
{
	unsigned n = sh_board_free_list(b);
	uint8_t count[SH_KINDS];
	unsigned i;

	if (n == 0)
		return 0;
	memset(count, 0, sizeof count);
	for (i = 0; i < n; ++i)
		if (++count[sh_kind(b->cell[b->freelist[i]].face)] >= 2)
			return -1;
	return 1;
}

// sub_0603FF8C: the visibility bits of every tile from its neighbours,
// into tile[].vis. Offsets are the original's byte offsets from the
// cell (4 bytes a cell, 0x88 a row, 0x908 a layer), read as (layer,
// row, col) deltas: the sixteen cells of the layer above that can cover
// a quarter of this tile, and the same-layer neighbours two columns
// right and two rows down that cover its 3D edges. The result: 0x10 the
// face shows, 0x08/0x04 the right edge's halves, 0x02/0x01 the bottom
// edge's, exactly as the drawer's edge tables are indexed.
static int Occ(const sh_board_t *b, unsigned c, int dl, int dr, int dc)
{
	return b->cell[c + dl * SH_GRID_LAYER + dr * SH_GRID_COLS + dc].face != 0;
}

static void VisibilityRange(sh_board_t *b, int r0, int r1, int c0, int c1)
{
	int layer, row, col;

	if (r0 < 0) r0 = 0;
	if (c0 < 0) c0 = 0;
	if (r1 > SH_LAYOUT_ROWS) r1 = SH_LAYOUT_ROWS;
	if (c1 > SH_LAYOUT_COLS) c1 = SH_LAYOUT_COLS;
	for (layer = 0; layer < SH_LAYERS; ++layer)
		for (row = r0; row < r1; ++row)
			for (col = c0; col < c1; ++col) {
				unsigned c = SH_CELL(layer, row, col);
				unsigned m = 0;
				int right_up = 0, bottom_left = 0;
				uint8_t v = 0;

				if (!b->cell[c].face)
					continue;
				if (layer < SH_LAYERS - 1) {
					if (Occ(b, c, 1, -1, -1)) m |= 0xCC00;
					if (Occ(b, c, 1, -1, 0)) m |= 0x6600;
					if (Occ(b, c, 1, -1, 1)) { m |= 0x3300; right_up = 1; }
					if (Occ(b, c, 1, 0, -1)) m |= 0xCC0;
					if (Occ(b, c, 1, 0, 0)) m |= 0x660;
					if (Occ(b, c, 1, 0, 1)) { m |= 0x330; right_up = 1; }
					if (Occ(b, c, 1, 0, 2)) { m |= 0x110; right_up = 1; }
					if (Occ(b, c, 1, -1, 2)) right_up = 1;
					if (Occ(b, c, 1, 1, -1)) { m |= 0xCC; bottom_left = 1; }
					if (Occ(b, c, 1, 1, 0)) { m |= 0x66; bottom_left = 1; }
					if (Occ(b, c, 1, 1, 1)) m |= 0x33;
					if (Occ(b, c, 1, 1, 2)) m |= 0x11;
					if (Occ(b, c, 1, 2, 1)) { m |= 6; bottom_left = 1; }
					if (Occ(b, c, 1, 2, 0)) bottom_left = 1;
					if (Occ(b, c, 1, 2, 2)) m |= 3;
					if (Occ(b, c, 1, 2, 3)) m |= 1;
				}
				if (Occ(b, c, 0, -1, 2)) right_up = 1;
				if (Occ(b, c, 0, 0, 2)) { m |= 0x111; right_up = 1; }
				if (Occ(b, c, 0, 1, 2)) m |= 0x11;
				if (Occ(b, c, 0, 2, -1)) bottom_left = 1;
				if (Occ(b, c, 0, 2, 0)) { m |= 7; bottom_left = 1; }
				if (Occ(b, c, 0, 2, 1)) m |= 3;
				if (Occ(b, c, 0, 2, 2)) m |= 1;
				if ((m & 0x660) != 0x660) v |= 0x10;
				if (!right_up) v |= 4;
				if ((m & 0x11) != 0x11) v |= 8;
				if (!bottom_left) v |= 1;
				if ((m & 3) != 3) v |= 2;
				b->tile[b->cell[c].face - 1].vis = v;
			}
}

void sh_board_visibility(sh_board_t *b)
{
	VisibilityRange(b, 0, SH_LAYOUT_ROWS, 0, SH_LAYOUT_COLS);
}

// The bits a change at cell `c` can affect: a tile reads cells up to two
// rows and three columns away on its own and the next layer; the tiles
// that read `c` lie within that reach the other way (the layer offset
// shifts by one cell at most).
void sh_board_visibility_near(sh_board_t *b, unsigned c)
{
	int row = (int) (((c - SH_GRID_ORIGIN) % SH_GRID_LAYER) / SH_GRID_COLS);
	int col = (int) ((c - SH_GRID_ORIGIN) % SH_GRID_COLS);

	VisibilityRange(b, row - 3, row + 4, col - 4, col + 5);
}

// sub_060408A0.
void sh_board_hint_light(sh_board_t *b)
{
	uint8_t count[SH_KINDS];
	unsigned n, i;

	memset(count, 0, sizeof count);
	n = sh_board_free_list(b);
	for (i = 0; i < n; ++i)
		++count[sh_kind(b->cell[b->freelist[i]].face)];
	for (i = 0; i < n; ++i) {
		sh_cell_t *k = &b->cell[b->freelist[i]];
		unsigned kind = sh_kind(k->face);
		int p;

		if (count[kind] < 2)
			continue;
		if (k->state & SH_ST_SEL) {
			k->state |= SH_ST_HINT_UNDER;
			continue;
		}
		k->state = SH_ST_HINT;
		for (p = 0; p < 2; ++p)
			if (b->player[p].selected && sh_kind(b->player[p].selected) == kind)
				k->state |= SH_ST_HINT_UNDER;
	}
}

// sub_060409BC.
void sh_board_hint_clear(sh_board_t *b)
{
	unsigned f;

	for (f = 0; f < SH_TILES; ++f) {
		sh_cell_t *k;
		uint8_t s;

		if (b->tile[f].cell < 0)
			continue;
		k = &b->cell[b->tile[f].cell];
		s = k->state;
		if (s == SH_ST_HINT || s == (SH_ST_HINT | SH_ST_HINT_UNDER))
			k->state = 0;
		else if (s == (SH_ST_SEL_P1 | SH_ST_HINT_UNDER))
			k->state = SH_ST_SEL_P1;
		else if (s == (SH_ST_SEL_P2 | SH_ST_HINT_UNDER))
			k->state = SH_ST_SEL_P2;
	}
}

// sub_06040A30's board part: a face's cell, or -1 when off the board or
// dying.
void sh_board_snapshot(const sh_board_t *b, sh_snapshot_t *s)
{
	unsigned f;

	for (f = 0; f < SH_TILES; ++f) {
		int16_t c = b->tile[f].cell;

		s->cell[f] = (int16_t) ((c >= 0 && !(b->cell[c].state & SH_ST_DYING)) ? c : -1);
	}
}

// sub_06040AF4's board part.
unsigned sh_board_restore(sh_board_t *b, const sh_snapshot_t *s)
{
	unsigned f, left = 0;

	for (f = 0; f < SH_TILES; ++f) {
		int16_t c = s->cell[f];
		sh_cell_t *k;

		if (c < 0)
			continue;
		k = &b->cell[c];
		k->state = 0;
		k->face = (uint8_t) (f + 1);
		k->pstate = 0;
		k->pface = (uint8_t) (f + 1);
		b->tile[f].cell = c;
		b->tile[f].points = 0;
		++left;
	}
	b->left = (uint8_t) left;
	b->player[0].selected = 0;
	b->player[1].selected = 0;
	return left;
}
