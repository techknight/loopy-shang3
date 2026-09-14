#!/usr/bin/env python3
# Shanghai: Triple Threat for the Casio Loopy
# Copyright (C) 2026 Derek Quenneville
# SPDX-License-Identifier: GPL-2.0-or-later
"""Decode the 29 sequences of BGM.SND into note lists.

The format is the one the 68000 driver's parser (BGM.SND block 0, code at
0x4C54..0x5048) reads: a header {u16 ppqn, u16 tempo entries, u16 track
offset, u16 tempo loop offset}, a tempo map of {u32 ticks, u32 us per
quarter}, then one event stream.  Every event ends with a delta byte:
the wait, in ticks, *before* the event fires.  Note bytes are
{g d ccccc, note, velocity, gate, delta} with bit 6 adding 256 to the
gate and bit 5 adding 256 to the delta; 0x88-0x8F add larger amounts to
the gate/delta of the next event; 0xA0-0xEF are MIDI-style channel
messages; 0x81 inserts n events from another offset, 0x82 marks the loop
(first seen: loop start, next: jump back), 0x83 ends the track.

    python3 tools/sat_seq.py --summary            # every sequence in one line each
    python3 tools/sat_seq.py --dump 27            # sequence 27's events
    python3 tools/sat_seq.py --selftest           # compare with test/golden/audio_sha1.txt
    python3 tools/sat_seq.py --write-golden       # (re)write the golden hashes

Only hashes of the decoded note lists leave this tool; the sequence bytes
stay on the disc.
"""
import hashlib
import os
import struct
import sys

HERE = os.path.dirname(os.path.abspath(__file__))
REPO = os.path.dirname(HERE)
GOLDEN = os.path.join(REPO, 'test', 'golden', 'audio_sha1.txt')
sys.path.insert(0, HERE)

# Sequence numbers -> where the game plays them.
ROLES = {
    0: 'stage 0', 1: 'stage', 2: 'stage / bonus game', 3: 'stage', 4: 'stage', 5: 'stage',
    6: 'Qingdao level 0', 7: 'stage', 8: 'stage', 9: 'stage', 10: 'stage', 11: 'Qingdao level 1',
    12: 'stage', 13: 'SelMain (mode select)', 14: 'Qingdao level 2', 15: 'ConfMain (config)',
    16: 'stage 0x1D', 17: 'ending part 2', 18: 'stage', 19: 'ranking', 20: 'jingle: board cleared',
    21: 'stage map', 22: 'jingle: game over', 23: 'jingle: game-over transition / no moves',
    24: 'unreferenced (BGM test only)', 25: 'stage', 26: 'jingle: continue prompt',
    27: 'title', 28: 'ending part 1',
}

# 0x88..0x8B / 0x8C..0x8F: the word table at driver 0x4F98, indexed by (byte - 0x80).
GATE_PREFIX = {0x88: 0x200, 0x89: 0x800, 0x8A: 0x1000, 0x8B: 0x2000}
DELTA_PREFIX = {0x8C: 0x100, 0x8D: 0x200, 0x8E: 0x800, 0x8F: 0x1000}

CC_NAMES = {1: 'modulation', 7: 'volume', 10: 'pan', 11: 'expression', 16: 'mixer preset',
            32: 'bank select', 64: 'sustain', 91: 'effect send'}


class SeqError(Exception):
    pass


class Event:
    """One decoded event.  kind: note | cc | prog | bend | aftertouch | pressure."""
    __slots__ = ('t', 'kind', 'ch', 'a', 'b', 'gate', 'off')

    def __init__(self, t, kind, ch, a, b=0, gate=0, off=0):
        self.t, self.kind, self.ch, self.a, self.b, self.gate, self.off = t, kind, ch, a, b, gate, off

    def line(self):
        if self.kind == 'note':
            return f'{self.t:6d} ch{self.ch:2d} note {self.a:3d} vel {self.b:3d} gate {self.gate:4d}'
        if self.kind == 'cc':
            return f'{self.t:6d} ch{self.ch:2d} cc {self.a:3d} = {self.b:3d}  ({CC_NAMES.get(self.a, "?")})'
        if self.kind == 'prog':
            return f'{self.t:6d} ch{self.ch:2d} program {self.a}'
        if self.kind == 'bend':
            return f'{self.t:6d} ch{self.ch:2d} bend {self.a - 64:+d}/64'
        return f'{self.t:6d} ch{self.ch:2d} {self.kind} {self.a} {self.b}'


