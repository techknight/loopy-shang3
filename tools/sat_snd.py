#!/usr/bin/env python3
# Shanghai: Triple Threat for the Casio Loopy
# Copyright (C) 2026 Derek Quenneville
# SPDX-License-Identifier: GPL-2.0-or-later
"""The two sound files' containers.

BGM.SND is a Sega standard sound driver bank: a zero-terminated table of
16-byte records {u32 offset, u32 length, u16 index, pad} followed by the
blocks -- the 68000 driver, the SCSP area map, the tone bank, the effect
bank and the sequence bank (u16 count, count x u32 offsets, the
sequences).  SE.SND is "$extpcm/" + u16 count + 84 records {u32 offset,
u32 rate*8, u32 frames, u32 loop} of 15-byte-frame 4-bit ADPCM.

    python3 tools/sat_snd.py --bgm          # the blocks and the sequence table
    python3 tools/sat_snd.py --se           # the effects
    python3 tools/sat_snd.py --dump DIR     # every block, sequence and effect as a file (gitignored build/)

Structure only; the bytes stay in build/.
"""
import os
import struct
import sys

HERE = os.path.dirname(os.path.abspath(__file__))
sys.path.insert(0, HERE)
from saturn_disc import Disc, DiscError  # noqa: E402

BLOCK_NAMES = {0: 'driver', 1: 'areamap', 2: 'tonebank', 3: 'effectbank', 4: 'seqbank'}


def bgm_blocks(data):
    """-> [(index, offset, length)] from the record table."""
    out = []
    o = 0
    while o + 16 <= len(data):
        off, ln, idx = struct.unpack_from('>IIH', data, o)
        if off == 0 and ln == 0:
            break
        out.append((idx, off, ln))
        o += 16
    return out


def areamap(block):
    """Six {u8 tag, u24 dest, u32 size} entries, 0xFFFF-terminated."""
    out = []
    o = 0
    while o + 8 <= len(block):
        w = struct.unpack_from('>I', block, o)[0]
        if (w >> 16) == 0xFFFF:
            break
        size = struct.unpack_from('>I', block, o + 4)[0]
        out.append((w >> 24, w & 0xFFFFFF, size))
        o += 8
    return out


def sequences(block):
    """The sequence bank -> [bytes]."""
    n = struct.unpack_from('>H', block, 0)[0]
    offs = list(struct.unpack_from(f'>{n}I', block, 2))
    offs.append(len(block))
    return [block[offs[i]:offs[i + 1]] for i in range(n)]


def se_records(data):
    assert data[:8] == b'$extpcm/', 'not an $extpcm/ file'
    n = struct.unpack_from('>H', data, 8)[0]
    out = []
    for i in range(n):
        off, rate8, frames, loop = struct.unpack_from('>IIII', data, 0x10 + i * 16)
        out.append({'index': i, 'offset': off, 'rate': rate8 // 8, 'frames': frames,
                    'loop': loop, 'bytes': frames * 15, 'seconds': frames * 28 / (rate8 / 8)})
    return out


def main(argv):
    try:
        disc = Disc.open()
    except DiscError as e:
        print(f'sat_snd: {e}', file=sys.stderr)
        return 2
    bgm = disc.file('BGM.SND')
    se = disc.file('SE.SND')
    blocks = bgm_blocks(bgm)
    if '--bgm' in argv or '--dump' in argv:
        for idx, off, ln in blocks:
            print(f'block {idx} {BLOCK_NAMES.get(idx, "?"):10} off 0x{off:06X} len {ln:7d}')
        am = areamap(bgm[blocks[1][1]:blocks[1][1] + blocks[1][2]])
        for tag, dest, size in am:
            print(f'  area tag {tag:02X}: sound RAM 0x{dest:06X} size 0x{size:X}')
        seqs = sequences(bgm[blocks[4][1]:blocks[4][1] + blocks[4][2]])
        print(f'{len(seqs)} sequences:')
        for i, s in enumerate(seqs):
            print(f'  seq {i:2d} {len(s):5d} bytes  head {s[:12].hex()}')
    if '--se' in argv or '--dump' in argv:
        for r in se_records(se):
            print(f'  se {r["index"]:2d} off 0x{r["offset"]:06X} {r["rate"]:5d} Hz '
                  f'{r["frames"]:5d} frames {r["seconds"]:5.2f} s loop {r["loop"]}')
    if '--dump' in argv:
        d = argv[argv.index('--dump') + 1]
        os.makedirs(d, exist_ok=True)
        for idx, off, ln in blocks:
            with open(os.path.join(d, f'bgm_block{idx}_{BLOCK_NAMES.get(idx, "x")}.bin'), 'wb') as fh:
                fh.write(bgm[off:off + ln])
        for i, s in enumerate(sequences(bgm[blocks[4][1]:blocks[4][1] + blocks[4][2]])):
            with open(os.path.join(d, f'seq{i:02d}.bin'), 'wb') as fh:
                fh.write(s)
        for r in se_records(se):
            with open(os.path.join(d, f'se{r["index"]:02d}.adpcm'), 'wb') as fh:
                fh.write(se[r['offset']:r['offset'] + r['bytes']])
        print(f'dumped into {d}')
    return 0


if __name__ == '__main__':
    sys.exit(main(sys.argv[1:]))
