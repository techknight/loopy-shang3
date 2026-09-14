#!/usr/bin/env python3
# Shanghai: Triple Threat for the Casio Loopy
# Copyright (C) 2026 Derek Quenneville
# SPDX-License-Identifier: GPL-2.0-or-later
"""The one way into the user's Saturn disc image.

Every tool that reads anything from Shanghai: Triple Threat imports this
module; nothing else opens the disc.  The image is identified by the SHA-1
of its data track -- filenames are irrelevant -- and refused, naming what
was found and what was expected, if it is not the known one.  A per-file
manifest (tools/disc_manifest.json: names, LBAs, sizes, SHA-1s -- no
content) is checked on every open once it exists.

    from saturn_disc import Disc
    disc = Disc.open()               # SHANGHAI_SATURN_DIR, default ../saturn
    data = disc.file('CG_ST01.BIN')
    a00  = disc.program()            # A00.BIN with its load address

    python3 tools/saturn_disc.py --list
    python3 tools/saturn_disc.py --info
    python3 tools/saturn_disc.py --extract build/disc [NAME ...]
    python3 tools/saturn_disc.py --write-manifest

Formats handled: a cue sheet naming one or more .bin files, with the data
track MODE1/2352 (raw sectors: 16 bytes of sync and header, then 2048
bytes of user data, then EDC/ECC) or MODE1/2048 (cooked).  The audio track
is never read; the game does not reference it.

A directory of files is accepted too -- the disc in an optical drive, or
the files copied off one -- when it holds A00.BIN and no cue sheet.  There
is no track to hash then, so the manifest is the identity: every file it
names must be present with its size and SHA-1 (the same bytes the image
would yield), and the disc counts as the known one only when all of them
match.  Names are matched without regard to case, because a Linux mount
shows the disc's upper-case names in lower case.
"""
import glob
import hashlib
import json
import os
import re
import struct
import sys

HERE = os.path.dirname(os.path.abspath(__file__))
REPO = os.path.dirname(HERE)
MANIFEST_PATH = os.path.join(HERE, 'disc_manifest.json')

# The data track of the one disc this port is built from.  Redump's
# "Shanghai - Triple-Threat (USA)" (T-13001, V1.002, 1995-07-27).
KNOWN = {
    '37f249e407a8fe2d53c1e43a709f83df58ccb098':
        'Shanghai - Triple-Threat (USA), Track 1 (data)',
}

# Where the IPL loads the first file of the root directory (IP.BIN
# offset 0xF0, "1st read address").
LOAD_BASE = 0x06010000

SECTOR_USER = 2048


class DiscError(Exception):
    """A problem with the disc image; the message says exactly what."""


def sha1_file(path, block=1 << 20):
    h = hashlib.sha1()
    with open(path, 'rb') as fh:
        while True:
            b = fh.read(block)
            if not b:
                break
            h.update(b)
    return h.hexdigest()


def find_dir():
    d = os.environ.get('SHANGHAI_SATURN_DIR')
    if not d:
        d = os.path.join(REPO, '..', 'saturn')
    return os.path.abspath(d)


def dir_files(dirpath):
    """The directory's plain files by upper-case name (a Linux mount shows
    the disc's names in lower case; a ';1' version suffix is dropped)."""
    out = {}
    for n in sorted(os.listdir(dirpath)):
        path = os.path.join(dirpath, n)
        if os.path.isfile(path):
            out[n.upper().split(';')[0]] = path
    return out


