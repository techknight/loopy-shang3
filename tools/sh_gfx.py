#!/usr/bin/env python3
# Shanghai: Triple Threat for the Casio Loopy
# Copyright (C) 2026 Derek Quenneville
# SPDX-License-Identifier: GPL-2.0-or-later
"""Decoders for the disc's CG_*.BIN graphics.

Every CG file is headerless 8bpp indexed pixels with a 256-entry 15-bit
palette in its last 512 bytes, big-endian words in the Saturn's own
0BBBBBGGGGGRRRRR order.  This module knows the two layouts that are fixed
by the file sizes -- the 320x248 stage backgrounds and the 16x24 tile cell
sheets -- and renders any other file at a caller-given width for looking
at.  Which sub-rectangles of the other sheets the game uses comes from the
program's sprite definitions (M2), not from guessing here.

    python3 tools/sh_gfx.py --all build/gfx        # PNGs of everything
    python3 tools/sh_gfx.py --st 1 --out st01.png
    python3 tools/sh_gfx.py --cells CG_PAIA1.BIN --out paia1.png
    python3 tools/sh_gfx.py --sheet CG_MAP.BIN --width 640 --out map.png
    python3 tools/sh_gfx.py --selftest

Palette conversion: the Saturn packs red in the low five bits and blue in
bits 10-14; the Loopy's RGB555 is the reverse (red high, blue low).  The
conversion swaps the two fields and is lossless.  All output PNGs here are
for eyes only and are gitignored.
"""
import os
import struct
import sys

HERE = os.path.dirname(os.path.abspath(__file__))
sys.path.insert(0, HERE)
from saturn_disc import Disc, DiscError  # noqa: E402

PAL_BYTES = 512

# CG_ST01..21: a 160-byte prefix, a 2,560-byte block that is NOT picture
# (rendered as eight 320-byte rows it is a 20-px-periodic pattern; what
# the program does with it is an M2 question), the 320x240 picture, a
# gap, two 16-colour sub-palettes, a gap, the palette.  82,080 bytes
# exactly.  st_image() returns the 240 picture rows.
ST_W, ST_H = 320, 240
ST_PREFIX = 160
ST_BLOCK = 2560
ST_PIX_OFF = ST_PREFIX + ST_BLOCK
ST_SUBPAL_OFF = 0x136C0
ST_SIZE = 82080

# CG_PAIA*/PAIB*: 16x24 cells.  Most tile faces sit in the top 20 rows
# with the 3D edge below, but some cells use all 24.
CELL_W, CELL_H = 16, 24
CELL_BYTES = CELL_W * CELL_H


def sat_rgb555(word):
    """Saturn 15-bit colour word -> (r, g, b) each 0..31."""
    return word & 31, (word >> 5) & 31, (word >> 10) & 31


def sat_to_loopy(word):
    """Saturn 0BBBBBGGGGGRRRRR -> Loopy RGB555 (red high)."""
    r, g, b = sat_rgb555(word)
    return (r << 10) | (g << 5) | b


def palette(data):
    """The 256 Saturn colour words at the end of a CG file."""
    return list(struct.unpack('>256H', data[-PAL_BYTES:]))


def palette_rgb8(pal):
    out = []
    for w in pal:
        r, g, b = sat_rgb555(w)
        out.append(((r << 3) | (r >> 2), (g << 3) | (g >> 2), (b << 3) | (b >> 2)))
    return out


def st_image(data):
    """A stage background -> (width, height, pixels, subpals, palette)."""
    if len(data) != ST_SIZE:
        raise ValueError(f'stage file is {len(data)} bytes, expected {ST_SIZE}')
    pix = data[ST_PIX_OFF:ST_PIX_OFF + ST_W * ST_H]
    sub = struct.unpack('>32H', data[ST_SUBPAL_OFF:ST_SUBPAL_OFF + 64])
    return ST_W, ST_H, pix, (sub[:16], sub[16:]), palette(data)


def st_block(data):
    """The 2,560 bytes between the prefix and the picture, meaning unknown."""
    return data[ST_PREFIX:ST_PREFIX + ST_BLOCK]


def cells(data):
    """A tile sheet -> list of 384-byte cells (16 wide, 24 rows)."""
    body = data[:-PAL_BYTES]
    n = len(body) // CELL_BYTES
    return [body[i * CELL_BYTES:(i + 1) * CELL_BYTES] for i in range(n)]


def cell_pixel(cell, x, y):
    return cell[y * CELL_W + x]


def sheet(data, width):
    """Any CG file as rows of `width` bytes (the last partial row dropped)."""
    body = data[:-PAL_BYTES]
    h = len(body) // width
    return width, h, body[:width * h]


def used_colours(pix):
    seen = bytearray(256)
    for b in pix:
        seen[b] = 1
    return [i for i in range(256) if seen[i]]


# --- PNG output (PIL) --------------------------------------------------------

def save_png(path, w, h, pix, pal, scale=1):
    from PIL import Image
    im = Image.frombytes('P', (w, h), bytes(pix))
    flat = []
    for r, g, b in palette_rgb8(pal):
        flat += [r, g, b]
    im.putpalette(flat)
    if scale != 1:
        im = im.resize((w * scale, h * scale), Image.NEAREST)
    im.save(path)


