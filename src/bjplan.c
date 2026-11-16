// Shanghai: Triple Threat for the Casio Loopy
// Copyright (C) 2026 Derek Quenneville
// SPDX-License-Identifier: GPL-2.0-or-later
//
// Beijing's planner (bjplan.h). The grid is the board's own 10 x 17 cells
// (BJ_CELL), each a kind 0..35 or one of three markers. The search is
// depth first over at most CANDS moves a position, best first by a score,
// with the positions already found to lead nowhere remembered by hash.
//
// It fits in some 3 KB: the cartridge's RAM is nearly full. Only the
// position under study is kept, with its candidates; going back a level,
// the position is rebuilt by replaying the path from the start and its
// candidates generated again -- in the same order, the restarts' jitter
// being seeded by the round and the depth. Everything lives in statics:
// the SH-1's stack is 8 KB.

#include <string.h>

#include "bjplan.h"
#include "beijing.h"

#define EMPTY 0xFF
#define WALL 0xFE              // a wall tile: stops a push, closes a side
#define EDGE 0xFD              // the border: stops a push, a side open
#define TILE(v) ((v) < SH_KINDS)
#define CANDS 24
#define DEAD_BITS 9
#define SLICE 20000ul          // positions a search, before a restart in another order

static uint8_t root[BJ_GRID], cur[BJ_GRID], nxt[BJ_GRID], scratch[BJ_GRID];
static sh_bjmove_t cand[CANDS];
static int16_t cand_score[CANDS];
static uint8_t ncand, next[SH_BJPLAN_MAX + 1];
static uint32_t dead[1u << DEAD_BITS];
static unsigned long visited;
static uint32_t jitter;        // 0 the plain order; else the LCG of a restart's depth

// The search in progress (sh_bjplan_begin / sh_bjplan_run).
static struct {
	int8_t state;              // 1 searching, 2 a round to start, -1 failed, 3 planned
	int depth, round, n;
	unsigned long budget, slice_end;
	sh_bjmove_t *moves;
} run;

static int Jitter(void)
{
	if (!jitter)
		return 0;
	jitter = jitter * 1103515245u + 12345u;
	return (int) ((jitter >> 16) % 7);
}

static const int8_t step[4] = { -BJ_STRIDE, 1, BJ_STRIDE, -1 };

static int Open(uint8_t v)
{
	return v == EMPTY || v == EDGE;
}

static int Free(const uint8_t *k, int c)
{
	return TILE(k[c]) && (Open(k[c - 1]) || Open(k[c + 1]));
}

// A tile left the last of its kind goes; the tiles left.
static int Orphans(uint8_t *k)
{
	uint8_t count[SH_KINDS];
	int c, n = 0;

	memset(count, 0, sizeof count);
	for (c = 0; c < BJ_GRID; ++c)
		if (TILE(k[c]))
			count[k[c]]++;
	for (c = 0; c < BJ_GRID; ++c)
		if (TILE(k[c])) {
			if (count[k[c]] == 1)
				k[c] = EMPTY;
			else
				++n;
		}
	return n;
}

// The same-kind group through c (orthogonal), cleared; its size.
static int Group(uint8_t *k, int c, uint8_t kind)
{
	int d, n = 1;

	k[c] = EMPTY;
	for (d = 0; d < 4; ++d)
		if (k[c + step[d]] == kind)
			n += Group(k, c + step[d], kind);
	return n;
}

// One cell of a push: the block from c to the first empty cell moves on;
// the picked tile's new cell, or -1 when a wall or the border is first.
static int PushOne(uint8_t *k, int c, int d)
{
	int s = step[d], p = c;

	while (TILE(k[p]))
		p += s;
	if (k[p] != EMPTY)
		return -1;
	for (; p != c; p -= s)
		k[p] = k[p - s];
	k[c] = EMPTY;
	return c + s;
}

// The release at c: every block tile touching its kind takes its group
// away (counted from a copy, so the groups are found as they stand); the
// tiles removed, 0 when nothing matched (the block returns).
static int Release(uint8_t *k, int c, int d)
{
	int s = step[d], p, n = 0;

	memcpy(scratch, k, BJ_GRID);
	for (p = c; TILE(k[p]); p += s) {
		uint8_t kind = k[p];
		int e, touches = 0;

		if (scratch[p] == EMPTY)
			continue;                 // gone with an earlier tile's group
		for (e = 0; e < 4; ++e)
			if (scratch[p + step[e]] == kind)
				touches = 1;
		if (touches)
			n += Group(scratch, p, kind);
	}
	if (n)
		memcpy(k, scratch, BJ_GRID);
	return n;
}

