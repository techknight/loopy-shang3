#!/usr/bin/env python3
"""The program's sprite definitions, cut out of the disc's CG files.

A00.BIN describes every sprite it draws in tables (RE notes gfx_engine,
sections 2 and 5): a *descriptor* names a block of pixels and a palette
block in a file, by virtual address, and points at `count` *definitions*,
each a rectangle inside that block.  This module walks those tables and
cuts the pixels out, so no rectangle is ever guessed; the tile-kind
records and the 3D-edge tables of the Classic drawer are decoded here too.

    from sh_sprites import Store
    st = Store(disc)
    sprites = st.cut_chain(0x0606EAE4, '32k_256')   # -> [Sprite, ...]

    python3 tools/sh_sprites.py --list [--scene game]
    python3 tools/sh_sprites.py --scene game --png build/sprites   # PNGs + contact sheets (PIL)
    python3 tools/sh_sprites.py --tiles          # the tile-kind records and edge tables
    python3 tools/sh_sprites.py --selftest

Descriptor (32 bytes, chained until count == 0; section 2):
    +0 u32 defs, +4 u32 count<<16, +8 u32 src_vaddr, +C u32 src_size,
    +10 u32 pn_vaddr, +14 u32 pn_size, +18 u32 cram_vaddr, +1C u32 cram_size
Definition (16 bytes):
    u16 w, u16 h, s16 hx, s16 hy, u16 bank, u16 0, u32 off

Pixel formats, by definer (section 2):
    '16'       SprDefine16   0x060257BA  4bpp, w*h/2 bytes, two pixels per
               byte, HIGH nibble first (the bytes go verbatim into VDP1
               VRAM, whose 16-colour format is MSB-first).  Palette: the
               16-colour palette number `bank` inside the block at
               cram_vaddr (32 bytes each; CMDCOLR = bank << 4).  Height
               quirk: defs 0x63..0x65 of the block at 0x021B0940 (the
               CG_GAME 16-colour set) are defined h-4.
    '256'      SprDefine256  0x060259F0  8bpp, w*h bytes; palette `bank`
               (0x200 bytes each) at cram_vaddr.
    '32k_256'  SprDefine32k_256 0x06025AF8 (and the mid-game re-definer
               0x06025D2E, same quirks): 8bpp indices converted to 15-bit
               RGB through the 256-colour palette at cram_vaddr +
               bank*0x200; index 0 is transparent whatever the palette
               says.  Height quirk (h-4): CG_GAME (src 0x021B0000) defs
               0x17..0x19; CG_PAIA* defs with w >= 16 and index < 0xB6;
               CG_PAIB* defs with w >= 16.
    '32k_16'   SprDefine32k_16 0x06025EFE  4bpp + the 16-colour palette at
               cram_vaddr + bank*0x20, converted to RGB.
    'vdp2'     the VDP2 bitmap copier 0x06026FD8: 8bpp, palette = the
               first 0x200 bytes at cram_vaddr.
    'cells'    the VDP2 cell copier 0x06026BB6: the WHOLE src block is 8x8
               8bpp cells (64 bytes each) copied to the cell pointer; the
               definitions are then rectangles of pattern names: {w, h in
               pixels, off = byte offset into the pn block (CG_GKEEP,
               u32 words; the frame builder 0x0603948A and the text
               writer 0x06028978 copy them with FUN_06026E1C / by hand)}.
               cut_chain() returns the block as one column-of-cells
               Sprite (w = 8, h = size/8) and the definitions verbatim.
A trimmed definition keeps the FIRST h-4 rows (the copy takes w*h bytes
from the file and the define uses the shorter height).

Virtual addresses -> files: one base constant per file (section 1,
FILE_BASES below).  `resolve()` finds the file whose extent contains the
address; CG_GORG's extent runs past CG_GKEEP's base, so containment, not
"the nearest base below", decides.  `--selftest` confirms every base
against the stage table 0x06066C6C (the ST files) and against the
catalogued descriptors' source and palette ranges (everything else).

Tile-kind records ("ChrPai", RE notes game): PTR_DAT_0606893C[style] ->
0x0606746C / 0x06067B5C / 0x0606824C, 148 records of 12 bytes indexed by
FACE (0 = empty, 1..144 the tiles, 145/146 Qingdao goals, 147 the wall /
face-down back):
    +0 u32 anim_seq (0 = static)   +4 s16 cell (VDP1 sprite id = 0xB8 + cell)
    +6 u8 points (1 or 3)          +7 u8 time (12, 24, 48)
    +8 s8 se (-1 = none)           +9..+B zero
Record 0 is all zero.  The drawer 0x0603F962 reads the face-down back as
the s16 at +0x6E8 = record 147's cell (RE notes game calls it "entry
148"; it is record 147, face 147, the wall).

Edge tables, from the Classic tile drawer 0x0603F962 (vis = the tile
record's visibility bits: 0x0C right edge halves, 0x03 bottom halves):
    0x06068948  s16[3 styles][3 variants][2 kinds][4]: sprite cell (+0xB8)
                of the tile-sheet edge piece; kind 0 = right edge indexed
                by (vis & 0x0C) >> 2, kind 1 = bottom edge (the doc's
                "0x06068950") indexed by vis & 3; variant = the face-down
                flag work+0x58 (0 up, 1 face-down; variant 2 is not read
                by the Classic drawer).  Strides: style 0x30, variant
                0x10, kind 8.  Entry 0 of each group is 0 (no edge).
    0x060689D8  s16[4] right, 0x060689E0 s16[4] bottom: RAW sprite ids
                (the CG_GAME 32k_256 defs 26..28 / 23..25) drawn by the
                half-transparent pass (param_5 != 0, CMDPMOD 3).
    0x060689E8  s16[4] right, 0x060689F0 s16[4] bottom: + 0x1D = sprite
                id, i.e. the CG_GAME 16-colour defs 102..104 / 99..101
                (single-colour shadow pieces, nibble 15), drawn by the
                normal pass with the CMDCOLR override 0x2210 at work+0x20.
                NOTE: that override selects a palette by absolute CRAM
                colour 0x210 plus the sprite bank's offset, which this
                module cannot settle without the CRAM mode; the pieces
                are cut with their definition's own bank (1) here, and
                the port's drawer must decide (RE notes gfx).
"""
import os
import struct
import sys