class Sequence:
    def __init__(self, index, data):
        self.index = index
        self.data = data
        self.ppqn, self.ntempo, self.track_off, self.tempo_loop = struct.unpack_from('>HHHH', data, 0)
        if not (0x18 <= self.ppqn <= 0x3C0):
            raise SeqError(f'seq {index}: ppqn {self.ppqn} outside the driver range 24..960')
        self.tempo = [struct.unpack_from('>II', data, 8 + 8 * i) for i in range(self.ntempo)]
        for ticks, us in self.tempo:
            if not (200000 <= us < 1500001):
                raise SeqError(f'seq {index}: tempo {us} us/quarter outside 200000..1500000')
        self.events = []
        self.loop_start = None      # tick of the first 0x82
        self.loop_end = None        # tick of the second 0x82 (jump back)
        self.end = None             # tick of 0x83 (never reached when the track loops)
        self.end_off = None         # byte offset just after the terminator
        self.calls = []             # (offset, count) of 0x81 macros
        self.parse()

    # -- the event stream ----------------------------------------------------
    def parse(self):
        d = self.data
        base = self.track_off
        p = base
        t = 0
        gate = delta = 0
        ret = None                  # 0x81 return pointer
        count = 0                   # events left in the 0x81 macro (0 = none)
        seen = set()
        while True:
            if p >= len(d):
                raise SeqError(f'seq {self.index}: ran off the end at 0x{p:X}')
            b = d[p]
            ev = None
            if b < 0x80:
                ch, note, vel, g, dl = d[p], d[p + 1], d[p + 2], d[p + 3], d[p + 4]
                gate += g + (((ch >> 6) & 1) << 8)
                delta += dl + (((ch >> 5) & 1) << 8)
                t += delta
                ev = Event(t, 'note', ch & 0x1F, note, vel, gate)
                p += 5
            elif b == 0x81:
                off = (d[p + 1] << 8) | d[p + 2]
                count = d[p + 3]
                self.calls.append((off, count))
                ret = p + 4
                p = base + off
                continue
            elif b == 0x82:
                delta += d[p + 1]
                if self.loop_start is None:
                    self.loop_start = t + delta
                    p += 2
                    continue
                self.loop_end = t + delta
                self.end_off = p + 2
                break
            elif b == 0x83:
                self.end = t + delta
                self.end_off = p + 1
                break
            elif b in GATE_PREFIX:
                gate += GATE_PREFIX[b]
                p += 1
                continue
            elif b in DELTA_PREFIX:
                delta += DELTA_PREFIX[b]
                p += 1
                continue
            elif 0xA0 <= b < 0xC0:
                d1, d2, dl = d[p + 1], d[p + 2], d[p + 3]
                ch = (b & 0xF) | ((d1 >> 7) << 4)
                delta += dl
                t += delta
                ev = Event(t, 'cc' if b >= 0xB0 else 'aftertouch', ch, d1 & 0x7F, d2)
                p += 4
            elif 0xC0 <= b < 0xE0:
                d1, dl = d[p + 1], d[p + 2]
                ch = (b & 0xF) | ((d1 >> 7) << 4)
                delta += dl
                t += delta
                ev = Event(t, 'prog' if b < 0xD0 else 'pressure', ch, d1 & 0x7F)
                p += 3
            elif 0xE0 <= b < 0xF0:
                d1, dl = d[p + 1], d[p + 2]
                ch = (b & 0xF) | ((d1 >> 7) << 4)
                delta += dl
                t += delta
                ev = Event(t, 'bend', ch, d1 & 0x7F)
                p += 3
            else:
                raise SeqError(f'seq {self.index}: byte 0x{b:02X} at 0x{p:X} is an error code in the driver')
            # an event was produced: the 0x81 macro counts it
            self.events.append(ev)
            gate = delta = 0
            if count:
                count -= 1
                if count == 0:
                    p = ret
            if (p, count, ret) in seen:
                raise SeqError(f'seq {self.index}: parser loops without a 0x82/0x83 at 0x{p:X}')
            seen.add((p, count, ret))

    # -- derived -----------------------------------------------------------
    @property
    def length(self):
        return self.loop_end if self.loop_end is not None else self.end

    def notes(self):
        return [e for e in self.events if e.kind == 'note']

    def channels(self):
        return sorted({e.ch for e in self.events if e.kind == 'note'})

    def programs(self):
        """channel -> [programs used, in order of appearance]"""
        out = {}
        for e in self.events:
            if e.kind == 'prog':
                out.setdefault(e.ch, [])
                if e.a not in out[e.ch]:
                    out[e.ch].append(e.a)
        return out

    def seconds(self, ticks):
        """Wall time of a tick count through the tempo map (the driver walks
        the map by ticks, looping at tempo_loop, else holding the last tempo)."""
        us = 0.0
        remaining = ticks
        i = 0
        entries = self.tempo
        loop_i = (self.tempo_loop - 8) // 8 if self.tempo_loop else None
        while remaining > 0 and entries:
            if i >= len(entries):
                if loop_i is None:
                    i = len(entries) - 1
                    n = remaining
                else:
                    i = loop_i
                    continue
            n = min(remaining, entries[i][0]) if i < len(entries) else remaining
            if n <= 0:
                n = remaining
            us += n * entries[i][1] / self.ppqn
            remaining -= n
            i += 1
        return us / 1e6

    def bpm(self):
        return sorted({round(60e6 / us, 2) for _, us in self.tempo})

    def canonical(self):
        """A stable text of the decoded stream; hashed for the golden file."""
        lines = [f'ppqn {self.ppqn} tempo {" ".join(f"{t}:{us}" for t, us in self.tempo)} '
                 f'loop {self.loop_start} {self.loop_end} end {self.end}']
        lines += [e.line() for e in self.events]
        return '\n'.join(lines) + '\n'

    def sha1(self):
        return hashlib.sha1(self.canonical().encode('ascii')).hexdigest()