def save_cells_png(path, cs, pal, per_row=16, scale=1):
    w = per_row * CELL_W
    h = ((len(cs) + per_row - 1) // per_row) * CELL_H
    pix = bytearray(w * h)
    for i, c in enumerate(cs):
        cx, cy = (i % per_row) * CELL_W, (i // per_row) * CELL_H
        for y in range(CELL_H):
            pix[(cy + y) * w + cx:(cy + y) * w + cx + CELL_W] = c[y * CELL_W:(y + 1) * CELL_W]
    save_png(path, w, h, pix, pal, scale)


# Widths for the sheets whose sub-rectangles are not yet known from the
# program: for looking at only.
SHEET_WIDTHS = {
    'CG_MAP.BIN': 640, 'CG_RANK.BIN': 304, 'CG_TITLE.BIN': 640,
    'CG_TEST.BIN': 224, 'CG_SEL.BIN': 240, 'CG_GAME.BIN': 320,
    'CG_END.BIN': 320, 'CG_CONF.BIN': 320, 'CG_BNS.BIN': 320,
    'CG_GORG.BIN': 320, 'CG_GARC.BIN': 320, 'CG_MESS.BIN': 320,
}


def selftest(disc):
    """Structural checks that hold for the known disc; hashes of the decoded
    data go to test/golden/gfx_sha1.txt (extract_sh.py)."""
    import hashlib
    ok = True
    for i in range(1, 22):
        d = disc.file(f'CG_ST{i:02d}.BIN')
        w, h, pix, sub, pal = st_image(d)
        assert len(pix) == ST_W * ST_H
        # Every ST file has the same skeleton: zero gaps around the
        # sub-palettes, and a magenta key (7C1F) in each sub-palette.
        if any(d[ST_PIX_OFF + ST_W * ST_H:ST_SUBPAL_OFF]) or \
           any(d[ST_SUBPAL_OFF + 64:ST_SIZE - PAL_BYTES]):
            print(f'CG_ST{i:02d}: non-zero padding'); ok = False
        if 0x7C1F not in sub[0] or 0x7C1F not in sub[1]:
            print(f'CG_ST{i:02d}: sub-palettes without the magenta key'); ok = False
    # The three A sheets share one palette and the three B sheets another
    # (seen 2026-09-08: two distinct palettes over the six files).
    for fam, want in (('CG_PAIA', 172), ('CG_PAIB', 154)):
        pals = set()
        for k in '123':
            d = disc.file(f'{fam}{k}.BIN')
            pals.add(hashlib.sha1(d[-PAL_BYTES:]).hexdigest())
            cs = cells(d)
            if len(cs) != want:
                print(f'{fam}{k}: {len(cs)} cells, expected {want}'); ok = False
        if len(pals) != 1:
            print(f'{fam}* palettes differ: {len(pals)} distinct'); ok = False
    print('sh_gfx selftest:', 'ok' if ok else 'FAILED')
    return ok


def main(argv):
    import argparse
    ap = argparse.ArgumentParser(description=__doc__.split('\n')[0])
    ap.add_argument('--st', type=int, help='stage background 1..21')
    ap.add_argument('--cells', metavar='NAME', help='tile sheet, e.g. CG_PAIA1.BIN')
    ap.add_argument('--sheet', metavar='NAME', help='any CG file, rendered --width wide')
    ap.add_argument('--width', type=int, default=320)
    ap.add_argument('--scale', type=int, default=1)
    ap.add_argument('--out', default=None)
    ap.add_argument('--all', metavar='DIR', help='render every CG file into DIR')
    ap.add_argument('--census', action='store_true', help='print colours used per file')
    ap.add_argument('--selftest', action='store_true')
    a = ap.parse_args(argv)
    try:
        disc = Disc.open()
    except DiscError as e:
        print(f'sh_gfx: {e}', file=sys.stderr)
        return 2
    if a.selftest:
        return 0 if selftest(disc) else 1
    if a.st:
        w, h, pix, sub, pal = st_image(disc.file(f'CG_ST{a.st:02d}.BIN'))
        save_png(a.out or f'st{a.st:02d}.png', w, h, pix, pal, a.scale)
    if a.cells:
        d = disc.file(a.cells)
        save_cells_png(a.out or 'cells.png', cells(d), palette(d), scale=a.scale)
    if a.sheet:
        d = disc.file(a.sheet)
        w, h, pix = sheet(d, a.width)
        save_png(a.out or 'sheet.png', w, h, pix, palette(d), a.scale)
    if a.all:
        os.makedirs(a.all, exist_ok=True)
        for name, lba, size in disc.files():
            if not name.startswith('CG_') or name == 'CG_GKEEP.BIN':
                continue
            d = disc.file(name)
            stem = os.path.join(a.all, name[:-4].lower())
            if name.startswith('CG_ST'):
                w, h, pix, sub, pal = st_image(d)
                save_png(stem + '.png', w, h, pix, pal)
            elif name.startswith('CG_PAI'):
                save_cells_png(stem + '.png', cells(d), palette(d))
            else:
                w, h, pix = sheet(d, SHEET_WIDTHS.get(name, 320))
                save_png(stem + '.png', w, h, pix, palette(d))
            print(f'{name:14} -> {stem}.png')
    if a.census:
        for name, lba, size in disc.files():
            if not name.startswith('CG_') or name == 'CG_GKEEP.BIN':
                continue
            d = disc.file(name)
            used = used_colours(d[:-PAL_BYTES])
            pal = palette(d)
            print(f'{name:14} {len(used):3d} colours used; '
                  f'pal[0]={pal[0]:04X} pal[255]={pal[255]:04X}')
    return 0


if __name__ == '__main__':
    sys.exit(main(sys.argv[1:]))