HERE = os.path.dirname(os.path.abspath(__file__))
sys.path.insert(0, HERE)
from saturn_disc import Disc, DiscError  # noqa: E402

# --- section 1: the virtual address map (RE notes gfx_engine, load call sites) ---
FILE_BASES = {
    'CG_TITLE.BIN': 0x02100000,   # 0602B1FC
    'CG_CONF.BIN': 0x02180000,    # 0602C56C
    'CG_GAME.BIN': 0x021B0000,    # 0603201C
    'CG_PAIA1.BIN': 0x02230000,   # 060320F2 / 0603380A
    'CG_PAIA2.BIN': 0x02250000,
    'CG_PAIA3.BIN': 0x02270000,
    'CG_PAIB1.BIN': 0x02290000,   # 060321AE / 0603380A
    'CG_PAIB2.BIN': 0x022B0000,
    'CG_PAIB3.BIN': 0x022D0000,
    'CG_GARC.BIN': 0x022F0000,    # 06032278
    'CG_GORG.BIN': 0x02300000,    # 060322FC
    'CG_GKEEP.BIN': 0x02320000,   # 06032460
    'CG_RANK.BIN': 0x02330000,    # 0602D99C
    'CG_SEL.BIN': 0x02370000,     # 0602E8B8
    'CG_MAP.BIN': 0x02470000,     # 0602FA58
    'CG_END.BIN': 0x024F0000,     # 06030A42 / 06033270
    'CG_BNS.BIN': 0x025F0000,     # 060322CC / stage table
    'CG_MESS.BIN': 0x02670000,    # 06031826
}
ST_BASE, ST_STRIDE = 0x02900000, 0x140A0     # 06032378 via the stage table
for _n in range(1, 22):
    FILE_BASES[f'CG_ST{_n:02d}.BIN'] = ST_BASE + (_n - 1) * ST_STRIDE

# --- the program's tables ---
STAGE_TABLE = 0x06066C6C          # 30 x 28 bytes {descA, cram, 0, descB, pal, file, name}
STAGE_TABLE_N = 30
TILE_PTRS = 0x0606893C            # PTR_DAT_0606893C[3] -> the ChrPai tables
TILE_RECORDS = 148
TILE_REC_SIZE = 12
EDGE_SHEET = 0x06068948           # s16[3][3][2][4], see the docstring
EDGE_GAME_HIDDEN = 0x060689D8     # s16[2][4] raw ids (0x060689D8 right, 0x060689E0 bottom)
EDGE_GAME = 0x060689E8            # s16[2][4] + 0x1D (0x060689E8 right, 0x060689F0 bottom)
EDGE_GAME_ID_BASE = 0x1D          # the "+0x1d" in 0x0603F962
TILE_ID_BASE = 0xB8               # the "+0xb8": the sheet's first sprite id
GAME16_ID_BASE_ID = 0x1D          # the "+0x1d": the 16-colour chain's first sprite id
NBG2_DESC = 0x0606FD64            # the NBG2 cell descriptor (PN = CG_GKEEP)
GARC_CHAIN = 0x0606EBE4           # CG_GARC's 67 16-colour definitions (the stage game's HUD, 0x06032278)
GARC_BASE = 0x022F0000            # loaded there; sprite ids from 0x0609E498 = 367 (Greatwall 340)
GARC_ID_BASE = 367
GORG32_CHAIN = 0x0606EB24         # CG_GORG's 19 256-colour plates and panels (the free-mode menu)
GORG16_CHAIN = 0x0606EB64         # CG_GORG's 124 16-colour words
GORG_BASE = 0x02300000            # loaded there (0x060322FC)
WINBOX_LISTS = 0x06068CD8         # WinBox(2)'s sprite lists, 9 u32 per column x 3 (RE notes hud_boxes 8)
FREE_TABLE = 0x06066A20           # the free mode's picture table (index 0x060A0E61), 21 entries
FREE_TABLE_N = 21
TINT_TABLE = 0x060671BE           # sub_06033B60's picture tint: 6 x {r, g, b} s16
GOURAUD_TABLES = 0x060671DC       # ColorGour's five descriptors: 4 vertices x {r, g, b} s16 each
DELFX_SEQ = [0x06072138, 0x0607215C, 0x06072190]   # PaiDelEffect's {id, frames} sequence per tile style
HITMARK_SEQ = [0x060722BC, 0x060722E0, 0x060722FC]   # the Hit mark's three {id, frames} sequences (32k_256 chain cells 1..22)
RANK_DEFAULTS = 0x06072928        # the default ranking tables, 3 modes x 5 x 12 bytes (0x06032816 copies them)
STAGE_WORDS = 0x060672CC          # StageBoard's glyph table, 5 u16 per stage
STAGE_SONGS = 0x060671AC          # sub_06033D20's scene -> song table, 17 bytes
MON_FONT = 0x06053560             # the debug monitor's 1bpp 8x8 font, 128 glyphs (FUN_06026CD4 -> NBG3 cells 0xB80..)
NBG2_CLASSIC_LAST = 20            # defs 0..17 the frame (0x0603948A), 18..20 the fonts (0x06028978)
KINDS_TABLE = 0x060689F8          # 36 bytes, RE notes game (follows the edge tables)

