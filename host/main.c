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
#include "board.h"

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
		sh_player_t p = { 0, 0 };
		int c1 = b.pairs[i], c2 = b.pairs[i + 1];

		CHECK(sh_board_pick(&b, &p, c1) == SH_PICK_SELECT);
		CHECK(sh_board_pick(&b, &p, c2) == SH_PICK_MATCH);
		sh_board_remove_dying(&b);
	}
	CHECK(b.left == 0);
	CHECK(sh_board_status(&b) == 0);
}

static void SelfTest(void)
{
	sh_rng_t r;

	CHECK(sizeof(uint32_t) == 4);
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
}

int main(int argc, char **argv)
{
	if (argc >= 2 && strcmp(argv[1], "golden") == 0) {
		RngGolden(stdout);
		return 0;
	}
	if (argc >= 3 && strcmp(argv[1], "rngcheck") == 0)
		return RngCompare(argv[2]);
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