static uint32_t Hash(const uint8_t *k)
{
	uint32_t h = 2166136261u;
	int c;

	for (c = 0; c < BJ_GRID; ++c)
		h = (h ^ k[c]) * 16777619u;
	return h | 1;
}

static void Keep(const sh_bjmove_t *m, int score)
{
	int n = ncand, i;

	if (n == CANDS && score <= cand_score[n - 1])
		return;
	if (n < CANDS)
		++n;
	for (i = n - 1; i > 0 && cand_score[i - 1] < score; --i) {
		cand[i] = cand[i - 1];
		cand_score[i] = cand_score[i - 1];
	}
	cand[i] = *m;
	cand_score[i] = (int16_t) score;
	ncand = (uint8_t) n;
}

// The pushes of the tile at c in direction d, along its line alone: the
// line's cells to the first wall or border (index j at c + j * step),
// the tiles' places on it; pushed k cells, tile i lands at max(its
// place, the one before it + 1) -- the block gathering what it meets --
// and the push holds while the last tile moved stays short of the stop.
// The block is the run from the picked tile; a block tile with its kind
// beside it (along the line as laid now, or across it, unchanged) is a
// match. Each distance with one is kept, scored by the matching tiles.
static void Pushes(const uint8_t *k, int c, int d)
{
	int s = step[d], side = step[(d + 1) & 3];
	uint8_t kind[17];
	int8_t at[17], to[17];
	int stop, ntile = 0, j, dist;
	sh_bjmove_t m;

	for (j = 0; ; ++j) {
		uint8_t v = k[c + j * s];

		if (!TILE(v) && v != EMPTY)
			break;
		if (TILE(v)) {
			kind[ntile] = v;
			at[ntile++] = (int8_t) j;
		}
	}
	stop = j;
	for (dist = 1; dist < stop; ++dist) {
		int i, run_len, hits = 0;

		to[0] = (int8_t) dist;
		for (i = 1; i < ntile; ++i)
			to[i] = (int8_t) (at[i] > to[i - 1] ? at[i] : to[i - 1] + 1);
		for (run_len = 1; run_len < ntile && to[run_len] == to[run_len - 1] + 1; ++run_len)
			;
		if (to[run_len - 1] >= stop)
			break;
		for (i = 0; i < run_len; ++i) {
			int p = c + to[i] * s;
			uint8_t v = kind[i];

			if ((i > 0 && kind[i - 1] == v) || (i + 1 < ntile && to[i + 1] == to[i] + 1 && kind[i + 1] == v) ||
			    k[p + side] == v || k[p - side] == v)
				++hits;
		}
		if (hits) {
			m.cell = (uint8_t) c;
			m.other = 0;
			m.dir = (int8_t) d;
			m.dist = (uint8_t) dist;
			Keep(&m, hits * 6 + 2 - dist + Jitter());
		}
	}
}

// The position's moves into cand[], the best CANDS of them, scored by the
// tiles they take (a push's a little more, the shorter the better); the
// jitter of a restart seeded by its round and the depth, so a level's
// candidates come out the same when they are generated again.
static void Moves(const uint8_t *k, int depth)
{
	uint8_t free_at[SH_KINDS][4], nfree[SH_KINDS];
	sh_bjmove_t m;
	int c, d, kind, i, j;

	jitter = run.round ? 0x9E3779B9u * (uint32_t) run.round + 0x85EBCA6Bu * (uint32_t) depth : 0;
	ncand = 0;
	memset(nfree, 0, sizeof nfree);
	for (c = BJ_ORIGIN; c < BJ_ORIGIN + BJ_ROWS * BJ_STRIDE; ++c) {
		if (!TILE(k[c]))
			continue;
		if (Free(k, c) && nfree[k[c]] < 4)
			free_at[k[c]][nfree[k[c]]++] = (uint8_t) c;
		for (d = 0; d < 4; ++d)
			Pushes(k, c, d);
	}
	for (kind = 0; kind < SH_KINDS; ++kind)
		for (i = 0; i < nfree[kind]; ++i)
			for (j = i + 1; j < nfree[kind]; ++j) {
				m.cell = free_at[kind][i];
				m.other = free_at[kind][j];
				m.dir = -1;
				m.dist = 0;
				Keep(&m, 8 + Jitter());
			}
}

// The move made on k in place; the tiles left.
static int Apply(uint8_t *k, const sh_bjmove_t *m)
{
	if (m->dir < 0) {
		k[m->cell] = EMPTY;
		k[m->other] = EMPTY;
	} else {
		int p = m->cell, i;

		for (i = 0; i < m->dist; ++i)
			p = PushOne(k, p, m->dir);
		Release(k, p, m->dir);
	}
	return Orphans(k);
}