# The game scene's chains (section 5) and the definer each is registered with
# (0x06031F28, 0x060320F2/0x060321AE, 0x06032378).
GAME_CHAINS = [
    ('game32', 0x0606EAE4, '32k_256'),   # CG_GAME  29 defs: 8x8 cells, edge pieces
    ('game16', 0x0606EBA4, '16'),        # CG_GAME 155 defs: boards, boxes, digits
    ('nbg0', 0x0606FDA4, 'vdp2'),        # CG_GAME  82 cursor frames -> the NBG0/NBG1 bitmap (0x06032094)
    ('nbg2', 0x0606FD64, 'cells'),       # CG_GAME 406 8x8 cells -> NBG2 (0x06026BB6); the 56 defs
                                         # are pattern-name rectangles into CG_GKEEP (0x06026E1C)
    ('paia1', 0x0606F1E4, '32k_256'),    # tile sheets, style 0..2, family A (modes 0,2,3)
    ('paia2', 0x0606F224, '32k_256'),
    ('paia3', 0x0606F264, '32k_256'),
    ('paib1', 0x0606F2A4, '32k_256'),    # family B (mode 1)
    ('paib2', 0x0606F2E4, '32k_256'),
    ('paib3', 0x0606F324, '32k_256'),
]
# The NBG0 strips: FUN_06031F28 calls FUN_06032094(first, last, vram, base)
# eight times; each strip is cells first..last laid side by side (each
# advanced by its own width) at rows n*24 of the 512-wide NBG0 bitmap.
# Rendered, the 82 cells are the two players' CURSOR animation frames (the
# hand, the hand with a 1/2, an arrow, a wand: 11/11/11/8 frames each), so
# NBG0 and NBG1 -- one bitmap, two scrolls, priority 5 above the tiles --
# are the cursor layers, not "back-BG strips" as RE notes gfx_engine has it
# (that is how PlCur draws without a sprite id: RE notes gfx_engine Open).
NBG0_STRIPS = [(0, 10), (0x16, 0x20), (0x2C, 0x36), (0x42, 0x49),
               (0xB, 0x15), (0x21, 0x2B), (0x37, 0x41), (0x4A, 0x51)]

# Every descriptor catalogued in section 5, with the file base its definer
# is called with, for the base confirmation in --selftest.
CATALOGUE = [
    ('title', 0x060704B4, '256', 0x02100000), ('title_bg', 0x06070504, 'vdp2rgb', 0x02100000),
    ('conf', 0x060709D4, '16', 0x02180000), ('conf_bg', 0x06070A24, 'vdp2', 0x02180000),
    ('rank', 0x06070E24, '32k_256', 0x02330000), ('rank_bg', 0x06070E74, 'vdp2', 0x02330000),
    ('sel', 0x060712A4, '256', 0x02370000), ('sel_bg', 0x060712F4, 'vdp2', 0x02370000),
    ('map', 0x06071794, '32k_256', 0x02470000), ('map_bg', 0x06071824, 'vdp2', 0x02470000),
    ('map_cells', 0x06071864, 'vdp2', 0x02470000),
    ('end', 0x06071914, '256', 0x024F0000),
    ('mess', 0x060720B4, '16', 0x02670000),
    ('garc', 0x0606EBE4, '16', 0x022F0000),
    ('gorg32', 0x0606EB24, '32k_256', 0x02300000), ('gorg16', 0x0606EB64, '16', 0x02300000),
    ('bns16', 0x0606EC24, '16', 0x025F0000), ('bns_bg', 0x0606FE24, 'vdp2', 0x025F0000),
    ('bns32k16', 0x0606EC64, '32k_16', 0x025F0000),
] + [(n, a, d, FILE_BASES['CG_' + n.upper() + '.BIN'] if n.startswith('pai') else 0x021B0000)
     for n, a, d in GAME_CHAINS]

DEF_SIZE = 16
DESC_SIZE = 32


class Definition:
    __slots__ = ('w', 'h', 'hx', 'hy', 'bank', 'zero', 'off')

    def __init__(self, raw):
        (self.w, self.h, self.hx, self.hy, self.bank, self.zero,
         self.off) = struct.unpack('>HHhhHHI', raw)


