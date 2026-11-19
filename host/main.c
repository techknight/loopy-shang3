// Shanghai: Triple Threat for the Casio Loopy
// Copyright (C) 2026 Derek Quenneville
// SPDX-License-Identifier: GPL-2.0-or-later
//
// Host harness entry point.
//
// Runs the hardware-free core natively under the sanitisers. Test data here
// is synthetic -- no disc content is embedded in this repository.
//

#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "sh.h"
#include "rng.h"
#include "save.h"
#include "greatwall.h"
#include "beijing.h"
#include "bjplan.h"
#include "autoplay.h"
#include "board.h"
#include "classic.h"

static int failures;

#define CHECK(cond)                                                       \
	do {                                                              \
		if (!(cond)) {                                            \
			printf("FAIL %s:%d: %s\n", __FILE__, __LINE__,    \
			       #cond);                                    \
			++failures;                                       \
		}                                                         \
	} while (0)

// FNV-1a over a byte string, printed as 8 hex digits: enough to pin a
// number stream in test/golden without storing it.
static uint32_t Fnv(const uint8_t *p, size_t n)
{
	uint32_t h = 2166136261u;

	while (n--)
		h = (h ^ *p++) * 16777619u;
	return h;
}

// The RNG's post-seed table and its first draws, as goldens. The table
// after sh_rng_seed(0) was checked against the original's memory under
// BizHawk (bizhawk/rng_dump.lua, 2026-09-08); the stream hash pins the
// draw routine.
static void RngGolden(FILE *out)
{
	sh_rng_t r;
	uint8_t buf[55 * 4];
	static uint8_t stream[10000 * 2];
	int k;

	sh_rng_seed(&r, 0);
	for (k = 1; k <= 55; ++k) {
		buf[(k - 1) * 4] = (uint8_t) (r.x[k] >> 24);
		buf[(k - 1) * 4 + 1] = (uint8_t) (r.x[k] >> 16);
		buf[(k - 1) * 4 + 2] = (uint8_t) (r.x[k] >> 8);
		buf[(k - 1) * 4 + 3] = (uint8_t) r.x[k];
	}
	fprintf(out, "%08X  rng.seed0.table\n", (unsigned) Fnv(buf, sizeof buf));
	for (k = 0; k < 10000; ++k) {
		uint32_t v = sh_rng_next(&r);

		stream[k * 2] = (uint8_t) (v >> 8);
		stream[k * 2 + 1] = (uint8_t) v;
	}
	fprintf(out, "%08X  rng.seed0.draws10000\n", (unsigned) Fnv(stream, sizeof stream));
}

// Compare sh_rng_seed(0)'s table with a dump of the original's memory
// (2 bytes of index, then x[0..55] big-endian, as bizhawk/rng_dump.lua
// writes it). Verification only; the dump is not committed.
static int RngCompare(const char *path)
{
	FILE *f = fopen(path, "rb");
	uint8_t d[2 + 56 * 4];
	sh_rng_t r;
	int k, bad = 0;

	if (!f || fread(d, 1, sizeof d, f) != sizeof d) {
		printf("cannot read %s\n", path);
		return 1;
	}
	fclose(f);
	sh_rng_seed(&r, 0);
	printf("dump index %u, port index %u\n", (unsigned) ((d[0] << 8) | d[1]), r.i);
	for (k = 1; k <= 55; ++k) {
		const uint8_t *p = d + 2 + k * 4;
		uint32_t v = ((uint32_t) p[0] << 24) | ((uint32_t) p[1] << 16) |
		             ((uint32_t) p[2] << 8) | p[3];

		if (v != r.x[k]) {
			if (bad < 5)
				printf("x[%d]: original %08X port %08X\n", k, v, r.x[k]);
			++bad;
		}
	}
	printf(bad ? "rng: %d of 55 differ\n" : "rng: table matches the original\n", bad);
	return bad != 0;
}

// A synthetic layout for the board tests: a 4 x 4 block of tiles on layer
// 0 plus one on layer 1 over its middle (16 + 1 tiles is odd, so a second
// upper tile is added: 18 tiles). No disc content.
static void TestLayout(uint32_t layout[SH_LAYOUT_WORDS])
{
	int r;

	memset(layout, 0, SH_LAYOUT_WORDS * sizeof layout[0]);
	for (r = 0; r < 4; ++r)
		layout[0 * SH_LAYOUT_ROWS + r * 2] = 0x55000000u;     // cols 1,3,5,7 on rows 0,2,4,6
	layout[1 * SH_LAYOUT_ROWS + 3] = 0x28000000u;              // layer 1: cols 2 and 4 on row 3
}

static void BoardTest(void)
{
	static sh_board_t b;
	uint32_t layout[SH_LAYOUT_WORDS];
	sh_rng_t r;
	unsigned i, placed = 0;
	uint8_t seen[SH_TILES + 1];

	TestLayout(layout);
	sh_rng_seed(&r, 0);
	sh_board_deal(&b, layout, &r, 0);
	CHECK(b.ntiles == 18);
	// Every position got a face, every face is 1..144, none twice.
	memset(seen, 0, sizeof seen);
	for (i = 0; i < SH_GRID_CELLS; ++i)
		if (b.facegrid[i]) {
			CHECK(b.facegrid[i] >= 1 && b.facegrid[i] <= SH_TILES);
			CHECK(!seen[b.facegrid[i]]);
			seen[b.facegrid[i]] = 1;
			++placed;
		}
	CHECK(placed == 18);
	// The removal order pairs kinds, and the generation removed them
	// from the full board in that order: playing it forward clears.
	sh_board_place_all(&b);
	CHECK(b.left == 18);
	for (i = 0; i < 18; i += 2)
		CHECK(sh_kind(b.facegrid[b.pairs[i]]) == sh_kind(b.facegrid[b.pairs[i + 1]]));
	for (i = 0; i < 18; i += 2) {
		sh_player_t p = { 0, 0, 0 };
		int c1 = b.pairs[i], c2 = b.pairs[i + 1];

		CHECK(sh_board_pick(&b, &p, c1) == SH_PICK_SELECT);
		CHECK(sh_board_pick(&b, &p, c2) == SH_PICK_MATCH);
		sh_board_remove_dying(&b);
	}
	CHECK(b.left == 0);
	CHECK(sh_board_status(&b) == 0);
}

// Compare the port's deal with a face grid dumped from the original
// (bizhawk/board_dump.lua): the original seeds 0 at boot and every draw
// since is deterministic, so some number N of draws precedes the deal.
// Try N = 0.. until the dealt grid matches; report N. Verification only.
#ifdef SH_HAVE_LAYOUTS
#include "sh_layouts.h"
static int DealCompare(int layout_index, const char *grid_path, unsigned option)
{
	static sh_board_t b;
	static uint8_t want[SH_GRID_CELLS];
	FILE *f = fopen(grid_path, "rb");
	sh_rng_t base;
	unsigned n, k;

	if (!f || fread(want, 1, sizeof want, f) != sizeof want) {
		printf("cannot read %s\n", grid_path);
		return 1;
	}
	fclose(f);
	if (layout_index < 0 || layout_index >= SH_CLASSIC_LAYOUTS) {
		printf("layout %d out of range\n", layout_index);
		return 1;
	}
	sh_rng_seed(&base, 0);
	for (n = 0; n < 200000; ++n) {
		sh_rng_t r = base;

		sh_board_deal(&b, sh_layout_classic[layout_index], &r, option);
		if (memcmp(b.facegrid, want, sizeof want) == 0) {
			printf("deal matches the original after %u draws (option %u); "
			       "RNG index after the deal %u\n", n, option, r.i);
			return 0;
		}
		(void) sh_rng_next(&base);
	}
	k = 0;
	for (n = 0; n < SH_GRID_CELLS; ++n)
		k += want[n] != 0;
	printf("no N under 200000 reproduces the grid (%u faces in the dump)\n", k);
	return 1;
}

// Deal from a dumped pre-deal RNG state (bizhawk/board_dump.lua's
// board_rng_pre.bin: the state at the end of the frame before the Classic
// record appeared) and compare with the dumped grid, trying a few extra
// draws for anything drawn earlier in the deal's frame.
static void LoadRngDump(sh_rng_t *r, const uint8_t *d)
{
	unsigned k;

	r->i = (uint16_t) ((d[0] << 8) | d[1]);
	for (k = 0; k < 56; ++k)
		r->x[k] = ((uint32_t) d[2 + k * 4] << 24) | ((uint32_t) d[3 + k * 4] << 16) |
		          ((uint32_t) d[4 + k * 4] << 8) | d[5 + k * 4];
}

static int DealFromState(int layout_index, const char *grid_path, const char *rng_path,
                         unsigned option)
{
	static sh_board_t b;
	static uint8_t want[SH_GRID_CELLS];
	uint8_t d[2 + 56 * 4];
	FILE *f;
	sh_rng_t base;
	unsigned n, k;

	f = fopen(grid_path, "rb");
	if (!f || fread(want, 1, sizeof want, f) != sizeof want)
		return 1;
	fclose(f);
	f = fopen(rng_path, "rb");
	if (!f || fread(d, 1, sizeof d, f) != sizeof d)
		return 1;
	fclose(f);
	LoadRngDump(&base, d);
	for (n = 0; n < 16; ++n) {
		sh_rng_t r = base;
		unsigned same = 0;

		sh_board_deal(&b, sh_layout_classic[layout_index], &r, option);
		for (k = 0; k < SH_GRID_CELLS; ++k)
			same += want[k] && want[k] == b.facegrid[k];
		printf("offset %u draws: %u of 144 cells identical\n", n, same);
		if (same == 144) {
			printf("deal matches the original from the dumped state (+%u draws, option %u)\n",
			       n, option);
			return 0;
		}
		(void) sh_rng_next(&base);
	}
	return 1;
}

// The same search keyed on the RNG table dumped with the grid: finds the
// draw count even when the grid differs, then shows how it differs.
static int DealDiff(int layout_index, const char *grid_path, const char *rng_path,
                    unsigned option)
{
	static sh_board_t b;
	static uint8_t want[SH_GRID_CELLS];
	uint8_t d[2 + 56 * 4];
	uint32_t wx[56];
	FILE *f;
	sh_rng_t base;
	unsigned n, k, same = 0, both = 0, kind_same = 0, pos_only = 0;

	f = fopen(grid_path, "rb");
	if (!f || fread(want, 1, sizeof want, f) != sizeof want)
		return 1;
	fclose(f);
	f = fopen(rng_path, "rb");
	if (!f || fread(d, 1, sizeof d, f) != sizeof d)
		return 1;
	fclose(f);
	for (k = 0; k < 56; ++k)
		wx[k] = ((uint32_t) d[2 + k * 4] << 24) | ((uint32_t) d[3 + k * 4] << 16) |
		        ((uint32_t) d[4 + k * 4] << 8) | d[5 + k * 4];
	sh_rng_seed(&base, 0);
	for (n = 0; n < 200000; ++n) {
		sh_rng_t r = base;

		sh_board_deal(&b, sh_layout_classic[layout_index], &r, option);
		if (memcmp(&r.x[1], &wx[1], 55 * 4) == 0)
			break;
		(void) sh_rng_next(&base);
	}
	if (n == 200000) {
		printf("no N reproduces the RNG table after the deal\n");
		return 1;
	}
	printf("RNG table matches after %u draws before the deal (option %u)\n", n, option);
	for (k = 0; k < SH_GRID_CELLS; ++k) {
		if (want[k] && b.facegrid[k]) {
			++both;
			if (want[k] == b.facegrid[k])
				++same;
			if (sh_kind(want[k]) == sh_kind(b.facegrid[k]))
				++kind_same;
		} else if (want[k] || b.facegrid[k]) {
			++pos_only;
		}
	}
	printf("cells occupied in both %u, identical face %u, same kind %u, "
	       "occupied in one only %u\n", both, same, kind_same, pos_only);
	for (k = 0; k < 8; ++k)
		printf("pair %u: original faces %u %u  port %u %u\n", k,
		       want[b.pairs[2 * k]], want[b.pairs[2 * k + 1]],
		       b.facegrid[b.pairs[2 * k]], b.facegrid[b.pairs[2 * k + 1]]);
	return 0;
}
#endif

#ifdef SH_HAVE_LAYOUTS
// The verified deal as a golden: layout 29 (the free mode's first board),
// seed 0 advanced 376 draws, shuffle option 2 -- the state the original
// was in when it dealt the free mode's board under BizHawk (2026-09-08),
// reproduced cell for cell. A hash of the dealt grid, no disc bytes.
static void DealGolden(FILE *out)
{
	static sh_board_t b;
	sh_rng_t r;
	unsigned n;

	sh_rng_seed(&r, 0);
	for (n = 0; n < 376; ++n)
		(void) sh_rng_next(&r);
	sh_board_deal(&b, sh_layout_classic[29], &r, 2);
	fprintf(out, "%08X  deal.layout29.seed0+376.opt2\n",
	        (unsigned) Fnv(b.facegrid, sizeof b.facegrid));
	fprintf(out, "%08X  deal.layout29.seed0+376.opt2.pairs\n",
	        (unsigned) Fnv((const uint8_t *) b.pairs, sizeof b.pairs));
}
#endif

// The trig the cursor's slides use. The original reads its own table
// (0x06010CD4, extracted at build time for the ROM); the host computes
// the same function to within the table's rounding until sh_tables.h
// carries the real one.
#ifdef SH_HAVE_TABLES
#include "sh_tables.h"
int32_t sh_trig_sin(uint32_t a)
{
	return (int32_t) sh_sin_table[(a >> 9) & 0x7FFF] * 4;
}
int32_t sh_trig_cos(uint32_t a)
{
	return (int32_t) sh_sin_table[((a >> 9) + 0x2000) & 0x7FFF] * 4;
}
#else
#include <math.h>
int32_t sh_trig_sin(uint32_t a)
{
	return (int32_t) lround(sin((double) (a & 0xFFFFFF) * (2.0 * 3.14159265358979 / 16777216.0)) * 16384.0) * 4;
}
int32_t sh_trig_cos(uint32_t a)
{
	return sh_trig_sin(a + 0x400000);
}
#endif

// Play a whole Classic game through the mode task: build-up, then pick
// every removal pair with the cursor teleported onto the tiles, then the
// cleared state.
static void ClassicTest(void)
{
	static sh_classic_t g;
	uint32_t layout[SH_LAYOUT_WORDS];
	sh_rng_t r;
	sh_cursor_in_t in;
	uint32_t frame = 0;
	unsigned i, k;

	TestLayout(layout);
	sh_rng_seed(&r, 0);
	memset(&in, 0, sizeof in);
	in.up = in.down = in.left = in.right = in.l = in.r = in.start = in.cancel = -1;
	in.pick = -1;
	sh_classic_start(&g, layout, &r, 0, 1);
	sh_classic_register(&g);
	sh_classic_go(&g);
	CHECK(g.state == SH_CL_BUILDUP);
	// 18 tiles: 18 build-up frames (the 19th finds nothing and starts play).
	for (i = 0; i < 18; ++i) {
		sh_classic_frame(&g, &in, frame++);
		CHECK(g.state == SH_CL_BUILDUP);
	}
	sh_classic_frame(&g, &in, frame++);
	CHECK(g.state == SH_CL_PLAY);
	CHECK(g.board.left == 18);
	// The cursor slid in (22 frames) and is enabled by now.
	// 18 build-up frames, then the 22-frame slide home; then play.
	for (i = 0; i < 60; ++i)
		sh_classic_frame(&g, &in, frame++);
	CHECK(g.cursor.state == 1);
	CHECK(g.cursor.in.enabled == 1);
	for (k = 0; k < 18; k += 2) {
		int c1 = g.board.pairs[k], c2 = g.board.pairs[k + 1];
		int l, row, col;

		// Teleport the cursor a few pixels inside each tile's top-left
		// (screen x = originX + col*8 - layer*4, y = originY + row*10 -
		// layer*4), let PlCur publish the position (the
		// mode reads what the cursor wrote last frame), then press.
		l = (c1 - SH_GRID_ORIGIN) / SH_GRID_LAYER;
		row = ((c1 - SH_GRID_ORIGIN) % SH_GRID_LAYER) / SH_GRID_COLS;
		col = (c1 - SH_GRID_ORIGIN) % SH_GRID_COLS;
		sh_cursor_teleport(&g.cursor, g.board.origin_x + col * 8 - l * 4 + 4,
		                   g.board.origin_y + row * 10 - l * 4 + 4);
		in.pick = -1;
		sh_classic_frame(&g, &in, frame++);
		in.pick = 0;
		sh_classic_frame(&g, &in, frame++);
		CHECK(g.board.player[0].selected != 0);
		in.pick = -1;
		sh_classic_frame(&g, &in, frame++);
		l = (c2 - SH_GRID_ORIGIN) / SH_GRID_LAYER;
		row = ((c2 - SH_GRID_ORIGIN) % SH_GRID_LAYER) / SH_GRID_COLS;
		col = (c2 - SH_GRID_ORIGIN) % SH_GRID_COLS;
		sh_cursor_teleport(&g.cursor, g.board.origin_x + col * 8 - l * 4 + 4,
		                   g.board.origin_y + row * 10 - l * 4 + 4);
		in.pick = -1;
		sh_classic_frame(&g, &in, frame++);
		in.pick = 0;
		sh_classic_frame(&g, &in, frame++);
		CHECK(g.animating == 1);
		in.pick = -1;
		// 12 frames of the death animation, then the removal.
		for (i = 0; i < 13; ++i)
			sh_classic_frame(&g, &in, frame++);
		CHECK(g.animating == 0);
	}
	CHECK(g.board.left == 0);
	CHECK(g.state == SH_CL_CLEARED);
	CHECK(g.countdown >= 0x76 && g.countdown <= 0x78);   // 0x78, less the frames run since the clear
}

// The stage game's HUD records on the synthetic layout: the timer's
// refill sweep and count-down, the match's score and time bonus, the
// pause and the time-up path.
static void StageTest(void)
{
	static sh_classic_t g;
	static sh_face_info_t faces[148];
	sh_timer_t timer;
	sh_score_t score;
	sh_topscore_t top;
	uint32_t layout[SH_LAYOUT_WORDS];
	sh_rng_t r;
	sh_cursor_in_t in;
	uint32_t frame = 0;
	int i, c1, c2, l, row, col;

	// Points and time are per kind (four faces a kind), as the real table.
	for (i = 0; i < 148; ++i) {
		faces[i].points = (uint8_t) ((((i - 1) / 4) & 1) ? 3 : 1);
		faces[i].time = 12;
	}
	TestLayout(layout);
	sh_rng_seed(&r, 5);
	sh_timer_init(&timer, 0);
	CHECK(timer.max == 3600 && timer.step == 45);
	sh_score_init(&score);
	sh_topscore_init(&top, 1500);
	sh_classic_start(&g, layout, &r, 0, 0);
	sh_classic_hud(&g, &timer, &score, &top);
	sh_classic_faces(&g, faces);
	sh_classic_register(&g);
	CHECK(timer.rem == 3600 && timer.disp == 0 && timer.running == 0);
	memset(&in, 0, sizeof in);
	in.up = in.down = in.left = in.right = in.l = in.r = in.pick = in.start = in.cancel = -1;
	// The refill sweep: disp climbs 45 a frame while the mode builds.
	sh_timer_frame(&timer, frame);
	CHECK(timer.disp == 45 && timer.bar_w == 1);
	for (i = 0; i < 90; ++i)
		sh_timer_frame(&timer, frame);
	CHECK(timer.disp == 3600 && timer.bar_w == 143 && timer.bar_on);
	sh_classic_go(&g);
	for (i = 0; i < 40; ++i) {
		sh_classic_frame(&g, &in, frame++);
		sh_timer_frame(&timer, frame);
	}
	CHECK(g.state == SH_CL_PLAY && timer.running == 1);
	CHECK(timer.rem < 3600);   // counting once the build-up ended
	// A match: 100 (or 300) points and 120 frames.
	{
		int16_t rem0;
		int32_t pts;

		c1 = g.board.pairs[0];
		c2 = g.board.pairs[1];
		pts = faces[g.board.cell[c1].face].points * 100;
		l = (c1 - SH_GRID_ORIGIN) / SH_GRID_LAYER;
		row = ((c1 - SH_GRID_ORIGIN) % SH_GRID_LAYER) / SH_GRID_COLS;
		col = (c1 - SH_GRID_ORIGIN) % SH_GRID_COLS;
		sh_cursor_teleport(&g.cursor, g.board.origin_x + col * 8 - l * 4 + 4, g.board.origin_y + row * 10 - l * 4 + 4);
		sh_classic_frame(&g, &in, frame++);
		in.pick = 0;
		sh_classic_frame(&g, &in, frame++);
		in.pick = -1;
		sh_classic_frame(&g, &in, frame++);
		l = (c2 - SH_GRID_ORIGIN) / SH_GRID_LAYER;
		row = ((c2 - SH_GRID_ORIGIN) % SH_GRID_LAYER) / SH_GRID_COLS;
		col = (c2 - SH_GRID_ORIGIN) % SH_GRID_COLS;
		sh_cursor_teleport(&g.cursor, g.board.origin_x + col * 8 - l * 4 + 4, g.board.origin_y + row * 10 - l * 4 + 4);
		sh_classic_frame(&g, &in, frame++);
		rem0 = timer.rem;
		in.pick = 0;
		sh_classic_frame(&g, &in, frame++);
		in.pick = -1;
		CHECK(g.animating == 1);
		CHECK(score.value == pts);
		CHECK(timer.rem == (rem0 + 120 > 3600 ? 3600 : rem0 + 120));   // the bonus, clamped to the max
		sh_score_frame(&score);
		CHECK(score.dirty && score.shown == pts);
		sh_topscore_frame(&top, &score);
		CHECK(top.value == 1500 && top.dirty);   // the first frame writes the cells
		sh_topscore_frame(&top, &score);
		CHECK(!top.dirty);
		// The timer stops while the tiles die.
		sh_classic_frame(&g, &in, frame++);
		CHECK(timer.running == 0);
		for (i = 0; i < 13; ++i)
			sh_classic_frame(&g, &in, frame++);
		CHECK(g.animating == 0 && timer.running == 1);
	}
	// Hints and undo: a HelpBox click lights the free
	// pairs, a match clears them; a BackBox click after a match brings the
	// pair back on the frame of the click, with the score.
	{
		sh_rect_t help = { 36, 208, 92, 216 }, back = { 36, 216, 92, 224 }, lamp = { 88, 216, 104, 232 };
		int lit = 0, n;
		int32_t before;

		sh_classic_boxes(&g, help, back, lamp);
		sh_cursor_teleport(&g.cursor, 40, 210);
		sh_classic_frame(&g, &in, frame++);
		in.pick = 0;
		sh_classic_frame(&g, &in, frame++);
		in.pick = -1;
		CHECK(g.help == 1 && g.hint_lit == 1);
		for (n = 0; n < SH_GRID_CELLS; ++n)
			if (g.board.cell[n].face && (g.board.cell[n].state & 0xC0) == SH_ST_HINT)
				++lit;
		CHECK(lit >= 2);
		// A second click while lit falls through to the (empty) tile test.
		sh_classic_frame(&g, &in, frame++);
		in.pick = 0;
		sh_classic_frame(&g, &in, frame++);
		in.pick = -1;
		CHECK(g.help == 1);
		// The next pair: the match pushes a snapshot and clears the hints.
		before = score.value;
		c1 = g.board.pairs[2];
		c2 = g.board.pairs[3];
		l = (c1 - SH_GRID_ORIGIN) / SH_GRID_LAYER;
		row = ((c1 - SH_GRID_ORIGIN) % SH_GRID_LAYER) / SH_GRID_COLS;
		col = (c1 - SH_GRID_ORIGIN) % SH_GRID_COLS;
		sh_cursor_teleport(&g.cursor, g.board.origin_x + col * 8 - l * 4 + 4, g.board.origin_y + row * 10 - l * 4 + 4);
		sh_classic_frame(&g, &in, frame++);
		in.pick = 0;
		sh_classic_frame(&g, &in, frame++);
		in.pick = -1;
		sh_classic_frame(&g, &in, frame++);
		l = (c2 - SH_GRID_ORIGIN) / SH_GRID_LAYER;
		row = ((c2 - SH_GRID_ORIGIN) % SH_GRID_LAYER) / SH_GRID_COLS;
		col = (c2 - SH_GRID_ORIGIN) % SH_GRID_COLS;
		sh_cursor_teleport(&g.cursor, g.board.origin_x + col * 8 - l * 4 + 4, g.board.origin_y + row * 10 - l * 4 + 4);
		sh_classic_frame(&g, &in, frame++);
		in.pick = 0;
		sh_classic_frame(&g, &in, frame++);
		in.pick = -1;
		CHECK(g.animating == 1 && g.snapshots == 2 && g.hint_lit == 0);
		CHECK(score.value > before);
		for (i = 0; i < 14; ++i)
			sh_classic_frame(&g, &in, frame++);
		CHECK(g.animating == 0 && g.board.left == 14);
		// Undo: the BackBox click restores the pair and the score.
		sh_cursor_teleport(&g.cursor, 40, 218);
		sh_classic_frame(&g, &in, frame++);
		in.pick = 0;
		sh_classic_frame(&g, &in, frame++);
		in.pick = -1;
		CHECK(g.back == 1 && g.snapshots == 1 && g.board.left == 16);
		CHECK(score.value == before);
		CHECK(g.board.cell[c1].face && g.board.cell[c2].face);
		CHECK(g.board.player[0].selected == 0);
	}
	// Pause: Start stops the timer and reports.
	in.start = 0;
	sh_classic_frame(&g, &in, frame++);
	CHECK(timer.running == 0 && g.nevents && g.events[0].type == SH_EV_PAUSE);
	CHECK(g.state == SH_CL_PAUSED);
	in.start = -1;
	sh_classic_frame(&g, &in, frame++);
	CHECK(g.state == SH_CL_PAUSED && timer.running == 0);   // nothing runs while the board is up
	sh_classic_unpause(&g, 1);
	CHECK(g.state == SH_CL_PLAY);
	// Time up: with 1 frame left the next running frame ends the stage.
	timer.rem = 1;
	timer.disp = 1;
	sh_classic_frame(&g, &in, frame++);
	sh_timer_frame(&timer, frame);
	CHECK(timer.rem == 0);
	sh_classic_frame(&g, &in, frame++);
	CHECK(g.state == SH_CL_NOMOVES && g.countdown == 300);
	CHECK(g.nevents >= 2 && g.events[0].type == SH_EV_MESSAGE && g.events[0].arg == 2);
	// 300 frames later: ContinueBoard (BGM 0x1A and the open event).
	{
		int k;

		for (k = 0; k < 299; ++k)
			sh_classic_frame(&g, &in, frame++);
		CHECK(g.state == SH_CL_NOMOVES);
		sh_classic_frame(&g, &in, frame++);
		CHECK(g.state == SH_CL_CONTINUE);
		CHECK(g.nevents == 2 && g.events[0].type == SH_EV_BGM && g.events[0].arg == 0x1A &&
		      g.events[1].type == SH_EV_CONTINUE);
	}
	// YES after a time-out: play again on the same board with a fresh timer
	// (rate 1, stopped), the boxes refilled, the score 0 and the top score
	// as at the stage start.
	g.help = 1;
	g.rate = 3;
	sh_score_op(&score, 1, 1234);
	sh_classic_board_result(&g, 1);
	CHECK(g.state == SH_CL_PLAY && g.rate == 1 && timer.rate == 1 && timer.rem == timer.max && !timer.running);
	CHECK(g.help == 3 && g.back == 3 && score.value == 0 && top.value == g.top_start);
	CHECK(g.nevents == 4 && g.events[2].type == SH_EV_MESSAGE && g.events[3].type == SH_EV_STAGE_BGM);
	sh_classic_frame(&g, &in, frame++);
	CHECK(timer.running);     // the playing frame starts it (op 4)
	// The reset lamp: YES rewinds (undo 0x48) with the rate one higher.
	g.state = SH_CL_RESET;
	sh_classic_board_result(&g, 1);
	CHECK(g.state == SH_CL_PLAY && g.undo_req == 0x48 && g.rate == 2 && timer.rate == 2 && !timer.running);
	g.undo_req = 0;
	// A no-moves stop: YES on ContinueBoard leads to TryAgainBoard; its
	// cancel comes back to ContinueBoard; a new deal rebuilds from scratch.
	g.state = SH_CL_CONTINUE;
	g.nevents = 0;
	sh_classic_board_result(&g, 1);
	CHECK(g.state == SH_CL_TRYAGAIN && g.nevents == 1 && g.events[0].type == SH_EV_TRYAGAIN);
	sh_classic_board_result(&g, -1);
	CHECK(g.state == SH_CL_CONTINUE && g.nevents == 3 && g.events[2].type == SH_EV_CONTINUE);
	g.state = SH_CL_TRYAGAIN;
	g.nevents = 0;
	{
		uint8_t faces_before[SH_GRID_CELLS];
		unsigned n = g.board.ntiles, k;

		memcpy(faces_before, g.board.facegrid, sizeof faces_before);
		sh_classic_board_result(&g, 1);          // the same deal
		CHECK(g.state == SH_CL_BUILDUP && g.board.left == 0);
		CHECK(memcmp(faces_before, g.board.facegrid, sizeof faces_before) == 0);
		CHECK(g.events[g.nevents - 1].type == SH_EV_RESTART);
		for (k = 0; k < 400 && g.state == SH_CL_BUILDUP; ++k)
			sh_classic_frame(&g, &in, frame++);
		CHECK(g.state == SH_CL_PLAY && g.board.left == n && g.snapshots == 0);
		g.state = SH_CL_TRYAGAIN;
		sh_classic_board_result(&g, 2);          // a new deal
		CHECK(g.state == SH_CL_BUILDUP && g.board.left == 0);
		CHECK(memcmp(faces_before, g.board.facegrid, sizeof faces_before) != 0);
		for (k = 0; k < 400 && g.state == SH_CL_BUILDUP; ++k)
			sh_classic_frame(&g, &in, frame++);
		CHECK(g.state == SH_CL_PLAY && g.board.left == n);
	}
	// Give up: the game over.
	g.state = SH_CL_CONTINUE;
	g.nevents = 0;
	sh_classic_board_result(&g, 2);
	CHECK(g.state == SH_CL_DONE && g.nevents == 2 && g.events[0].type == SH_EV_BGM && g.events[0].arg == 0x17 &&
	      g.events[1].type == SH_EV_GAMEOVER);
	// Six-character formatting.
	{
		char buf[7];

		sh_format6(0, buf);
		CHECK(strcmp(buf, "     0") == 0);
		sh_format6(1200, buf);
		CHECK(strcmp(buf, "  1200") == 0);
		sh_format6(999999, buf);
		CHECK(strcmp(buf, "999999") == 0);
	}
}

// A free same-kind pair's cells, or 0 when there is none.
static int FreePair(const sh_board_t *b, int *c1, int *c2)
{
	int a, z;

	for (a = 0; a < SH_GRID_CELLS; ++a) {
		if (!b->cell[a].face || !sh_board_is_free(b, (unsigned) a))
			continue;
		for (z = a + 1; z < SH_GRID_CELLS; ++z)
			if (b->cell[z].face && sh_kind(b->cell[z].face) == sh_kind(b->cell[a].face) &&
			    sh_board_is_free(b, (unsigned) z)) {
				*c1 = a;
				*c2 = z;
				return 1;
			}
	}
	return 0;
}

// The two clicks of a match (the cursor teleported inside each tile, as in
// ClassicTest), then the death animation.
static void Match(sh_classic_t *g, sh_cursor_in_t *in, uint32_t *frame, int c1, int c2)
{
	int k, c, l, row, col;

	for (k = 0; k < 2; ++k) {
		c = k ? c2 : c1;
		l = (c - SH_GRID_ORIGIN) / SH_GRID_LAYER;
		row = ((c - SH_GRID_ORIGIN) % SH_GRID_LAYER) / SH_GRID_COLS;
		col = (c - SH_GRID_ORIGIN) % SH_GRID_COLS;
		sh_cursor_teleport(&g->cursor, g->board.origin_x + col * 8 - l * 4 + 4,
		                   g->board.origin_y + row * 10 - l * 4 + 4);
		in->pick = -1;
		sh_classic_frame(g, in, (*frame)++);
		in->pick = 0;
		sh_classic_frame(g, in, (*frame)++);
		in->pick = -1;
		sh_classic_frame(g, in, (*frame)++);
	}
	for (k = 0; k < 14; ++k)
		sh_classic_frame(g, in, (*frame)++);
}

// The free mode's undo across a scatter (hints_undo.md's open question):
// match, scatter ("Shuffle tiles", which trades the tiles' places), match,
// undo, undo. The snapshots outlive the scatter and the restore writes
// cells without clearing any; the scatter keeps the set of occupied cells,
// so the second undo rewrites every occupied cell and the board is the
// first snapshot's again, with no stale tile left behind.
static void FreeScatterUndoTest(void)
{
	static sh_classic_t g;
	uint32_t layout[SH_LAYOUT_WORDS];
	uint8_t before[SH_GRID_CELLS], scattered[SH_GRID_CELLS];
	sh_rng_t r;
	sh_cursor_in_t in;
	uint32_t frame = 0;
	int i, c1, c2, moved = 0, consistent = 1;
	unsigned f;

	TestLayout(layout);
	sh_rng_seed(&r, 3);
	memset(&in, 0, sizeof in);
	in.up = in.down = in.left = in.right = in.l = in.r = in.start = in.cancel = -1;
	in.pick = -1;
	sh_classic_start(&g, layout, &r, 0, 1);
	sh_classic_register(&g);
	sh_classic_go(&g);
	for (i = 0; i < 100; ++i)
		sh_classic_frame(&g, &in, frame++);
	CHECK(g.state == SH_CL_PLAY && g.board.left == 18 && g.cursor.in.enabled);
	for (i = 0; i < SH_GRID_CELLS; ++i)
		before[i] = g.board.cell[i].face;
	CHECK(FreePair(&g.board, &c1, &c2));
	Match(&g, &in, &frame, c1, c2);
	CHECK(g.board.left == 16 && g.snapshots == 1);
	for (i = 0; i < SH_GRID_CELLS; ++i)
		scattered[i] = g.board.cell[i].face;
	sh_classic_menu_action(&g, SH_ACT_SCATTER, 0x18, NULL);
	for (i = 0; i < 2000 && (g.pending || g.state != SH_CL_PLAY || g.animating); ++i)
		sh_classic_frame(&g, &in, frame++);
	for (i = 0; i < 60; ++i)
		sh_classic_frame(&g, &in, frame++);
	CHECK(g.state == SH_CL_PLAY && g.board.left == 16 && g.snapshots == 1);
	for (i = 0; i < SH_GRID_CELLS; ++i) {
		if (g.board.cell[i].face != scattered[i])
			moved = 1;
		CHECK((g.board.cell[i].face != 0) == (scattered[i] != 0));   // the same cells occupied
	}
	CHECK(moved);
	CHECK(FreePair(&g.board, &c1, &c2));
	Match(&g, &in, &frame, c1, c2);
	CHECK(g.board.left == 14 && g.snapshots == 2);
	sh_classic_menu_undo(&g);
	sh_classic_frame(&g, &in, frame++);
	sh_classic_menu_undo(&g);
	sh_classic_frame(&g, &in, frame++);
	CHECK(g.snapshots == 0 && g.board.left == 18);
	for (i = 0; i < SH_GRID_CELLS; ++i)
		if (g.board.cell[i].face != before[i])
			consistent = 0;
	for (f = 0; f < SH_TILES; ++f)
		if (g.board.tile[f].cell >= 0 && g.board.cell[g.board.tile[f].cell].face != f + 1)
			consistent = 0;
	CHECK(consistent);
}

// The menu's "What's left" and "Shuffle tiles": the click turns the
// cursors' input off (WinBox), the effect's start turns it back on
// (sub_06039FA8 / sub_06039F3A: sub_0604FFEC(2, 4, 1)). The piles,
// a button, the flight home, and the hand moves again (2026-11-15 report:
// it never did).
static void FreeMenuCursorTest(void)
{
	static sh_classic_t g;
	uint32_t layout[SH_LAYOUT_WORDS];
	sh_rng_t r;
	sh_cursor_in_t in;
	uint32_t frame = 0;
	int i, act;

	for (act = 0; act < 2; ++act) {
		TestLayout(layout);
		sh_rng_seed(&r, 3);
		memset(&in, 0, sizeof in);
		in.up = in.down = in.left = in.right = in.l = in.r = in.start = in.cancel = -1;
		in.pick = -1;
		sh_classic_start(&g, layout, &r, 0, 1);
		sh_classic_register(&g);
		sh_classic_go(&g);
		for (i = 0; i < 100; ++i)
			sh_classic_frame(&g, &in, frame++);
		CHECK(g.state == SH_CL_PLAY && g.cursor.in.enabled);
		sh_cursor_enable(&g.cursor, 0);       // the menu's click
		sh_classic_menu_action(&g, act ? SH_ACT_SCATTER : SH_ACT_SHUFFLE, act ? 0x18 : 0x10, NULL);
		if (!act) {
			for (i = 0; i < 200 && g.state != SH_CL_SHUFFLE_OUT; ++i)
				sh_classic_frame(&g, &in, frame++);
			CHECK(g.state == SH_CL_SHUFFLE_OUT && g.cursor.in.enabled);
			for (i = 0; i < 60; ++i)
				sh_classic_frame(&g, &in, frame++);
			in.cancel = 0;                    // back to the board
			sh_classic_frame(&g, &in, frame++);
			in.cancel = -1;
		}
		for (i = 0; i < 2000 && (g.pending || g.state != SH_CL_PLAY); ++i)
			sh_classic_frame(&g, &in, frame++);
		CHECK(g.state == SH_CL_PLAY && g.cursor.in.enabled);
	}
}

#ifdef SH_HAVE_LAYOUTS
// sub_0604026C as the port first had it: the free list over the whole
// grid for every pair. sh_board_deal now walks only the filled cells;
// the boards must come out the same, pair for pair.
static void DealReference(sh_board_t *b, const uint32_t layout[SH_LAYOUT_WORDS],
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

		while (pairs_left > 0) {
			unsigned m = sh_board_free_list(b);
			unsigned a, c;

			if (m < 2)
				goto restart;
			a = (sh_rng_next(rng) * m) >> 16;
			c = (sh_rng_next(rng) * (m - 1)) >> 16;
			if (c == a)
				++c;
			b->pairs[k++] = b->freelist[a];
			b->cell[b->freelist[a]].face = 0;
			b->pairs[k++] = b->freelist[c];
			b->cell[b->freelist[c]].face = 0;
			--pairs_left;
		}
	}
	sh_board_facelist(b->facelist, n, rng, option);
	for (i = 0; i < n; ++i)
		b->facegrid[b->pairs[i]] = b->facelist[i];
}

