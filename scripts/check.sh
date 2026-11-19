#!/bin/bash
# Shanghai: Triple Threat for the Casio Loopy
# Copyright (C) 2026 Derek Quenneville
# SPDX-License-Identifier: GPL-2.0-or-later
#
# Everything that must be green before a commit: the host build's selftests
# under the sanitisers, the committed goldens, and the guard against
# disc-derived bytes in the tree. Extended as the milestones add checks
# (decoder selftests, cited.py non-regression).
#
# Usage: scripts/check.sh
#
set -e
SRC="$(cd "$(dirname "$0")/.." && pwd)"
cd "$SRC"

echo "== host selftest"
MAKE="$(command -v gmake || command -v make)"   # GNU make; gmake on macOS
"$MAKE" -s -f Makefile.host check
echo "== core goldens"
./shhost golden | diff - <(grep -v "^#" test/golden/rng.txt) && echo "rng golden ok"
echo "== the autopilot clears every stage of each game (AUTOPILOT=1's board play)"
for game in 0 1 2; do
	out="$(./shhost autoplay "$game" 1)" || { echo "$out"; exit 1; }
	echo "$out" | tail -n 1
done
echo "== the free mode's menu closing over each game's board (under the sanitisers)"
for game in 0 1 2; do
	./shhost menuclose "$game" 30
done

echo "== decoders against the disc"
python3 tools/sh_gfx.py --selftest
python3 tools/extract_sh.py --check
echo "== audio bake against the disc"
python3 tools/sat_seq.py --selftest
python3 tools/sh_audio.py --selftest

echo "== tree guard"
scripts/hooks/pre-commit --all

echo "== check.sh: all green"
