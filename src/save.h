// Shanghai: Triple Threat for the Casio Loopy
// Copyright (C) 2026 Derek Quenneville
// SPDX-License-Identifier: GPL-2.0-or-later
//
// The backup record SHANG_TH_01: the five saved areas
// packed back to back (the table 0x06065DDC, sub_06022DA8 / sub_06022DEA)
// and the CRC over them (sub_06022CFA). Hardware-free; the Loopy side
// (platform/lp_game.c) fills the record from the game's globals and
// keeps it in the cartridge SRAM.

#ifndef SH_SAVE_H
#define SH_SAVE_H

#include <stdint.h>

// The record's byte layout (the areas in the table's order).
#define SH_SAVE_OFF_CRC 0          // u16 0x060A24B0: the CRC of bytes 2..209
#define SH_SAVE_OFF_OPTION 2       // 13 bytes 0x060A0D95..0x060A0DA1
#define SH_SAVE_OFF_RANK 15        // 3 modes x 5 entries x 12 bytes, 0x060A0DA4
#define SH_SAVE_OFF_FURTHEST 195   // 4 x u16 0x060A0E58: the furthest stage a mode
#define SH_SAVE_OFF_FREE 203       // 7 bytes 0x060A0E60..66: BGM, picture, free stages, free mode
#define SH_SAVE_SIZE 210
#define SH_SAVE_OPTIONS 13
#define SH_SAVE_RANK_ENTRY 12      // {u32 score, char name[4], s16 stage + 1, u8 player, pad}

// sub_06022CFA: CRC-16 over rec[2 .. SH_SAVE_SIZE - 1] (polynomial 0x8408
// bit-reversed, seeded 0xFFFF, complemented: CRC-16/X-25).
uint16_t sh_save_crc(const uint8_t *rec);

// The same over an arbitrary buffer (the selftest's check value).
uint16_t sh_save_crc_bytes(const uint8_t *p, unsigned n);

#endif
