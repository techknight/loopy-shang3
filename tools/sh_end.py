#!/usr/bin/env python3
# Shanghai: Triple Threat for the Casio Loopy
# Copyright (C) 2026 Derek Quenneville
# SPDX-License-Identifier: GPL-2.0-or-later
"""The ending's art (CG_END.BIN) -> src/sh_gen/sh_end.h.

CG_END.BIN (the End rows, and the three
descriptors 0x06071D54 / 0x06071D94 / 0x06071DD4 EndMain loads itself):
  +0x00000  7 definitions of the 256-colour set (0x060718A4): the candle
            frames, the door leaf, the FIN mark; palette +0x306B4
  +0x0B540  the congratulation picture as NBG2 cells (734 8x8 8bpp cells)
            with its 40 x 30 pattern-name map at +0x2AEA0 (u32, the cell in
            32-byte units, bit 30 a flip); palette +0x308B4
  +0x16AC0  the hall bitmap, 320 x 240 8bpp (RBG0 from t 480); the same
            palette
  +0x296C0  the credits' 191 4bpp cells; their lines at +0x2C164 as 61
            pattern-name blocks (definitions 0x06071984: 296 x 16 or 288 x
            16); palette +0x30AB4 (16 colours)

The port's screen is 256 wide: the hall is cropped to columns 32..287;
the congratulation (a certificate whose text runs edge to edge) and the
credits lines (296 px at x 16 of 320, so 16..311) are narrowed to 256
columns -- a crop would cut the text: the congratulation by nearest
sampling, each credits line by dropping, near each column nearest
sampling would drop, the one its letters miss most (_squeeze_cols). Each line is its own blob, unpacked as
it enters the crawl (the scene's RAM). The palette: entries 191..255 stay the last
stage's photograph (the game palette's photo region -- the stage 30
picture is shown under the congratulation); the sprites' colours, the
credits' 15 colours and the hall / congratulation pictures (one palette
between them, quantised) share entries 1..190.
"""

import struct

import sh_lz
import sh_pal

DEFS = 0x060718A4
NDEFS = 7
PALETTE = 0x306B4
CELLS1, NCELLS1, PN1 = 0xB540, 0xB580 // 64, 0x2AEA0
PIC_PALETTE = 0x308B4
HALL = 0x16AC0
CRED_CELLS, NCRED, CRED_PN = 0x296C0, 0x17E0 // 32, 0x2C164
CRED_PALETTE = 0x30AB4
CRED_DEFS = 0x06071984
NCRED_DEFS = 61
CRAWL1, CRAWL2 = 0x06066908, 0x06066968
CANDLE_SEQ = 0x060728C8
PIC_W, PIC_H = 320, 240
CROP_X = 32
OUT_W = 256
PHOTO_BASE = 191            # sh_game.h SH_PAL_PHOTO_BASE: the stage photograph's entries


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


