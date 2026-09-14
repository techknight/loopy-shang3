#!/usr/bin/env python3
# Shanghai: Triple Threat for the Casio Loopy
# Copyright (C) 2026 Derek Quenneville
# SPDX-License-Identifier: GPL-2.0-or-later
"""Tracing recursive-descent disassembler for A00.BIN (SH-2, big-endian).

    python tools/dis_sh2.py [--bin FILE --base 0x06010000] [--report]
                            [--table ADDR:N[:sub]]... [--capstone-check]

Inputs (all relative to tools/ unless overridden):
    sh2_entries.txt   `HEXADDR [name]` entry points; `table HEXADDR N [sub]`
    sh2_data.txt      `HEXSTART HEXEND label` byte ranges fenced as data
    sh2_names.txt     `HEXADDR name` labels
Outputs:
    build/a00.lst           the listing (one line per instruction)
    build/a00_routines.txt  `sub_06XXXXXX callers insts bytes name` per routine,
                            then candidates, jump tables, warnings, coverage

How the trace works.  A work list of addresses is decoded sequentially.  A
delayed branch decodes its slot instruction as part of the same block (the
SH-2 executes the slot, then branches); both arms of bt/bf(/s) are followed;
bra/bsr targets are followed; jsr/jmp @Rn and bsrf/braf Rn are followed when
Rn holds a constant the block established (mov.l @(disp,pc), mov #imm, mova,
add/shll on a known value).  Constants are forgotten on any other write to
the register, at block starts and after a call.  Every PC-relative literal
is fenced as data so a bad trace cannot decode a pool; jump tables are
enumerated when their base is known and a preceding cmp bounded the index.

PC-relative instructions in a delay slot use the slot's own address (see
sh2_decode.py); each occurrence is listed under the warnings.
"""
import argparse
import bisect
import os
import re
import sys

HERE = os.path.dirname(os.path.abspath(__file__))
sys.path.insert(0, HERE)
from saturn_disc import Program, Disc, LOAD_BASE, REPO      # noqa: E402
from sh2_decode import decode, capstone_compare, _capstone, is_sh2a_only  # noqa: E402

VEC_LO, VEC_HI = 0x06000000, 0x06000400      # SH-2 vector table (VBR = 0x06000000)
BIOS_LO = 0x06000000                         # BIOS work/vectors below the program
SCU_VECTORS = {
    0x40: 'v-blank-in', 0x41: 'v-blank-out', 0x42: 'h-blank-in', 0x43: 'timer0',
    0x44: 'timer1', 0x45: 'DSP end', 0x46: 'sound request', 0x47: 'system manager',
    0x48: 'pad interrupt', 0x49: 'level-2 DMA end', 0x4A: 'level-1 DMA end',
    0x4B: 'level-0 DMA end', 0x4C: 'DMA illegal', 0x4D: 'sprite draw end',
}
# The SH-2 ABI keeps r8-r14 across calls; the tracer nevertheless forgets
# everything after a call (the specification asks for that, and the game's
# call-through-table sites establish their registers locally anyway).
CALLER_SAVED = tuple(range(16))
COVER_NONE, COVER_CODE, COVER_LIT, COVER_FENCE = 0, 1, 2, 3


def hw_note(v):
    """Name the Saturn hardware / memory region a 32-bit constant points at."""
    v &= 0xFFFFFFFF
    m = v & 0xDFFFFFFF                       # fold the cache-through mirror (bit 29)
    if v == 0:
        return None
    if m < 0x00080000:
        return 'BIOS ROM'
    if 0x00100000 <= m < 0x00100100:
        return 'SMPC'
    if 0x00180000 <= m < 0x00190000:
        return 'backup RAM'
    if 0x00200000 <= m < 0x00300000:
        return 'low work RAM'
    if 0x02000000 <= m < 0x04000000:
        return 'cart (A-bus CS0)'
    if 0x05800000 <= m < 0x05900000:
        return 'CD block'
    if 0x05A00000 <= m < 0x05B00000:
        return 'sound RAM'
    if 0x05B00000 <= m < 0x05C00000:
        return 'SCSP regs'
    if 0x05C00000 <= m < 0x05D00000:
        return 'VDP1 VRAM/framebuffer' if m < 0x05C80000 else 'VDP1 framebuffer'
    if 0x05D00000 <= m < 0x05E00000:
        return 'VDP1 regs'
    if 0x05E00000 <= m < 0x05F00000:
        return 'VDP2 VRAM'
    if 0x05F00000 <= m < 0x05F80000:
        return 'VDP2 CRAM'
    if 0x05F80000 <= m < 0x05FE0000:
        return 'VDP2 regs'
    if 0x05FE0000 <= m < 0x06000000:
        return 'SCU regs'
    if 0x06000000 <= m < 0x06010000:
        return 'BIOS vectors/work'
    if 0x06010000 <= m < 0x06100000:
        return 'work RAM'
    if 0xFFFFFE00 <= v <= 0xFFFFFFFF:
        return 'SH-2 on-chip regs'
    return None