class Descriptor:
    __slots__ = ('addr', 'defs_addr', 'count', 'src', 'src_size', 'pn', 'pn_size',
                 'cram', 'cram_size', 'defs')

    def __init__(self, prog, addr):
        r = struct.unpack('>8I', prog.read(addr, DESC_SIZE))
        self.addr = addr
        self.defs_addr = r[0]
        self.count = r[1] >> 16
        self.src, self.src_size, self.pn, self.pn_size = r[2], r[3], r[4], r[5]
        self.cram, self.cram_size = r[6], r[7]
        self.defs = [Definition(prog.read(self.defs_addr + i * DEF_SIZE, DEF_SIZE))
                     for i in range(self.count)]


def chain(prog, addr):
    """The descriptors from `addr` until one with count == 0."""
    out = []
    while True:
        d = Descriptor(prog, addr)
        if d.count == 0:
            break
        out.append(d)
        addr += DESC_SIZE
    return out


def trimmed_height(definer, src_vaddr, index, w, h):
    """The height the definer registers (section 2's quirks; the code
    tests the descriptor's src vaddr and the definition's index)."""
    if definer == '16' and src_vaddr == 0x021B0940 and 0x63 <= index <= 0x65:
        return h - 4
    if definer == '32k_256':
        if src_vaddr == 0x021B0000 and 0x17 <= index <= 0x19:
            return h - 4
        if src_vaddr in (0x02230000, 0x02250000, 0x02270000) and w >= 16 and index < 0xB6:
            return h - 4
        if src_vaddr in (0x02290000, 0x022B0000, 0x022D0000) and w >= 16:
            return h - 4
    return h


def bits_per_pixel(definer):
    return 4 if definer in ('16', '32k_16') else 8


_HI = bytes(b >> 4 for b in range(256))
_LO = bytes(b & 15 for b in range(256))


def unpack4(data, n):
    """4bpp -> one byte per pixel, high nibble first."""
    out = bytearray(len(data) * 2)
    out[0::2] = data.translate(_HI)
    out[1::2] = data.translate(_LO)
    return bytes(out[:n])


class Sprite:
    """One definition, cut out: `pix` has one byte per pixel (0..15 for
    4bpp, 0..255 for 8bpp; 0 = transparent), `pal` the Saturn colour words
    those indices select (16 or 256), `h` the trimmed height."""
    __slots__ = ('label', 'index', 'w', 'h', 'h_full', 'hx', 'hy', 'bank', 'off',
                 'bpp', 'pix', 'pal', 'file', 'foff', 'pal_file', 'pal_off', 'cells')

    def __init__(self, **kw):
        for k in self.__slots__:
            setattr(self, k, kw.get(k))

    def rgb555(self, x, y):
        return self.pal[self.pix[y * self.w + x]]


