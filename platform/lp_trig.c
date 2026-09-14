// Shanghai: Triple Threat for the Casio Loopy
// Copyright (C) 2026 Derek Quenneville
// SPDX-License-Identifier: GPL-2.0-or-later
//
// The original's sine helpers over its own table (0x06010CD4, extracted
// into sh_tables.h by tools/sh_tables.py): sub_06010CA4 (sin) and
// sub_06010CB4 (cos) return entry * 4 for an angle whose full turn is
// 0x1000000. The cursor's slides depend on the table's own rounding.
//

#include <stdint.h>

#include "sh_tables.h"

int32_t sh_trig_sin(uint32_t a)
{
	return (int32_t) sh_sin_table[(a >> 9) & 0x7FFF] * 4;
}

int32_t sh_trig_cos(uint32_t a)
{
	return (int32_t) sh_sin_table[((a >> 9) + 0x2000) & 0x7FFF] * 4;
}
