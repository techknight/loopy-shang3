#!/usr/bin/env python3
# Shanghai: Triple Threat for the Casio Loopy
# Copyright (C) 2026 Derek Quenneville
# SPDX-License-Identifier: GPL-2.0-or-later
"""The select screen's art (CG_SEL.BIN) -> src/sh_gen/sh_sel.h.

CG_SEL.BIN (the Select rows):
  +0x00000  63 definitions of the 256-colour set (0x06070EB4): 8bpp, the
            set's palette at +0x54180 (256 words)
  +0x41580  the NBG0 picture, 320 x 240 8bpp, its palette at +0x54380

The port's screen is 256 wide, so the picture is cropped to columns
32..287; the two 256-entry palettes become one: the
sprites' used colours first (entries 1..), the picture quantised into
the rest (sh_pal.quantise) and mapped to its own entries.
"""

import struct

import sh_lz
import sh_pal

DEFS = 0x06070EB4
NDEFS = 63
PALETTE = 0x54180
PICTURE = 0x41580
PIC_PALETTE = 0x54380
PIC_W, PIC_H = 320, 240
CROP_X = 32
OUT_W = 256
MODE_TABLE = 0x06066720     # 4 x {pic def, x, y, text def, x, y} (s16)
SYMBOLS = 0x06066750        # the password symbols in cursor order
PASSWORDS = 0x060729DC      # 30 stages x 3 modes: pointers to 3-char codes
TEXT_FIRST = 47             # definitions 47..50: the rules texts, 264x88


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
    f = store.data('CG_SEL.BIN')
    prog = store.prog
    defs = [struct.unpack('>hhhhHHI', prog.read(DEFS + 16 * i, 16)) for i in range(NDEFS)]
    pal = [(f[PALETTE + 2 * i] << 8) | f[PALETTE + 2 * i + 1] for i in range(256)]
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
    # the four rules texts (47..50, 23 KB each) are their own blobs, unpacked
    # one at a time (the scene's RAM); the rest is one blob
    blob = bytearray()
    texts = []
    sdefs = []
    for i, ((w, h, hx, hy, bank, b2, off), px) in enumerate(zip(defs, pieces)):
        px = bytes(lut[v] for v in px)
        if TEXT_FIRST <= i < TEXT_FIRST + 4:
            sdefs.append((w, h, hx, hy, 0))
            texts.append(px)
        else:
            sdefs.append((w, h, hx, hy, len(blob)))
            blob += px
    ppal = [sh_pal.sat_rgb((f[PIC_PALETTE + 2 * i] << 8) | f[PIC_PALETTE + 2 * i + 1]) for i in range(256)]
    hist = {}
    rows = []
    for y in range(PIC_H):
        row = bytes(f[PICTURE + y * PIC_W + CROP_X:PICTURE + y * PIC_W + CROP_X + OUT_W])
        rows.append(row)
        for v in row:
            c = ppal[v]
            hist[c] = hist.get(c, 0) + 1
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
    modes = [[prog.s16(MODE_TABLE + m * 12 + 2 * i) for i in range(6)] for m in range(4)]
    symbols = bytes(prog.read(SYMBOLS, 39)).decode('ascii')
    codes = []
    for stage in range(30):
        row = []
        for mode in range(3):
            t = prog.u32(PASSWORDS + stage * 12 + mode * 4)
            row.append(bytes(prog.read(t, 3)).decode('ascii'))
        codes.append(row)
    return {'defs': sdefs, 'blob': bytes(blob), 'texts': texts, 'pic': bytes(pic), 'pal': merged,
            'nsprite': len(colours), 'nphoto': len(photo), 'photo_base': photo_base,
            'modes': modes, 'symbols': symbols, 'codes': codes}


