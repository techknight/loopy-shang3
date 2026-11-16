#!/usr/bin/env python3
# Shanghai: Triple Threat for the Casio Loopy
# Copyright (C) 2026 Derek Quenneville
# SPDX-License-Identifier: GPL-2.0-or-later
"""shprof.py SAVE [--windows]: read a PROFILE=1 build's frame-time log.

Build with `scripts/build.sh PROFILE=1`, play on the console, dump the
cartridge's SRAM (the .sav) and run this on it. platform/lp_prof.c writes
the log after the game's record; it is found by its magic, "SHPF",
anywhere in the file, so a dump with a header of its own works, and a
dump whose 16-bit words are swapped is recognised and swapped back.

Prints, in milliseconds a frame:
  - per scene and per kind of frame (what it was doing): the frames, the
    mean cost and its phases, the worst frame, and the share of frames
    that needed two or three+ display fields (a frame over one field
    slows the game, which counts frames);
  - each scene's set-up, its first frame, apart from the rest;
  - the sixteen costliest frames, phase by phase;
  - with --windows, every 64-frame window in order.

Phases: L logic, K the board image recomposed, A palettes rebuilt, C the
clear, S a pan's copy, D draws, B the blit (DMA), W the vsync wait, F the
flip, P the profiler. A frame's cost is all but W; on the console W reads
low (bios_vsync() merges the clock's ticks). Logic frames ("steps") are
counted in the title, the map and the board only.
"""
import struct
import sys

MAGIC = b"SHPF"
SCENES = ["boot", "title", "select", "map", "classic", "greatwall",
          "beijing", "demo", "rank", "end", "config", "gallery"]
KINDS = ["idle", "move", "compose", "scroll", "fade", "message", "menu",
         "buildup", "over", "bonus", "clear", "flight"]
PHASES = ["L", "K", "A", "C", "S", "D", "B", "W", "F", "P"]
NP = len(PHASES)
WAIT = PHASES.index("W")
COUNTED = ["move", "compose", "msg", "menu", "fade", "flight", "clear", "skip"]
FLAGS = ["move", "compose", "message", "menu", "fade", "buildup", "over",
         "bonus", "clear", "flight", "scroll", "skip"]
FIELD_MS = 16.683
MODES = ["Classic", "Great Wall", "Beijing", "Qingdao"]


def find(data):
    at = data.find(MAGIC)
    if at >= 0:
        return data, at
    if len(data) % 2:
        data += b"\0"
    sw = bytearray(len(data))
    sw[0::2] = data[1::2]
    sw[1::2] = data[0::2]
    at = bytes(sw).find(MAGIC)
    if at >= 0:
        print("(the dump's 16-bit words were swapped; read swapped back)")
        return bytes(sw), at
    sys.exit("no SHPF log in this file: not a PROFILE=1 build's save?")


def mode_name(m):
    s = MODES[m & 3] + (" free" if m & 4 else " stage")
    return s + (" demo" if m & 8 else "")


def flag_names(f):
    return ",".join(n for i, n in enumerate(FLAGS) if f >> i & 1) or "-"