def load_sequences():
    import saturn_disc
    import sat_snd
    disc = saturn_disc.Disc.open()
    bgm = disc.file('BGM.SND')
    blocks = sat_snd.bgm_blocks(bgm)
    idx, off, ln = [b for b in blocks if b[0] == 4][0]
    return [Sequence(i, s) for i, s in enumerate(sat_snd.sequences(bgm[off:off + ln]))]


def summary(seqs):
    print('seq  bytes   ticks  loop@   seconds  bpm     notes chans          programs (ch:prog)            role')
    for s in seqs:
        progs = ' '.join(f'{ch}:{"/".join(map(str, p))}' for ch, p in sorted(s.programs().items()))
        loop = f'{s.loop_start:5d}' if s.loop_start is not None else '  --- '
        secs = s.seconds(s.length)
        print(f'{s.index:3d} {len(s.data):6d} {s.length:7d} {loop} {secs:8.2f}  {"/".join(map(str, s.bpm())):7} '
              f'{len(s.notes()):5d} {",".join(map(str, s.channels())):14} {progs:30} {ROLES.get(s.index, "")}')
    print(f'{len(seqs)} sequences, {sum(len(s.notes()) for s in seqs)} notes, '
          f'{sum(len(s.events) for s in seqs)} events')


def dump(s):
    print(f'sequence {s.index}: {len(s.data)} bytes, ppqn {s.ppqn}, track at 0x{s.track_off:X}')
    for i, (ticks, us) in enumerate(s.tempo):
        mark = ' <- loop' if s.tempo_loop == 8 + 8 * i else ''
        print(f'  tempo entry {i}: {ticks} ticks at {us} us/quarter = {60e6 / us:.2f} bpm{mark}')
    for off, count in s.calls:
        print(f'  0x81 macro: {count or "all"} events from track offset 0x{off:X}')
    for e in s.events:
        print('  ' + e.line())
    if s.loop_start is not None:
        print(f'  loop: ticks {s.loop_start} .. {s.loop_end} (jump back), '
              f'{s.seconds(s.loop_start):.2f} s .. {s.seconds(s.loop_end):.2f} s')
    else:
        print(f'  end at tick {s.end} = {s.seconds(s.end):.2f} s')
    left = len(s.data) - s.end_off
    if left:
        print(f'  {left} unreachable byte(s) after the terminator')


