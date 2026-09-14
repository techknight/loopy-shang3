#!/usr/bin/env python3
# Shanghai: Triple Threat for the Casio Loopy
# Copyright (C) 2026 Derek Quenneville
# SPDX-License-Identifier: GPL-2.0-or-later
"""Disassemble the 68000 sound driver of BGM.SND.

The driver (BGM.SND block 0, Sega standard sound driver v1.29) is loaded
at sound RAM 0, so blob offsets are the 68000 addresses.  Capstone
(CS_ARCH_M68K, CS_MODE_M68K_000) decodes; a recursive tracer walks from
the reset/interrupt vectors and every branch, call and jump, and expands
the driver's dispatch idiom `jmp table(pc,dN.w)` followed by a table of
`jmp xxx(pc)` / `bra.w` stubs.  Code nobody reached is shown as bytes.

    python3 tools/dis_m68k.py                 # -> build/m68k.lst (gitignored)
    python3 tools/dis_m68k.py -o out.lst --entry 0x1000 --entry 0x2A52
    python3 tools/dis_m68k.py --a00           # the v1.27 copy inside A00.BIN (code only; add --entry for its IRQ handler)
    python3 tools/dis_m68k.py --xref 0x1E76   # who calls/jumps to an address

Only the listing (derived from the game's code) is written, into build/.
"""
import argparse
import os
import struct
import sys

HERE = os.path.dirname(os.path.abspath(__file__))
sys.path.insert(0, HERE)
import capstone as cs  # noqa: E402

A00_DRIVER_OFF = 0x458B8       # the v1.27 driver inside A00.BIN

# Names for the v1.29 driver (BGM.SND block 0).
NAMES_129 = {
    # core
    0x1000: 'reset',
    0x106A: 'main_loop',
    0x1134: 'voice_service',        # 8 of the 32 voice records per pass: bend/envelopes -> pitch
    0x111C: 'efx_poll',
    0x11A6: 'host_ring_poll',       # sound RAM 0x700: 8 x 16-byte command slots
    0x1696: 'host_cmd_dispatch',    # byte 0: 0x00-0x10 -> host_cmd_table, 0x80-0x8F -> host_cmd80_table
    0x1716: 'host_cmd_table',
    0x16B2: 'host_cmd80_table',
    0x1710: 'cmd_nop',
    0x139C: 'irq_timer_b',          # ~500 Hz: the sequencer tick (seq_tick)
    0x14D0: 'cmd08_chg_map',
    0x1756: 'cmd01_start_seq',
    0x1776: 'cmd02_stop_seq',
    0x1786: 'cmd03_pause_seq',
    0x1792: 'cmd04_cont_seq',
    0x179E: 'cmd05_seq_vol',
    0x17AE: 'cmd06_stop_all_seq',
    0x17BA: 'cmd07_seq_tempo',
    0x17CA: 'cmd09_midi_inject',
    0x1806: 'cmd0C_clear_log',
    0x1818: 'cmd0D_scsp_reinit',
    0x184E: 'cmd0E_seq_pan',
    0x18CE: 'cmd80_cdda_efsend',
    0x1912: 'cmd81_cdda_pan',
    0x1956: 'cmd82_master_vol',
    0x1962: 'cmd83_chg_effect',
    0x196C: 'cmd85_start_pcm',
    0x1BEC: 'cmd86_stop_pcm',
    0x1C30: 'cmd87_mixer_slot',
    0x1C4E: 'cmd88_efx_param',
    0x1C6A: 'cmd8A_hw_test',
    0x1C84: 'hw_test_table',
    0x1DF6: 'find_sequence',        # map type 0x10 bank -> sequence bank -> song pointer
    0x13F4: 'find_tone_bank',       # map type 0x00 bank -> tone bank address
    0x1442: 'cc16_mixer_preset',
    0x157C: 'cc32_bank_select',
    0x159C: 'program_change',
    0x1E76: 'efx_interp',
    0x219C: 'midi_dispatch',        # 4-byte messages from the 0x1A00 queue -> class table 0x21E2
    0x21E2: 'midi_class_table',
    0x2202: 'cc_dispatch',
    0x2868: 'cc01_modulation',
    0x28DE: 'cc07_cc11_volume',
    0x2936: 'cc10_pan',
    0x29B2: 'cc64_sustain',
    0x283E: 'cc91_effect_send',
    0x27FE: 'cc17_slot_pan',
    0x2A52: 'load_dsp_effect',
    0x2B76: 'pitch_bend',
    0x2C14: 'note_on',
    0x2EEA: 'voice_program',        # zone record -> SCSP slot registers
    0x3106: 'voice_pitch',          # note + fine - basekey (+bend) -> OCT/FNS
    0x323E: 'note_off',
    0x34E2: 'scsp_init_slots',
    0x3576: 'scsp_init_regs',
    0x35C2: 'tbl_oct_semitone',
    0x3682: 'tbl_fns',
    0x3CA8: 'semitone_to_fixed',
    # the sequencer module (work area = *0x450 + 0x2000)
    0x4060: 'seq_cmd_start',
    0x406A: 'seq_cmd_stop',
    0x4074: 'seq_cmd_pause',
    0x407E: 'seq_cmd_cont',
    0x4088: 'seq_cmd_vol',
    0x409E: 'seq_cmd_by_state',     # jmp table(state) -- the one indirect jump the tracer cannot follow
    0x4256: 'seq_tick',
    0x42F8: 'seq_set_tempo_scale',
    0x4344: 'seq_stop_all',
    0x438E: 'seq_start',
    0x469A: 'seq_slot_tick',
    0x48E8: 'seq_noteoff_tick',
    0x4A38: 'seq_work_base',
    0x4A54: 'seq_kill_notes',
    0x4AEE: 'seq_post_status',
    0x4B18: 'seq_schedule_noteoff',
    0x4B64: 'seq_emit_midi',
    0x4C2C: 'seq_fade_step_calc',
    0x4C54: 'seq_parse',            # d0 = mode (0 next event, 1 track start, 2 tempo start, 3 tempo next)
    0x4C70: 'seq_parse_event',
    0x4C9C: 'seq_parse_done',
    0x4CB6: 'seq_parse_state',      # 8 x 32 bytes
    0x4DB6: 'seq_macro_count',
    0x4DE2: 'seq_ctl_dispatch',     # bytes 0x80..0xFF -> word table 0x4DF2
    0x4DF2: 'seq_ctl_table',
    0x4EF2: 'seq_ctl81_macro',
    0x4F0E: 'seq_ctl82_loop',
    0x4F30: 'seq_ctl83_end',
    0x4F36: 'seq_msg_2byte',        # 0xC0-0xDF
    0x4F40: 'seq_msg_bend',         # 0xE0-0xEF
    0x4F4C: 'seq_msg_3byte',        # 0xA0-0xBF
    0x4F84: 'seq_ctl88_gate_add',
    0x4F8E: 'seq_ctl8C_delta_add',
    0x4F98: 'tbl_prefix_add',
    0x4FB8: 'seq_ctl_error',
    0x4FD2: 'seq_parse_mode1',
    0x4FEA: 'seq_parse_mode2',
    0x5012: 'seq_parse_mode3',
}


