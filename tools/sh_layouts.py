#!/usr/bin/env python3
# Shanghai: Triple Threat for the Casio Loopy
# Copyright (C) 2026 Derek Quenneville
# SPDX-License-Identifier: GPL-2.0-or-later
"""The four layout tables, decoded from A00.BIN.

    python3 tools/sh_layouts.py --counts             # tiles per entry, per table
    python3 tools/sh_layouts.py --show classic 0      # ASCII picture of an entry
    python3 tools/sh_layouts.py --selftest            # the structural facts the doc states

Formats (all read by the deal routines named in the doc):

  classic   0x06072B44, 30 x 300 bytes: 75 big-endian u32 = word[layer*15 +
            row], bit (31 - col) = a tile whose top-left half-cell is
            (layer, row, col); 32 x 15 half-cells of 8 x 10 px, 5 layers.
  qingdao   0x06077B6C, same format, columns 0..15 only (mirrored at build).
  greatwall 0x06074E6C, 30 x 32 bytes: 8 rows, each a u32 bit stream over
            32 half-cells MSB first: 0 = one empty cell, 1 = a tile two
            cells wide whose next bit says 0 normal / 1 wall.
  beijing   0x0607576C, 30 x 128 bytes: 8 rows x 16 cells, a byte per
            cell: 0 empty, 1 tile, 0xFF wall.

extract_sh.py turns these into src/sh_gen/sh_layouts.h; nothing here is
committed (the tables are the game's).
"""
import os
import struct
import sys

HERE = os.path.dirname(os.path.abspath(__file__))
sys.path.insert(0, HERE)
from saturn_disc import Disc, DiscError  # noqa: E402

CLASSIC = 0x06072B44
GREATWALL = 0x06074E6C
BEIJING = 0x0607576C
QINGDAO = 0x06077B6C
LAYERS, ROWS, COLS = 5, 15, 32
CLASSIC_COUNT = 30
GREATWALL_COUNT = 30
BEIJING_COUNT = 30
QINGDAO_COUNT = 18      # sub_06032494 draws 0..17; 22 entries look valid


def classic_entry(p, base, n):
    """-> list of (layer, row, col) in the deal's scan order."""
    tiles = []
    a = base + n * 300
    for layer in range(LAYERS):
        for row in range(ROWS):
            w = p.u32(a + (layer * ROWS + row) * 4)
            for col in range(COLS):
                if w & (1 << (31 - col)):
                    tiles.append((layer, row, col))
    return tiles


def greatwall_entry(p, n):
    """-> list of (row, col, kind) with kind 'tile' or 'wall'; col in half-cells."""
    tiles = []
    a = GREATWALL + n * 32
    for row in range(8):
        w = p.u32(a + row * 4)
        bit = 31
        col = 0
        while bit >= 0 and col < COLS:
            if (w >> bit) & 1:
                bit -= 1
                wall = (w >> bit) & 1 if bit >= 0 else 0
                tiles.append((row, col, 'wall' if wall else 'tile'))
                col += 2
            else:
                col += 1
            bit -= 1
    return tiles


def beijing_entry(p, n):
    """-> 8 rows of 16 values (0 empty, 1 tile, 0xFF wall)."""
    a = BEIJING + n * 128
    return [[p.u8(a + r * 16 + c) for c in range(16)] for r in range(8)]


def classic_ascii(tiles, cols=COLS):
    grid = [[['.'] * cols for _ in range(ROWS)] for _ in range(LAYERS)]
    for layer, row, col in tiles:
        grid[layer][row][col] = '#'
    out = []
    for layer in range(LAYERS):
        n = sum(1 for t in tiles if t[0] == layer)
        if n == 0:
            continue
        out.append(f'layer {layer} ({n})')
        out += [''.join(r) for r in grid[layer]]
    return '\n'.join(out)


def selftest(p):
    ok = True
    for n in range(CLASSIC_COUNT):
        c = len(classic_entry(p, CLASSIC, n))
        if c != 144:
            print(f'classic {n}: {c} tiles, expected 144'); ok = False
    for n in range(QINGDAO_COUNT):
        t = classic_entry(p, QINGDAO, n)
        if len(t) != 73 or any(col >= 16 for _, _, col in t):
            print(f'qingdao {n}: {len(t)} tiles / columns past 15'); ok = False
    gw0 = greatwall_entry(p, 0)
    if sum(1 for t in gw0 if t[2] == 'tile') != 106:
        print(f'greatwall 0: {len(gw0)} entries, expected 106 tiles'); ok = False
    b1 = beijing_entry(p, 1)
    walls = sum(1 for r in b1 for v in r if v == 0xFF)
    if walls != 2:
        print(f'beijing 1: {walls} walls, expected 2'); ok = False
    print('sh_layouts selftest:', 'ok' if ok else 'FAILED')
    return ok


def main(argv):
    try:
        p = Disc.open().program()
    except DiscError as e:
        print(f'sh_layouts: {e}', file=sys.stderr)
        return 2
    if '--selftest' in argv:
        return 0 if selftest(p) else 1
    if '--counts' in argv:
        for n in range(CLASSIC_COUNT):
            t = classic_entry(p, CLASSIC, n)
            per = [sum(1 for x in t if x[0] == L) for L in range(LAYERS)]
            print(f'classic {n:2d}: {len(t)} = {"/".join(map(str, per))}')
        for n in range(GREATWALL_COUNT):
            t = greatwall_entry(p, n)
            print(f'greatwall {n:2d}: {sum(1 for x in t if x[2]=="tile")} tiles, '
                  f'{sum(1 for x in t if x[2]=="wall")} walls')
        for n in range(BEIJING_COUNT):
            g = beijing_entry(p, n)
            print(f'beijing {n:2d}: {sum(1 for r in g for v in r if v == 1)} tiles, '
                  f'{sum(1 for r in g for v in r if v == 0xFF)} walls')
        for n in range(QINGDAO_COUNT + 4):
            print(f'qingdao {n:2d}: {len(classic_entry(p, QINGDAO, n))} tiles')
        return 0
    if '--show' in argv:
        i = argv.index('--show')
        which, n = argv[i + 1], int(argv[i + 2])
        if which == 'classic':
            print(classic_ascii(classic_entry(p, CLASSIC, n)))
        elif which == 'qingdao':
            print(classic_ascii(classic_entry(p, QINGDAO, n), cols=16))
        elif which == 'greatwall':
            rows = [['.'] * COLS for _ in range(8)]
            for row, col, kind in greatwall_entry(p, n):
                rows[row][col] = 'W' if kind == 'wall' else '#'
                rows[row][col + 1] = ' '
            print('\n'.join(''.join(r) for r in rows))
        elif which == 'beijing':
            for r in beijing_entry(p, n):
                print(''.join('.' if v == 0 else 'W' if v == 0xFF else '#' for v in r))
        return 0
    print(__doc__)
    return 0


if __name__ == '__main__':
    sys.exit(main(sys.argv[1:]))