def find_source(dirpath):
    """-> ('image', cue path) or ('directory', dirpath)."""
    if not os.path.isdir(dirpath):
        raise DiscError(
            f'{dirpath} is not a directory\n'
            f'  Point SHANGHAI_SATURN_DIR at the directory holding the Redump bin/cue\n'
            f'  of Shanghai - Triple-Threat (USA), or at the mounted disc itself.')
    cues = sorted(glob.glob(os.path.join(dirpath, '*.cue')))
    if len(cues) > 1:
        raise DiscError(f'more than one .cue in {dirpath}: {cues}\n'
                        f'  Leave exactly one, or set SHANGHAI_SATURN_DIR.')
    if cues:
        return 'image', cues[0]
    if 'A00.BIN' in dir_files(dirpath):
        return 'directory', dirpath
    raise DiscError(
        f'nothing to read in {dirpath}: no .cue sheet and no A00.BIN\n'
        f'  Put the Redump bin/cue of Shanghai - Triple-Threat (USA) there, or point\n'
        f'  SHANGHAI_SATURN_DIR at the directory holding it -- or at the mounted\n'
        f'  disc (a directory of its files).')


def parse_cue(path):
    """-> [{'file': path, 'number': n, 'mode': 'MODE1/2352'|..., 'indexes': {i: frames}}]"""
    tracks = []
    cur_file = None
    base = os.path.dirname(path)
    with open(path, 'r', encoding='utf-8', errors='replace') as fh:
        for line in fh:
            line = line.strip()
            m = re.match(r'FILE\s+"?(.+?)"?\s+(BINARY|WAVE|MP3|AIFF)$', line, re.I)
            if m:
                cur_file = os.path.join(base, m.group(1))
                continue
            m = re.match(r'TRACK\s+(\d+)\s+(\S+)', line, re.I)
            if m:
                tracks.append({'file': cur_file, 'number': int(m.group(1)),
                               'mode': m.group(2).upper(), 'indexes': {}})
                continue
            m = re.match(r'INDEX\s+(\d+)\s+(\d+):(\d+):(\d+)', line, re.I)
            if m and tracks:
                mm, ss, ff = int(m.group(2)), int(m.group(3)), int(m.group(4))
                tracks[-1]['indexes'][int(m.group(1))] = (mm * 60 + ss) * 75 + ff
    if not tracks:
        raise DiscError(f'{path}: no TRACK lines')
    return tracks


class DataTrack:
    """Logical-sector access to the data track, whatever its raw format."""

    def __init__(self, path, mode):
        self.path = path
        if mode == 'MODE1/2352':
            self.raw, self.skip = 2352, 16
        elif mode in ('MODE1/2048', 'MODE2/2048'):
            self.raw, self.skip = 2048, 0
        elif mode == 'MODE2/2352':
            self.raw, self.skip = 2352, 24
        else:
            raise DiscError(f'{path}: unsupported track mode {mode}')
        self.fh = open(path, 'rb')
        self.fh.seek(0, 2)
        self.size = self.fh.tell()
        self.sectors = self.size // self.raw
        if self.raw == 2352:
            self.fh.seek(0)
            sync = self.fh.read(12)
            if sync != b'\x00' + b'\xff' * 10 + b'\x00':
                raise DiscError(f'{path}: MODE1/2352 track without a sync pattern '
                                f'in sector 0 -- not a raw-sector image')

    def sector(self, lba):
        if lba < 0 or lba >= self.sectors:
            raise DiscError(f'{self.path}: sector {lba} is past the end '
                            f'({self.sectors} sectors)')
        self.fh.seek(lba * self.raw + self.skip)
        return self.fh.read(SECTOR_USER)

    def read(self, lba, nbytes):
        out = bytearray()
        n = (nbytes + SECTOR_USER - 1) // SECTOR_USER
        for i in range(n):
            out += self.sector(lba + i)
        return bytes(out[:nbytes])


