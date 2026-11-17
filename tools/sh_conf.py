#!/usr/bin/env python3
# Shanghai: Triple Threat for the Casio Loopy
# Copyright (C) 2026 Derek Quenneville
# SPDX-License-Identifier: GPL-2.0-or-later
"""The options screen's art and tables (CG_CONF.BIN) -> src/sh_gen/sh_conf.h.

CG_CONF.BIN (the Conf rows):
  +0x00000  73 definitions of the 16-colour set (0x06070544): 4bpp pieces, each
            drawn through a 16-colour bank of the sprite palette (CMDCOLR =
            bank << 4); the selected item uses definition 53's bank instead
  +0x059C0  the NBG0 picture, 320 x 240 8bpp
  +0x185C0  the sprite palette (1024 words; banks 0..3 carry colours)
  +0x18DC0  the picture's palette (256 words)

The port keeps the pieces as nibbles in one 8bpp blob and a 16-entry
table per bank into the merged palette (sh_conf_bank), so any piece can
be drawn in its own bank or the highlight's. The picture is cropped to
columns 32..287; the footer's L+X+Y+Z becomes L+R+D (the Loopy's reset
gesture, its letters cut from the footer), which leaves it 252 px wide:
no scaling. The key-config panels' shadow (ConfBoardShadow: a
colour-calc blend of bank 1's colour 7 over the picture, 7/32 of it)
becomes a palette table (sh_conf_shadow). The option items
(0x0606633C), their value-word tables, the key configurations' rows
(0x060663A4) and their button assignments (0x06065E4C) come along as
tables.
"""

import struct

import sh_lz
import sh_pal

DEFS = 0x06070544
NDEFS = 73
PALETTE = 0x185C0
PICTURE = 0x59C0
PIC_PALETTE = 0x18DC0
PIC_W, PIC_H = 320, 240
CROP_X = 32
OUT_W = 256
NBANKS = 4
HIGHLIGHT_DEF = 53          # DAT_0607089C: the selected item's bank
SHADOW_BANK, SHADOW_NIBBLE = 1, 7   # ConfBoardShadow: CMDCOLR 0xE10, definition 72's solid nibble
SHADOW_RATIO = 7            # colour-calc ratio 7: (32 - 7) picture + 7 colour, of 32 (measured)
ITEMS = 0x0606633C          # 13 x {s16 label def, s16 value count, u32 value defs}
NITEMS = 13
KEYCFG = 0x060663A4         # 6 configurations x 8 rows x {s16 button def, s16 function def}
KEYFN = 0x06065E4C          # 6 x {u16 pick1, pick2, alt1, alt2}: hold-counter indices


FOOTER_DEF = 2              # PRESS BUTTONS L+X+Y+Z TO RESET SETTINGS (264 x 8)
GLYPH_W = 6                 # its font: 6 px a letter, shading included (T and Y 7)