def sanitise(name):
    name = re.sub(r'[^A-Za-z0-9_]+', '_', name.strip()).strip('_')
    if not name:
        return 'x'
    if name[0].isdigit():
        name = '_' + name
    return name


class Dis:
    def __init__(self, prog):
        self.prog = prog
        self.cover = bytearray(len(prog.data))
        self.insns = {}          # addr -> Insn
        self.lits = {}           # addr -> size
        self.lit_users = {}      # literal addr -> [insn addr]
        self.fences = []         # (start, end, label)
        self.routines = {}       # start -> name or None
        self.locs = set()
        self.names = {}          # addr -> name (explicit, from files or discovery)
        self.callers = {}        # target -> set(call site)
        self.resolved = {}       # call/jump site -> target address
        self.notes = {}          # addr -> [comment]
        self.snap = {}           # call/jump site -> regs after the delay slot
        self.worklist = []       # (addr, kind, name)
        self.seen_entries = set()
        self.followed = set()      # entries added as plausible table pointers
        self.warnings = []
        self.tables = {}         # base -> (n, kind) declared via --table
        self.jumptables = {}     # base -> dict(site, n, entries, kind)
        self.unbounded = {}      # base -> site
        self.vectors = []        # (site, vector index, handler)
        self.slot_pcrel = []
        self.string_args = {}    # call site -> [(reg, string)]
        self.eve = {'entry': None, 'printers': set(), 'tasks': [], 'kinds': {}}

    # --- setup ---------------------------------------------------------------

    def fence(self, start, end, label):
        p = self.prog
        start, end = max(start, p.base), min(end, p.end)
        if start >= end:
            return
        self.fences.append((start, end, label))
        for o in range(start - p.base, end - p.base):
            self.cover[o] = COVER_FENCE
        self.fences.sort()

    def add_entry(self, addr, kind='sub', name=None, why=''):
        """Queue addr for tracing.  kind: 'sub' (routine) or 'loc' (label)."""
        if not self.prog.contains(addr) or addr & 1:
            self.warn(f'entry {addr:08X} ({why}) is outside the program or odd')
            return False
        if self.cover[addr - self.prog.base] == COVER_FENCE:
            self.warn(f'entry {addr:08X} ({why}) lies in fenced data')
            return False
        if kind == 'sub':
            self.routines.setdefault(addr, None)
        else:
            self.locs.add(addr)
        if name and addr not in self.names:
            self.set_name(addr, name)
        if addr in self.seen_entries:
            return False
        self.seen_entries.add(addr)
        self.worklist.append(addr)
        return True

    def set_name(self, addr, name):
        used = set(self.names.values())
        base, n = name, 2
        while name in used and self.names.get(addr) != name:
            name = f'{base}_{n}'
            n += 1
        self.names[addr] = name

    def warn(self, msg):
        self.warnings.append(msg)

    def note(self, addr, text):
        self.notes.setdefault(addr, [])
        if text not in self.notes[addr]:
            self.notes[addr].append(text)

    def label(self, addr):
        if addr in self.names:
            return self.names[addr]
        if addr in self.routines:
            return f'sub_{addr:08X}'
        return f'loc_{addr:08X}'

    def string_at(self, addr, minlen=3, maxlen=48):
        p = self.prog
        if not p.contains(addr):
            return None
        o = addr - p.base
        end = p.data.find(b'\0', o, o + maxlen)
        if end < 0 or end - o < minlen:
            return None
        s = p.data[o:end]
        if all(0x20 <= c < 0x7F for c in s):
            return s.decode('ascii')
        return None

    # --- the trace -------------------------------------------------------------

    def run(self):
        while self.worklist:
            self.trace(self.worklist.pop())

    def mark_lit(self, insn):
        a, size = insn.litref, insn.litsize
        p = self.prog
        if not p.contains(a) or not p.contains(a + size - 1):
            self.warn(f'{insn.pc:08X}: literal at {a:08X} outside the program')
            return
        self.lit_users.setdefault(a, []).append(insn.pc)
        for o in range(a - p.base, a - p.base + size):
            if self.cover[o] == COVER_CODE:
                self.warn(f'{insn.pc:08X}: literal {a:08X} overlaps decoded code')
                return
        if self.cover[a - p.base] == COVER_FENCE:
            return                                  # reading a fenced table: fine
        for o in range(a - p.base, a - p.base + size):
            self.cover[o] = COVER_LIT
        if self.lits.get(a, 0) < size:
            self.lits[a] = size

    def step(self, insn, regs, loaded):
        """Apply insn to the constant tracker (regs: reg -> value; loaded:
        reg -> address it was loaded from, for BIOS-call recognition)."""
        p = self.prog
        mn, n = insn.mnemonic, insn.reg_dst
        if insn.litref is not None:
            self.mark_lit(insn)
            if p.contains(insn.litref) and p.contains(insn.litref + insn.litsize - 1):
                if mn == 'mova':
                    v = insn.litref
                elif mn == 'mov.w':
                    v = p.s16(insn.litref) & 0xFFFFFFFF
                else:
                    v = p.u32(insn.litref)
                regs[n] = v
            else:
                regs.pop(n, None)
            loaded.pop(n, None)
            return
        w = insn.word
        if mn == 'mov' and insn.imm is not None:
            regs[n] = insn.imm & 0xFFFFFFFF
        elif mn == 'mov' and (w & 0xF00F) == 0x6003:            # mov Rm,Rn
            if insn.reg_src in regs:
                regs[n] = regs[insn.reg_src]
            else:
                regs.pop(n, None)
        elif mn == 'add' and insn.imm is not None:
            if n in regs:
                regs[n] = (regs[n] + insn.imm) & 0xFFFFFFFF
        elif mn == 'add':
            if n in regs and insn.reg_src in regs:
                regs[n] = (regs[n] + regs[insn.reg_src]) & 0xFFFFFFFF
            else:
                regs.pop(n, None)
        elif mn in ('shll', 'shll2', 'shll8', 'shll16'):
            if n in regs:
                sh = {'shll': 1, 'shll2': 2, 'shll8': 8, 'shll16': 16}[mn]
                regs[n] = (regs[n] << sh) & 0xFFFFFFFF
        elif mn == 'mov.l' and (w & 0xF00F) == 0x2002:           # mov.l Rm,@Rn
            self.check_vector_store(insn, regs.get((w >> 8) & 0xF), regs.get((w >> 4) & 0xF))
        elif mn == 'mov.l' and (w >> 12) == 0x1:                  # mov.l Rm,@(disp,Rn)
            base = regs.get((w >> 8) & 0xF)
            if base is not None:
                base = (base + (w & 0xF) * 4) & 0xFFFFFFFF
            self.check_vector_store(insn, base, regs.get((w >> 4) & 0xF))
        elif mn == 'mov.l' and (w & 0xF00F) == 0x6002:           # mov.l @Rm,Rn
            src = regs.get(insn.reg_src)
            for r in insn.regs_written:
                regs.pop(r, None)
                loaded.pop(r, None)
            if src is not None:
                loaded[n] = src
            return
        else:
            for r in insn.regs_written:
                regs.pop(r, None)
        for r in insn.regs_written:
            loaded.pop(r, None)

    def check_vector_store(self, insn, addr, value):
        """(b) a code address stored into the master vector table."""
        if addr is None or value is None:
            return
        if VEC_LO <= addr < VEC_HI and self.prog.contains(value) and not value & 1:
            vec = (addr - VEC_LO) // 4
            desc = SCU_VECTORS.get(vec, '')
            self.vectors.append((insn.pc, vec, value))
            self.note(insn.pc, f'installs vector 0x{vec:02X} {desc} -> {value:08X}'.replace('  ', ' '))
            self.add_entry(value, 'sub', f'vec_{vec:02X}', 'vector store')

    def trace(self, start):
        p = self.prog
        regs, loaded = {}, {}
        hist = []                        # (insn, regs before it) for this block
        pc = start
        while True:
            if not p.contains(pc) or pc & 1:
                self.warn(f'trace ran outside the program at {pc:08X} (from {start:08X})')
                return
            c = self.cover[pc - p.base]
            if c == COVER_FENCE:
                self.warn(f'trace from {start:08X} ran into fenced data at {pc:08X}')
                return
            if c == COVER_LIT:
                self.warn(f'trace from {start:08X} ran into a literal pool at {pc:08X}')
                return
            if pc in self.insns:
                return                                   # joined an earlier trace
            insn = decode(p.u16(pc), pc)
            if insn.cls == 'illegal':
                self.warn(f'illegal opcode {insn.word:04X} at {pc:08X} (block from {start:08X})')
                return
            self.record(insn)
            hist.append((insn, dict(regs)))
            self.step(insn, regs, loaded)
            regs_at_branch = dict(regs)
            slot = None
            if insn.delay:
                slot = self.decode_slot(insn, start)
                if slot is None:
                    return
                hist.append((slot, dict(regs)))
                self.step(slot, regs, loaded)
            cls = insn.cls
            if cls == 'branch':                          # bra
                self.add_entry(insn.target, 'loc', why=f'bra at {pc:08X}')
                return
            if cls == 'cbranch':
                self.add_entry(insn.target, 'loc', why=f'{insn.mnemonic} at {pc:08X}')
                pc += 4 if insn.delay else 2
                continue
            if cls == 'call':
                self.snap[pc] = dict(regs)               # arguments as the callee sees them
                self.record_string_args(pc, regs)
                tgt = self.call_target(insn, regs_at_branch, loaded, hist)
                if tgt is not None:
                    self.resolved[pc] = tgt
                    self.callers.setdefault(tgt, set()).add(pc)
                    self.add_entry(tgt, 'sub', why=f'{insn.mnemonic} at {pc:08X}')
                regs.clear()
                loaded.clear()
                pc += 4
                continue
            if cls == 'jump':
                tgt = self.call_target(insn, regs_at_branch, loaded, hist)
                if tgt is not None:
                    self.resolved[pc] = tgt
                    self.add_entry(tgt, 'loc', why=f'{insn.mnemonic} at {pc:08X}')
                return
            if cls in ('ret', 'rte'):
                return
            pc += 2                                      # plain, trap

    def decode_slot(self, insn, start):
        p = self.prog
        spc = insn.pc + 2
        if not p.contains(spc) or self.cover[spc - p.base] in (COVER_FENCE, COVER_LIT):
            self.warn(f'delay slot of {insn.pc:08X} is not code')
            return None
        if spc in self.insns:
            return self.insns[spc]
        slot = decode(p.u16(spc), spc)
        if slot.cls == 'illegal':
            self.warn(f'illegal opcode {slot.word:04X} in delay slot at {spc:08X}')
            return None
        if slot.delay or slot.cls in ('branch', 'cbranch', 'call', 'jump', 'trap'):
            self.warn(f'branch in delay slot at {spc:08X} (slot-illegal on SH-2)')
        if slot.is_pc_rel:
            self.slot_pcrel.append(spc)
            self.note(spc, 'pc-relative in delay slot: resolved from its own address')
        self.record(slot)
        return slot

    def record(self, insn):
        self.insns[insn.pc] = insn
        o = insn.pc - self.prog.base
        self.cover[o] = self.cover[o + 1] = COVER_CODE

    def record_string_args(self, site, regs):
        args = []
        for r in (4, 5, 6, 7):
            if r in regs:
                s = self.string_at(regs[r])
                if s:
                    args.append((r, s))
        if args:
            self.string_args[site] = args
            self.note(site, ', '.join(f'r{r}="{s}"' for r, s in args))

    def call_target(self, insn, regs, loaded, hist):
        """Resolve jsr/jmp @Rn, bsrf/braf Rn.  regs: constants at the branch
        (before its delay slot ran).  Returns an address or None."""
        p = self.prog
        if insn.target is not None:                              # bsr
            return insn.target
        r = insn.reg_src
        if insn.mnemonic in ('bsrf', 'braf'):
            if r in regs:
                return (insn.pc + 4 + regs[r]) & 0xFFFFFFFF
        elif r in regs:
            v = regs[r]
            if p.contains(v):
                return v
            self.note(insn.pc, f'-> {v:08X} {hw_note(v) or ""}'.rstrip())
            return None
        if r in loaded and BIOS_LO <= loaded[r] < p.base:
            self.bios_call(insn, loaded[r], hist)
            return None
        self.jump_table(insn, r, hist)
        return None

    def bios_call(self, insn, vec, hist):
        """jsr through a BIOS function pointer.  The system-interrupt setters
        take (vector, handler) in r4/r5: treat a code pointer there as (b)."""
        self.note(insn.pc, f'BIOS call via *(0x{vec:08X})')
        regs = self.snap.get(insn.pc) or (hist[-1][1] if hist else {})
        r4, r5 = regs.get(4), regs.get(5)
        if r4 is not None and r4 < 0x100 and r5 is not None and self.prog.contains(r5) and not r5 & 1:
            self.vectors.append((insn.pc, r4, r5))
            self.note(insn.pc, f'installs vector 0x{r4:02X} {SCU_VECTORS.get(r4, "")} -> {r5:08X}')
            self.add_entry(r5, 'sub', f'vec_{r4:02X}', 'BIOS vector call')

    def jump_table(self, insn, r, hist):
        """jmp/jsr @rM where rM came from mov.l/mov.w @(r0,rN),rM."""
        p = self.prog
        load = None
        for i in range(len(hist) - 1, -1, -1):
            h, hregs = hist[i]
            if h.pc == insn.pc:
                continue
            if r in h.regs_written:
                w = h.word
                if h.mnemonic in ('mov.l', 'mov.w') and (w & 0xF000) == 0 and (w & 0xF) in (0xD, 0xE):
                    load = (i, h, hregs)
                break
        if load is None:
            return
        i, h, hregs = load
        rn = (h.word >> 4) & 0xF
        base = None
        for cand in (0, rn):
            v = hregs.get(cand)
            if v is not None and p.contains(v):
                base = v
        if base is None:
            return
        width = 2 if h.mnemonic == 'mov.w' else 4
        n = None
        for j in range(i - 1, max(-1, i - 40), -1):
            c, cregs = hist[j]
            if c.mnemonic in ('cmp/hi', 'cmp/hs', 'cmp/gt', 'cmp/ge'):
                m, nn = (c.word >> 4) & 0xF, (c.word >> 8) & 0xF
                k = cregs.get(m) if m in cregs else cregs.get(nn)
                if k is not None and k < 4096:
                    n = k + 1 if c.mnemonic in ('cmp/hi', 'cmp/gt') else k
                    break
        if n is None and base in self.tables:
            n = self.tables[base][0]
        if n is None:
            self.unbounded[base] = insn.pc
            self.note(insn.pc, f'unbounded jump table at {base:08X} (declare with --table)')
            return
        kind = 'sub' if insn.cls == 'call' else 'loc'
        entries = self.enumerate_table(base, n, width, insn, kind)
        self.jumptables[base] = {'site': insn.pc, 'n': n, 'entries': entries, 'kind': kind}
        self.note(insn.pc, f'jump table at {base:08X}, {n} entries')

    def enumerate_table(self, base, n, width, insn, kind):
        p = self.prog
        out = []
        for k in range(n):
            a = base + k * width
            if not p.contains(a + width - 1):
                break
            if width == 4:
                v = p.u32(a)
                if insn.mnemonic == 'braf':
                    v = (insn.pc + 4 + v) & 0xFFFFFFFF
            else:
                v = (insn.pc + 4 + p.s16(a)) & 0xFFFFFFFF
            if not p.contains(v) or v & 1 or self.cover[v - p.base] == COVER_FENCE:
                self.warn(f'jump table {base:08X} entry {k} = {v:08X} is not code; stopped')
                break
            out.append(v)
            for o in range(a - p.base, a - p.base + width):
                if self.cover[o] == COVER_NONE:
                    self.cover[o] = COVER_LIT
            self.lits.setdefault(a, width)
            self.note(a, f'table[{k}] -> {v:08X}')
            self.add_entry(v, kind, why=f'jump table {base:08X}')
        return out

    # --- discovery ---------------------------------------------------------------

    def routine_of(self, addr):
        starts = sorted(self.routines)
        i = bisect.bisect_right(starts, addr) - 1
        return starts[i] if i >= 0 else None

    def discover_eve(self):
        """(c) task registrations.  A registration call passes the task
        function in an argument register; the same caller then reports the
        failure with "<Kind>Over! " and the task name through the debug
        printers.  Returns the number of new entries."""
        p = self.prog
        starts = sorted(self.routines)
        sites = sorted(self.snap)
        str_sites = sorted(self.string_args)
        hits = {}                     # registration routine -> [(site, fn, name)]
        kinds = {}
        for site in sites:
            tgt = self.resolved.get(site)
            if tgt is None:
                continue
            regs = self.snap[site]
            fns = [v for r, v in sorted(regs.items()) if r in (4, 5, 6, 7)
                   and p.contains(v) and not v & 1
                   and self.cover[v - p.base] in (COVER_NONE, COVER_CODE)
                   and self.string_at(v) is None]
            if not fns:
                continue
            i = bisect.bisect_right(starts, site) - 1
            rend = starts[i + 1] if i + 1 < len(starts) else p.end
            j = bisect.bisect_right(str_sites, site)
            strs = []
            while j < len(str_sites) and str_sites[j] < rend and len(strs) < 2:
                for r, s in self.string_args[str_sites[j]]:
                    strs.append((s, self.resolved.get(str_sites[j])))
                j += 1
            if not strs or 'Over!' not in strs[0][0]:
                continue
            kind = sanitise(strs[0][0].split('Over!')[0])
            name = strs[1][0] if len(strs) > 1 and 'Over!' not in strs[1][0] else None
            self.eve['printers'].update(t for _, t in strs if t)
            hits.setdefault(tgt, []).append((site, fns[-1], name))
            kinds.setdefault(tgt, kind)
        if not hits:
            return 0
        new = 0
        best = max(hits, key=lambda t: len(hits[t]))
        self.eve['entry'] = best
        for tgt, lst in hits.items():
            kind = kinds[tgt]
            self.eve['kinds'][tgt] = (kind, len(lst))
            if tgt not in self.names:
                self.set_name(tgt, kind)
            for site, fn, name in lst:
                label = sanitise(name) if name else f'task_{fn:08X}'
                if fn not in self.seen_entries:
                    new += 1
                    self.eve['tasks'].append((site, fn, name or ''))
                self.add_entry(fn, 'sub', label, f'{kind} at {site:08X}')
                self.note(site, f'{kind}: task "{name or "?"}" = {fn:08X}')
        return new

    def pointer_candidates(self):
        """(a) longwords pointing at unreached, unfenced program bytes."""
        p = self.prog
        found = {}
        for o in range(0, len(p.data) - 3, 4):
            v = p.u32(p.base + o)
            if p.contains(v) and not v & 1 and self.cover[v - p.base] == COVER_NONE:
                found.setdefault(v, []).append(p.base + o)
        return found

    def fixpoint(self):
        self.run()
        while True:
            n = self.discover_eve()
            self.run()
            if not n and not self.worklist:
                break

    def plausible_code(self, addr, need=8):
        """Does a straight decode from addr look like code: `need` legal
        instructions in a row, none of them a literal already claimed."""
        p = self.prog
        a = addr
        for _ in range(need):
            if not p.contains(a + 1):
                return False
            c = self.cover[a - p.base]
            if c in (COVER_LIT, COVER_FENCE):
                return False
            insn = decode(p.u16(a), a)
            if insn.cls == 'illegal':
                return False
            if insn.cls in ('ret', 'rte'):
                return True
            a += 2
        return True

    def follow_candidates(self, code_ranges):
        """Trace the pointer candidates that lie in a code range and decode
        plausibly, to a fixpoint. The game reaches most of its routines
        through tables of function pointers (scene tables, task tables,
        the sprite definers' callbacks), which a pure control-flow trace
        never sees; this is what lifts coverage from a quarter of the code
        to nearly all of it. Each such entry is marked `why=table pointer`
        and listed in the report, so a wrong one can be fenced."""
        rounds = 0
        while True:
            added = 0
            for v in sorted(self.pointer_candidates()):
                if not any(lo <= v < hi for lo, hi in code_ranges):
                    continue
                if self.plausible_code(v) and self.add_entry(v, 'sub', why='table pointer'):
                    self.followed.add(v)
                    added += 1
            if not added:
                break
            rounds += 1
            self.fixpoint()
        return rounds

    # --- reports --------------------------------------------------------------------

    def routine_stats(self):
        """-> [(start, callers, insts, bytes)] in address order."""
        p = self.prog
        starts = sorted(self.routines)
        out = []
        for i, s in enumerate(starts):
            nxt = starts[i + 1] if i + 1 < len(starts) else p.end
            end = s
            insts = 0
            a = s
            while a < nxt:
                c = self.cover[a - p.base]
                if c == COVER_CODE:
                    insts += 1
                    end = a + 2
                    a += 2
                elif c == COVER_LIT:
                    end = a + 1
                    a += 1
                else:
                    break
            out.append((s, len(self.callers.get(s, ())), insts, end - s))
        return out

    def code_regions(self):
        """The program minus the fences -> [(start, end)]."""
        p = self.prog
        regions, a = [], p.base
        for s, e, _ in self.fences:
            if s > a:
                regions.append((a, s))
            a = max(a, e)
        if a < p.end:
            regions.append((a, p.end))
        return regions

    def coverage(self):
        p = self.prog
        rows = []
        for s, e in self.code_regions():
            seg = self.cover[s - p.base:e - p.base]
            rows.append((s, e, seg.count(COVER_CODE), seg.count(COVER_LIT)))
        return rows

    def literal_comment(self, insn):
        p = self.prog
        a = insn.litref
        if not p.contains(a):
            return ''
        if insn.mnemonic == 'mova':
            return f'; -> {self.describe(a)}'
        if insn.litsize == 2:
            v = p.s16(a)
            return f'; ={v} (0x{v & 0xFFFF:04X})'
        v = p.u32(a)
        return f'; =0x{v:08X} {self.describe_value(v)}'.rstrip()

    def describe_value(self, v):
        p = self.prog
        if p.contains(v):
            s = self.string_at(v)
            if s:
                return f'"{s}"'
            if v in self.routines or v in self.locs:
                return f'-> {self.label(v)}'
            c = self.cover[v - p.base]
            if c == COVER_FENCE:
                return f'-> data ({self.fence_label(v)})'
            if c == COVER_CODE:
                return f'-> inside {self.label(self.routine_of(v) or v)}'
            return '-> unreached program bytes'
        return hw_note(v) or ''

    def describe(self, a):
        if a in self.routines or a in self.locs:
            return self.label(a)
        return f'0x{a:08X} {self.describe_value(a)}'.rstrip()

    def fence_label(self, a):
        for s, e, label in self.fences:
            if s <= a < e:
                return label
        return ''

    def operand_text(self, insn):
        if insn.target is not None and insn.cls in ('branch', 'cbranch', 'call'):
            return self.label(insn.target)
        return insn.operands

    def write_listing(self, path):
        p = self.prog
        fence_at = {s: (e, label) for s, e, label in self.fences}
        lines = [f'; A00.BIN listing: {len(self.insns)} instructions, '
                 f'{len(self.routines)} routines; generated by tools/dis_sh2.py']
        a = p.base
        while a < p.end:
            if a in fence_at:
                e, label = fence_at[a]
                lines.append('')
                lines.append(f'{a:08X}  ; data fence: {label} [{a:08X}, {e:08X}) {e - a} bytes')
                a = e
                continue
            if a in self.routines:
                n = len(self.callers.get(a, ()))
                lines.append('')
                lines.append(f'{self.label(a)}:' + (f'    ; sub_{a:08X}' if a in self.names else '')
                             + f'    ; {n} caller{"s" if n != 1 else ""}')
            elif a in self.locs:
                lines.append(f'{self.label(a)}:')
            if a in self.insns:
                insn = self.insns[a]
                com = []
                if insn.litref is not None:
                    com.append(self.literal_comment(insn))
                if a in self.resolved and insn.cls in ('call', 'jump') and insn.target is None:
                    com.append(f'; -> {self.label(self.resolved[a])}')
                for t in self.notes.get(a, ()):
                    com.append(f'; {t}')
                text = f'{a:08X}  {insn.word:04X}  {insn.mnemonic:8} {self.operand_text(insn)}'
                lines.append(f'{text:48}{"  ".join(com)}'.rstrip())
                a += 2
                continue
            if a in self.lits:
                size = self.lits[a]
                if size == 4 and p.contains(a + 3):
                    v = p.u32(a)
                    d = self.describe_value(v)
                    text = f'{a:08X}  .long 0x{v:08X}'
                else:
                    size = 2
                    v = p.u16(a)
                    d = ''
                    text = f'{a:08X}  .word 0x{v:04X}'
                com = [f'; {d}'] if d else []
                for t in self.notes.get(a, ()):
                    com.append(f'; {t}')
                lines.append(f'{text:48}{"  ".join(com)}'.rstrip())
                a += size
                continue
            b = a
            while b < p.end and self.cover[b - p.base] == COVER_NONE and b not in self.routines and b not in self.locs:
                b += 1
            if b == a:                                    # covered but unlisted (mid-literal)
                b = a + 1
            lines.append(f'{a:08X}  ; {b - a} bytes not reached')
            a = b
        with open(path, 'w', encoding='utf-8', newline='\n') as fh:
            fh.write('\n'.join(lines) + '\n')

    def write_routines(self, path):
        p = self.prog
        stats = self.routine_stats()
        cands = self.pointer_candidates()
        cov = self.coverage()
        out = [f'; A00.BIN routines: {len(stats)} routines, {len(self.insns)} instructions',
               '; sub_ADDR callers insts bytes name [; hint]']
        for s, ncall, insts, nbytes in stats:
            name = self.names.get(s, '-')
            hint = ''
            if s not in self.names:
                strs = [x for site in sorted(self.string_args) if self.routine_of(site) == s
                        for _, x in self.string_args[site] if 'Over!' not in x]
                if strs:
                    hint = f'  ; prints "{strs[0]}"'
            out.append(f'sub_{s:08X} {ncall} {insts} {nbytes} {name}{hint}')
        out.append('')
        out.append('; data fences (start end label)')
        for s, e, label in self.fences:
            out.append(f'; data {s:08X} {e:08X} {label}')
        out.append('')
        nrefs = sum(len(v) for v in cands.values())
        out.append(f'; unreached candidates: {len(cands)} distinct targets, {nrefs} references '
                   f'(longwords pointing at unreached, unfenced program bytes; not traced)')
        for v in sorted(cands, key=lambda k: (-len(cands[k]), k)):
            refs = cands[v]
            out.append(f'{v:08X} refs={len(refs)} from ' + ' '.join(f'{r:08X}' for r in refs[:6])
                       + (' ...' if len(refs) > 6 else ''))
        out.append('')
        out.append(f'; jump tables: {len(self.jumptables)} enumerated')
        for base, jt in sorted(self.jumptables.items()):
            out.append(f'{base:08X} site={jt["site"]:08X} entries={jt["n"]} kind={jt["kind"]}')
        out.append(f'; unbounded jump tables: {len(self.unbounded)} (declare with --table ADDR:N)')
        for base, site in sorted(self.unbounded.items()):
            out.append(f'{base:08X} site={site:08X}')
        out.append('')
        out.append(f'; vector installs: {len(self.vectors)}')
        for site, vec, h in self.vectors:
            out.append(f'{site:08X} vector 0x{vec:02X} {SCU_VECTORS.get(vec, "")} -> {self.label(h)}')
        out.append('')
        e = self.eve
        out.append(f'; eve: registration routine {e["entry"]:08X}' if e['entry'] else '; eve: none found')
        for tgt, (kind, n) in sorted(e['kinds'].items()):
            out.append(f'; eve kind {kind} = {tgt:08X}, {n} registrations')
        out.append(f'; eve printers: ' + ' '.join(f'{t:08X}' for t in sorted(e['printers'])))
        out.append(f'; eve tasks: {len(e["tasks"])}')
        for site, fn, name in sorted(e['tasks'], key=lambda t: t[1]):
            out.append(f'{fn:08X} "{name}" registered at {site:08X}')
        out.append('')
        out.append(f'; warnings: {len(self.warnings)}')
        for w in self.warnings:
            out.append(f'; {w}')
        out.append('')
        out.append('; coverage (code regions = program minus the fences)')
        tot = totc = totl = 0
        for s, en, c, l in cov:
            out.append(f'; region {s:08X}-{en:08X}: {c} code + {l} literal of {en - s} bytes '
                       f'= {100.0 * (c + l) / (en - s):.1f}%')
            tot += en - s
            totc += c
            totl += l
        out.append(f'; total: {totc} code + {totl} literal of {tot} bytes = '
                   f'{100.0 * (totc + totl) / tot:.1f}% ({len(self.insns)} instructions)')
        first_fence = self.fences[0][0] if self.fences else p.end
        seg = self.cover[0:first_fence - p.base]
        out.append(f'; spec region [{p.base:08X}, first fence {first_fence:08X}): '
                   f'{100.0 * (seg.count(COVER_CODE) + seg.count(COVER_LIT)) / len(seg):.1f}%')
        with open(path, 'w', encoding='utf-8', newline='\n') as fh:
            fh.write('\n'.join(out) + '\n')
        return out

    def capstone_check(self):
        md = _capstone()
        if md is None:
            print('capstone not installed; skipping')
            return 0
        bad = 0
        for a in sorted(self.insns):
            ok, ours, theirs, note = capstone_compare(md, self.insns[a].word, a)
            if not ok:
                bad += 1
                if bad <= 30:
                    print(f'  {a:08X} ours={ours!r} capstone={theirs!r} ({note})')
        print(f'capstone check over {len(self.insns)} decoded instructions: {bad} mismatches')
        return bad


