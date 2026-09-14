// Shanghai: Triple Threat for the Casio Loopy
// Copyright (C) 2026 Derek Quenneville
// SPDX-License-Identifier: GPL-2.0-or-later
//
// sub_060240B4 (seed) and sub_06024188 (draw), transcribed from the
// decompile and the listing.
//
// Seed: x[55] = seed; then for i = 1..54, at position p = (21 * i) mod 55
// (the original computes it with the compiler's division helper
// sub_060522C4): x[p] = mk; mj = x[p]... i.e. the Numerical Recipes ran3
// scatter with mk starting at 1 and mj at the seed, all in 32-bit wrap
// (no MBIG normalisation in the original). Then three warm-up passes:
// x[1..24] -= x[32..55], x[25..55] -= x[1..31]. Index = 55.
//
// Draw: with i the index, x[i] -= x[i+31] when i < 25, else x[i] -= x[i-24];
// then i = i + 1, wrapping 56 -> 1; return x[new i] & 0xFFFF.
//

#include "rng.h"

void sh_rng_seed(sh_rng_t *r, int32_t seed)
{
	// Unsigned on purpose: the original's subtractions wrap in 32 bits.
	uint32_t mj = (uint32_t) seed;
	uint32_t mk = 1;
	int i;

	r->x[55] = (uint32_t) seed;
	for (i = 1; i < 55; ++i) {
		int p = (21 * i) % 55;
		uint32_t t;

		r->x[p] = mk;
		t = mj - mk;
		mj = r->x[p];
		mk = t;
	}
	for (i = 0; i < 3; ++i) {
		int k;

		for (k = 1; k <= 24; ++k)
			r->x[k] -= r->x[k + 31];
		for (k = 25; k <= 55; ++k)
			r->x[k] -= r->x[k - 24];
	}
	r->i = 55;
}

uint32_t sh_rng_next(sh_rng_t *r)
{
	unsigned i = r->i;

	if (i < 25)
		r->x[i] -= r->x[i + 31];
	else
		r->x[i] -= r->x[i - 24];
	++i;
	if (i > 55)
		i = 1;
	r->i = (uint16_t) i;
	return r->x[i] & 0xFFFFu;
}