// The position after the path's first `depth` moves, into k.
static void Replay(uint8_t *k, int depth)
{
	int i;

	memcpy(k, root, BJ_GRID);
	for (i = 0; i < depth; ++i)
		Apply(k, &run.moves[i]);
}

unsigned long sh_bjplan_visited(void)
{
	return visited;
}

// Up to `quota` more positions of the depth-first search under way (cur
// the position at run.depth, cand[] its candidates, next[] each level's
// next one): 1 when it ended (run.n moves, or failed), 0 to go on.
static int Search(unsigned quota)
{
	unsigned long stop = visited + quota;

	for (;;) {
		int depth = run.depth;

		if (visited >= stop)
			return 0;
		if (next[depth] < ncand && visited < run.slice_end) {
			const sh_bjmove_t *m = &cand[next[depth]++];
			int left;
			uint32_t h;

			memcpy(nxt, cur, BJ_GRID);
			left = Apply(nxt, m);
			++visited;
			run.moves[depth] = *m;
			if (left == 0) {
				run.n = depth + 1;
				return 1;
			}
			if (depth + 1 >= SH_BJPLAN_MAX)
				continue;
			h = Hash(nxt);
			if (dead[h & ((1u << DEAD_BITS) - 1)] == h)
				continue;
			run.depth = depth + 1;
			next[depth + 1] = 0;
			memcpy(cur, nxt, BJ_GRID);
			Moves(cur, depth + 1);
			continue;
		}
		if (visited >= run.slice_end) {
			run.n = -1;
			return 1;
		}
		// every move kept from here fails
		{
			uint32_t h = Hash(cur);

			dead[h & ((1u << DEAD_BITS) - 1)] = h;
		}
		if (depth == 0) {
			run.n = -1;
			return 1;
		}
		// back a level: its position rebuilt, its candidates again
		run.depth = depth - 1;
		Replay(cur, depth - 1);
		Moves(cur, depth - 1);
	}
}

int sh_bjplan_run(unsigned quota)
{
	while (quota && (run.state == 1 || run.state == 2)) {
		unsigned long before = visited;

		if (run.state == 2) {
			// the plain order first, then restarts with the scores
			// jittered: a long search stuck under one bad early move does
			// worse than several short ones
			if (visited >= run.budget) {
				run.state = -1;
				break;
			}
			run.slice_end = visited + SLICE < run.budget ? visited + SLICE : run.budget;
			run.depth = 0;
			next[0] = 0;
			memset(dead, 0, sizeof dead);
			memcpy(cur, root, BJ_GRID);
			Moves(cur, 0);
			run.state = 1;
		}
		if (Search(quota)) {
			if (run.n >= 0) {
				run.state = 3;
				break;
			}
			++run.round;
			run.state = 2;
		}
		quota -= (unsigned) (visited - before) < quota ? (unsigned) (visited - before) : quota;
	}
	return run.state == 3 ? run.n : run.state == -1 ? -1 : -2;
}

static void Load(const sh_classic_t *g, uint8_t *k)
{
	int c;

	for (c = 0; c < BJ_GRID; ++c) {
		int row = BJ_ROW(c), col = BJ_COL(c);
		uint8_t f = g->board.cell[c].face;

		if (row < 0 || row >= BJ_ROWS || col < 0 || col >= BJ_COLS)
			k[c] = EDGE;
		else if (f == BJ_WALL)
			k[c] = WALL;
		else if (f)
			k[c] = (uint8_t) sh_kind(f);
		else
			k[c] = EMPTY;
	}
}

int sh_bjplan_expect(const sh_classic_t *g, int done)
{
	if (run.state != 3 || done < 0 || done > run.n)
		return 0;
	Load(g, nxt);
	Replay(cur, done);
	return memcmp(nxt, cur, BJ_GRID) == 0;
}

int sh_bjplan_first(const sh_classic_t *g, sh_bjmove_t *m)
{
	Load(g, cur);
	run.round = 0;
	Moves(cur, 0);
	if (!ncand)
		return 0;
	*m = cand[0];
	return 1;
}

void sh_bjplan_begin(const sh_classic_t *g, sh_bjmove_t moves[SH_BJPLAN_MAX], unsigned long budget)
{
	Load(g, root);
	visited = 0;
	run.moves = moves;
	run.budget = budget;
	run.round = 0;
	run.n = 0;
	run.state = Orphans(root) == 0 ? 3 : 2;
}

int sh_bjplan(const sh_classic_t *g, sh_bjmove_t moves[SH_BJPLAN_MAX], unsigned long budget)
{
	int n;

	sh_bjplan_begin(g, moves, budget);
	while ((n = sh_bjplan_run(4096)) == -2)
		;
	return n;
}
