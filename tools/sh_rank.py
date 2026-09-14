#!/usr/bin/env python3
# Shanghai: Triple Threat for the Casio Loopy
# Copyright (C) 2026 Derek Quenneville
# SPDX-License-Identifier: GPL-2.0-or-later
"""The ranking screen's art (CG_RANK.BIN) -> src/sh_gen/sh_rank.h.

CG_RANK.BIN (the Demo/Rank rows):
  +0x00000  60 definitions of the 32k_256 set (0x06070A64): 8bpp through the
            palette at +0x18D00, converted to RGB by the original's loader
  +0x08300  the NBG0 picture, 304 x 224 8bpp, palette +0x18F00

The port's screen is 256 wide, so the picture is cropped to columns
24..279. The letters (definitions 13..53) are drawn
through VDP1 gouraud tables in the original (the named row: player 1's
table 0x0606660E, player 2's 0x06066616); the port carries tinted copies
of the letters' colours and maps through them (sh_rank_tint).
"""

import struct

import sh_lz
import sh_pal

DEFS = 0x06070A64
NDEFS = 60
PALETTE = 0x18D00
PICTURE = 0x8300
PIC_PALETTE = 0x18F00
PIC_W, PIC_H = 304, 224
CROP_X = 24
OUT_W = 256
LETTER_FIRST, LETTER_LAST = 13, 53
GOURAUD = (0x0606660E, 0x06066616)
FONT = 0x060664E4           # the text font: definition per ASCII code (0..95)
CHARS = 0x060665E4          # the name entry's character map (42 bytes)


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


def _gouraud(colour, table):
    # VDP1 gouraud: each component offset by (g - 16), g the table's 5-bit
    # component (0BBBBBGGGGGRRRRR words); the four corners of the tables
    # here are near-equal, so the mean is used. Colours are (r, g, b) 0..31.
    off = [sum(((w >> s) & 31) for w in table) / 4 - 16 for s in (0, 5, 10)]
    return tuple(max(0, min(31, int(round(c + d)))) for c, d in zip(colour, off))


def extract(store):
    f = store.data('CG_RANK.BIN')
    prog = store.prog
    defs = [struct.unpack('>hhhhHHI', prog.read(DEFS + 16 * i, 16)) for i in range(NDEFS)]
    pal = [(f[PALETTE + 2 * i] << 8) | f[PALETTE + 2 * i + 1] for i in range(256)]
    used = set()
    letter_used = set()
    pieces = []
    for i, (w, h, hx, hy, bank, b2, off) in enumerate(defs):
        px = bytes(f[off:off + w * h])
        used |= set(px)
        if LETTER_FIRST <= i <= LETTER_LAST:
            letter_used |= set(px)
        pieces.append(px)
    used.discard(0)
    letter_used.discard(0)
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
    for (w, h, hx, hy, bank, b2, off), px in zip(defs, pieces):
        sdefs.append((w, h, hx, hy, len(blob)))
        blob += bytes(lut[v] for v in px)
    # the tinted copies of the letters' colours, one set per gouraud table
    letter_entries = sorted(set(lut[i] for i in letter_used))
    tables = []
    for addr in GOURAUD:
        tables.append([prog.u16(addr + 2 * k) for k in range(4)])
    tint = [list(range(256)), list(range(256))]
    for t, table in enumerate(tables):
        for e in letter_entries:
            c = _gouraud(colours[e - 1], table)
            if c not in cmap:
                cmap[c] = len(colours) + 1
                colours.append(c)
            tint[t][e] = cmap[c]
    ppal = [sh_pal.sat_rgb((f[PIC_PALETTE + 2 * i] << 8) | f[PIC_PALETTE + 2 * i + 1]) for i in range(256)]
    hist = {}
    rows = []
    for y in range(PIC_H):
        row = bytes(f[PICTURE + y * PIC_W + CROP_X:PICTURE + y * PIC_W + CROP_X + OUT_W])
        rows.append(row)
        for v in row:
            hist[ppal[v]] = hist.get(ppal[v], 0) + 1
    budget = 255 - len(colours)
    photo = sh_pal.quantise(hist, budget, colours)
    photo_base = 1 + len(colours)
    plut = [photo_base + sh_pal.nearest(ppal[i], photo) for i in range(256)]
    pic = bytearray()
    for row in rows:
        pic += bytes(plut[v] for v in row)
    merged = [None] + colours + photo
    while len(merged) < 256:
        merged.append(None)
    font = [prog.s16(FONT + 2 * c) for c in range(96)]
    chars = bytes(prog.read(CHARS, 42))
    return {'defs': sdefs, 'blob': bytes(blob), 'pic': bytes(pic), 'pal': merged, 'tint': tint,
            'nsprite': len(colours), 'nphoto': len(photo), 'photo_base': photo_base,
            'font': font, 'chars': chars}