static void DealEquivalenceTest(void)
{
	static sh_board_t a, b;
	sh_rng_t ra, rb;
	unsigned layout, seed;
	int same = 1;

	for (layout = 0; layout < 30; ++layout)
		for (seed = 0; seed < 4; ++seed) {
			sh_rng_seed(&ra, seed * 7 + layout);
			sh_rng_seed(&rb, seed * 7 + layout);
			sh_board_deal(&a, sh_layout_classic[layout], &ra, seed % 3);
			DealReference(&b, sh_layout_classic[layout], &rb, seed % 3);
			if (memcmp(a.facegrid, b.facegrid, sizeof a.facegrid) ||
			    memcmp(a.pairs, b.pairs, sizeof a.pairs) || ra.i != rb.i ||
			    sh_rng_next(&ra) != sh_rng_next(&rb))
				same = 0;
		}
	CHECK(same);
}
#endif

// Every face on the grid is its tile's: cell c holds face f only when
// tile f - 1 points back at c. Animate visits the tiles' cells instead of
// walking the grid, which finds the same dying tiles only while this
// holds; checked on every frame of a game played with matches, undo, the
// scatter and the piles.
static int CellsMatchTiles(const sh_board_t *b)
{
	unsigned c;

	for (c = 0; c < SH_GRID_CELLS; ++c)
		if (b->cell[c].face && b->tile[b->cell[c].face - 1].cell != (int16_t) c)
			return 0;
	return 1;
}