def _footer_loopy(px, w, h):
    """The footer's L+X+Y+Z as the Loopy's gesture, L+R+D (the pad has no
    X, Y or Z; the port's reset is L + R + D): the letters cut from the
    footer itself -- R from PRESS, D from an O with B's straight stem
    column (the font's D is its O with square left corners) -- and the
    line 13 px shorter, 251 px, so it fits the screen without being
    squeezed. Returns (pixels, width)."""
    def glyph(x0):
        return [px[y * w + x0:y * w + x0 + GLYPH_W] for y in range(h)]

    # where the letters are (columns): the gesture L + X + Y + Z spans
    # 93..135 (Y 7 wide), its + signs at 99, 111 and 124; PRESS's R at 6
    # is RESET's at 168; TO's O at 151 is BUTTONS's at 67; B at 41
    gesture, end = 93, 136
    assert glyph(99) == glyph(111) == glyph(124), 'the footer\'s + signs moved'
    r, o, b = glyph(6), glyph(151), glyph(41)
    assert r == glyph(168), 'the footer\'s R moved'
    assert o == glyph(67), 'the footer\'s O moved'
    d = [b[y][:1] + o[y][1:] for y in range(h)]
    letters = [glyph(gesture), glyph(99), r, glyph(99), d]
    out = bytearray()
    for y in range(h):
        out += bytes(px[y * w:y * w + gesture])
        for g in letters:
            out += bytes(g[y])
        out += bytes(px[y * w + end:y * w + w])
    return bytes(out), w - (end - gesture) + len(letters) * GLYPH_W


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
    f = store.data('CG_CONF.BIN')
    prog = store.prog
    defs = [struct.unpack('>hhhhHHI', prog.read(DEFS + 16 * i, 16)) for i in range(NDEFS)]
    pal = [(f[PALETTE + 2 * i] << 8) | f[PALETTE + 2 * i + 1] for i in range(16 * NBANKS)]
    # the pieces as nibbles; the nibbles each bank actually shows
    blob = bytearray()
    sdefs = []
    used = [set() for _ in range(NBANKS)]
    for i, (w, h, hx, hy, bank, b2, off) in enumerate(defs):
        raw = f[off:off + w * h // 2]
        px = bytearray()
        for b in raw:
            px += bytes(((b >> 4) & 15, b & 15))
        if i == FOOTER_DEF:
            px, w = _footer_loopy(px, w, h)
            hx = -(w // 2)
        if w > OUT_W:
            # the footer (264 px centred on x 160) scaled to the screen's
            # 256 columns by nearest sampling, its hot spot with it
            px = bytes(px[y * w + (x * w) // OUT_W] for y in range(h) for x in range(OUT_W))
            hx = -(OUT_W // 2)
            w = OUT_W
        for bk in {bank, defs[HIGHLIGHT_DEF][4]}:
            used[bk] |= set(px)
        sdefs.append((w, h, hx, hy, bank, len(blob)))
        blob += px
    colours = []
    cmap = {}
    banks = [[0] * 16 for _ in range(NBANKS)]
    for bk in range(NBANKS):
        for n in sorted(used[bk]):
            if n == 0:
                continue
            c = sh_pal.sat_rgb(pal[bk * 16 + n])
            if c not in cmap:
                cmap[c] = len(colours) + 1
                colours.append(c)
            banks[bk][n] = cmap[c]
    # the picture: cropped columns, quantised into what is left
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
    # the shadow: every entry to the nearest entry of its blend with the
    # shadow colour (the picture's entries are the ones it lands on)
    shade = sh_pal.sat_rgb(pal[SHADOW_BANK * 16 + SHADOW_NIBBLE])
    shadow = [0] * 256
    for e in range(1, 256):
        if merged[e] is None:
            continue
        c = tuple(int(round(((32 - SHADOW_RATIO) * merged[e][k] + SHADOW_RATIO * shade[k]) / 32)) for k in range(3))
        shadow[e] = sh_pal.nearest(c, merged)
    # the option items and their value words
    items = []
    values = []
    for i in range(NITEMS):
        lab, n, ptr = struct.unpack('>hhI', prog.read(ITEMS + i * 8, 8))
        first = len(values)
        if n and ptr:
            values += [prog.s16(ptr + 2 * k) for k in range(n)]
        items.append((lab, n, first if ptr else -1))
    keycfg = [[(prog.s16(KEYCFG + (c * 8 + r) * 4), prog.s16(KEYCFG + (c * 8 + r) * 4 + 2))
               for r in range(8)] for c in range(6)]
    keyfn = [[prog.u16(KEYFN + c * 8 + 2 * k) for k in range(4)] for c in range(6)]
    return {'defs': sdefs, 'blob': bytes(blob), 'pic': bytes(pic), 'pal': merged, 'banks': banks, 'shadow': shadow,
            'nsprite': len(colours), 'nphoto': len(photo), 'photo_base': photo_base,
            'items': items, 'values': values, 'keycfg': keycfg, 'keyfn': keyfn}


def header(m, lz_ref):
    words = [0 if c is None else sh_pal.loopy_word(c) for c in m['pal']]
    h = ['#ifndef SH_CONF_H', '#define SH_CONF_H', '',
         '// The options screen (ConfMain): CG_CONF\'s 16-colour set as',
         '// nibbles in one 8bpp blob with a palette table per bank, the picture cropped',
         '// to 256 columns and quantised, the item and key-configuration tables.', '',
         f'#define SH_CONF_DEFS {len(m["defs"])}', f'#define SH_CONF_RAW {len(m["blob"])}',
         f'#define SH_CONF_PIC_W {OUT_W}', f'#define SH_CONF_PIC_H {PIC_H}', f'#define SH_CONF_CROP_X {CROP_X}',
         f'#define SH_CONF_SPRITE_N {m["nsprite"]}', f'#define SH_CONF_PHOTO_BASE {m["photo_base"]}',
         f'#define SH_CONF_PHOTO_N {m["nphoto"]}', f'#define SH_CONF_BANKS {NBANKS}',
         f'#define SH_CONF_HIGHLIGHT_BANK {m["defs"][HIGHLIGHT_DEF][4]}', f'#define SH_CONF_ITEMS {NITEMS}', '',
         'extern const uint8_t sh_blob_conf[];', 'extern const uint8_t sh_blob_conf_pic[];',
         f'static const lp_lz_t sh_conf_lz = {lz_ref("sh_blob_conf")};',
         f'static const lp_lz_t sh_conf_pic_lz = {lz_ref("sh_blob_conf_pic")};', '',
         '// {w, h, hot spot x, y, palette bank, offset into the blob}',
         'typedef struct { int16_t w, h, hx, hy; uint8_t bank; uint32_t off; } sh_conf_def_t;',
         'static const sh_conf_def_t sh_conf_def[SH_CONF_DEFS] = {']
    for i, (w, hh, hx, hy, bank, off) in enumerate(m['defs']):
        h.append(f'\t{{ {w}, {hh}, {hx}, {hy}, {bank}, {off}u }},\t// {i} (0x{i:02X})')
    h += ['};', '',
          '// A bank\'s sixteen nibbles -> the merged palette (0 = transparent).',
          _c_array('uint8_t', 'sh_conf_bank', f'[{NBANKS}][16]', [v for b in m['banks'] for v in b], str, 16),
          '// ConfBoardShadow\'s blend (7/32 of bank 1\'s colour 7 over the picture):',
          '// entry -> the nearest entry of the blended colour.',
          _c_array('uint8_t', 'sh_conf_shadow', '[256]', m['shadow'], str, 16),
          '// 0x0606633C: the items {label def, value count, first value word in',
          '// sh_conf_value (-1: the value is a number)}; the item\'s option byte is',
          '// 0x060A0D95 + item.',
          'typedef struct { int16_t label; int16_t count; int16_t first; } sh_conf_item_t;',
          'static const sh_conf_item_t sh_conf_item[SH_CONF_ITEMS] = {']
    for lab, n, first in m['items']:
        h.append(f'\t{{ {lab}, {n}, {first} }},')
    h += ['};',
          _c_array('int16_t', 'sh_conf_value', f'[{len(m["values"])}]', m['values'], str, 16),
          '// 0x060663A4: the key configurations\' eight rows {button def, function def}.',
          _c_array('int16_t', 'sh_conf_keycfg', '[6][8][2]', [v for c in m['keycfg'] for r in c for v in r], str, 16),
          '// 0x06065E4C: per configuration the hold-counter indices {pick1, pick2, alt1,',
          '// alt2} the pick (sub_06023BE6) and cancel (sub_06023F22) tests read',
          '// (5 = A, 6 = B, 7 = C).',
          _c_array('uint8_t', 'sh_conf_keyfn', '[6][4]', [v for c in m['keyfn'] for v in c], str, 4),
          "// The merged palette, Loopy RGB555.",
          _c_array('uint16_t', 'sh_conf_pal', '[256]', words, lambda v: f'0x{v:04X}'),
          '#endif']
    return '\n'.join(h) + '\n'


def blobs(m):
    return [('sh_blob_conf', len(m['blob']), sh_lz.compress(m['blob']), 'conf.lz'),
            ('sh_blob_conf_pic', len(m['pic']), sh_lz.compress(m['pic']), 'conf_pic.lz')]


def golden_entries(m, sha):
    return {'conf.blob': sha(m['blob']), 'conf.pic': sha(m['pic']),
            'conf.pal': sha(b''.join(struct.pack('>H', 0 if c is None else sh_pal.loopy_word(c)) for c in m['pal']))}
