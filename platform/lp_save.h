// Shanghai: Triple Threat for the Casio Loopy
// Copyright (C) 2026 Derek Quenneville
// SPDX-License-Identifier: GPL-2.0-or-later
//
// Battery-backed save RAM.
//

#ifndef __LP_SAVE_H__
#define __LP_SAVE_H__

#include <stdint.h>

// Fixed block offsets within SRAM: one block, the original's backup
// record SHANG_TH_01 (src/save.h) behind the header.
#define LP_SAVE_OFF_RECORD 0x0000
// PROFILE=1 builds only: the frame-time log (lp_prof.c), from here to the
// end of SRAM. The record above takes 218 bytes.
#define LP_SAVE_OFF_PROF 0x0100

// Returns 0 (dst untouched) unless a block of exactly this length was
// previously written at this offset.
int LP_SaveRead(uint32_t offset, void *dst, uint16_t len);
void LP_SaveWrite(uint32_t offset, const void *src, uint16_t len);

#endif