class Program:
    """A00.BIN as the CPU sees it: bytes addressed by their loaded VA."""

    def __init__(self, data, base=LOAD_BASE):
        self.data = data
        self.base = base
        self.end = base + len(data)

    def off(self, addr):
        if not (self.base <= addr < self.end):
            raise ValueError(f'address 0x{addr:08X} is outside A00.BIN '
                             f'[0x{self.base:08X}, 0x{self.end:08X})')
        return addr - self.base

    def addr(self, off):
        return self.base + off

    def contains(self, addr):
        return self.base <= addr < self.end

    def read(self, addr, n):
        o = self.off(addr)
        return self.data[o:o + n]

    def u8(self, addr):
        return self.data[self.off(addr)]

    def u16(self, addr):
        return struct.unpack_from('>H', self.data, self.off(addr))[0]

    def u32(self, addr):
        return struct.unpack_from('>I', self.data, self.off(addr))[0]

    def s8(self, addr):
        return struct.unpack_from('>b', self.data, self.off(addr))[0]

    def s16(self, addr):
        return struct.unpack_from('>h', self.data, self.off(addr))[0]

    def s32(self, addr):
        return struct.unpack_from('>i', self.data, self.off(addr))[0]

    def cstr(self, addr, maxlen=256):
        o = self.off(addr)
        end = self.data.find(b'\0', o, o + maxlen)
        if end < 0:
            end = o + maxlen
        return self.data[o:end].decode('ascii', 'replace')

    def find(self, needle, start=0):
        o = self.data.find(needle, start)
        return self.addr(o) if o >= 0 else None