def check(seqs):
    """Sanity checks the doc relies on; -> list of complaints."""
    bad = []
    for s in seqs:
        if s.loop_end is None and s.end is None:
            bad.append(f'seq {s.index}: no terminator')
        if any(e.kind in ('aftertouch', 'pressure') for e in s.events):
            bad.append(f'seq {s.index}: has messages the driver rejects')
        for e in s.notes():
            if e.b == 0:
                bad.append(f'seq {s.index}: note with velocity 0 at {e.t} (driver treats it as a note-off)')
            if e.gate == 0:
                bad.append(f'seq {s.index}: zero-gate note at {e.t}')
            if e.ch > 31:
                bad.append(f'seq {s.index}: channel {e.ch}')
    return bad


def main(argv):
    import argparse
    ap = argparse.ArgumentParser(description=__doc__.split('\n')[0])
    ap.add_argument('--summary', action='store_true')
    ap.add_argument('--dump', type=int, metavar='N')
    ap.add_argument('--selftest', action='store_true')
    ap.add_argument('--write-golden', action='store_true')
    a = ap.parse_args(argv)
    try:
        seqs = load_sequences()
    except SeqError as e:
        print(f'sat_seq: {e}', file=sys.stderr)
        return 1
    except Exception as e:  # saturn_disc.DiscError etc.
        print(f'sat_seq: {e}', file=sys.stderr)
        return 2
    if a.summary:
        summary(seqs)
    if a.dump is not None:
        dump(seqs[a.dump])
    if a.write_golden:
        os.makedirs(os.path.dirname(GOLDEN), exist_ok=True)
        with open(GOLDEN, 'w', newline='\n') as fh:
            fh.write('# SHA-1 of the decoded event list of each BGM.SND sequence (tools/sat_seq.py canonical())\n')
            for s in seqs:
                fh.write(f'{s.sha1()}  seq{s.index:02d}  {len(s.notes())} notes  {s.length} ticks\n')
        print(f'wrote {GOLDEN}')
    if a.selftest:
        bad = check(seqs)
        want = {}
        if os.path.isfile(GOLDEN):
            for line in open(GOLDEN):
                if line.startswith('#') or not line.strip():
                    continue
                h, name = line.split()[:2]
                want[name] = h
        else:
            bad.append(f'{GOLDEN} missing (run --write-golden)')
        for s in seqs:
            name = f'seq{s.index:02d}'
            if name in want and want[name] != s.sha1():
                bad.append(f'{name}: sha1 {s.sha1()} != golden {want[name]}')
        if bad:
            print('\n'.join(bad))
            print(f'selftest FAILED ({len(bad)} problems)')
            return 1
        print(f'selftest ok: {len(seqs)} sequences match {os.path.relpath(GOLDEN, REPO)}')
    if not (a.summary or a.dump is not None or a.selftest or a.write_golden):
        ap.print_help()
    return 0


if __name__ == '__main__':
    sys.exit(main(sys.argv[1:]))
