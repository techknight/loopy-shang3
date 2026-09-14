// Shanghai: Triple Threat for the Casio Loopy
// Copyright (C) 2026 Derek Quenneville
// SPDX-License-Identifier: GPL-2.0-or-later
//
// The backup record's CRC. sub_06022CFA builds a 256-entry
// table of the reflected polynomial 0x8408 on a heap buffer each call,
// runs the bytes after the CRC word through it from 0xFFFF and returns
// the complement: CRC-16/X-25 (the check value of "123456789" is 0x906E).

#include "save.h"

static uint16_t Step(uint16_t crc, uint8_t b)
{
	unsigned v = (unsigned) ((crc ^ b) & 0xFF);
	int k;

	for (k = 0; k < 8; ++k)
		v = (v & 1) ? (v >> 1) ^ 0x8408u : v >> 1;
	return (uint16_t) ((crc >> 8) ^ v);
}

uint16_t sh_save_crc_bytes(const uint8_t *p, unsigned n)
{
	uint16_t crc = 0xFFFF;

	while (n--)
		crc = Step(crc, *p++);
	return (uint16_t) (crc ^ 0xFFFF);
}

uint16_t sh_save_crc(const uint8_t *rec)
{
	return sh_save_crc_bytes(rec + 2, SH_SAVE_SIZE - 2);
}