# --- input files -------------------------------------------------------------------

def read_lines(path):
    if not os.path.isfile(path):
        return []
    out = []
    with open(path, encoding='utf-8') as fh:
        for line in fh:
            line = line.split('#', 1)[0].strip()
            if line:
                out.append(line.split())
    return out


def load_program(a):
    if a.bin:
        with open(a.bin, 'rb') as fh:
            return Program(fh.read(), int(a.base, 16))
    cached = os.path.join(REPO, 'build', 'disc', 'A00.BIN')
    if os.path.isfile(cached):
        with open(cached, 'rb') as fh:
            return Program(fh.read(), LOAD_BASE)
    return Disc.open().program()


def main(argv):
    ap = argparse.ArgumentParser(description=__doc__.split('\n')[0])
    ap.add_argument('--bin', help='A00.BIN (default build/disc/A00.BIN, else the disc)')
    ap.add_argument('--base', default='0x06010000')
    ap.add_argument('--entries', default=os.path.join(HERE, 'sh2_entries.txt'))
    ap.add_argument('--data', default=os.path.join(HERE, 'sh2_data.txt'))
    ap.add_argument('--names', default=os.path.join(HERE, 'sh2_names.txt'))
    ap.add_argument('--table', action='append', default=[], metavar='ADDR:N[:sub]',
                    help='declare a jump table of N longwords at ADDR')
    ap.add_argument('--lst', default=os.path.join(REPO, 'build', 'a00.lst'))
    ap.add_argument('--routines', default=os.path.join(REPO, 'build', 'a00_routines.txt'))
    ap.add_argument('--follow', action='append', default=[], metavar='LO:HI',
                    help='also trace plausible pointer candidates inside this code range')
    ap.add_argument('--report', action='store_true', help='print the summary')
    ap.add_argument('--capstone-check', action='store_true')
    a = ap.parse_args(argv)

    prog = load_program(a)
    d = Dis(prog)
    for f in read_lines(a.data):
        if len(f) >= 2:
            d.fence(int(f[0], 16), int(f[1], 16), ' '.join(f[2:]) or 'data')
    for f in read_lines(a.names):
        if len(f) >= 2:
            d.set_name(int(f[0], 16), f[1])
    tables = list(a.table)
    entries = []
    for f in read_lines(a.entries):
        if f[0].lower() == 'table' and len(f) >= 3:
            tables.append(':'.join(f[1:]))
        else:
            entries.append((int(f[0], 16), f[1] if len(f) > 1 else None))
    for t in tables:
        parts = t.split(':')
        base, n = int(parts[0], 16), int(parts[1], 0)
        kind = 'sub' if len(parts) > 2 and parts[2] == 'sub' else 'loc'
        d.tables[base] = (n, kind)
    for addr, name in entries:
        d.add_entry(addr, 'sub', name, 'entries file')
    for base, (n, kind) in d.tables.items():
        for k in range(n):
            if prog.contains(base + k * 4 + 3):
                v = prog.u32(base + k * 4)
                d.add_entry(v, kind, why=f'--table {base:08X}')
    d.fixpoint()
    ranges = []
    for r in a.follow:
        lo, hi = r.split(':')
        ranges.append((int(lo, 16), int(hi, 16)))
    if ranges:
        d.follow_candidates(ranges)

    os.makedirs(os.path.dirname(a.lst), exist_ok=True)
    d.write_listing(a.lst)
    rep = d.write_routines(a.routines)
    if a.report:
        stats = d.routine_stats()
        print(f'instructions decoded: {len(d.insns)}')
        print(f'routines: {len(stats)}; labels: {len(d.locs)}; literals: {len(d.lits)}')
        for line in rep:
            if line.startswith('; region') or line.startswith('; total') or line.startswith('; spec region'):
                print(line[2:])
        e = d.eve
        print(f'eve: entry routine {e["entry"]:08X}, {len(e["tasks"])} task entries; '
              f'kinds {", ".join(f"{k}={t:08X}({n})" for t, (k, n) in sorted(e["kinds"].items()))}; '
              f'printers {" ".join(f"{t:08X}" for t in sorted(e["printers"]))}'
              if e['entry'] else 'eve: no registrations found')
        cands = d.pointer_candidates()
        print(f'pointer candidates: {len(cands)} targets, {sum(len(v) for v in cands.values())} refs')
        print(f'jump tables: {len(d.jumptables)} enumerated, {len(d.unbounded)} unbounded')
        print(f'vector installs: {len(d.vectors)}; delay-slot pc-relative: {len(d.slot_pcrel)}; '
              f'warnings: {len(d.warnings)}')
        big = sorted(stats, key=lambda s: -s[3])[:15]
        print('largest routines:')
        for s, ncall, insts, nbytes in big:
            print(f'  {d.label(s):24} {nbytes:6d} bytes {insts:5d} insts {ncall:3d} callers')
        print(f'wrote {a.lst} and {a.routines}')
    if a.capstone_check:
        return 1 if d.capstone_check() else 0
    return 0


if __name__ == '__main__':
    sys.exit(main(sys.argv[1:]))
