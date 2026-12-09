#!/usr/bin/env python3
# Shanghai: Triple Threat for the Casio Loopy
# Copyright (C) 2026 Derek Quenneville
# SPDX-License-Identifier: GPL-2.0-or-later
"""The map scene's assets (CG_MAP.BIN) -> src/sh_gen/sh_map.h.

CG_MAP.BIN (the Map row):
  +0x00000  the 70 sprites, 8bpp, one after the other (definitions 0x06071334)
  +0x0BCC0  the map, 640x208 8bpp (NBG0's bitmap)
  +0x2C4C0  235 8x8 8bpp cells (NBG2; the pixels index the palette directly)
  +0x2FF80  the cells' pattern-name maps: definition 0's 8x8 cell, then
            three 40x28 maps of u32 words (the frame per mode): bits 0..14
            the character number in VDP2's 32-byte units (an 8bpp cell is
            two), bits 30 / 31 the flips
  +0x33404  four 256-entry palettes, alike from entry 16 up (the map's and
            the sprites' colours) and differing in their first block (the
            frame cells' 16 colours, which the sprites use too): the third
            is the one seen under Classic (bizhawk/map_probe.lua,
            2026-09-09; which palette the other modes load is open)

The scene draws every layer through the one CRAM bank, so the Loopy
palette is that palette as it is: no remap, no quantisation. The tables
the tasks read (the city and wall-piece positions, the glyph font, the
passwords) come from the program.
"""

import struct

import sh_lz
import sh_pal
import sh_sprites

SPRITES = 0x0
MAP = 0xBCC0
CELLS = 0x2C4C0
PN = 0x2FF80
PALETTES = 0x33404
MAP_W, MAP_H = 640, 208
N_SPRITES = 70
N_CELLS = 235
FRAME_COLS, FRAME_ROWS = 40, 28
PALETTE_OF_MODE = [2, 2, 2]     # which of the four palettes a mode loads (Classic seen: the third)

DEFS = 0x06071334            # the 70 sprite definitions (16 bytes each)
CITIES = 0x06066890          # 11 x {u16 x, u16 y}: the cities every three stages
DOTS = 0x060668BC            # 19 x {u16 x, u16 y}: the stages between
GLYPHS = 0x06066788          # s16 per ASCII code: the glyph definition, -1 none
PASSWORDS = 0x060729DC       # 30 stages x 3 modes: pointers to 3-char strings


class _Surface:
    def __init__(self, pix, pal):
        self.pix = pix
        self.pal = pal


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
    """-> dict of the decoded pieces (bytes and tables), remapped to one palette."""
    f = store.data('CG_MAP.BIN')
    prog = store.prog
    pals = [[(f[PALETTES + 0x200 * k + 2 * i] << 8) | f[PALETTES + 0x200 * k + 2 * i + 1] for i in range(256)]
            for k in range(4)]
    defs = [struct.unpack('>hhhhHHI', prog.read(DEFS + 16 * i, 16)) for i in range(N_SPRITES)]
    spr_pix = bytes(f[SPRITES:SPRITES + sum(w * h for w, h, *_ in defs)])
    map_pix = bytes(f[MAP:MAP + MAP_W * MAP_H])
    cell_pix = bytes(f[CELLS:CELLS + N_CELLS * 64])
    pn = []
    for k in range(3):
        base = PN + 4 + k * FRAME_COLS * FRAME_ROWS * 4
        words = [struct.unpack('>I', f[base + 4 * i:base + 4 * i + 4])[0] for i in range(FRAME_COLS * FRAME_ROWS)]
        # u16: the cell (the character number halved: < 235) with the flip bits above it
        pn.append([((w & 0x7FFF) >> 1) | (((w >> 30) & 3) << 14) for w in words])

    # the palettes as they are, in the Loopy's word order (entry 0 black)
    pal_words = [[sh_pal.loopy_word(sh_pal.sat_rgb(w)) if i else 0 for i, w in enumerate(p)] for p in pals]
    stats = {'palettes': 4}

    cities = [(prog.u16(CITIES + 4 * k), prog.u16(CITIES + 4 * k + 2)) for k in range(11)]
    dots = [(prog.u16(DOTS + 4 * k), prog.u16(DOTS + 4 * k + 2)) for k in range(19)]
    glyphs = [prog.s16(GLYPHS + 2 * c) for c in range(128)]
    passwords = []
    for st in range(30):
        row = []
        for m in range(3):
            a = prog.u32(PASSWORDS + st * 12 + m * 4)
            row.append(prog.cstr(a, 8))
        passwords.append(row)
    return {
        'defs': [(w, h, hx, hy, off) for (w, h, hx, hy, a, b, off) in defs],
        'sprites': spr_pix,
        'map': map_pix,
        'cells': cell_pix,
        'pn': pn,
        'pals': pal_words,
        'cities': cities, 'dots': dots, 'glyphs': glyphs, 'passwords': passwords,
        'stats': stats,
    }


def map_hist_by_index(pix):
    h = {}
    for v in pix:
        if v:
            h[v] = h.get(v, 0) + 1
    return h