class Disc:
    def __init__(self, cue, tracks, track):
        self.cue = cue
        self.tracks = tracks
        self.track = track           # None: a directory of files
        self.track_sha1 = None
        self.ip = None               # the system area; None for a directory
        self.entries = {}    # name -> (lba, size)
        self.order = []      # names in directory order
        self.dirpath = None  # directory mode: where the files are
        self.paths = {}      # directory mode: name -> path

    @property
    def source(self):
        return 'directory' if self.track is None else 'image'

    @classmethod
    def open(cls, dirpath=None, verify=True):
        dirpath = dirpath or find_dir()
        kind, where = find_source(dirpath)
        if kind == 'directory':
            return cls._open_directory(where)
        cue = where
        tracks = parse_cue(cue)
        data_tracks = [t for t in tracks if t['mode'].startswith('MODE')]
        if not data_tracks:
            raise DiscError(f'{cue}: no data track')
        t1 = data_tracks[0]
        if not os.path.isfile(t1['file']):
            raise DiscError(f'{cue} names {t1["file"]}, which is missing')
        disc = cls(cue, tracks, DataTrack(t1['file'], t1['mode']))
        disc.track_sha1 = sha1_file(t1['file'])
        if disc.track_sha1 not in KNOWN:
            want = '\n'.join(f'    {k}  {v}' for k, v in KNOWN.items())
            raise DiscError(
                f'{t1["file"]}\n'
                f'  SHA-1 {disc.track_sha1} is not a disc this port knows.\n'
                f'  Expected the data track of:\n{want}\n'
                f'  (identified by hash; the filename does not matter)')
        disc.ip = disc.track.read(0, 16 * SECTOR_USER)
        disc._read_root()
        if verify and os.path.isfile(MANIFEST_PATH):
            disc.verify_manifest(MANIFEST_PATH)
        return disc

    @classmethod
    def _open_directory(cls, dirpath):
        """The mounted disc, or its files copied off.  Without a track to
        hash the manifest is the identity: every file it names must be there
        with its size and SHA-1, and only then is this the known disc."""
        if not os.path.isfile(MANIFEST_PATH):
            raise DiscError(
                f'{os.path.relpath(MANIFEST_PATH, REPO)} is missing: a directory of files\n'
                f'  can only be verified against it (an image writes it with --write-manifest).')
        with open(MANIFEST_PATH, 'r', encoding='utf-8') as fh:
            want = json.load(fh)
        disc = cls(None, [], None)
        disc.dirpath = dirpath
        disc.paths = dir_files(dirpath)
        for w in want['files']:
            if not w.get('sha1'):
                continue     # CDDA.SND: a phantom of the audio track, no file to read
            name = w['name']
            if name not in disc.paths:
                raise DiscError(
                    f'{name}: not in {dirpath}\n'
                    f'  A directory stands in for the disc only when it holds every file of\n'
                    f'  it (the mounted disc, or a complete copy).')
            disc.entries[name] = (w['lba'], w['size'])
            disc.order.append(name)
        disc.track_sha1 = want['track1_sha1']
        disc.verify_manifest(MANIFEST_PATH)
        return disc

    def _read_root(self):
        pvd = self.track.sector(16)
        if pvd[0] != 1 or pvd[1:6] != b'CD001':
            raise DiscError(f'{self.track.path}: no ISO9660 primary volume '
                            f'descriptor at sector 16')
        root = pvd[156:156 + 34]
        root_lba = struct.unpack_from('>I', root, 6)[0]    # big-endian half
        root_size = struct.unpack_from('>I', root, 14)[0]
        d = self.track.read(root_lba, root_size)
        i = 0
        while i < len(d):
            ln = d[i]
            if ln == 0:
                i = (i // SECTOR_USER + 1) * SECTOR_USER
                continue
            e = d[i:i + ln]
            lba = struct.unpack_from('>I', e, 6)[0]
            size = struct.unpack_from('>I', e, 14)[0]
            flags = e[25]
            nl = e[32]
            name = e[33:33 + nl].decode('ascii', 'replace').split(';')[0]
            if not (flags & 2) and name not in ('', '\0', '\x01'):
                self.entries[name] = (lba, size)
                self.order.append(name)
            i += ln

    # --- files ------------------------------------------------------------

    def files(self):
        return [(n,) + self.entries[n] for n in self.order]

    def file(self, name):
        if self.track is None:
            key = name.upper()
            if key not in self.entries:
                raise DiscError(f'{name}: not in {self.dirpath} (have {", ".join(self.order)})')
            with open(self.paths[key], 'rb') as fh:
                return fh.read()
        if name not in self.entries:
            raise DiscError(f'{name}: not on the disc (have {", ".join(self.order)})')
        lba, size = self.entries[name]
        return self.track.read(lba, size)

    def program(self):
        return Program(self.file('A00.BIN'))

    # --- the IP header -------------------------------------------------------

    def ip_fields(self):
        if self.ip is None:
            raise DiscError('no IP header: a directory of files has no system area '
                            '(the bin/cue image has)')
        ip = self.ip
        f = lambda a, n: ip[a:a + n].decode('ascii', 'replace').rstrip()
        return {
            'hardware': f(0x00, 16), 'maker': f(0x10, 16),
            'product': f(0x20, 10), 'version': f(0x2A, 6),
            'release': f(0x30, 8), 'device': f(0x38, 8),
            'area': f(0x40, 10), 'peripherals': f(0x50, 16),
            'title': f(0x60, 112),
            'ip_size': struct.unpack_from('>I', ip, 0xE0)[0],
            'first_read_addr': struct.unpack_from('>I', ip, 0xF0)[0],
            'first_read_size': struct.unpack_from('>I', ip, 0xF4)[0],
        }

    # --- manifest --------------------------------------------------------------

    def manifest(self):
        if self.track is None:
            raise DiscError('the manifest is written from the bin/cue image, '
                            'not from a directory of files (it records the LBAs)')
        files = []
        for name, lba, size in self.files():
            if name == 'CDDA.SND':
                # A phantom entry mapping the audio track into the filesystem;
                # its extent lies past the end of the data track.
                files.append({'name': name, 'lba': lba, 'size': size,
                              'sha1': None, 'note': 'CD-DA track 2; not read'})
                continue
            files.append({'name': name, 'lba': lba, 'size': size,
                          'sha1': hashlib.sha1(self.file(name)).hexdigest()})
        return {'disc': KNOWN[self.track_sha1], 'track1_sha1': self.track_sha1,
                'load_base': f'0x{LOAD_BASE:08X}', 'files': files}

    def verify_manifest(self, path):
        with open(path, 'r', encoding='utf-8') as fh:
            want = json.load(fh)
        if want['track1_sha1'] != self.track_sha1:
            raise DiscError(f'{path}: manifest is for track SHA-1 '
                            f'{want["track1_sha1"]}, disc is {self.track_sha1}')
        for w in want['files']:
            name = w['name']
            if self.track is None and not w.get('sha1'):
                continue     # the CD-DA phantom: nothing to read from a mount
            if name not in self.entries:
                raise DiscError(f'{name}: in the manifest but not on the disc')
            lba, size = self.entries[name]
            if self.track is None:
                got = os.path.getsize(self.paths[name])
                if got != w['size']:
                    raise DiscError(f'{self.paths[name]}: {got} bytes, manifest '
                                    f'says {w["size"]}')
            elif (lba, size) != (w['lba'], w['size']):
                raise DiscError(f'{name}: at LBA {lba} size {size}, manifest '
                                f'says LBA {w["lba"]} size {w["size"]}')
            if w.get('sha1'):
                got = hashlib.sha1(self.file(name)).hexdigest()
                if got != w['sha1']:
                    where = self.paths[name] if self.track is None else name
                    raise DiscError(f'{where}: SHA-1 {got}, manifest says {w["sha1"]}')
        return True


# --- CLI ---------------------------------------------------------------------

def main(argv):
    import argparse
    ap = argparse.ArgumentParser(description=__doc__.split('\n')[0])
    ap.add_argument('--dir', help='directory holding the bin/cue, or the disc\'s files '
                    '(else SHANGHAI_SATURN_DIR, else ../saturn)')
    ap.add_argument('--list', action='store_true', help='list the root directory')
    ap.add_argument('--info', action='store_true', help='print the IP header fields')
    ap.add_argument('--extract', metavar='DIR', help='write files (all, or the NAMEs given) into DIR')
    ap.add_argument('--hash', action='store_true', help='print the manifest JSON')
    ap.add_argument('--write-manifest', action='store_true',
                    help=f'write {os.path.relpath(MANIFEST_PATH, REPO)}')
    ap.add_argument('names', nargs='*')
    a = ap.parse_args(argv)
    try:
        disc = Disc.open(a.dir, verify=not a.write_manifest)
    except DiscError as e:
        print(f'saturn_disc: {e}', file=sys.stderr)
        return 2
    if a.info:
        if disc.ip is None:
            print(f'{"source":16} directory of files: {disc.dirpath}')
            print(f'{"ip_header":16} (none: a directory has no system area)')
        else:
            print(f'{"source":16} image: {disc.cue}')
            for k, v in disc.ip_fields().items():
                print(f'{k:16} {v:#x}' if isinstance(v, int) else f'{k:16} {v}')
        print(f'{"track1_sha1":16} {disc.track_sha1}'
              + (' (from the manifest; every file matched)' if disc.ip is None else ''))
    if a.list:
        for name, lba, size in disc.files():
            print(f'{name:14} LBA {lba:6d}  {size:8d}')
        print(f'{len(disc.order)} files')
    if a.extract:
        os.makedirs(a.extract, exist_ok=True)
        if disc.ip is not None:
            with open(os.path.join(a.extract, 'IP.BIN'), 'wb') as fh:
                fh.write(disc.ip)
        for name, lba, size in disc.files():
            if a.names and name not in a.names:
                continue
            if name == 'CDDA.SND':
                continue
            with open(os.path.join(a.extract, name), 'wb') as fh:
                fh.write(disc.file(name))
            print(f'{name:14} {size:8d}')
    if a.hash or a.write_manifest:
        m = disc.manifest()
        text = json.dumps(m, indent=1)
        if a.write_manifest:
            with open(MANIFEST_PATH, 'w', encoding='utf-8', newline='\n') as fh:
                fh.write(text + '\n')
            print(f'wrote {MANIFEST_PATH} ({len(m["files"])} files)')
        else:
            print(text)
    if not (a.info or a.list or a.extract or a.hash or a.write_manifest):
        how = 'a directory of files' if disc.ip is None else 'the bin/cue image'
        print(f'ok: {KNOWN[disc.track_sha1]} ({len(disc.order)} files, from {how})')
    return 0


if __name__ == '__main__':
    sys.exit(main(sys.argv[1:]))