def load_driver(a00=False):
    """-> (bytes, description) through tools/saturn_disc.py."""
    import saturn_disc
    disc = saturn_disc.Disc.open()
    if a00:
        # The copy starts at the reset code (driver address 0x1000): no
        # vector table, so pad it into place and start from 0x1000.
        data = disc.program().data
        blob = bytes(0x1000) + bytes(data[A00_DRIVER_OFF:A00_DRIVER_OFF + 0x5000])
        return blob, f'A00.BIN+0x{A00_DRIVER_OFF:X} = driver address 0x1000 (driver v1.27, no vectors)'
    import sat_snd
    bgm = disc.file('BGM.SND')
    blocks = sat_snd.bgm_blocks(bgm)
    idx, off, ln = [b for b in blocks if b[0] == 0][0]
    return bytes(bgm[off:off + ln]), f'BGM.SND block 0 at file offset 0x{off:X}, {ln} bytes'


class Tracer:
    """Recursive-descent disassembly of a flat 68000 image at address 0."""

    def __init__(self, blob):
        self.blob = blob
        self.md = cs.Cs(cs.CS_ARCH_M68K, cs.CS_MODE_M68K_000)
        self.md.detail = True
        self.insns = {}          # addr -> capstone insn
        self.labels = {}         # addr -> 'sub' | 'loc' | 'tbl' | 'vec'
        self.xrefs = {}          # target -> [(from, kind)]
        self.tables = {}         # table base -> number of entries
        self.unresolved = []     # (addr, text) of jumps the tracer could not follow
        self.queue = []

    # -- helpers ---------------------------------------------------------
    def u16(self, a):
        return struct.unpack_from('>H', self.blob, a)[0]

    def u32(self, a):
        return struct.unpack_from('>I', self.blob, a)[0]

    def label(self, addr, kind):
        old = self.labels.get(addr)
        rank = {'vec': 4, 'sub': 3, 'tbl': 2, 'loc': 1}
        if old is None or rank[kind] > rank[old]:
            self.labels[addr] = kind

    def add(self, target, frm, kind):
        if 0 <= target < len(self.blob):
            self.xrefs.setdefault(target, []).append((frm, kind))
            self.label(target, 'sub' if kind == 'call' else 'loc')
            self.queue.append(target)

    # -- tracing ---------------------------------------------------------
    def entry(self, addr, kind='vec'):
        if 0 <= addr < len(self.blob):
            self.label(addr, kind)
            self.queue.append(addr)

    def run(self):
        while self.queue:
            a = self.queue.pop()
            self.trace(a)

    def trace(self, a):
        run = []                 # the instructions of this linear run, for table idioms
        while a < len(self.blob) and a not in self.insns:
            if a & 1:
                return
            it = self.md.disasm(self.blob[a:a + 10], a, count=1)
            insn = next(it, None)
            if insn is None:
                self.unresolved.append((a, 'undecodable'))
                return
            self.insns[a] = insn
            run.append(insn)
            if not self.follow(insn, run):
                return
            a += insn.size

    def target_of(self, insn, op):
        """Absolute target of a branch/jump operand; ('table', base) for
        the pc-indexed idioms; None when the operand is not a code address
        the tracer can resolve statically."""
        M = cs.m68k
        if op.type == M.M68K_OP_BR_DISP:
            return insn.address + 2 + op.br_disp.disp
        if op.type == M.M68K_OP_MEM:
            am = op.address_mode
            if am in (M.M68K_AM_ABSOLUTE_DATA_SHORT, M.M68K_AM_ABSOLUTE_DATA_LONG):
                return op.imm
            if am == M.M68K_AM_PCI_DISP:
                return insn.address + 2 + op.mem.disp
            if am == M.M68K_AM_PCI_INDEX_8_BIT_DISP:
                return ('table', insn.address + 2 + op.mem.disp)
        return None

    def table_shape(self, insn, run):
        """-> (stride, count, word_table) for `jmp base(pc,dN.w)`, from the
        instructions before it in the same run: `andi.w #m,dN` fixes the
        index range (stride = lowest set bit of m, count = m/stride + 1),
        `add.w dN,dN` / `lsl.w` / `lsr.w` rescale it, a load into dN
        resets it, and a `move.w base(pc,dX.w),dN` before the jump marks a
        table of 16-bit offsets.  A row of jmp/bra.w stubs at the base is
        recognised on its own when nothing else is known."""
        M = cs.m68k
        idx = insn.operands[0].mem.index_reg
        chain = []                      # the operations on the index, newest first
        for prev in reversed(run[-10:-1]):
            ops = prev.operands
            if len(ops) != 2 or ops[1].type != M.M68K_OP_REG or ops[1].reg != idx:
                continue
            src = ops[0]
            if prev.mnemonic in ('move.w', 'move.l') and src.type == M.M68K_OP_REG:
                idx = src.reg               # follow the rename
                continue
            chain.append((prev.mnemonic, src))
            if prev.mnemonic == 'andi.w' or not (
                    (prev.mnemonic == 'add.w' and src.type == M.M68K_OP_REG and src.reg == idx)
                    or prev.mnemonic in ('lsl.w', 'asl.w', 'lsr.w')):
                break                       # a load, or the mask: the start of the chain
        mask, mult, word_table = None, 1, False
        for mn, src in reversed(chain):
            if mn == 'move.w' and src.type == M.M68K_OP_MEM and                     src.address_mode == M.M68K_AM_PCI_INDEX_8_BIT_DISP:
                word_table = True
            elif mn == 'add.w':
                mask, mult = (mask << 1 if mask is not None else None), mult * 2
            elif mn in ('lsl.w', 'asl.w') and src.type == M.M68K_OP_IMM:
                mask, mult = (mask << src.imm if mask is not None else None), mult << src.imm
            elif mn == 'lsr.w' and src.type == M.M68K_OP_IMM:
                mask = mask >> src.imm if mask is not None else None
            elif mn == 'andi.w' and src.type == M.M68K_OP_IMM:
                mask, mult = src.imm, 1
        if word_table:
            return 2, None, True
        if mask:
            stride = mask & -mask
            return stride, mask // stride + 1, False
        if mult > 1:
            return mult, None, False
        base = insn.address + 2 + insn.operands[0].mem.disp
        if base + 4 <= len(self.blob) and self.u16(base) in (0x4EFA, 0x6000):
            return 4, None, False
        return 1, None, False

    def expand_table(self, insn, run, kind):
        """Queue every entry of a pc-indexed dispatch table.  Entries are
        either 16-bit offsets from the base (word_table) or code rows of
        `stride` bytes (the driver uses rows of `jmp xxx(pc)` stubs,
        `bra.b` stubs and plain inline instructions).  When the count is
        unknown the table ends at its lowest forward target."""
        base = insn.address + 2 + insn.operands[0].mem.disp
        stride, count, word_table = self.table_shape(insn, run)
        self.label(base, 'tbl')
        self.xrefs.setdefault(base, []).append((insn.address, kind + '-table'))
        if count is None and stride == 1 and not word_table:
            self.unresolved.append((insn.address, f'{insn.mnemonic} {insn.op_str} (unknown stride)'))
            self.tables[base] = 0
            return
        entries = []
        a = base
        end = None if count is None else base + count * stride
        while a + stride <= len(self.blob) and (end is None or a < end):
            if word_table:
                off = struct.unpack_from('>h', self.blob, a)[0]
                tgt = base + off
                if tgt & 1 or not (0 <= tgt < len(self.blob)):
                    break
            else:
                w = self.u16(a)
                if w == 0x4EFA or w == 0x6000:
                    tgt = a + 2 + struct.unpack_from('>h', self.blob, a + 2)[0]
                elif (w >> 8) == 0x60 and (w & 0xFF) not in (0, 0xFF):
                    tgt = a + 2 + struct.unpack_from('>b', self.blob, a + 1)[0]
                else:
                    tgt = None
            if end is None and tgt is None and not word_table and                     any(t is not None for _, t in entries):
                break                         # the stub row ended
            entries.append((a, tgt))
            if end is None:
                fwd = [t for _, t in entries if t is not None and t > base]
                if fwd and a + stride >= min(fwd):
                    break
            a += stride
        self.tables[base] = len(entries)
        for a, tgt in entries:
            if word_table:
                self.add(tgt, a, 'jump')
            else:
                self.queue.append(a)      # the row is code; the stub follows itself

    def expand_stub_row(self, base, frm):
        """Queue a row of bra.w / jmp(pc) stubs starting at base (used for
        tables reached through an address register)."""
        self.label(base, 'tbl')
        self.xrefs.setdefault(base, []).append((frm, 'lea-table'))
        n = 0
        a = base
        while a + 4 <= len(self.blob) and self.u16(a) in (0x6000, 0x4EFA):
            self.queue.append(a)
            n += 1
            a += 4
        self.tables[base] = n

    def follow(self, insn, run):
        """Queue the successors of insn; -> whether execution falls through."""
        M = cs.m68k
        m = insn.mnemonic.split('.')[0]          # 'bra.b' -> 'bra'
        grp = set(insn.groups)
        is_jump = cs.CS_GRP_JUMP in grp
        is_call = cs.CS_GRP_CALL in grp
        is_ret = cs.CS_GRP_RET in grp or m in ('rts', 'rte', 'rtr')
        if m in ('illegal', 'stop', 'trap'):
            return False
        if m == 'lea' and insn.operands[0].type == M.M68K_OP_MEM and                 insn.operands[0].address_mode in (M.M68K_AM_ABSOLUTE_DATA_LONG,
                                                  M.M68K_AM_ABSOLUTE_DATA_SHORT):
            # `lea table.l,aN ... jmp (aN)`: a row of bra.w stubs is a table
            base = insn.operands[0].imm
            if base + 4 <= len(self.blob) and self.u16(base) == 0x6000:
                self.expand_stub_row(base, insn.address)
            return True
        if is_jump or is_call:
            kind = 'call' if is_call else 'jump'
            for op in insn.operands:
                if op.type == M.M68K_OP_REG:
                    continue                      # dbcc's counter
                t = self.target_of(insn, op)
                if isinstance(t, tuple):
                    self.expand_table(insn, run, kind)
                elif t is None:
                    self.unresolved.append((insn.address, f'{m} {insn.op_str}'))
                else:
                    self.add(t, insn.address, kind)
            return m not in ('bra', 'jmp')        # bcc/dbcc/bsr/jsr fall through
        return not is_ret