static void AnimateInvariantTest(void)
{
	static sh_classic_t g;
	uint32_t layout[SH_LAYOUT_WORDS];
	sh_rng_t r;
	sh_cursor_in_t in;
	uint32_t frame = 0;
	int i, round, c1, c2, ok = 1;

	TestLayout(layout);
	sh_rng_seed(&r, 11);
	memset(&in, 0, sizeof in);
	in.up = in.down = in.left = in.right = in.l = in.r = in.start = in.cancel = -1;
	in.pick = -1;
	sh_classic_start(&g, layout, &r, 0, 1);
	sh_classic_register(&g);
	sh_classic_go(&g);
	for (i = 0; i < 100; ++i)
		sh_classic_frame(&g, &in, frame++);
	for (round = 0; round < 12 && FreePair(&g.board, &c1, &c2); ++round) {
		Match(&g, &in, &frame, c1, c2);
		ok &= CellsMatchTiles(&g.board);
		if (round == 3) {
			sh_classic_menu_undo(&g);
			sh_classic_frame(&g, &in, frame++);
		}
		if (round == 5 || round == 8) {
			sh_classic_menu_action(&g, round == 5 ? SH_ACT_SCATTER : SH_ACT_SHUFFLE, 0x10, NULL);
			for (i = 0; i < 2000 && (g.pending || g.state != SH_CL_PLAY); ++i) {
				if (g.state == SH_CL_SHUFFLE_OUT)
					in.cancel = 0;
				sh_classic_frame(&g, &in, frame++);
				in.cancel = -1;
				ok &= g.board_hidden || CellsMatchTiles(&g.board);
			}
		}
		for (i = 0; i < 20; ++i) {
			sh_classic_frame(&g, &in, frame++);
			ok &= CellsMatchTiles(&g.board);
		}
	}
	CHECK(round >= 6);
	CHECK(ok);
}

