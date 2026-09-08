#!/usr/bin/env python3
"""The bonus stage's sprites (CG_BNS.BIN, docs/bonus.md) -> src/sh_gen/sh_bonus.h.

CG_BNS.BIN (docs/gfx_engine.md section 5, the Bonus rows):
  +0x00000  25 definitions of the 16-colour set (0x0606DF84): 4bpp, CMDCOLR
            bank -> a 16-colour palette
  +0x04AE0  14 definitions of the 32k_16 set (0x0606E114): 4bpp with a
            16-colour palette per bank, converted to RGB by the loader
  +0x06B60  the stage's picture, 320x240 8bpp (extract_sh.py takes it as
            picture 21; palette +0x19F60)
  +0x19760  the 16-colour palettes, bank k at +k*0x20

The bonus game runs after the board is cleared, when the tile region of
the game palette (SH_PAL_TILE_BASE.., docs/gfx.md) shows nothing, so its
sprites are remapped into that region: sh_bonus_pal lists their colours
(the union of the banks' 16-colour palettes, a few dozen) and the pixels
index it from 1 (0 transparent); the scene writes the colours into the
tile entries and adds SH_PAL_TILE_BASE - 1 to the pixels as it draws.
"""

import struct

import sh_lz
import sh_pal

DEFS16 = 0x0606DF84
DEFS32 = 0x0606E114
N16 = 25
N32 = 14
SPR32 = 0x4AE0
PALETTES = 0x19760
REWARDS = 0x06068DDC        # u16 per card kind 0..5: the reward definition
FONT = 0x06068DE8           # s16 per ASCII code: the totals' glyph definition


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
    f = store.data('CG_BNS.BIN')
    prog = store.prog
    defs16 = [struct.unpack('>hhhhHHI', prog.read(DEFS16 + 16 * i, 16)) for i in range(N16)]
    defs32 = [struct.unpack('>hhhhHHI', prog.read(DEFS32 + 16 * i, 16)) for i in range(N32)]
    banks = sorted(set(d[4] for d in defs16) | set(d[4] for d in defs32))
    pal16 = {}
    for b in banks:
        pal16[b] = [(f[PALETTES + b * 0x20 + 2 * i] << 8) | f[PALETTES + b * 0x20 + 2 * i + 1] for i in range(16)]
    # the colours: every bank's entries 1..15 that a pixel uses
    colours = []
    cmap = {}

    def index_of(bank, v):
        c = sh_pal.sat_rgb(pal16[bank][v])
        if c not in cmap:
            cmap[c] = len(colours) + 1
            colours.append(c)
        return cmap[c]

    blob = bytearray()
    defs = []
    for base, table in ((0, defs16), (SPR32, defs32)):
        for (w, h, hx, hy, bank, b2, off) in table:
            raw = f[base + off:base + off + w * h // 2]
            px = bytearray()
            for byte in raw:
                for v in ((byte >> 4) & 15, byte & 15):
                    px.append(index_of(bank, v) if v else 0)
            defs.append((w, h, hx, hy, len(blob)))
            blob += px[:w * h]
    rewards = [prog.u16(REWARDS + 2 * i) for i in range(6)]
    font = [prog.s16(FONT + 2 * c) for c in range(64)]     # 0x80 bytes: 0x06068E68 is the card state table
    return {'defs': defs, 'n16': N16, 'blob': bytes(blob), 'colours': colours,
            'rewards': rewards, 'font': font}


def header(m, lz_ref):
    h = ['#ifndef SH_BONUS_HEADER_H', '#define SH_BONUS_HEADER_H', '',
         '// The bonus game (BonusGame, docs/bonus.md): the 16-colour set (definitions',
         '// 0..24) and the 32k_16 set (25..38) of CG_BNS as one 8bpp blob whose',
         '// pixels index sh_bonus_pal from 1; the reward and glyph tables.', '',
         f'#define SH_BONUS_DEFS {len(m["defs"])}', f'#define SH_BONUS_DEFS16 {m["n16"]}',
         f'#define SH_BONUS_RAW {len(m["blob"])}', f'#define SH_BONUS_COLOURS {len(m["colours"])}', '',
         'extern const uint8_t sh_blob_bonus[];',
         f'static const lp_lz_t sh_bonus_lz = {lz_ref("sh_blob_bonus")};', '',
         'static const sh_def_t sh_bonus_def[SH_BONUS_DEFS] = {']
    for i, (w, hh, hx, hy, off) in enumerate(m['defs']):
        h.append(f'\t{{ {w}, {hh}, {hx}, {hy}, {off}u }},\t// {i} (0x{i:02X})' + ('' if i < m['n16'] else f'  32k {i - m["n16"]}'))
    h += ['};', '',
          "// The sprites' colours, Loopy RGB555, for the tile region's entries.",
          _c_array('uint16_t', 'sh_bonus_pal', '[SH_BONUS_COLOURS]', [sh_pal.loopy_word(c) for c in m['colours']], lambda v: f'0x{v:04X}'),
          '// 0x06068DDC: the reward definition (32k set) per card kind 0..5.',
          _c_array('uint8_t', 'sh_bonus_reward', '[6]', m['rewards'], str),
          "// 0x06068DE8: the totals' glyph (16-colour set) per ASCII code 0..63, -1 none.",
          _c_array('int16_t', 'sh_bonus_glyph', '[64]', m['font'], str, 16),
          '#endif']
    return '\n'.join(h) + '\n'


def blobs(m):
    return [('sh_blob_bonus', len(m['blob']), sh_lz.compress(m['blob']), 'bonus.lz')]


def golden_entries(m, sha):
    return {'bonus.blob': sha(m['blob']),
            'bonus.pal': sha(b''.join(struct.pack('>H', sh_pal.loopy_word(c)) for c in m['colours']))}