def header(m, lz_ref):
    words = [0 if c is None else sh_pal.loopy_word(c) for c in m['pal']]
    h = ['#ifndef SH_RANK_H', '#define SH_RANK_H', '',
         '// The ranking screen (RankMain / RankNaming): CG_RANK\'s 32k_256',
         '// set as one 8bpp blob, the picture cropped to 256 columns and quantised, the',
         '// letters\' gouraud tints as palette copies, the text font and the name map.', '',
         f'#define SH_RANK_DEFS {len(m["defs"])}', f'#define SH_RANK_RAW {len(m["blob"])}',
         f'#define SH_RANK_PIC_W {OUT_W}', f'#define SH_RANK_PIC_H {PIC_H}', f'#define SH_RANK_CROP_X {CROP_X}',
         f'#define SH_RANK_SPRITE_N {m["nsprite"]}', f'#define SH_RANK_PHOTO_BASE {m["photo_base"]}',
         f'#define SH_RANK_PHOTO_N {m["nphoto"]}', '',
         'extern const uint8_t sh_blob_rank[];', 'extern const uint8_t sh_blob_rank_pic[];',
         f'static const lp_lz_t sh_rank_lz = {lz_ref("sh_blob_rank")};',
         f'static const lp_lz_t sh_rank_pic_lz = {lz_ref("sh_blob_rank_pic")};', '',
         'static const sh_def_t sh_rank_def[SH_RANK_DEFS] = {']
    for i, (w, hh, hx, hy, off) in enumerate(m['defs']):
        h.append(f'\t{{ {w}, {hh}, {hx}, {hy}, {off}u }},\t// {i} (0x{i:02X})')
    h += ['};', '',
          '// The letters\' entries through the gouraud tables 0x0606660E (player 1) and',
          '// 0x06066616 (player 2): entry -> tinted entry (others unchanged).',
          _c_array('uint8_t', 'sh_rank_tint', '[2][256]', m['tint'][0] + m['tint'][1], str, 16),
          '// 0x060664E4: the text font, the definition per ASCII code 0..95 (-1 none).',
          _c_array('int16_t', 'sh_rank_font', '[96]', m['font'], str, 16),
          '// 0x060665E4: the name entry\'s characters by code 0..41 (40 = backspace, 41 = end).',
          'static const char sh_rank_chars[43] = "' + m['chars'].decode('latin-1').replace('\\', '\\\\').replace('"', '\\"') + '";',
          "// The merged palette, Loopy RGB555.",
          _c_array('uint16_t', 'sh_rank_pal', '[256]', words, lambda v: f'0x{v:04X}'),
          '#endif']
    return '\n'.join(h) + '\n'


def blobs(m):
    return [('sh_blob_rank', len(m['blob']), sh_lz.compress(m['blob']), 'rank.lz'),
            ('sh_blob_rank_pic', len(m['pic']), sh_lz.compress(m['pic']), 'rank_pic.lz')]


def golden_entries(m, sha):
    return {'rank.blob': sha(m['blob']), 'rank.pic': sha(m['pic']),
            'rank.pal': sha(b''.join(struct.pack('>H', 0 if c is None else sh_pal.loopy_word(c)) for c in m['pal']))}