def _squeeze_cols(line, w_in, w_out, h):
    """The columns a line of text keeps, w_in -> w_out (loopy-prince's
    text_keep, tools/pop_emit_gfx.py, for a whole line at once): each of
    the w_in - w_out columns nearest sampling drops (x * w_in // w_out
    skips them) still costs one column within 3 of it, so the text stays
    where it was, but the one chosen is the one whose loss changes the
    letters least -- inside a wide space between words nothing; a 1-px gap
    that closes, a 1-px stroke that goes, a lone pixel, dear; never two
    side by side; the plain column on a tie."""
    def px(r, c):
        return line[r * w_in + c] if 0 <= c < w_in else 0

    def blank(c):
        return 0 <= c < w_in and not any(px(r, c) for r in range(h))

    def cost(c):
        if blank(c):
            lo = hi = c
            while blank(lo - 1):
                lo -= 1
            while blank(hi + 1):
                hi += 1
            return {1: 200, 2: 60, 3: 30, 4: 8}.get(hi - lo + 1, 0)
        n = 0
        for r in range(h):
            v, lv, rv = px(r, c), px(r, c - 1), px(r, c + 1)
            if v != lv and v != rv:
                n += 10
            elif v != lv or v != rv:
                n += 1
        # a stroke whose run down this column alone joins its two sides
        r = 0
        while r < h:
            if not px(r, c):
                r += 1
                continue
            a = r
            while r < h and px(r, c):
                r += 1
            near = range(max(0, a - 1), min(h, r + 1))
            left = {k for k in near if px(k, c - 1)}
            right = {k for k in near if px(k, c + 1)}
            if left and right and not any(abs(p - q) <= 1 for p in left for q in right):
                n += 20
        return n

    read = {x * w_in // w_out for x in range(w_out)}
    plain = [c for c in range(w_in) if c not in read]
    drops = []
    for k, d in enumerate(plain):
        lo = max(d - 3, drops[-1] + 2 if drops else 0)
        hi = min(d + 3, plain[k + 1] - 2 if k + 1 < len(plain) else w_in - 1)
        cands = [c for c in range(lo, hi + 1)] or [max(d, lo)]
        drops.append(min(cands, key=lambda c: (cost(c), abs(c - d))))
    dropped = set(drops)
    return [c for c in range(w_in) if c not in dropped]


YEAR_SHIFT = 8              # a character: the history's years moved in from the edge
YEAR_GAP = 16               # a line's first word moves only with this much space after it


def _years_in(line, w=256, h=16):
    """The history's years one character (8 px) to the right: narrowed to
    256 columns the lines start at column 0, and a CRT's overscan cuts the
    first digit (a console report). A line whose first word starts at the
    edge and has YEAR_GAP blank columns after it (the years, before their
    text) has that word moved; the role labels that start there run into
    their names and stay."""
    ink = [any(line[r * w + x] for r in range(h)) for x in range(w)]
    if not any(ink) or ink.index(True) > 4:
        return bytes(line)
    end, x = 0, ink.index(True)
    while x < w:
        if ink[x]:
            end = x
            x += 1
            continue
        g = x
        while g < w and not ink[g]:
            g += 1
        if g - x >= 6 or g >= w:
            break
        x = g
    g = end + 1
    while g < w and not ink[g]:
        g += 1
    if g - end - 1 < YEAR_GAP:
        return bytes(line)
    out = bytearray(line)
    for r in range(h):
        word = line[r * w:r * w + end + 1]
        out[r * w:r * w + end + 1 + YEAR_SHIFT] = bytes(YEAR_SHIFT) + word
    return bytes(out)


def _words(f, off, n):
    return [struct.unpack('>I', f[off + 4 * i:off + 4 * i + 4])[0] for i in range(n)]


def extract(store):
    f = store.data('CG_END.BIN')
    prog = store.prog
    defs = [struct.unpack('>hhhhHHI', prog.read(DEFS + 16 * i, 16)) for i in range(NDEFS)]
    spal = [sh_pal.sat_rgb((f[PALETTE + 2 * i] << 8) | f[PALETTE + 2 * i + 1]) for i in range(256)]
    ppal = [sh_pal.sat_rgb((f[PIC_PALETTE + 2 * i] << 8) | f[PIC_PALETTE + 2 * i + 1]) for i in range(256)]
    cpal = [sh_pal.sat_rgb((f[CRED_PALETTE + 2 * i] << 8) | f[CRED_PALETTE + 2 * i + 1]) for i in range(16)]
    colours = []
    cmap = {}

    def entry(c):
        if c not in cmap:
            cmap[c] = len(colours) + 1
            colours.append(c)
        return cmap[c]

    # the sprites
    pieces = []
    for (w, h, hx, hy, bank, b2, off) in defs:
        pieces.append(bytes(f[off:off + w * h]))
    lut = bytearray(256)
    for i in sorted(set(b for px in pieces for b in px) - {0}):
        lut[i] = entry(spal[i])
    blob = bytearray()
    sdefs = []
    for (w, h, hx, hy, bank, b2, off), px in zip(defs, pieces):
        sdefs.append((w, h, hx, hy, len(blob)))
        blob += bytes(lut[v] for v in px)
    # the credits' colours (index 0 transparent)
    clut = bytearray(16)
    for i in range(1, 16):
        clut[i] = entry(cpal[i])
    # the two pictures share one palette: the congratulation from its cells,
    # the hall from its bitmap (cropped)
    pic1 = bytearray(PIC_W * PIC_H)
    pn = _words(f, PN1, 40 * 30)
    for k, wd in enumerate(pn):
        c = (wd & 0xFFFF) // 2
        cx, cy = (k % 40) * 8, (k // 40) * 8
        for r in range(8):
            row = f[CELLS1 + c * 64 + r * 8:CELLS1 + c * 64 + r * 8 + 8]
            if wd & 0x40000000:
                row = row[::-1]
            pic1[(cy + r) * PIC_W + cx:(cy + r) * PIC_W + cx + 8] = row
    hall = f[HALL:HALL + PIC_W * PIC_H]
    # the congratulation scaled to 256 columns (output x reads x * 320 / 256)
    pic1_s = bytearray()
    for y in range(PIC_H):
        pic1_s += bytes(pic1[y * PIC_W + (x * PIC_W) // OUT_W] for x in range(OUT_W))
    hist = {}
    for v in pic1_s:
        if v:
            hist[ppal[v]] = hist.get(ppal[v], 0) + 1
    for y in range(PIC_H):
        for v in hall[y * PIC_W + CROP_X:y * PIC_W + CROP_X + OUT_W]:
            if v:
                hist[ppal[v]] = hist.get(ppal[v], 0) + 1
    budget = PHOTO_BASE - 1 - len(colours)
    photo = sh_pal.quantise(hist, budget, colours)
    photo_base = 1 + len(colours)
    plut = [0] + [photo_base + sh_pal.nearest(ppal[i], photo) for i in range(1, 256)]
    pic1_out = bytearray()
    hall_out = bytearray()
    pic1_out += bytes(plut[v] for v in pic1_s)
    for y in range(PIC_H):
        hall_out += bytes(plut[v] for v in hall[y * PIC_W + CROP_X:y * PIC_W + CROP_X + OUT_W])
    merged = [None] + colours + photo
    while len(merged) < 256:
        merged.append(None)
    # the credits lines: 61 blocks of 296 x 16 (or 288 x 16) through the
    # 4bpp cells, one blob of 296 x 16 lines (the narrower padded)
    exp = bytearray()
    for c in range(NCRED):
        for b in f[CRED_CELLS + c * 32:CRED_CELLS + c * 32 + 32]:
            exp += bytes(((b >> 4) & 15, b & 15))
    cdefs = [struct.unpack('>hhhhHHI', prog.read(CRED_DEFS + 16 * i, 16)) for i in range(NCRED_DEFS)]
    lines = []
    widths = []
    for (w, h, hx, hy, bank, b2, off) in cdefs:
        cols, rows = w // 8, h // 8
        widths.append(w)
        line = bytearray(296 * 16)
        words = _words(f, CRED_PN + off, cols * rows)
        for k, wd in enumerate(words):
            c = wd & 0x3FFFFFFF
            cx, cy = (k % cols) * 8, (k // cols) * 8
            for r in range(8):
                src = exp[c * 64 + r * 8:c * 64 + r * 8 + 8] if c < NCRED else bytes(8)
                line[(cy + r) * 296 + cx:(cy + r) * 296 + cx + 8] = bytes(clut[v] for v in src)
        # 296 -> 256 columns, each line's 40 dropped columns chosen where
        # they hurt its letters least (nearest sampling cut the edge off a
        # 3 in "1993", 2026-11-16 report)
        keep = _squeeze_cols(line, 296, 256, 16)
        out = bytearray()
        for r in range(16):
            out += bytes(line[r * 296 + c] for c in keep)
        lines.append(_years_in(out))
    crawl1 = []
    a = CRAWL1
    while True:
        v = prog.s16(a)
        crawl1.append(v)
        a += 2
        if v < 0:
            break
    crawl2 = []
    a = CRAWL2
    while True:
        v = prog.s16(a)
        crawl2.append(v)
        a += 2
        if v < 0:
            break
    seq = [prog.s16(CANDLE_SEQ + 2 * i) for i in range(10)]
    return {'defs': sdefs, 'blob': bytes(blob), 'pic1': bytes(pic1_out), 'hall': bytes(hall_out),
            'lines': lines, 'widths': widths, 'pal': merged, 'nsprite': len(colours),
            'nphoto': len(photo), 'photo_base': photo_base, 'crawl1': crawl1, 'crawl2': crawl2, 'seq': seq}


def header(m, lz_ref):
    words = [0 if c is None else sh_pal.loopy_word(c) for c in m['pal']]
    h = ['#ifndef SH_END_H', '#define SH_END_H', '',
         '// The ending (EndMain): CG_END\'s sprites, the congratulation',
         '// (scaled to 256 columns) and the hall (cropped), one quantised palette, the 61 credits lines',
         '// (scaled to 256 x 16 8bpp, index 0 clear, one blob each), the crawl tables', '// and the candle sequence.', '',
         f'#define SH_END_DEFS {len(m["defs"])}', f'#define SH_END_RAW {len(m["blob"])}',
         f'#define SH_END_PIC_W {OUT_W}', f'#define SH_END_PIC_H {PIC_H}', f'#define SH_END_CROP_X {CROP_X}',
         f'#define SH_END_LINE_W 256', f'#define SH_END_LINE_H 16', f'#define SH_END_LINES {len(m["widths"])}',
         f'#define SH_END_SPRITE_N {m["nsprite"]}', f'#define SH_END_PHOTO_BASE {m["photo_base"]}',
         f'#define SH_END_PHOTO_N {m["nphoto"]}', f'#define SH_END_CRAWL1_N {len(m["crawl1"])}',
         f'#define SH_END_CRAWL2_N {len(m["crawl2"])}', '',
         'extern const uint8_t sh_blob_end[], sh_blob_end_pic1[], sh_blob_end_hall[];',
         'extern const uint8_t ' + ', '.join(f'sh_blob_end_line{i}[]' for i in range(len(m['lines']))) + ';',
         f'static const lp_lz_t sh_end_lz = {lz_ref("sh_blob_end")};',
         f'static const lp_lz_t sh_end_pic1_lz = {lz_ref("sh_blob_end_pic1")};',
         f'static const lp_lz_t sh_end_hall_lz = {lz_ref("sh_blob_end_hall")};',
         'static const lp_lz_t sh_end_line_lz[SH_END_LINES] = {',
         ] + [f'\t{lz_ref(f"sh_blob_end_line{i}")},' for i in range(len(m['lines']))] + ['};', '',
         'static const sh_def_t sh_end_def[SH_END_DEFS] = {']
    names = ['candles 1', 'candles 2', 'candles 3', 'candles 4', 'candles 5', 'door leaf', 'FIN']
    for i, (w, hh, hx, hy, off) in enumerate(m['defs']):
        h.append(f'\t{{ {w}, {hh}, {hx}, {hy}, {off}u }},\t// {i} {names[i]}')
    h += ['};', '',
          '// The credits lines\' original widths (296 or 288, from x 16 of 320).',
          _c_array('uint16_t', 'sh_end_line_w', '[SH_END_LINES]', m['widths'], str, 16),
          '// 0x06066908 / 0x06066968: the crawls, a line every 32 frames (0 blank, -1 end).',
          _c_array('int8_t', 'sh_end_crawl1', '[SH_END_CRAWL1_N]', m['crawl1'], str, 16),
          _c_array('int8_t', 'sh_end_crawl2', '[SH_END_CRAWL2_N]', m['crawl2'], str, 16),
          '// 0x060728C8: the candles\' {definition, frames} sequence (0 frames: the end).',
          _c_array('int16_t', 'sh_end_candle_seq', '[10]', m['seq'], str, 10),
          '// The palette, Loopy RGB555: entries from SH_END_PHOTO_BASE.. the pictures;',
          '// 191..255 are left for the stage photograph (sh_game_pal\'s photo region).',
          _c_array('uint16_t', 'sh_end_pal', '[256]', words, lambda v: f'0x{v:04X}'),
          '#endif']
    return '\n'.join(h) + '\n'


def blobs(m):
    return [('sh_blob_end', len(m['blob']), sh_lz.compress(m['blob']), 'end.lz'),
            ('sh_blob_end_pic1', len(m['pic1']), sh_lz.compress(m['pic1']), 'end_pic1.lz'),
            ('sh_blob_end_hall', len(m['hall']), sh_lz.compress(m['hall']), 'end_hall.lz'),
            ] + [(f'sh_blob_end_line{i}', len(t), sh_lz.compress(t), f'end_line{i}.lz') for i, t in enumerate(m['lines'])]


def golden_entries(m, sha):
    return {'end.blob': sha(m['blob']), 'end.pic1': sha(m['pic1']), 'end.hall': sha(m['hall']),
            'end.lines': sha(b''.join(m['lines'])),
            'end.pal': sha(b''.join(struct.pack('>H', 0 if c is None else sh_pal.loopy_word(c)) for c in m['pal']))}