def header(m, lz_ref):
    words = [0 if c is None else sh_pal.loopy_word(c) for c in m['pal']]
    h = ['#ifndef SH_SEL_H', '#define SH_SEL_H', '',
         '// The select screen (SelMain): CG_SEL\'s 256-colour set as one',
         '// 8bpp blob (entries 1..SH_SEL_SPRITE_N), the picture cropped to 256 columns',
         '// and quantised to the entries from SH_SEL_PHOTO_BASE, the mode table, the',
         '// password symbols and the codes.', '',
         f'#define SH_SEL_DEFS {len(m["defs"])}', f'#define SH_SEL_RAW {len(m["blob"])}',
         f'#define SH_SEL_TEXT_FIRST {TEXT_FIRST}', f'#define SH_SEL_TEXT_RAW {len(m["texts"][0])}',
         f'#define SH_SEL_PIC_W {OUT_W}', f'#define SH_SEL_PIC_H {PIC_H}', f'#define SH_SEL_CROP_X {CROP_X}',
         f'#define SH_SEL_SPRITE_N {m["nsprite"]}', f'#define SH_SEL_PHOTO_BASE {m["photo_base"]}',
         f'#define SH_SEL_PHOTO_N {m["nphoto"]}', '',
         'extern const uint8_t sh_blob_sel[];', 'extern const uint8_t sh_blob_sel_pic[];',
         'extern const uint8_t sh_blob_sel_text0[], sh_blob_sel_text1[], sh_blob_sel_text2[], sh_blob_sel_text3[];',
         f'static const lp_lz_t sh_sel_lz = {lz_ref("sh_blob_sel")};',
         f'static const lp_lz_t sh_sel_pic_lz = {lz_ref("sh_blob_sel_pic")};',
         '// The rules texts (definitions SH_SEL_TEXT_FIRST..+3, offset 0 in their own blob).',
         'static const lp_lz_t sh_sel_text_lz[4] = { ' + ', '.join(lz_ref(f'sh_blob_sel_text{i}') for i in range(4)) + ' };', '',
         'static const sh_def_t sh_sel_def[SH_SEL_DEFS] = {']
    for i, (w, hh, hx, hy, off) in enumerate(m['defs']):
        h.append(f'\t{{ {w}, {hh}, {hx}, {hy}, {off}u }},\t// {i} (0x{i:02X})')
    h += ['};', '',
          '// 0x06066720: per mode {picture def, x, y, rules-text def, x, y}.',
          _c_array('int16_t', 'sh_sel_mode', '[4][6]', [v for r in m['modes'] for v in r], str, 6),
          '// 0x06066750: the password symbols in cursor order (definitions 7..).',
          f'static const char sh_sel_symbols[40] = "{m["symbols"]}";',
          '// 0x060729DC: the codes, [stage][mode] (Classic, Greatwall, Beijing).',
          'static const char sh_sel_code[30][3][4] = {']
    for row in m['codes']:
        h.append('\t{ ' + ', '.join(f'"{c}"' for c in row) + ' },')
    h += ['};', '',
          "// The merged palette, Loopy RGB555.",
          _c_array('uint16_t', 'sh_sel_pal', '[256]', words, lambda v: f'0x{v:04X}'),
          '#endif']
    return '\n'.join(h) + '\n'


def blobs(m):
    return [('sh_blob_sel', len(m['blob']), sh_lz.compress(m['blob']), 'sel.lz'),
            ('sh_blob_sel_pic', len(m['pic']), sh_lz.compress(m['pic']), 'sel_pic.lz')] +            [(f'sh_blob_sel_text{i}', len(t), sh_lz.compress(t), f'sel_text{i}.lz') for i, t in enumerate(m['texts'])]


def golden_entries(m, sha):
    return {'sel.blob': sha(m['blob']), 'sel.pic': sha(m['pic']), 'sel.texts': sha(b''.join(m['texts'])),
            'sel.pal': sha(b''.join(struct.pack('>H', 0 if c is None else sh_pal.loopy_word(c)) for c in m['pal']))}