def header(m, lz_ref):
    """The C header text. `lz_ref(name)` -> the lp_lz_t initialiser text."""
    h = ['#ifndef SH_MAP_HEADER_H', '#define SH_MAP_HEADER_H', '',
         '// The map scene (MapMain): one palette, the map bitmap, the',
         '// sprites, the frame cells and the program tables.', '',
         f'#define SH_MAP_W {MAP_W}', f'#define SH_MAP_H {MAP_H}',
         f'#define SH_MAP_SPRITES {N_SPRITES}', f'#define SH_MAP_CELLS {N_CELLS}',
         f'#define SH_MAP_FRAME_COLS {FRAME_COLS}', f'#define SH_MAP_FRAME_ROWS {FRAME_ROWS}',
         f'#define SH_MAP_SPR_RAW {len(m["sprites"])}', '',
         'extern const uint8_t sh_blob_map[];', 'extern const uint8_t sh_blob_mapspr[];',
         'extern const uint8_t sh_blob_mapcells[];', '',
         f'static const lp_lz_t sh_map_lz = {lz_ref("sh_blob_map")};',
         f'static const lp_lz_t sh_map_spr_lz = {lz_ref("sh_blob_mapspr")};',
         f'static const lp_lz_t sh_map_cells_lz = {lz_ref("sh_blob_mapcells")};', '',
         '// The 70 sprite definitions 0x06071334: 0..6 the flag, 7 / 8 the PRESS',
         '// START and SELECT STAGE strips, 9 / 10 the stage dot (lit), 0xB..0x1D',
         '// the wall pieces, 0x1E..0x44 the glyph font, 0x45 the PASSWORD plate.',
         'static const sh_def_t sh_map_def[SH_MAP_SPRITES] = {']
    for i, (w, hh, hx, hy, off) in enumerate(m['defs']):
        h.append(f'\t{{ {w}, {hh}, {hx}, {hy}, {off}u }},\t// {i} (0x{i:02X})')
    h += ['};', '',
          "// The frame's pattern names per variant (definitions 1..3 of 0x060717E4:",
          '// the mode picks 2, 3, 1 for modes 0, 1, 2): the cell in bits 0..13, the',
          '// horizontal flip in bit 14, the vertical in bit 15.',
          'static const uint8_t sh_map_frame_of_mode[3] = { 1, 2, 0 };']
    flat = [v for k in range(3) for v in m['pn'][k]]
    h.append(_c_array('uint16_t', 'sh_map_pn', '[3][SH_MAP_FRAME_COLS * SH_MAP_FRAME_ROWS]', flat, lambda v: f'0x{v:04X}', 14))
    h.append("// The four palettes of CG_MAP+0x33404, Loopy RGB555 ([0] transparent):")
    h.append('// alike from entry 16, the frame block differing; a mode loads one')
    h.append('// (sh_map_pal_of_mode: Classic seen with the third, the others open).')
    h.append(_c_array('uint8_t', 'sh_map_pal_of_mode', '[3]', PALETTE_OF_MODE, str))
    h.append(_c_array('uint16_t', 'sh_map_pal', '[4][256]', [v for p in m['pals'] for v in p], lambda v: f'0x{v:04X}'))
    h.append('// The cities 0x06066890 (every third stage; entry 10 for stage 0x1D) and')
    h.append('// the stages between 0x060668BC, in map pixels.')
    h.append(_c_array('int16_t', 'sh_map_city', '[11][2]', [v for c in m['cities'] for v in c], str, 8))
    h.append(_c_array('int16_t', 'sh_map_dot', '[19][2]', [v for c in m['dots'] for v in c], str, 8))
    h.append('// The glyph font 0x06066788: the sprite definition for an ASCII code, -1 none.')
    h.append(_c_array('int16_t', 'sh_map_glyph', '[128]', m['glyphs'], str, 16))
    h.append('// The passwords 0x060729DC: three characters per stage and mode.')
    h.append('static const char sh_password[30][3][4] = {')
    for st in range(30):
        h.append('\t{ ' + ', '.join('"' + p.replace('\\', '\\\\').replace('"', '\\"') + '"' for p in m['passwords'][st]) + ' },')
    h.append('};')
    h.append('')
    h.append('#endif')
    return '\n'.join(h) + '\n'


def blobs(m):
    """-> [(symbol, raw_len, packed, file name)] for the assets file."""
    out = []
    for sym, data, fn in (('sh_blob_map', m['map'], 'map.lz'),
                          ('sh_blob_mapspr', m['sprites'], 'mapspr.lz'),
                          ('sh_blob_mapcells', m['cells'], 'mapcells.lz')):
        out.append((sym, len(data), sh_lz.compress(data), fn))
    return out


def golden_entries(m, sha):
    return {
        'map.map': sha(m['map']), 'map.sprites': sha(m['sprites']), 'map.cells': sha(m['cells']),
        'map.pn': sha(b''.join(struct.pack('>H', v) for k in range(3) for v in m['pn'][k])),
        'map.pal': sha(b''.join(struct.pack('>H', v) for p in m['pals'] for v in p)),
    }