class Store:
    """Files of the disc by virtual address, and the cutter."""

    def __init__(self, disc):
        self.disc = disc
        self.prog = disc.program()
        self._files = {}
        self.sizes = {n: s for n, lba, s in disc.files()}

    def data(self, name):
        if name not in self._files:
            self._files[name] = self.disc.file(name)
        return self._files[name]

    def resolve(self, vaddr, size=0, base=None):
        """-> (file name, offset).  With `base` (the definer's file_base
        argument) the file is that one; otherwise the file whose extent
        contains [vaddr, vaddr+size), the nearest base below on a tie."""
        cands = []
        for name, b in FILE_BASES.items():
            if base is not None and b != base:
                continue
            sz = self.sizes.get(name)
            if sz is None:
                continue
            if b <= vaddr and vaddr + size <= b + sz:
                cands.append((b, name))
        if not cands:
            raise ValueError(f'vaddr 0x{vaddr:08X}+0x{size:X} is in no file')
        b, name = max(cands)
        return name, vaddr - b

    def cut(self, desc, i, definer, label='', base=None):
        d = desc.defs[i]
        bpp = bits_per_pixel(definer)
        nbytes = d.w * d.h * bpp // 8
        fname, foff = self.resolve(desc.src + d.off, nbytes, base)
        data = self.data(fname)
        raw = data[foff:foff + nbytes]
        h = trimmed_height(definer, desc.src, i, d.w, d.h)
        if bpp == 4:
            pix = unpack4(raw, d.w * h)
            pal_bytes, pal_n = d.bank * 0x20, 16
        else:
            pix = bytes(raw[:d.w * h])
            pal_bytes, pal_n = d.bank * 0x200, 256
        if definer == 'vdp2':
            pal_bytes = 0
        pname, poff = self.resolve(desc.cram + pal_bytes, pal_n * 2)
        pal = struct.unpack(f'>{pal_n}H', self.data(pname)[poff:poff + pal_n * 2])
        return Sprite(label=label, index=i, w=d.w, h=h, h_full=d.h, hx=d.hx, hy=d.hy,
                      bank=d.bank, off=d.off, bpp=bpp, pix=pix, pal=pal, file=fname,
                      foff=foff, pal_file=pname, pal_off=poff)

    def cut_block(self, desc, label='', base=None):
        """A 'cells' descriptor's whole source block as one Sprite, 8 wide."""
        fname, foff = self.resolve(desc.src, desc.src_size, base)
        pix = bytes(self.data(fname)[foff:foff + desc.src_size])
        pname, poff = self.resolve(desc.cram, 512)
        pal = struct.unpack('>256H', self.data(pname)[poff:poff + 512])
        return Sprite(label=label, index=0, w=8, h=desc.src_size // 8, h_full=desc.src_size // 8,
                      hx=0, hy=0, bank=0, off=0, bpp=8, pix=pix, pal=pal, file=fname, foff=foff,
                      pal_file=pname, pal_off=poff)

    def pn_words(self, desc, base=None):
        """The pattern-name block of a descriptor as u32 words."""
        fname, foff = self.resolve(desc.pn, desc.pn_size, base)
        return list(struct.unpack(f'>{desc.pn_size // 4}I', self.data(fname)[foff:foff + desc.pn_size // 4 * 4]))

    def cut_chain(self, addr, definer, label='', base=None):
        out = []
        for desc in chain(self.prog, addr):
            if definer == 'cells':
                out.append(self.cut_block(desc, label, base))
                continue
            for i in range(desc.count):
                out.append(self.cut(desc, i, definer, label, base))
        return out

    def chain_defs(self, addr):
        """The definitions of a chain, verbatim."""
        return [d for desc in chain(self.prog, addr) for d in desc.defs]

    # --- the stage table, tile records, edge tables ---

    def stage_table(self, addr=STAGE_TABLE, n=STAGE_TABLE_N):
        out = []
        for k in range(n):
            r = struct.unpack('>7I', self.prog.read(addr + 28 * k, 28))
            out.append({'descA': r[0], 'cram': r[1], 'descB': r[3], 'pal': r[4],
                        'file': r[5], 'name': self.prog.cstr(r[6])})
        return out

    def tile_tables(self):
        """PTR_DAT_0606893C[0..2]: the three ChrPai tables' addresses."""
        return [self.prog.u32(TILE_PTRS + 4 * s) for s in range(3)]

    def tile_records(self, style):
        base = self.tile_tables()[style]
        out = []
        for i in range(TILE_RECORDS):
            anim, cell, points, time, se = struct.unpack(
                '>IhBBb', self.prog.read(base + i * TILE_REC_SIZE, 9))
            out.append({'anim': anim, 'cell': cell, 'points': points, 'time': time, 'se': se})
        return out

    def edge_tables(self):
        p = self.prog
        sheet = [[[[p.s16(EDGE_SHEET + s * 0x30 + v * 0x10 + k * 8 + j * 2)
                    for j in range(4)] for k in range(2)] for v in range(3)] for s in range(3)]
        hidden = [[p.s16(EDGE_GAME_HIDDEN + k * 8 + j * 2) for j in range(4)] for k in range(2)]
        game = [[p.s16(EDGE_GAME + k * 8 + j * 2) for j in range(4)] for k in range(2)]
        return {'sheet': sheet, 'game_hidden': hidden, 'game': game}

    def kinds(self):
        return list(self.prog.read(KINDS_TABLE, 36))

    # --- the game scene ---

    def bank16_palette(self, spr, bank):
        """The 16 colours of another palette bank of a 16-colour sprite's set
        (the CMDCOLR overrides of the boards' flashing items)."""
        data = self.data(spr.pal_file)
        base = spr.pal_off - spr.bank * 0x20 + bank * 0x20
        return [struct.unpack('>H', data[base + i * 2:base + i * 2 + 2])[0] for i in range(16)]

    def nbg2_cells(self, first, last):
        """The cell numbers the NBG2 definitions first..last reference through
        CG_GKEEP's pattern names (cell number = (word & 0x7FFF) / 2: an 8bpp
        8x8 cell is two 32-byte character units)."""
        desc = chain(self.prog, NBG2_DESC)[0]
        pn = self.pn_words(desc)
        cells = set()
        for d in desc.defs[first:last + 1]:
            for k in range((d.w // 8) * (d.h // 8)):
                cells.add((pn[d.off // 4 + k] & 0x7FFF) // 2)
        return sorted(cells)

    def game_scene(self):
        """{label: [Sprite]} for every chain the Classic screen draws from,
        plus the 21 stage banners (the stage table's descA, definer 16).
        'nbg2' is the cells the Classic frame builder 0x0603948A (defs
        0..17) and the text writer 0x06028978 (the fonts, defs 18..20)
        reach, concatenated (Sprite.cells lists their numbers);
        'nbg2_block' is the whole 406-cell block (defs 21..55 belong to
        the other modes' frames)."""
        out = {}
        for label, addr, definer in GAME_CHAINS:
            out[label] = self.cut_chain(addr, definer, label)
        out['garc'] = self.cut_chain(GARC_CHAIN, '16', 'garc', base=GARC_BASE)
        # the free-mode menu WinBox(2) (RE notes hud_boxes 8): CG_GORG's
        # 256-colour plates and panels and its 16-colour words (0x060322FC)
        out['gorg32'] = self.cut_chain(GORG32_CHAIN, '32k_256', 'gorg32', base=GORG_BASE)
        out['gorg16'] = self.cut_chain(GORG16_CHAIN, '16', 'gorg16', base=GORG_BASE)
        block = out['nbg2'][0]
        out['nbg2_block'] = [block]
        cells = self.nbg2_cells(0, NBG2_CLASSIC_LAST)
        pix = b''.join(block.pix[c * 64:(c + 1) * 64] for c in cells)
        out['nbg2'] = [Sprite(label='nbg2', index=0, w=8, h=len(pix) // 8, h_full=len(pix) // 8,
                              hx=0, hy=0, bank=0, off=0, bpp=8, pix=pix, pal=block.pal,
                              file=block.file, foff=block.foff, pal_file=block.pal_file,
                              pal_off=block.pal_off, cells=cells)]
        for e in self.stage_table():
            if e['name'].startswith('CG_ST'):
                lab = e['name'][3:7].lower()
                if lab not in out:
                    out[lab] = self.cut_chain(e['descA'], '16', lab, base=e['file'])
        return out


# --- PNG output (PIL, only here) -----------------------------------------------

def _rgb8(word):
    r, g, b = word & 31, (word >> 5) & 31, (word >> 10) & 31
    return ((r << 3) | (r >> 2), (g << 3) | (g >> 2), (b << 3) | (b >> 2))


def sprite_image(spr):
    from PIL import Image
    im = Image.new('RGBA', (spr.w, spr.h))
    px = im.load()
    for y in range(spr.h):
        for x in range(spr.w):
            i = spr.pix[y * spr.w + x]
            px[x, y] = (0, 0, 0, 0) if i == 0 else _rgb8(spr.pal[i]) + (255,)
    return im


def contact_sheet(path, sprites, per_row=16, scale=2):
    from PIL import Image, ImageDraw
    cw = max(s.w for s in sprites) + 2
    ch = max(s.h for s in sprites) + 10
    rows = (len(sprites) + per_row - 1) // per_row
    im = Image.new('RGBA', (per_row * cw, rows * ch), (48, 48, 48, 255))
    dr = ImageDraw.Draw(im)
    for k, s in enumerate(sprites):
        x, y = (k % per_row) * cw, (k // per_row) * ch
        dr.rectangle([x, y + 8, x + cw - 1, y + ch - 1], outline=(80, 80, 80, 255))
        dr.text((x + 1, y - 1), str(k), fill=(200, 200, 200, 255))
        im.alpha_composite(sprite_image(s), (x + 1, y + 9))
    if scale != 1:
        im = im.resize((im.width * scale, im.height * scale), Image.NEAREST)
    im.save(path)


def write_pngs(scene, outdir, scale=2):
    from PIL import Image
    os.makedirs(outdir, exist_ok=True)
    for label, sprites in scene.items():
        if label == 'nbg2_block':
            continue
        d = os.path.join(outdir, label)
        os.makedirs(d, exist_ok=True)
        for s in sprites:
            im = sprite_image(s)
            if scale != 1:
                im = im.resize((s.w * scale, s.h * scale), Image.NEAREST)
            im.save(os.path.join(d, f'{s.index:03d}.png'))
        contact_sheet(os.path.join(outdir, f'{label}.png'), sprites)
        print(f'{label:8} {len(sprites):3d} sprites -> {d}')


# --- checks ---------------------------------------------------------------------

def confirm_bases(store, verbose=False):
    """Every FILE_BASES entry that some catalogued descriptor's source,
    palette or pattern-name range lies in (and fits), plus the stage
    table's file column for the ST files.  Returns (confirmed, problems)."""
    confirmed = set()
    problems = []
    for label, addr, definer, base in CATALOGUE:
        for desc in chain(store.prog, addr):
            for what, va, sz in (('src', desc.src, desc.src_size),
                                 ('cram', desc.cram, desc.cram_size),
                                 ('pn', desc.pn, desc.pn_size)):
                if va == 0:
                    continue
                try:
                    name, off = store.resolve(va, sz, base if what == 'src' else None)
                except ValueError as e:
                    problems.append(f'{label} {what}: {e}')
                    continue
                confirmed.add(name)
                if verbose:
                    print(f'  {label:10} {what:4} 0x{va:08X}+0x{sz:X} -> {name}+0x{off:X}')
            # every definition inside the source block (with a pattern-name
            # block the definitions are rectangles of pattern names, not pixels)
            if desc.pn:
                continue
            bpp = bits_per_pixel(definer) if definer != 'vdp2rgb' else 16
            for i, d in enumerate(desc.defs):
                end = d.off + d.w * d.h * bpp // 8
                if end > desc.src_size:
                    problems.append(f'{label}[{i}] ends at +0x{end:X}, block is 0x{desc.src_size:X}')
    for e in store.stage_table():
        want = FILE_BASES.get(e['name'])
        if want != e['file']:
            problems.append(f'stage table {e["name"]}: file 0x{e["file"]:08X}, FILE_BASES 0x{want:08X}')
        else:
            confirmed.add(e['name'])
    return confirmed, problems


def selftest(disc):
    ok = True

    def check(cond, msg):
        nonlocal ok
        if not cond:
            print('FAIL:', msg)
            ok = False

    store = Store(disc)
    confirmed, problems = confirm_bases(store)
    for pr in problems:
        check(False, pr)
    unconfirmed = sorted(set(FILE_BASES) - confirmed)
    print('bases confirmed:', len(confirmed), 'of', len(FILE_BASES),
          ('unconfirmed: ' + ', '.join(unconfirmed)) if unconfirmed else '')
    check(not unconfirmed, 'unconfirmed bases')

    scene = store.game_scene()
    want = {'game32': 29, 'game16': 155, 'nbg0': 82, 'nbg2': 1,
            'paia1': 183, 'paia2': 183, 'paia3': 183, 'paib1': 156, 'paib2': 156, 'paib3': 156}
    for k, n in want.items():
        check(len(scene[k]) == n, f'{k}: {len(scene[k])} definitions, expected {n}')
    for n in range(1, 22):
        lab = f'st{n:02d}'
        check(len(scene.get(lab, [])) == 1, f'{lab}: banner definition missing')
        s = scene[lab][0]
        check((s.w, s.h, s.hx, s.hy, s.bank) == (40, 136, -20, -68, 1), f'{lab}: banner def {s.w}x{s.h}')
    # rects inside their files (cut() raises otherwise) and the quirks
    g32, g16 = scene['game32'], scene['game16']
    check(all(s.h == s.h_full - 4 for s in g32[0x17:0x1A]), 'game32 defs 0x17..0x19 not trimmed')
    check(all(s.h == s.h_full - 4 for s in g16[0x63:0x66]), 'game16 defs 0x63..0x65 not trimmed')
    # (RE notes gfx_engine says cells 0..171: it is 0..163 -- 164..172 are the
    # 16x8/24x8 bottom edges, packed inside the cell area)
    for lab in ('paia1', 'paia2', 'paia3'):
        check(all(s.w == 16 and s.h == 20 for s in scene[lab][:164]), f'{lab}: cells 0..163 not 16x20')
        check(all(s.h == 4 for s in scene[lab][164:173]), f'{lab}: 164..172 not the 4-row bottom edges')
        check(scene[lab][182].h == 24, f'{lab}: def 182 trimmed')
    for lab in ('paib1', 'paib2', 'paib3'):
        check(all(s.w == 16 and s.h == 20 for s in scene[lab][:152]), f'{lab}: cells 0..151 not 16x20')
        check([s.h for s in scene[lab][152:]] == [4, 4, 24, 24], f'{lab}: edge pieces')
    # (the doc says 82 32x24 cells: 44..54 are 24x24)
    check(all(s.h == 24 and s.w in (24, 32) for s in scene['nbg0']), 'nbg0: not all 24-row cells')
    check(len(scene['nbg2_block'][0].pix) == 406 * 64, 'nbg2: cell block is not 406 cells')
    check(len(scene['nbg2'][0].cells) == 240, f'nbg2: {len(scene["nbg2"][0].cells)} Classic cells, expected 240')
    nbg2_defs = store.chain_defs(0x0606FD64)
    check(len(nbg2_defs) == 56, 'nbg2: 56 definitions')
    pn = store.pn_words(chain(store.prog, 0x0606FD64)[0])
    check(len(pn) == 660 and all(d.off + (d.w // 8) * (d.h // 8) * 4 <= len(pn) * 4 for d in nbg2_defs),
          'nbg2: definitions outside CG_GKEEP')
    check(all((w & 0xFFFF) < 406 * 2 for w in pn), 'CG_GKEEP: a cell number past the block')
    # the three definition tables of a family are identical
    for fam, addrs in (('A', (0x0606F1E4, 0x0606F224, 0x0606F264)),
                       ('B', (0x0606F2A4, 0x0606F2E4, 0x0606F324))):
        tabs = [store.prog.read(chain(store.prog, a)[0].defs_addr, DEF_SIZE * chain(store.prog, a)[0].count)
                for a in addrs]
        check(tabs[0] == tabs[1] == tabs[2], f'family {fam}: definition tables differ')
    # tile records
    check(store.tile_tables() == [0x0606746C, 0x06067B5C, 0x0606824C], 'PTR_DAT_0606893C differs from the doc')
    for style in range(3):
        recs = store.tile_records(style)
        check(recs[0] == {'anim': 0, 'cell': 0, 'points': 0, 'time': 0, 'se': -1}, f'style {style}: record 0')
        for i, r in enumerate(recs[1:], 1):
            check(r['points'] in (1, 3), f'style {style} rec {i}: points {r["points"]}')
            check(r['time'] in (12, 24, 48), f'style {style} rec {i}: time {r["time"]}')
            check(0 <= r['cell'] <= 43, f'style {style} rec {i}: cell {r["cell"]}')
            check(r['anim'] == 0 or store.prog.contains(r['anim']), f'style {style} rec {i}: anim')
            check(r['se'] == -1 or r['se'] >= 0, f'style {style} rec {i}: se')
        check(recs[147]['cell'] == 42, f'style {style}: record 147 (the wall) cell {recs[147]["cell"]}')
        check(store.prog.s16(store.tile_tables()[style] + 0x6E8) == recs[147]['cell'],
              'the +0x6E8 read is not record 147\'s cell')
    edges = store.edge_tables()
    na, nb = len(scene['paia1']), len(scene['game32'])
    for s in range(3):
        for v in range(3):
            for k in range(2):
                for j in range(4):
                    val = edges['sheet'][s][v][k][j]
                    check((val == 0) == (j == 0), f'sheet edge [{s}][{v}][{k}][{j}] = {val}')
                    check(0 <= val < na, f'sheet edge value {val} outside the A sheet')
                    sp = scene['paia1'][val]
                    if k == 0 and j:
                        check(sp.w == 8, f'right edge {val} is {sp.w} wide')
                    if k == 1 and j:
                        check(sp.h == 4, f'bottom edge {val} is {sp.h} tall')
    check(edges['sheet'][0] == edges['sheet'][1] == edges['sheet'][2], 'sheet edge tables differ per style')
    for k in range(2):
        for j in range(4):
            v = edges['game_hidden'][k][j]
            check(0 <= v < nb, f'hidden edge {v} outside game32')
            g = edges['game'][k][j]
            check(0 <= g < len(g16), f'game edge {g} outside game16')
            if j:
                check(g16[g].bank == 1 and set(g16[g].pix) <= {0, 15}, f'game edge {g}: not a nibble-15 shadow')
    check(store.kinds() == [0, 8, 9, 17, 18, 26, 27, 28, 29, 30, 31, 32, 33, 34, 35, 1, 2, 3, 4, 5, 6, 7,
                            10, 11, 12, 13, 14, 15, 16, 19, 20, 21, 22, 23, 24, 25], 'kinds table')
    # the merged palette holds every sprite colour exactly (sh_pal)
    import sh_pal
    lay = sh_pal.game_layout(scene)
    for lab, sprites in scene.items():
        if lab == 'nbg2_block':
            continue        # only the Classic cells are guaranteed exact
        for s in sprites:
            styles = range(3) if lab.startswith('pai') else [0]
            for st in styles:
                if lab.startswith('pai') and int(lab[-1]) - 1 != st:
                    continue
                cmap = lay.cmap(st)
                for i in set(s.pix) - {0}:
                    check(sh_pal.sat_rgb(s.pal[i]) in cmap, f'{lab}[{s.index}] colour not in the palette')
    print(f'palette: fixed {len(lay.fixed)}, tiles {[len(t) for t in lay.tiles]} (slots {lay.tile_slots}), '
          f'photo {lay.photo_budget} at {lay.photo_base}')
    print('sh_sprites selftest:', 'ok' if ok else 'FAILED')
    return ok


def main(argv):
    import argparse
    ap = argparse.ArgumentParser(description=__doc__.split('\n')[0])
    ap.add_argument('--scene', default='game', help='game (the only one so far)')
    ap.add_argument('--list', action='store_true', help='print the definitions')
    ap.add_argument('--png', metavar='DIR', help='render every definition and a contact sheet per chain')
    ap.add_argument('--scale', type=int, default=2)
    ap.add_argument('--tiles', action='store_true', help='print the tile-kind records and edge tables')
    ap.add_argument('--bases', action='store_true', help='show how every catalogued range resolves')
    ap.add_argument('--selftest', action='store_true')
    a = ap.parse_args(argv)
    try:
        disc = Disc.open()
    except DiscError as e:
        print(f'sh_sprites: {e}', file=sys.stderr)
        return 2
    if a.selftest:
        return 0 if selftest(disc) else 1
    store = Store(disc)
    if a.bases:
        confirmed, problems = confirm_bases(store, verbose=True)
        for p in problems:
            print('problem:', p)
        print('unconfirmed:', sorted(set(FILE_BASES) - confirmed) or 'none')
    if a.scene != 'game':
        print('only --scene game is known', file=sys.stderr)
        return 2
    scene = store.game_scene()
    if a.list:
        for label, sprites in scene.items():
            if label == 'nbg2_block':
                continue
            print(f'== {label} ({len(sprites)})')
            for s in sprites:
                trim = f' (h {s.h_full})' if s.h != s.h_full else ''
                print(f'  [{s.index:3d}=0x{s.index:02X}] {s.w:3d}x{s.h:<3d}{trim:9} hs=({s.hx:4d},{s.hy:4d}) '
                      f'bank={s.bank:2d} off=0x{s.off:05X} {s.file}+0x{s.foff:X} {s.bpp}bpp')
    if a.tiles:
        for style in range(3):
            print(f'== tile records style {style} (0x{store.tile_tables()[style]:08X})')
            for i, r in enumerate(store.tile_records(style)):
                print(f'  face {i:3d}: cell {r["cell"]:2d} points {r["points"]} time {r["time"]:2d} '
                      f'se {r["se"]:3d} anim 0x{r["anim"]:08X}')
        e = store.edge_tables()
        for s in range(3):
            for v in range(3):
                print(f'sheet edges style {s} variant {v}: right {e["sheet"][s][v][0]} bottom {e["sheet"][s][v][1]}')
        print('game hidden-pass edges (raw ids): right', e['game_hidden'][0], 'bottom', e['game_hidden'][1])
        print('game normal-pass edges (+0x1D): right', e['game'][0], 'bottom', e['game'][1])
    if a.png:
        write_pngs(scene, a.png, a.scale)
    return 0


if __name__ == '__main__':
    sys.exit(main(sys.argv[1:]))
