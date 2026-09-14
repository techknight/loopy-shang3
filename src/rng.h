// Shanghai: Triple Threat for the Casio Loopy
// Copyright (C) 2026 Derek Quenneville
// SPDX-License-Identifier: GPL-2.0-or-later
//
// The original's random number generator: Knuth's 55-element subtractive
// generator, seeded and drawn exactly as sub_060240B4 / sub_06024188 do.
// Every deal and random pick in the
// port goes through this so a seed reproduces the original's sequence.
//

#ifndef SH_RNG_H
#define SH_RNG_H

#include <stdint.h>

typedef struct {
	uint32_t x[56];   // 0x060A0EDC: x[1..55] used, x[0] unused
	uint16_t i;       // 0x060A0EDA: the index, 1..55
} sh_rng_t;

// sub_060240B4(seed). main seeds with 0 at boot.
void sh_rng_seed(sh_rng_t *r, int32_t seed);

// sub_06024188(): the next value, 16 bits.
uint32_t sh_rng_next(sh_rng_t *r);

#endif
