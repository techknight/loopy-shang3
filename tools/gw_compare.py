#!/usr/bin/env python3
# Shanghai: Triple Threat for the Casio Loopy
# Copyright (C) 2026 Derek Quenneville
# SPDX-License-Identifier: GPL-2.0-or-later
"""Diff the port's Great Wall simulation against the original's grid dumps.

    python3 tools/gw_compare.py build/port_sim.txt bizhawk/out gw2_grid [OFFSET]

OFFSET (default 0) is the dump index at which the original's second pick
registered (its press lands a frame or two after the schedule's start):
port frame n is compared with dump n + OFFSET.

port_sim.txt is `shhost gwsim`'s output (one line a frame: F<n> then
<state><face> in hex per cell of the 9 x 35 grid); the dumps are
bizhawk/gw_probe2.lua's gw2_grid_NNNN.bin (the 1260 grid bytes: state,
face, and the drawer's two copies per cell). Prints, per frame, the
cells whose state or face differ (the copies are not compared), and a
summary. Verification only.
"""

import os
import sys


def main(argv):
    sim_path, dump_dir, prefix = argv[1], argv[2], argv[3]
    offset = int(argv[4]) if len(argv) > 4 else 0
    # Beijing's dumps (bj_probe.lua): 170 cells of 5 bytes, the state at +0
    # and the face at +2; the simulation's cell i is the dump's cell i
    beijing = len(argv) > 5 and argv[5] == 'bj'
    cells, size, face_at, pad = (170, 5, 2, 0) if beijing else (9 * 35, 4, 1, 3)
    sim = {}
    for line in open(sim_path, encoding='utf-8'):
        parts = line.split()
        if not parts or not parts[0].startswith('F'):
            continue
        n = int(parts[0][1:])
        sim[n] = [(int(c[:2], 16), int(c[2:], 16)) for c in parts[1:]]
    first_bad = None
    bad_frames = 0
    frames = 0
    for n in sorted(sim):
        path = os.path.join(dump_dir, f'{prefix}_{n + offset:04d}.bin')
        if not os.path.exists(path):
            continue
        d = open(path, 'rb').read()
        # the dump starts at cell (0, 0) (+0x67); the simulation prints
        # from the three padding cells before it
        orig = [(d[size * i], d[size * i + face_at]) for i in range(cells)]
        diffs = [(i + pad, sim[n][i + pad], orig[i]) for i in range(cells - pad) if sim[n][i + pad] != orig[i]]
        frames += 1
        if diffs:
            bad_frames += 1
            if first_bad is None:
                first_bad = n
            if bad_frames <= 6:
                print(f'F{n}: {len(diffs)} cells differ; first few:')
                for i, p, o in diffs[:8]:
                    row, col = ((i // 17) - 1, (i % 17) - 1) if beijing else ((i - 3) // 35, (i - 3) % 35)
                    print(f'  cell {i} (row {row} col {col}): port state {p[0]:02X} face {p[1]:02X}, original state {o[0]:02X} face {o[1]:02X}')
    print(f'{frames} frames compared, {bad_frames} differ' + (f', the first at F{first_bad}' if first_bad is not None else ''))
    return 1 if bad_frames else 0


if __name__ == '__main__':
    sys.exit(main(sys.argv))