def main(argv):
    if not argv or argv[0].startswith("-"):
        sys.exit(__doc__.strip().split("\n\n")[0])
    data, at = find(open(argv[0], "rb").read())
    h = struct.unpack_from(">IHHHHHHHHHHHHHHHHIIII", data, at)
    (_, version, hdr_size, fine, nphase, nscene, nkind, bucket_off,
     bucket_size, worst_off, nworst, worst_size, load_off, load_size,
     ring_off, ring_cap, rec_size, windows, frames, uptime, sram) = h
    if version not in (1, 2):
        sys.exit("log version %d: this reader knows 1 and 2" % version)
    if (nphase, nscene, nkind) != (len(PHASES), len(SCENES), len(KINDS)):
        sys.exit("the log's tables differ from this reader's (%d phases, %d scenes, %d kinds)"
                 % (nphase, nscene, nkind))
    end = at + ring_off + ring_cap * rec_size
    if end > len(data):
        print("(the dump ends inside the log: %d of %d bytes)" % (len(data) - at, end - at))
    print("%d frames filed, %d windows, %.1f minutes up; SRAM %d KB; clock: %s"
          % (frames, windows, uptime / 60000.0, sram // 1024,
             "ITU1's counter (0.5 us)" if fine else "the 2 ms tick (aliased: an emulator build)"))

    # Buckets.
    print("\nPer scene and kind, ms a frame (cost = all but W):")
    print("%-10s %-8s %7s %6s  %s %6s  %5s %5s" % (
        "scene", "kind", "frames", "cost", " ".join("%5s" % p for p in PHASES),
        "worst", "2+fld", "3+fld"))
    for s in range(nscene):
        tot = None
        rows = []
        for k in range(nkind):
            off = at + bucket_off + (s * nkind + k) * bucket_size
            if off + bucket_size > len(data):
                continue
            b = struct.unpack_from(">I%dI3IHH" % NP, data, off)
            n = b[0]
            if not n:
                continue
            ph = b[1:1 + NP]
            fl = b[1 + NP:4 + NP]
            rows.append((k, n, ph, fl, b[4 + NP]))
        for k, n, ph, fl, mx in rows:
            cost = sum(v for i, v in enumerate(ph) if i != WAIT) / 100.0 / n
            print("%-10s %-8s %7d %6.2f  %s %6.1f  %4.0f%% %4.0f%%" % (
                SCENES[s], KINDS[k], n, cost,
                " ".join("%5.2f" % (v / 100.0 / n) for v in ph), mx / 10.0,
                100.0 * (fl[1] + fl[2]) / n, 100.0 * fl[2] / n))

    # Loads.
    print("\nScene set-up (each entry's first frame), ms:")
    for s in range(nscene):
        off = at + load_off + s * load_size
        if off + load_size > len(data):
            continue
        count, total, mx, _ = struct.unpack_from(">IIHH", data, off)
        if count:
            print("  %-10s %4d entries, mean %7.1f, worst %7.1f" % (
                SCENES[s], count, total / 10.0 / count, mx / 10.0))

    # Worst frames.
    worst = []
    for i in range(nworst):
        off = at + worst_off + i * worst_size
        if off + worst_size > len(data):
            continue
        w = struct.unpack_from(">%dHIHBBBBH" % NP, data, off)
        ph, (frame, flags, scene, kind, mode, stage, cost) = w[:NP], w[NP:]
        if cost:
            worst.append((cost, frame, scene, kind, mode, stage, ph, flags))
    worst.sort(key=lambda w: -w[0])
    print("\nThe costliest frames, ms (%s):" % " ".join(PHASES))
    for cost, frame, scene, kind, mode, stage, ph, flags in worst:
        print("  %6.1f  frame %7d  %-9s %-8s %-18s stage %2d  %s  [%s]" % (
            cost / 10.0, frame, SCENES[scene], KINDS[kind], mode_name(mode),
            stage + 1, " ".join("%5.1f" % (v / 10.0) for v in ph), flag_names(flags)))

    if "--windows" not in argv:
        print("\n(--windows lists every 64-frame window)")
        return
    n = min(windows, ring_cap)
    print("\nWindows, oldest first (ms a frame; fld = frames needing 2+ / 3+ fields of the frames):")
    for i in range(windows - n, windows):
        off = at + ring_off + (i % ring_cap) * rec_size
        if off + rec_size > len(data):
            break
        r = struct.unpack_from(">%dHHHBBBBBBBB8B" % NP + ("BB" if version >= 2 else ""), data, off)
        ph, mx, period = r[:NP], r[NP], r[NP + 1]
        scene, mode, stage, nfr, o1, o2, steps = r[NP + 2:NP + 9]
        cnt = r[NP + 10:NP + 18]
        cost = sum(v for j, v in enumerate(ph) if j != WAIT) / 10.0
        extra = " ".join("%s %d" % (COUNTED[j], c) for j, c in enumerate(cnt) if c)
        if version >= 2:
            # frames with the mouse present, and with anything held or moved
            extra += " | mouse %d input %d" % (r[NP + 9], r[NP + 18])
        print("%5d %-9s %-18s st %2d  %2d fr %3d steps  cost %5.1f worst %5.1f  period %5.1f  fld %2d/%2d  %s  %s" % (
            i, SCENES[scene], mode_name(mode), stage + 1, nfr, steps, cost, mx / 10.0,
            period / 10.0, o1, o2, " ".join("%4.1f" % (v / 10.0) for v in ph), extra))


if __name__ == "__main__":
    main(sys.argv[1:])