static void SelfTest(void)
{
	sh_rng_t r;

	CHECK(sizeof(uint32_t) == 4);
	// sub_06022CFA is CRC-16/X-25: the check value, and the record's CRC
	// skips its own word
	{
		static const uint8_t check[9] = "123456789";
		uint8_t rec[SH_SAVE_SIZE];
		int k;

		CHECK(sh_save_crc_bytes(check, 9) == 0x906E);
		for (k = 0; k < SH_SAVE_SIZE; ++k)
			rec[k] = (uint8_t) k;
		CHECK(sh_save_crc(rec) == sh_save_crc_bytes(rec + 2, SH_SAVE_SIZE - 2));
		rec[0] ^= 0xFF;
		CHECK(sh_save_crc(rec) == sh_save_crc_bytes(rec + 2, SH_SAVE_SIZE - 2));
		CHECK(SH_SAVE_OFF_FREE + 7 == SH_SAVE_SIZE);
	}
	sh_rng_seed(&r, 0);
	CHECK(r.i == 55);
	// Fifty-five draws bring the index back to 55.
	{
		int k;

		for (k = 0; k < 55; ++k)
			(void) sh_rng_next(&r);
		CHECK(r.i == 55);
	}
	BoardTest();
	ClassicTest();
	StageTest();
	FreeScatterUndoTest();
	FreeMenuCursorTest();
	AnimateInvariantTest();
#ifdef SH_HAVE_LAYOUTS
	DealEquivalenceTest();
#endif
}

