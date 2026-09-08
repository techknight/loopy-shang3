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