def format_listing(t, title, names):
    out = []
    out.append(f'; {title}')
    out.append(f'; {len(t.insns)} instructions traced, {len(t.tables)} dispatch tables, '
               f'{len(t.unresolved)} unresolved jumps')
    out.append('')
    blob = t.blob
    a = 0
    n = len(blob)

    def name(addr):
        if addr in names:
            return names[addr]
        k = t.labels.get(addr)
        return f'{k}_{addr:04X}' if k else None

    while a < n:
        if a in t.insns:
            i = t.insns[a]
            lab = name(a)
            if lab:
                refs = t.xrefs.get(a, [])
                who = ', '.join(f'{f:04X}' for f, _ in sorted(set(refs))[:8])
                more = '' if len(set(refs)) <= 8 else f' +{len(set(refs)) - 8}'
                out.append(f'{lab}:' + (f'    ; <- {who}{more}' if who else ''))
            ops = i.op_str
            # annotate targets with labels
            note = ''
            for op in i.operands:
                tg = t.target_of(i, op)
                if isinstance(tg, tuple):
                    lab2 = name(tg[1])
                    note = f' ; -> table {lab2 or "%04X" % tg[1]} ({t.tables.get(tg[1], 0)} entries)'
                elif isinstance(tg, int):
                    lab2 = name(tg)
                    if lab2 and lab2 != f'{tg:04X}':
                        note = f' ; -> {lab2}'
            hx = blob[a:a + i.size].hex()
            out.append(f'  {a:04X}  {hx:20}  {i.mnemonic:8} {ops}{note}')
            a += i.size
        else:
            # data run until the next instruction or label
            b = a
            while b < n and b not in t.insns and (b == a or b not in t.labels):
                b += 1
            lab = name(a)
            if lab:
                out.append(f'{lab}:')
            while a < b:
                chunk = blob[a:min(b, a + 16)]
                txt = ''.join(chr(c) if 32 <= c < 127 else '.' for c in chunk)
                out.append(f'  {a:04X}  dc.b {chunk.hex():32}  ; {txt}')
                a += len(chunk)
    out.append('')
    if t.unresolved:
        out.append('; unresolved jumps (indirect through a register):')
        for addr, txt in sorted(t.unresolved):
            out.append(f';   {addr:04X}  {txt}')
    out.append('; dispatch tables:')
    for base, cnt in sorted(t.tables.items()):
        out.append(f';   {base:04X}  {cnt} entries  {name(base) or ""}')
    return '\n'.join(out) + '\n'


