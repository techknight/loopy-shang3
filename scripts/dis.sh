#!/bin/bash
# Shanghai: Triple Threat for the Casio Loopy
# Copyright (C) 2026 Derek Quenneville
# SPDX-License-Identifier: GPL-2.0-or-later
#
# Regenerate the disassembly (build/a00.lst, build/a00_routines.txt) and
# diff its coverage against what the docs cite. The listing is derived
# from the disc and stays in build/ (gitignored).
#
# Usage: scripts/dis.sh
#
set -e
SRC="$(cd "$(dirname "$0")/.." && pwd)"
cd "$SRC"
PY="${PYTHON:-python3}"

# The two code segments: before the in-place data
# and the library after .bss. Pointer candidates inside them are traced
# when they decode plausibly (tools/dis_sh2.py --follow).
"$PY" tools/dis_sh2.py --report \
    --follow 06010000:0605483C --follow 060A24DC:060B693C

echo
# the reverse-engineering notes live outside the repository (../notes/docs)
"$PY" tools/cited.py build/a00_routines.txt ../notes/docs/*.md README.md | head -40
