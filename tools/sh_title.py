#!/usr/bin/env python3
# Shanghai: Triple Threat for the Casio Loopy
# Copyright (C) 2026 Derek Quenneville
# SPDX-License-Identifier: GPL-2.0-or-later
"""The title screen's art (CG_TITLE.BIN) -> src/sh_gen/sh_title.h.

CG_TITLE.BIN (the Title rows):
  +0x00000  21 definitions of the 256-colour set (0x06070364): 8bpp, one
            palette for the set at +0x5E480 (256 words)
  +0x0E480  the NBG0 bitmap, 320 x 512 15-bit RGB words (the Great Wall
            photograph the title pans over)

The port's screen is 256 wide, so the bitmap is cropped to columns
32..287 and, having no RGB layer, quantised: the
sprites' used colours come first in the merged palette (entries 1..), the
photograph takes the rest through the same median cut as the stage
pictures (sh_pal.quantise), mapped to its own entries only so the
original's colour-offset set B (NBG0 alone) can be applied to them.
"""

import struct

import sh_lz
import sh_pal

DEFS = 0x06070364
NDEFS = 21
PALETTE = 0x5E480
BITMAP = 0xE480
BM_W, BM_H = 320, 512
CROP_X = 32
OUT_W = 256
DEF_SHANGHAI = 18           # the one definition the port resamples (the tickers stay 456 / 88 / 160 wide)


def _c_array(ctype, name, dims, values, fmt, per_line=12):
    out = [f'static const {ctype} {name}{dims} = {{']
    line = []
    for i, v in enumerate(values):
        line.append(fmt(v))
        if len(line) == per_line or i == len(values) - 1:
            out.append('\t' + ', '.join(line) + ',')
            line = []
    out.append('};')
    return '\n'.join(out) + '\n'


def extract(store):
    f = store.data('CG_TITLE.BIN')
    prog = store.prog
    defs = [struct.unpack('>hhhhHHI', prog.read(DEFS + 16 * i, 16)) for i in range(NDEFS)]
    pal = [(f[PALETTE + 2 * i] << 8) | f[PALETTE + 2 * i + 1] for i in range(256)]
    # the sprites: one 8bpp blob, the used colours renumbered from 1
    used = set()
    pieces = []
    for (w, h, hx, hy, bank, b2, off) in defs:
        px = bytes(f[off:off + w * h])
        used |= set(px)
        pieces.append(px)
    used.discard(0)
    colours = []
    cmap = {}
    lut = bytearray(256)
    for i in sorted(used):
        c = sh_pal.sat_rgb(pal[i])
        if c not in cmap:
            cmap[c] = len(colours) + 1
            colours.append(c)
        lut[i] = cmap[c]
    blob = bytearray()
    sdefs = []
    for i, ((w, h, hx, hy, bank, b2, off), px) in enumerate(zip(defs, pieces)):
        if i == DEF_SHANGHAI:
            # the SHANGHAI: logo (280 px centred on x 160) scaled to the
            # screen's 256 columns by nearest sampling, its hot spot with
            # it (a crop cut its letters)
            px = bytes(px[y * w + (x * w) // OUT_W] for y in range(h) for x in range(OUT_W))
            hx = -(OUT_W // 2)
            w = OUT_W
        sdefs.append((w, h, hx, hy, len(blob)))
        blob += bytes(lut[v] for v in px)
    # the photograph: its cropped columns as RGB, the histogram, the cut
    rows = []
    hist = {}
    for y in range(BM_H):
        base = BITMAP + (y * BM_W + CROP_X) * 2
        row = [sh_pal.sat_rgb((f[base + 2 * x] << 8) | f[base + 2 * x + 1]) for x in range(OUT_W)]
        rows.append(row)
        for c in row:
            hist[c] = hist.get(c, 0) + 1
    budget = 255 - len(colours)
    photo = sh_pal.quantise(hist, budget, colours)
    photo_base = 1 + len(colours)
    entries = list(photo)
    cache = {}
    bm = bytearray()
    for row in rows:
        for c in row:
            j = cache.get(c)
            if j is None:
                j = photo_base + sh_pal.nearest(c, entries)
                cache[c] = j
            bm.append(j)
    merged = [None] + colours + photo
    while len(merged) < 256:
        merged.append(None)
    return {'defs': sdefs, 'blob': bytes(blob), 'bm': bytes(bm), 'pal': merged,
            'nsprite': len(colours), 'nphoto': len(photo), 'photo_base': photo_base}


def header(m, lz_ref):
    words = [0 if c is None else sh_pal.loopy_word(c) for c in m['pal']]
    h = ['#ifndef SH_TITLE_H', '#define SH_TITLE_H', '',
         '// The title screen (TitleMain): CG_TITLE\'s 256-colour set as',
         '// one 8bpp blob (its colours at palette entries 1..SH_TITLE_SPRITE_N) and',
         '// the Great Wall photograph, cropped to 256 columns and quantised to the',
         '// entries from SH_TITLE_PHOTO_BASE.', '',
         f'#define SH_TITLE_DEFS {len(m["defs"])}', f'#define SH_TITLE_RAW {len(m["blob"])}',
         f'#define SH_TITLE_BM_W {OUT_W}', f'#define SH_TITLE_BM_H {BM_H}', f'#define SH_TITLE_CROP_X {CROP_X}',
         f'#define SH_TITLE_SPRITE_N {m["nsprite"]}', f'#define SH_TITLE_PHOTO_BASE {m["photo_base"]}',
         f'#define SH_TITLE_PHOTO_N {m["nphoto"]}', '',
         'extern const uint8_t sh_blob_title[];', 'extern const uint8_t sh_blob_title_bm[];',
         f'static const lp_lz_t sh_title_lz = {lz_ref("sh_blob_title")};',
         f'static const lp_lz_t sh_title_bm_lz = {lz_ref("sh_blob_title_bm")};', '',
         'static const sh_def_t sh_title_def[SH_TITLE_DEFS] = {']
    names = ['trademark line (the ticker)', 'JTB Photo credit', '(c)1995 Activision', 'line 16', 'line 32', 'line 48',
             'line 80', 'line 128', 'line 160', 'line 208', 'TRIPLE THREAT', 'ARCADE MODE (lit)', 'ARCADE MODE',
             'OPTIONS (lit)', 'OPTIONS', 'ORIGINAL MODE (lit)', 'ORIGINAL MODE', 'PRESS START BUTTON', 'SHANGHAI:',
             'menu cursor', 'ACTIVISION']
    for i, (w, hh, hx, hy, off) in enumerate(m['defs']):
        h.append(f'\t{{ {w}, {hh}, {hx}, {hy}, {off}u }},\t// {i} (0x{i:02X}) {names[i]}')
    h += ['};', '',
          "// The merged palette, Loopy RGB555.",
          _c_array('uint16_t', 'sh_title_pal', '[256]', words, lambda v: f'0x{v:04X}'),
          '#endif']
    return '\n'.join(h) + '\n'


def blobs(m):
    return [('sh_blob_title', len(m['blob']), sh_lz.compress(m['blob']), 'title.lz'),
            ('sh_blob_title_bm', len(m['bm']), sh_lz.compress(m['bm']), 'title_bm.lz')]


def golden_entries(m, sha):
    return {'title.blob': sha(m['blob']), 'title.bm': sha(m['bm']),
            'title.pal': sha(b''.join(struct.pack('>H', 0 if c is None else sh_pal.loopy_word(c)) for c in m['pal']))}