def disassemble(blob, entries=(), names=None):
    t = Tracer(blob)
    # vectors: reset PC (0x4) and every interrupt/exception vector whose
    # target lies inside the blob and is not the default handler shared by
    # all unused vectors
    vec = [t.u32(i) for i in range(4, 0x400, 4)]
    default = max(set(vec), key=vec.count)
    if default == 0:
        t.entry(0x1000, 'sub')          # a code-only image (the A00.BIN copy)
    else:
        for i, v in enumerate(vec):
            if v != default and v < len(blob) and not (v & 1):
                t.entry(v, 'vec')
        t.entry(default, 'vec')
    for e in entries:
        t.entry(e, 'sub')
    t.run()
    return t


def main(argv):
    ap = argparse.ArgumentParser(description=__doc__.split('\n')[0])
    ap.add_argument('-o', '--out', default=os.path.join(HERE, '..', 'build', 'm68k.lst'))
    ap.add_argument('--a00', action='store_true', help='disassemble the v1.27 copy inside A00.BIN')
    ap.add_argument('--file', help='disassemble this raw blob instead of the disc')
    ap.add_argument('--entry', action='append', default=[], help='extra entry (hex)')
    ap.add_argument('--xref', help='print the callers of this address (hex) and exit')
    args = ap.parse_args(argv)
    if args.file:
        blob = open(args.file, 'rb').read()
        title = args.file
    else:
        blob, title = load_driver(args.a00)
    names = {} if args.a00 or args.file else NAMES_129
    t = disassemble(blob, [int(e, 16) for e in args.entry], names)
    if args.xref:
        a = int(args.xref, 16)
        for f, k in sorted(set(t.xrefs.get(a, []))):
            print(f'{f:04X} {k}')
        return 0
    os.makedirs(os.path.dirname(os.path.abspath(args.out)), exist_ok=True)
    with open(args.out, 'w') as fh:
        fh.write(format_listing(t, title, names))
    print(f'{args.out}: {len(t.insns)} instructions, {len(t.tables)} tables, '
          f'{len(t.unresolved)} unresolved')
    return 0


if __name__ == '__main__':
    sys.exit(main(sys.argv[1:]))