int main(int argc, char **argv)
{
	if (argc >= 2 && strcmp(argv[1], "golden") == 0) {
		RngGolden(stdout);
#ifdef SH_HAVE_LAYOUTS
		DealGolden(stdout);
#endif
		return 0;
	}
	if (argc >= 3 && strcmp(argv[1], "rngcheck") == 0)
		return RngCompare(argv[2]);
	// gwdeal STAGE RNGDUMP FACEGRID [ADVANCE]: the Great Wall deal from the
	// RNG state dumped before it (bizhawk/gw_probe.lua's gw_rng_*.bin: the
	// index, then x[0..55]), against the dumped face grid (315 bytes).
	if (argc >= 5 && strcmp(argv[1], "gwdeal") == 0) {
		static sh_classic_t g;
		sh_rng_t r;
		uint8_t d[2 + 56 * 4], want[GW_ROWS * GW_STRIDE];
		FILE *f = fopen(argv[3], "rb");
		unsigned k, adv = argc >= 6 ? (unsigned) atoi(argv[5]) : 0, bad = 0;

		if (!f || fread(d, 1, sizeof d, f) != sizeof d) {
			printf("cannot read %s\n", argv[3]);
			return 1;
		}
		fclose(f);
		f = fopen(argv[4], "rb");
		if (!f || fread(want, 1, sizeof want, f) != sizeof want) {
			printf("cannot read %s\n", argv[4]);
			return 1;
		}
		fclose(f);
		r.i = (uint16_t) ((d[0] << 8) | d[1]);
		for (k = 0; k < 56; ++k)
			r.x[k] = ((uint32_t) d[2 + 4 * k] << 24) | ((uint32_t) d[3 + 4 * k] << 16) |
			         ((uint32_t) d[4 + 4 * k] << 8) | d[5 + 4 * k];
		for (k = 0; k < adv; ++k)
			(void) sh_rng_next(&r);
		sh_greatwall_start(&g, sh_layout_greatwall[atoi(argv[2])], &r, 2, 0);
		sh_greatwall_register(&g);
		for (k = 0; k < sizeof want; ++k)
			if (g.board.facegrid[k] != want[k]) {
				if (bad < 8)
					printf("cell %u (row %d col %d): port %u original %u\n", k, (int) (k - GW_PAD) / GW_STRIDE,
					       (int) (k - GW_PAD) % GW_STRIDE, g.board.facegrid[k], want[k]);
				++bad;
			}
		printf("gwdeal: %u of %u cells differ (advance %u, rng index now %u)\n", bad, (unsigned) sizeof want, adv, r.i);
		return bad != 0;
	}
	// curtest GAME: the scene's start / register / go sequence of a game (0
	// Classic, 2 Beijing) and the cursor's place, state and input enable
	// every 50 frames: does the hand slide home and take the pad?
	if (argc >= 3 && strcmp(argv[1], "curtest") == 0) {
		static sh_classic_t g;
		sh_rng_t r;
		sh_cursor_in_t in;
		int game = atoi(argv[2]), t;

		sh_rng_seed(&r, 0);
		if (game == 2)
			sh_beijing_start(&g, sh_layout_beijing[0], &r, 2, 0);
		else
			sh_classic_start(&g, sh_layout_classic[0], &r, 2, 0);
		sh_cursor_style(&g.cursor, 0);
		memset(&in, 0x80, sizeof in);
		in.mouse_dx = in.mouse_dy = 0;
		for (t = 0; t < 600; ++t) {
			if (t == 140) {
				if (game == 2) sh_beijing_register(&g); else sh_classic_register(&g);
			}
			if (t == 190) {
				if (game == 2) sh_beijing_go(&g); else sh_classic_go(&g);
			}
			in.left = (int16_t) (t >= 500 ? t - 500 : -0x8000);
			if (game == 2) sh_beijing_frame(&g, &in, (uint32_t) t); else sh_classic_frame(&g, &in, (uint32_t) t);
			if (t % 50 == 0 || t == 599)
				printf("t%d state=%u go=%u cur=%d,%d cstate=%u sliding=%u enabled=%u\n", t, g.state, g.go,
				       g.cursor.x >> 16, g.cursor.y >> 16, (unsigned) g.cursor.state, g.cursor.in.sliding, g.cursor.in.enabled);
		}
		return 0;
	}
	// autoplay GAME SEEDS [free]: every stage of GAME (0 Classic, 1 Great
	// Wall, 2 Beijing) dealt from SEEDS seeds and played by the autopilot
	// (src/autoplay.c) through the core, its buttons turned into the hold
	// counters as lp_pad.c turns the pad's: cleared or not, and the frames
	if (argc >= 4 && strcmp(argv[1], "autoplay") == 0) {
		static sh_classic_t g;
		static sh_auto_t a;
		int game = atoi(argv[2]), seeds = atoi(argv[3]), free_mode = argc >= 5 && strcmp(argv[4], "free") == 0;
		int stage, seed, cleared = 0, total = 0;
		long worst = 0, sum = 0;

		for (stage = 0; stage < 30; ++stage)
			for (seed = 0; seed < seeds; ++seed) {
				sh_rng_t r;
				sh_cursor_in_t in;
				int16_t pick = -0x8000, dirs[4] = { -0x8000, -0x8000, -0x8000, -0x8000 };
				long t;

				sh_rng_seed(&r, (int32_t) (stage * 1000 + seed + 7));
				if (game == 1)
					sh_greatwall_start(&g, sh_layout_greatwall[stage], &r, 2, free_mode);
				else if (game == 2)
					sh_beijing_start(&g, sh_layout_beijing[stage], &r, 2, free_mode);
				else
					sh_classic_start(&g, sh_layout_classic[stage], &r, 2, free_mode);
				if (game == 1)
					sh_greatwall_register(&g);
				else if (game == 2)
					sh_beijing_register(&g);
				else
					sh_classic_register(&g);
				if (game == 1)
					sh_greatwall_go(&g);
				else if (game == 2)
					sh_beijing_go(&g);
				else
					sh_classic_go(&g);
				sh_auto_reset(&a);
				for (t = 0; t < 60L * 60 * 20; ++t) {
					sh_auto_out_t o;
					int d;

					sh_auto_board(&a, &g, &o);
					pick = o.pick ? (pick < 0 ? 0 : (int16_t) (pick + 1)) : (pick >= 0 ? -1 : (int16_t) (pick > -0x7FFF ? pick - 1 : pick));
					for (d = 0; d < 4; ++d)
						dirs[d] = o.dir == d ? (dirs[d] < 0 ? 0 : (int16_t) (dirs[d] + 1))
						                     : (dirs[d] >= 0 ? -1 : (int16_t) (dirs[d] > -0x7FFF ? dirs[d] - 1 : dirs[d]));
					memset(&in, 0x80, sizeof in);
					in.mouse_dx = in.mouse_dy = 0;
					in.pick = pick;
					in.up = dirs[0];
					in.right = dirs[1];
					in.down = dirs[2];
					in.left = dirs[3];
					if (game == 1)
						sh_greatwall_frame(&g, &in, (uint32_t) t);
					else if (game == 2)
						sh_beijing_frame(&g, &in, (uint32_t) t);
					else
						sh_classic_frame(&g, &in, (uint32_t) t);
					if (g.state != SH_CL_BUILDUP && g.state != SH_CL_PLAY)
						break;
				}
				++total;
				if (g.state == SH_CL_CLEARED || g.state == SH_CL_WAIT) {
					++cleared;
					sum += t;
					if (t > worst)
						worst = t;
				}
				if (!(g.state == SH_CL_CLEARED || g.state == SH_CL_WAIT) || seeds == 1)
					printf("stage %2d seed %d: state %u after %ld frames, %u tiles left, plan %d at %u of %u\n", stage + 1, seed,
					       g.state, t, g.board.left, a.plan, a.at, a.nmoves);
				if (game == 1 && g.state == SH_CL_PLAY) {
					// where the deal's order stopped: the pair's faces, their
					// cells and whether play finds them free
					unsigned i;

					printf("  pair %d: faces %u %u", a.k, g.board.facelist[a.k], g.board.facelist[a.k + 1]);
					for (i = 0; i < GW_CELLS; ++i)
						if (g.board.cell[i].face == g.board.facelist[a.k] || g.board.cell[i].face == g.board.facelist[a.k + 1])
							printf(" | face %u row %d col %d state %02X free %d", g.board.cell[i].face, GW_ROW(i), GW_COL(i),
							       g.board.cell[i].state, sh_greatwall_is_free(&g, i));
					printf("\n");
					for (i = 0; i < 8; ++i) {
						unsigned col;

						printf("  ");
						for (col = 0; col < GW_COLS; ++col) {
							uint8_t f = g.board.cell[GW_CELL(i, col)].face;

							printf(f == GW_WALL ? "##" : f ? "%02u" : "..", f % 100);
						}
						printf("\n");
					}
				}
			}
		printf("autoplay game %d: %d of %d cleared, frames mean %ld worst %ld\n", game, cleared, total,
		       cleared ? sum / cleared : 0L, worst);
		return cleared == total ? 0 : 1;
	}
	// menuclose GAME SEEDS: the free mode's GAME dealt from SEEDS seeds,
	// played to its first frames, the menu opened (Start) and closed as the
	// scene closes it (sh_classic_menu_closed), then 120 frames -- under
	// the sanitisers (a 2026-11-16 console freeze: Great Wall's frame after
	// the menu's game change)
	if (argc >= 4 && strcmp(argv[1], "menuclose") == 0) {
		static sh_classic_t g;
		int game = atoi(argv[2]), seeds = atoi(argv[3]), seed;

		for (seed = 0; seed < seeds; ++seed) {
			sh_rng_t r;
			sh_cursor_in_t in;
			long t;
			int stage = seed % 30;

			sh_rng_seed(&r, (int32_t) (seed * 7919 + 13));
			if (game == 1) {
				sh_greatwall_start(&g, sh_layout_greatwall[stage], &r, 2, 1);
				sh_greatwall_register(&g);
				sh_greatwall_go(&g);
			} else if (game == 2) {
				sh_beijing_start(&g, sh_layout_beijing[stage], &r, 2, 1);
				sh_beijing_register(&g);
				sh_beijing_go(&g);
			} else {
				sh_classic_start(&g, sh_layout_classic[stage], &r, 2, 1);
				sh_classic_register(&g);
				sh_classic_go(&g);
			}
			memset(&in, 0x80, sizeof in);
			in.mouse_dx = in.mouse_dy = 0;
			for (t = 0; t < 4000 && g.state != SH_CL_PLAY; ++t)
				game == 1 ? sh_greatwall_frame(&g, &in, (uint32_t) t) : game == 2 ? sh_beijing_frame(&g, &in, (uint32_t) t)
				          : sh_classic_frame(&g, &in, (uint32_t) t);
			in.start = 0;                    // Start: the menu
			game == 1 ? sh_greatwall_frame(&g, &in, 5000) : game == 2 ? sh_beijing_frame(&g, &in, 5000) : sh_classic_frame(&g, &in, 5000);
			in.start = -1;
			if (g.state != SH_CL_MENU) {
				printf("seed %d: no menu (state %u)\n", seed, g.state);
				continue;
			}
			sh_classic_menu_closed(&g);
			for (t = 0; t < 120; ++t)
				game == 1 ? sh_greatwall_frame(&g, &in, 5001u + (unsigned) t) : game == 2 ? sh_beijing_frame(&g, &in, 5001u + (unsigned) t)
				          : sh_classic_frame(&g, &in, 5001u + (unsigned) t);
		}
		printf("menuclose game %d: %d deals survived\n", game, seeds);
		return 0;
	}
	// bjplan SEEDS BUDGET: every Beijing stage dealt from SEEDS seeds and
	// built up to play, then planned (src/bjplan.c): solved or not, the
	// positions searched and the moves
	if (argc >= 4 && strcmp(argv[1], "bjplan") == 0) {
		static sh_classic_t g;
		static sh_bjmove_t mv[SH_BJPLAN_MAX];
		int seeds = atoi(argv[2]), stage, seed, fails = 0, total = 0;
		unsigned long budget = strtoul(argv[3], NULL, 10), worst = 0, sum = 0;

		for (stage = 0; stage < SH_BEIJING_LAYOUTS; ++stage)
			for (seed = 0; seed < seeds; ++seed) {
				sh_rng_t r;
				sh_cursor_in_t in;
				int t, n;

				sh_rng_seed(&r, (int32_t) (stage * 1000 + seed));
				sh_beijing_start(&g, sh_layout_beijing[stage], &r, 2, 0);
				sh_beijing_register(&g);
				sh_beijing_go(&g);
				memset(&in, 0x80, sizeof in);
				in.mouse_dx = in.mouse_dy = 0;
				for (t = 0; t < 3000 && g.state != SH_CL_PLAY; ++t)
					sh_beijing_frame(&g, &in, (uint32_t) t);
				for (t = 0; t < 60; ++t)
					sh_beijing_frame(&g, &in, 3000u + (unsigned) t);
				n = sh_bjplan(&g, mv, budget);
				++total;
				sum += sh_bjplan_visited();
				if (sh_bjplan_visited() > worst)
					worst = sh_bjplan_visited();
				if (n < 0)
					++fails;
				if (n < 0 || seeds == 1)
					printf("stage %2d seed %d: %u tiles, %s, %lu positions\n", stage + 1, seed, g.board.left,
					       n < 0 ? "NO PLAN" : "planned", sh_bjplan_visited());
			}
		printf("bjplan: %d of %d boards planned, positions mean %lu worst %lu\n", total - fails, total,
		       sum / (unsigned long) total, worst);
		return 0;
	}
	// bjdeal STAGE RNGDUMP GRIDDUMP: Beijing's deal from the RNG dumped
	// before it (bizhawk/bj_probe.lua), built up, against the probe's
	// grid dump (10 x 17 cells of 5 bytes; the face at +2) once the spiral
	// is done: the tiles' faces cell by cell.
	if (argc >= 5 && strcmp(argv[1], "bjdeal") == 0) {
		static sh_classic_t g;
		sh_rng_t r;
		sh_cursor_in_t in;
		uint8_t d[2 + 56 * 4], grid[10 * 17 * 5];
		FILE *f = fopen(argv[3], "rb");
		unsigned k, n, bad = 0, tiles = 0;

		if (!f || fread(d, 1, sizeof d, f) != sizeof d) {
			printf("cannot read %s\n", argv[3]);
			return 1;
		}
		fclose(f);
		f = fopen(argv[4], "rb");
		if (!f || fread(grid, 1, sizeof grid, f) != sizeof grid) {
			printf("cannot read %s\n", argv[4]);
			return 1;
		}
		fclose(f);
		r.i = (uint16_t) ((d[0] << 8) | d[1]);
		for (k = 0; k < 56; ++k)
			r.x[k] = ((uint32_t) d[2 + 4 * k] << 24) | ((uint32_t) d[3 + 4 * k] << 16) |
			         ((uint32_t) d[4 + 4 * k] << 8) | d[5 + 4 * k];
		// bjdeal ... scatter RNG2 deals in the free mode (bizhawk/bj_probe5.lua)
		sh_beijing_start(&g, sh_layout_beijing[atoi(argv[2])], &r, 2, argc >= 7 && strcmp(argv[5], "scatter") == 0);
		// faces=PATH (anywhere after the dumps): the original's ChrPai
		// table as a probe dumped it (148 records of 12 bytes: +6 points,
		// +7 time), so the score and the records' ScoreEffect bytes count
		// as the original's do (bizhawk/bj_probe4.lua)
		for (k = 5; k < (unsigned) argc; ++k)
			if (strncmp(argv[k], "faces=", 6) == 0) {
				static uint8_t rec[148 * 12];
				static sh_face_info_t faces[148];
				static sh_timer_t timer;
				static sh_score_t score;
				static sh_topscore_t top;
				FILE *ff = fopen(argv[k] + 6, "rb");
				unsigned i;

				if (!ff || fread(rec, 1, sizeof rec, ff) != sizeof rec) {
					printf("cannot read %s\n", argv[k] + 6);
					return 1;
				}
				fclose(ff);
				for (i = 0; i < 148; ++i) {
					faces[i].points = rec[i * 12 + 6];
					faces[i].time = rec[i * 12 + 7];
				}
				sh_timer_init(&timer, 0);
				sh_score_init(&score);
				sh_topscore_init(&top, 0);
				sh_classic_hud(&g, &timer, &score, &top);
				sh_classic_faces(&g, faces);
				argc = (int) k;               // the rest of the parsing as before
				break;
			}
		sh_beijing_register(&g);
		sh_beijing_go(&g);                   // GameMain's go: the cursor enabled at the build-up's end
		memset(&in, 0x80, sizeof in);
		in.mouse_dx = in.mouse_dy = 0;
		for (n = 0; n < 400 && g.state == SH_CL_BUILDUP && !g.bj.removing; ++n)
			sh_beijing_frame(&g, &in, n);
		for (k = 0; k < 10 * 17; ++k) {
			uint8_t want = grid[k * 5 + 2], have = g.board.cell[k].face;

			if (want && want != BJ_WALL)
				++tiles;
			if (want != have) {
				if (bad < 10)
					printf("cell %u (row %d col %d): port face %u, original %u\n", k, BJ_ROW(k), BJ_COL(k), have, want);
				++bad;
			}
		}
		printf("bjdeal: built in %u frames, %u tiles left, %u of %u cells differ (%u tiles)\n", n, g.board.left, bad, 10 * 17, tiles);
		// bjdeal ... find: play reached, every slidable tile pushed each way
		// it can go until it stops, released: the pushes that end in a
		// collision match (for a probe of one)
		if (argc >= 6 && strcmp(argv[5], "find") == 0) {
			static sh_classic_t h;
			int t;
			unsigned row, col, dir;

			for (t = 0; t < 2000 && g.state != SH_CL_PLAY; ++t)
				sh_beijing_frame(&g, &in, n + (unsigned) t);
			for (t = 0; t < 60; ++t)
				sh_beijing_frame(&g, &in, n + (unsigned) t + 800);
			for (row = 0; row < BJ_ROWS; ++row)
				for (col = 0; col < BJ_COLS; ++col)
					for (dir = 0; dir < 4; ++dir) {
						int c = BJ_CELL(row, col), last = -1, still = 0, dying = 0, moved = 0;
						unsigned kk;

						if (!(sh_beijing_slidable(&g, c) & (1u << dir)))
							continue;
						h = g;
						h.rng = &r;
						sh_cursor_teleport(&h.cursor, h.board.origin_x + BJ_COL(c) * 16, h.board.origin_y + BJ_ROW(c) * 20);
						for (t = 0; t < 2; ++t) {
							memset(&in, 0x80, sizeof in);
							in.mouse_dx = in.mouse_dy = 0;
							sh_beijing_frame(&h, &in, 5000 + (unsigned) t);
						}
						for (t = 0; t < 400; ++t) {
							int here;

							memset(&in, 0x80, sizeof in);
							in.mouse_dx = in.mouse_dy = 0;
							in.pick = (int16_t) t;
							if (t >= 1)
								*(dir == 0 ? &in.up : dir == 1 ? &in.right : dir == 2 ? &in.down : &in.left) = (int16_t) (t - 1);
							sh_beijing_frame(&h, &in, 5100 + (unsigned) t);
							here = h.bj.col + h.bj.row * 17;
							if (h.bj.dir && here != last) {
								last = here;
								still = 0;
								++moved;
							} else if (++still > 20 && t > 30) {
								break;
							}
						}
						for (t = 0; t < 4; ++t) {
							memset(&in, 0x80, sizeof in);
							in.mouse_dx = in.mouse_dy = 0;
							in.pick = (int16_t) (-1 - t);
							sh_beijing_frame(&h, &in, 5600 + (unsigned) t);
						}
						for (kk = 0; kk < BJ_GRID; ++kk)
							if (h.board.cell[kk].face && (h.board.cell[kk].state & 0x38) == SH_ST_DYING)
								++dying;
						if (dying)
							printf("tile row %u col %u (screen %d,%d) face %u dir %u: %d cells, %d dying, score %ld\n", row, col,
							       g.board.origin_x + (int) col * 16, g.board.origin_y + (int) row * 20, g.board.cell[c].face, dir, moved - 1, dying,
							       h.score ? (long) h.score->value : 0L);
					}
			return 0;
		}
		// bjdeal ... scatter RNG2: the free mode's deal (GRIDDUMP is the
		// original's grid at play, after the build-up's removals): play
		// reached and compared, the RNG reloaded from RNG2 (dumped at the
		// menu click), the menu's scatter asked (WaitExec 0x18), and the
		// grid printed every frame for tools/gw_compare.py ... bj against
		// the probe's bj5_grid_NNNN.bin
		if (argc >= 7 && strcmp(argv[5], "scatter") == 0) {
			uint8_t d2[2 + 56 * 4];
			int t;

			for (t = 0; t < 2000 && g.state != SH_CL_PLAY; ++t)
				sh_beijing_frame(&g, &in, n + (unsigned) t);
			for (bad = 0, k = 0; k < 10 * 17; ++k)
				if (grid[k * 5 + 2] != g.board.cell[k].face || grid[k * 5] != g.board.cell[k].state)
					++bad;
			printf("play at frame %u, %u tiles, %u of %u cells differ from the original's at play\n",
			       n + (unsigned) t, g.board.left, bad, 10 * 17);
			f = fopen(argv[6], "rb");
			if (!f || fread(d2, 1, sizeof d2, f) != sizeof d2) {
				printf("cannot read %s\n", argv[6]);
				return 1;
			}
			fclose(f);
			r.i = (uint16_t) ((d2[0] << 8) | d2[1]);
			for (k = 0; k < 56; ++k)
				r.x[k] = ((uint32_t) d2[2 + 4 * k] << 24) | ((uint32_t) d2[3 + 4 * k] << 16) |
				         ((uint32_t) d2[4 + 4 * k] << 8) | d2[5 + 4 * k];
			sh_classic_menu_action(&g, SH_ACT_SCATTER, 0x18, NULL);
			for (t = 0; t < 420; ++t) {
				sh_beijing_frame(&g, &in, 9000 + (unsigned) t);
				printf("F%d", t);
				for (k = 0; k < 10 * 17; ++k)
					printf(" %02X%02X", g.board.cell[k].state, g.board.cell[k].face);
				printf("\n");
				printf("t%d state=%u removing=%u left=%u snapshots=%u\n", t, g.state, g.bj.removing, g.board.left, g.snapshots);
			}
			return 0;
		}
		// bjdeal ... slide DIR PUSH HOLD: play reached, the first slidable
		// tile picked, the cursor pushed DIR (0 up 1 right 2 down 3 left) at
		// PUSH px a frame for HOLD frames of the button held, then released;
		// the player block and the block's cells printed every frame
		if (argc >= 9 && strcmp(argv[5], "slide") == 0) {
			int dir = atoi(argv[6]), push = atoi(argv[7]), hold = atoi(argv[8]), t, c = -1;
			int delay = argc >= 10 ? atoi(argv[9]) : 1;      // frames of the button alone before the push
			int want = argc >= 12 ? BJ_CELL(atoi(argv[10]), atoi(argv[11])) : -1;   // ROW COL: this tile, not the first slidable
			unsigned row, col;

			for (t = 0; t < 2000 && g.state != SH_CL_PLAY; ++t)
				sh_beijing_frame(&g, &in, n + (unsigned) t);
			printf("play at frame %u, %u tiles, score %ld\n", n + (unsigned) t, g.board.left,
			       g.score ? (long) g.score->value : 0L);
			for (t = 0; t < 60; ++t)              // the cursor's slide home ends
				sh_beijing_frame(&g, &in, n + (unsigned) t + 800);
			for (row = 0; row < BJ_ROWS && c < 0; ++row)
				for (col = 0; col < BJ_COLS; ++col)
					if ((want < 0 || want == (int) BJ_CELL(row, col)) && (sh_beijing_slidable(&g, BJ_CELL(row, col)) & (1u << dir))) {
						c = BJ_CELL(row, col);
						break;
					}
			if (c < 0) {
				printf("no tile slides that way\n");
				return 1;
			}
			printf("tile at cell %d (row %d col %d) face %u\n", c, BJ_ROW(c), BJ_COL(c), g.board.cell[c].face);
			sh_cursor_teleport(&g.cursor, g.board.origin_x + BJ_COL(c) * 16, g.board.origin_y + BJ_ROW(c) * 20);
			for (t = 0; t < 2; ++t)               // the cursor lands (its input struct follows a frame later)
				sh_beijing_frame(&g, &in, n + (unsigned) t + 900);
			for (t = 0; t < hold + 60; ++t) {
				int p = t < hold ? t : -(t - hold + 1), q;

				memset(&in, 0x80, sizeof in);
				in.mouse_dx = in.mouse_dy = 0;
				in.pick = (int16_t) p;
				if (t >= delay && t < hold) {      // the pad held that way: PlCur's velocity 2 px a frame (push > 1: L held, 4 px)
					*(dir == 0 ? &in.up : dir == 1 ? &in.right : dir == 2 ? &in.down : &in.left) = (int16_t) (t - 1);
					if (push > 1)
						in.l = (int16_t) (t - 1);
				}
				sh_beijing_frame(&g, &in, n + (unsigned) t + 1000);
				printf("t%d cur=%d,%d pick=%d picking=%u picked=%d dir=%u req=%u phase=%u speed=%u col=%u row=%u sel=%u |", t, g.cursor.in.x >> 16, g.cursor.in.y >> 16, p, g.cursor.in.picking,
				       g.bj.picked, g.bj.dir, g.bj.req, g.bj.phase, g.bj.speed, g.bj.col, g.bj.row, g.bj.sel);
				for (q = c - 2 * sh_bj_dir[dir].step; q != c + 6 * sh_bj_dir[dir].step; q += sh_bj_dir[dir].step)
					if (q >= 0 && q < BJ_GRID)
						printf(" %02X/%u/%u", g.board.cell[q].state, g.board.cell[q].face, g.bj_sub[q]);
				printf(" ev");
				for (q = 0; q < (int) g.nevents; ++q)
					printf(" %u:%u", g.events[q].type, g.events[q].arg);
				if (g.score)
					printf(" score=%ld", (long) g.score->value);
				// the records' ScoreEffect bytes (+12 value in tens, +13 / +14)
				for (q = 0; q < (int) SH_TILES; ++q)
					if (g.board.tile[q].points)
						printf(" fx%d=%u/%u/%u", q + 1, g.board.tile[q].points, g.board.tile[q].unused[1], g.board.tile[q].unused[2]);
				printf("\n");
				// the whole grid too, for tools/gw_compare.py ... bj against bj_probe2.lua's dumps
				printf("F%d", t);
				for (k = 0; k < 10 * 17; ++k)
					printf(" %02X%02X", g.board.cell[k].state, g.board.cell[k].face);
				printf("\n");
			}
			return 0;
		}
		// bjdeal ... FRAMES: then the pre-adjacent removals, the grid (state,
		// face per cell) printed every frame from the build-up's end
		if (argc >= 6) {
			int frames = atoi(argv[5]), t;

			for (t = 0; t < frames; ++t) {
				sh_beijing_frame(&g, &in, n + (unsigned) t);
				printf("F%d", t + 1);
				for (k = 0; k < 10 * 17; ++k)
					printf(" %02X%02X", g.board.cell[k].state, g.board.cell[k].face);
				printf("\n");
			}
		}
		return bad != 0;
	}
	// gwpairs STAGE RNGDUMP: the dealt wall built up, then its free pairs
	// (cells, rows, columns, the original's screen points to click) --
	// for a probe that removes one. gwsim STAGE RNGDUMP C1 C2 FRAMES: the
	// same, then a pick on cell C1, one on C2 forty frames later, and the
	// grid (state, face per cell) printed every frame for FRAMES frames
	// from the second pick, to diff against the probe's dumps.
	if (argc >= 4 && (strcmp(argv[1], "gwpairs") == 0 || strcmp(argv[1], "gwsim") == 0)) {
		static sh_classic_t g;
		static sh_face_info_t fi[148];
		sh_rng_t r;
		sh_cursor_in_t in;
		uint8_t d[2 + 56 * 4];
		FILE *f;
		unsigned k, n;

		if (strcmp(argv[3], "seed") == 0) {
			sh_rng_seed(&r, 0);              // the port's own boot (SCENE=classic FROM=0)
		} else {
			f = fopen(argv[3], "rb");
			if (!f || fread(d, 1, sizeof d, f) != sizeof d) {
				printf("cannot read %s\n", argv[3]);
				return 1;
			}
			fclose(f);
			r.i = (uint16_t) ((d[0] << 8) | d[1]);
			for (k = 0; k < 56; ++k)
				r.x[k] = ((uint32_t) d[2 + 4 * k] << 24) | ((uint32_t) d[3 + 4 * k] << 16) |
				         ((uint32_t) d[4 + 4 * k] << 8) | d[5 + 4 * k];
		}
		for (k = 1; k < 148; ++k) {
			fi[k].points = (uint8_t) ((((k - 1) / 4) & 1) ? 3 : 1);
			fi[k].time = 12;
			fi[k].se = -1;
		}
		sh_greatwall_start(&g, sh_layout_greatwall[atoi(argv[2])], &r, 2, 0);
		sh_greatwall_faces(&g, fi);
		sh_greatwall_register(&g);
		memset(&in, 0x80, sizeof in);        // every counter -0x8000: nothing held
		in.mouse_dx = in.mouse_dy = 0;
		for (n = 0; n < 400 && g.state == SH_CL_BUILDUP; ++n)
			sh_greatwall_frame(&g, &in, n);
		if (strcmp(argv[1], "gwpairs") == 0) {
			unsigned i, j;

			printf("built in %u frames, %u tiles\n", n, g.board.left);
			for (i = 0; i < SH_TILES; ++i)
				for (j = i + 1; j < SH_TILES; ++j) {
					int a = g.board.tile[i].cell, b = g.board.tile[j].cell;

					if (a < 0 || b < 0 || sh_kind(i + 1) != sh_kind(j + 1))
						continue;
					if (!sh_greatwall_is_free(&g, (unsigned) a) || !sh_greatwall_is_free(&g, (unsigned) b))
						continue;
					printf("faces %u %u: cells %d %d (row %d col %d -> click %d,%d; row %d col %d -> click %d,%d)%s\n",
					       i + 1, j + 1, a, b, GW_ROW(a), GW_COL(a), 40 + 8 * GW_COL(a) + 4, 43 + 20 * GW_ROW(a),
					       GW_ROW(b), GW_COL(b), 40 + 8 * GW_COL(b) + 4, 43 + 20 * GW_ROW(b),
					       (GW_ROW(a) > 0 && (g.board.cell[a - GW_STRIDE].face || g.board.cell[a - GW_STRIDE - 1].face || g.board.cell[a - GW_STRIDE + 1].face)) ||
					       (GW_ROW(b) > 0 && (g.board.cell[b - GW_STRIDE].face || g.board.cell[b - GW_STRIDE - 1].face || g.board.cell[b - GW_STRIDE + 1].face)) ? " (tiles above)" : "");
				}
			return 0;
		}
		if (argc < 7) {
			printf("usage: gwsim STAGE RNGDUMP C1 C2 FRAMES\n");
			return 1;
		}
		{
			int c1 = atoi(argv[4]), c2 = atoi(argv[5]), frames = atoi(argv[6]), t;

			for (t = 0; t < 40 + frames; ++t) {
				int c = t == 0 ? c1 : t == 40 ? c2 : -1;

				memset(&in, 0x80, sizeof in);
				in.mouse_dx = in.mouse_dy = 0;
				if (c >= 0) {
					g.cursor.in.x = (40 + 8 * GW_COL(c) + 4) << 16;
					g.cursor.in.y = (43 + 20 * GW_ROW(c)) << 16;
					in.pick = 0;
				}
				sh_greatwall_frame(&g, &in, 400 + t);
				if (t >= 40) {
					unsigned i;

					printf("F%d", t - 40);
					for (i = 0; i < 9 * 35; ++i)
						printf(" %02X%02X", g.board.cell[i].state, g.board.cell[i].face);
					printf("\n");
				}
			}
		}
		return 0;
	}
#ifdef SH_HAVE_LAYOUTS
	if (argc >= 4 && strcmp(argv[1], "dealcheck") == 0)
		return DealCompare(atoi(argv[2]), argv[3], argc >= 5 ? (unsigned) atoi(argv[4]) : 1u);
	if (argc >= 5 && strcmp(argv[1], "dealfrom") == 0)
		return DealFromState(atoi(argv[2]), argv[3], argv[4], argc >= 6 ? (unsigned) atoi(argv[5]) : 1u);
	if (argc >= 5 && strcmp(argv[1], "dealdiff") == 0)
		return DealDiff(atoi(argv[2]), argv[3], argv[4], argc >= 6 ? (unsigned) atoi(argv[5]) : 1u);
	// pressheld LAYOUT DRAWS: the Loopy scene's input shape -- the full
	// build-up with every counter at -0x8000, then the pick counter held
	// 0, 1, 2, ... for 36 frames and released. Prints the selection and the
	// events around the press.
	if (argc >= 4 && strcmp(argv[1], "pressheld") == 0) {
		static sh_classic_t g;
		sh_rng_t r;
		sh_cursor_in_t in;
		uint32_t frame = 0;
		int n, f;

		sh_rng_seed(&r, 0);
		for (n = atoi(argv[3]); n > 0; --n)
			(void) sh_rng_next(&r);
		sh_classic_start(&g, sh_layout_classic[atoi(argv[2])], &r, 2, 1);
		sh_classic_register(&g);
		sh_classic_go(&g);
		memset(&in, 0, sizeof in);
		in.up = in.down = in.left = in.right = in.l = in.r = in.pick = in.start = in.cancel = -0x8000;
		for (f = 0; f < 360; ++f)
			sh_classic_frame(&g, &in, frame++);
		printf("after 360 frames: state %d cursor (%d,%d) cstate %d enabled %d\n", g.state,
		       sh_cursor_px(&g.cursor), sh_cursor_py(&g.cursor), g.cursor.state, g.cursor.in.enabled);
		for (f = 0; f < 40; ++f) {
			unsigned e;

			in.pick = (int16_t) (f < 36 ? f : -(f - 35));
			sh_classic_frame(&g, &in, frame++);
			if (g.nevents || f < 3 || f == 36) {
				printf("f%d pick %d: selected %d cursor (%d,%d) events", f, in.pick,
				       g.board.player[0].selected, sh_cursor_px(&g.cursor), sh_cursor_py(&g.cursor));
				for (e = 0; e < g.nevents; ++e)
					printf(" %d/%d", g.events[e].type, g.events[e].arg);
				printf("\n");
			}
		}
		return 0;
	}
	// pairs LAYOUT DRAWS N: the first N pairs of the deal's removal order
	// (a playable order) with each tile's cell and screen position on the
	// free mode's board -- to drive the cursor under an emulator.
	if (argc >= 5 && strcmp(argv[1], "pairs") == 0) {
		static sh_board_t b;
		sh_rng_t r;
		int n, k;

		sh_rng_seed(&r, 0);
		for (n = atoi(argv[3]); n > 0; --n)
			(void) sh_rng_next(&r);
		b.origin_x = 0x26;
		b.origin_y = 0x35;
		sh_board_deal(&b, sh_layout_classic[atoi(argv[2])], &r, 2);
		for (k = 0; k < 2 * atoi(argv[4]); ++k) {
			int c = b.pairs[k];
			int l = (c - SH_GRID_ORIGIN) / SH_GRID_LAYER;
			int row = ((c - SH_GRID_ORIGIN) % SH_GRID_LAYER) / SH_GRID_COLS;
			int col = (c - SH_GRID_ORIGIN) % SH_GRID_COLS;

			printf("pair %d tile %d: cell %d layer %d row %d col %d face %d kind %u at (%d,%d)\n",
			       k / 2, k % 2, c, l, row, col, b.facegrid[c], sh_kind(b.facegrid[c]),
			       b.origin_x + col * 8 - l * 4, b.origin_y + row * 10 - l * 4);
		}
		return 0;
	}
	// hit LAYOUT DRAWS X Y: the tile under screen point (X, Y) on the free
	// mode's board (seed 0 advanced DRAWS, option 2, origin (0x26, 0x35)),
	// and whether it is free -- what a pick there would do.
	if (argc >= 6 && strcmp(argv[1], "hit") == 0) {
		static sh_board_t b;
		sh_rng_t r;
		int n, c;

		sh_rng_seed(&r, 0);
		for (n = atoi(argv[3]); n > 0; --n)
			(void) sh_rng_next(&r);
		b.origin_x = 0x26;
		b.origin_y = 0x35;
		sh_board_deal(&b, sh_layout_classic[atoi(argv[2])], &r, 2);
		sh_board_place_all(&b);
		c = sh_board_hit(&b, atoi(argv[4]), atoi(argv[5]));
		if (c < 0) {
			printf("no tile\n");
			return 0;
		}
		printf("cell %d: layer %d row %d col %d face %d kind %u free %d\n", c,
		       (c - SH_GRID_ORIGIN) / SH_GRID_LAYER,
		       ((c - SH_GRID_ORIGIN) % SH_GRID_LAYER) / SH_GRID_COLS,
		       (c - SH_GRID_ORIGIN) % SH_GRID_COLS, b.cell[c].face,
		       sh_kind(b.cell[c].face), sh_board_is_free(&b, (unsigned) c));
		return 0;
	}
#endif
	if (argc >= 2 && strcmp(argv[1], "selftest") == 0) {
		SelfTest();
		if (failures) {
			printf("selftest: %d failure(s)\n", failures);
			return 1;
		}
		printf("selftest: ok\n");
		return 0;
	}
	printf("usage: shhost selftest | golden | rngcheck DUMP\n");
	return 2;
}
