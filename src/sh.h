// Shanghai: Triple Threat for the Casio Loopy
// Copyright (C) 2026 Derek Quenneville
// SPDX-License-Identifier: GPL-2.0-or-later
//
// The game core's shared declarations. Everything in src/ is hardware-free
// and builds on the host (Makefile.host) as well as the cartridge; the
// original's data structures are mirrored here so the tables the extractor
// pulls from the disc drop in without translation.
//
// Every value and behaviour in src/ cites the SH-2 routine or table it was
// read from. Nothing here is measured from an emulator.
//

#ifndef SH_H
#define SH_H

#include <stdint.h>

#define SH_VERSION "0.0.0"

#endif
