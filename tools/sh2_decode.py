#!/usr/bin/env python3
# Shanghai: Triple Threat for the Casio Loopy
# Copyright (C) 2026 Derek Quenneville
# SPDX-License-Identifier: GPL-2.0-or-later
"""SH-2 (SH7604) instruction decoder.

    from sh2_decode import decode
    insn = decode(word, pc)          # word: 16-bit opcode, pc: its address

Insn fields:
    word, pc      the opcode and its address
    mnemonic      Renesas spelling, lower case ('mov.l', 'cmp/eq', 'bt/s')
    operands      Renesas operand text ('@(0x0c,pc),r0', '#0x10,r0', '@r15+,pr')
    cls           'plain' | 'branch' | 'cbranch' | 'call' | 'jump' | 'ret'
                  | 'rte' | 'trap' | 'illegal'
    delay         True if the instruction has a delay slot
    target        absolute branch target for bra/bsr/bt/bf/bt/s/bf/s, else None
    litref        absolute address of a PC-relative literal (mov.w/mov.l
                  @(disp,pc), mova), else None
    litsize       2 or 4 (mova counts as 4: it yields the address of a
                  longword-aligned object), else None
    reg_dst       the general register the instruction writes (loads, moves,
                  alu ops, shifts, mova, movt, sts/stc to a register), else None
    regs_written  every general register written, including the address
                  register of @Rn+ / @-Rn forms (for a constant tracker)
    reg_src       source general register for two-register forms, else None
    imm           the immediate for #imm forms (sign-extended where the
                  instruction sign-extends), else None
    is_pc_rel     litref is not None or target is not None

PC-relative semantics (SH7604 manual, section 5):
    mov.w @(disp,pc),Rn   addr = pc + 4 + disp*2
    mov.l @(disp,pc),Rn   addr = (pc & ~3) + 4 + disp*4
    mova  @(disp,pc),r0   addr = (pc & ~3) + 4 + disp*4
    bra/bsr disp12        target = pc + 4 + disp*2 (sign-extended)
    bt/bf(/s) disp8       target = pc + 4 + disp*2 (sign-extended)
    braf/bsrf Rm          target = pc + 4 + Rm  (needs the register value)
where pc is the address of the instruction itself.  For an instruction in
a delay slot this decoder still uses the slot instruction's own address:
the manual's note that a PC-relative instruction in a delay slot sees
"the branch destination + 2" describes a hardware quirk no compiler
emits code for (gcc refuses to put a pc-relative load in a delay slot),
capstone and Ghidra use the plain address, and the tracer flags every
such instruction it meets so the choice can be audited.

    python tools/sh2_decode.py --selftest            # the _start stub of A00.BIN
    python tools/sh2_decode.py --capstone-check      # every even offset vs capstone
"""
import os
import sys

HERE = os.path.dirname(os.path.abspath(__file__))
sys.path.insert(0, HERE)

CLASSES = ('plain', 'branch', 'cbranch', 'call', 'jump', 'ret', 'rte',
           'trap', 'illegal')


class Insn:
    __slots__ = ('word', 'pc', 'mnemonic', 'operands', 'cls', 'delay',
                 'target', 'litref', 'litsize', 'reg_dst', 'regs_written',
                 'reg_src', 'imm')

    def __init__(self, word, pc, mnemonic, operands='', cls='plain',
                 delay=False, target=None, litref=None, litsize=None,
                 reg_dst=None, regs_written=(), reg_src=None, imm=None):
        self.word = word
        self.pc = pc
        self.mnemonic = mnemonic
        self.operands = operands
        self.cls = cls
        self.delay = delay
        self.target = target
        self.litref = litref
        self.litsize = litsize
        self.reg_dst = reg_dst
        self.regs_written = tuple(regs_written) if regs_written else (
            (reg_dst,) if reg_dst is not None else ())
        self.reg_src = reg_src
        self.imm = imm

    @property
    def is_pc_rel(self):
        return self.litref is not None or self.target is not None

    @property
    def size(self):
        return 2

    def text(self):
        return f'{self.mnemonic} {self.operands}'.rstrip()

    def __repr__(self):
        return f'Insn({self.word:04X} @{self.pc:08X} {self.text()!r} {self.cls})'


def _s8(v):
    return v - 0x100 if v & 0x80 else v


def _s12(v):
    return v - 0x1000 if v & 0x800 else v


def _imm(v):
    """Render an immediate the way the manual prints it: #imm, hex, signed."""
    return f'#-0x{-v:x}' if v < 0 else f'#0x{v:x}'


def _r(n):
    return f'r{n}'


def _disp(d):
    return f'0x{d:02x}'


# --- the fixed-word instructions -------------------------------------------
_FIXED = {
    0x0008: ('clrt', 'plain'), 0x0009: ('nop', 'plain'),
    0x000B: ('rts', 'ret'), 0x0018: ('sett', 'plain'),
    0x0019: ('div0u', 'plain'), 0x001B: ('sleep', 'plain'),
    0x0028: ('clrmac', 'plain'), 0x002B: ('rte', 'rte'),
}

# 0x0n?? and 0x4n?? forms indexed by the low byte, single register n.
_ZERO_N = {           # 0000nnnn xxxxxxxx
    0x02: ('stc', 'sr,{n}'), 0x12: ('stc', 'gbr,{n}'), 0x22: ('stc', 'vbr,{n}'),
    0x0A: ('sts', 'mach,{n}'), 0x1A: ('sts', 'macl,{n}'), 0x2A: ('sts', 'pr,{n}'),
    0x29: ('movt', '{n}'),
}
_FOUR_N = {           # 0100nnnn xxxxxxxx; (mnemonic, operands, writes Rn?)
    0x00: ('shll', '{n}', True), 0x01: ('shlr', '{n}', True),
    0x02: ('sts.l', 'mach,@-{n}', True), 0x03: ('stc.l', 'sr,@-{n}', True),
    0x04: ('rotl', '{n}', True), 0x05: ('rotr', '{n}', True),
    0x06: ('lds.l', '@{n}+,mach', True), 0x07: ('ldc.l', '@{n}+,sr', True),
    0x08: ('shll2', '{n}', True), 0x09: ('shlr2', '{n}', True),
    0x0A: ('lds', '{n},mach', False), 0x0E: ('ldc', '{n},sr', False),
    0x10: ('dt', '{n}', True), 0x11: ('cmp/pz', '{n}', False),
    0x12: ('sts.l', 'macl,@-{n}', True), 0x13: ('stc.l', 'gbr,@-{n}', True),
    0x15: ('cmp/pl', '{n}', False),
    0x16: ('lds.l', '@{n}+,macl', True), 0x17: ('ldc.l', '@{n}+,gbr', True),
    0x18: ('shll8', '{n}', True), 0x19: ('shlr8', '{n}', True),
    0x1A: ('lds', '{n},macl', False), 0x1B: ('tas.b', '@{n}', False),
    0x1E: ('ldc', '{n},gbr', False),
    0x20: ('shal', '{n}', True), 0x21: ('shar', '{n}', True),
    0x22: ('sts.l', 'pr,@-{n}', True), 0x23: ('stc.l', 'vbr,@-{n}', True),
    0x24: ('rotcl', '{n}', True), 0x25: ('rotcr', '{n}', True),
    0x26: ('lds.l', '@{n}+,pr', True), 0x27: ('ldc.l', '@{n}+,vbr', True),
    0x28: ('shll16', '{n}', True), 0x29: ('shlr16', '{n}', True),
    0x2A: ('lds', '{n},pr', False), 0x2E: ('ldc', '{n},vbr', False),
}

# two-register forms: low nibble -> (mnemonic, operand template, writes Rn?)
_ZERO_NM = {          # 0000nnnn mmmm xxxx
    0x4: ('mov.b', '{m},@(r0,{n})', False), 0x5: ('mov.w', '{m},@(r0,{n})', False),
    0x6: ('mov.l', '{m},@(r0,{n})', False), 0x7: ('mul.l', '{m},{n}', False),
    0xC: ('mov.b', '@(r0,{m}),{n}', True), 0xD: ('mov.w', '@(r0,{m}),{n}', True),
    0xE: ('mov.l', '@(r0,{m}),{n}', True),
}
_TWO_NM = {           # 0010nnnn mmmm xxxx
    0x0: ('mov.b', '{m},@{n}', False), 0x1: ('mov.w', '{m},@{n}', False),
    0x2: ('mov.l', '{m},@{n}', False),
    0x4: ('mov.b', '{m},@-{n}', True), 0x5: ('mov.w', '{m},@-{n}', True),
    0x6: ('mov.l', '{m},@-{n}', True),
    0x7: ('div0s', '{m},{n}', False), 0x8: ('tst', '{m},{n}', False),
    0x9: ('and', '{m},{n}', True), 0xA: ('xor', '{m},{n}', True),
    0xB: ('or', '{m},{n}', True), 0xC: ('cmp/str', '{m},{n}', False),
    0xD: ('xtrct', '{m},{n}', True), 0xE: ('mulu.w', '{m},{n}', False),
    0xF: ('muls.w', '{m},{n}', False),
}
_THREE_NM = {         # 0011nnnn mmmm xxxx
    0x0: ('cmp/eq', '{m},{n}', False), 0x2: ('cmp/hs', '{m},{n}', False),
    0x3: ('cmp/ge', '{m},{n}', False), 0x4: ('div1', '{m},{n}', True),
    0x5: ('dmulu.l', '{m},{n}', False), 0x6: ('cmp/hi', '{m},{n}', False),
    0x7: ('cmp/gt', '{m},{n}', False), 0x8: ('sub', '{m},{n}', True),
    0xA: ('subc', '{m},{n}', True), 0xB: ('subv', '{m},{n}', True),
    0xC: ('add', '{m},{n}', True), 0xD: ('dmuls.l', '{m},{n}', False),
    0xE: ('addc', '{m},{n}', True), 0xF: ('addv', '{m},{n}', True),
}
_SIX_NM = {           # 0110nnnn mmmm xxxx; all write Rn; (mnemonic, tmpl, also writes Rm)
    0x0: ('mov.b', '@{m},{n}', False), 0x1: ('mov.w', '@{m},{n}', False),
    0x2: ('mov.l', '@{m},{n}', False), 0x3: ('mov', '{m},{n}', False),
    0x4: ('mov.b', '@{m}+,{n}', True), 0x5: ('mov.w', '@{m}+,{n}', True),
    0x6: ('mov.l', '@{m}+,{n}', True), 0x7: ('not', '{m},{n}', False),
    0x8: ('swap.b', '{m},{n}', False), 0x9: ('swap.w', '{m},{n}', False),
    0xA: ('negc', '{m},{n}', False), 0xB: ('neg', '{m},{n}', False),
    0xC: ('extu.b', '{m},{n}', False), 0xD: ('extu.w', '{m},{n}', False),
    0xE: ('exts.b', '{m},{n}', False), 0xF: ('exts.w', '{m},{n}', False),
}
# 1100xxxx dddddddd: GBR-relative and r0-immediate logic forms
_C_FORMS = {
    0x0: ('mov.b', 'r0,@({d},gbr)', 1, None), 0x1: ('mov.w', 'r0,@({d},gbr)', 2, None),
    0x2: ('mov.l', 'r0,@({d},gbr)', 4, None),
    0x4: ('mov.b', '@({d},gbr),r0', 1, 0), 0x5: ('mov.w', '@({d},gbr),r0', 2, 0),
    0x6: ('mov.l', '@({d},gbr),r0', 4, 0),
    0x8: ('tst', '{i},r0', 0, None), 0x9: ('and', '{i},r0', 0, 0),
    0xA: ('xor', '{i},r0', 0, 0), 0xB: ('or', '{i},r0', 0, 0),
    0xC: ('tst.b', '{i},@(r0,gbr)', 0, None), 0xD: ('and.b', '{i},@(r0,gbr)', 0, None),
    0xE: ('xor.b', '{i},@(r0,gbr)', 0, None), 0xF: ('or.b', '{i},@(r0,gbr)', 0, None),
}


def decode(word, pc):
    """Decode one 16-bit SH-2 opcode at address pc -> Insn."""
    word &= 0xFFFF
    top = word >> 12
    n = (word >> 8) & 0xF
    m = (word >> 4) & 0xF
    low = word & 0xF
    d8 = word & 0xFF
    rn, rm = _r(n), _r(m)

    def I(mn, ops='', **kw):
        return Insn(word, pc, mn, ops, **kw)

    if word in _FIXED:
        mn, cls = _FIXED[word]
        return I(mn, cls=cls, delay=(cls in ('ret', 'rte')))

    if top == 0x0:
        if low in _ZERO_NM:
            mn, tmpl, wr = _ZERO_NM[low]
            return I(mn, tmpl.format(n=rn, m=rm), reg_dst=n if wr else None,
                     reg_src=m)
        if low == 0xF:
            return I('mac.l', f'@{rm}+,@{rn}+', regs_written=(n, m), reg_src=m)
        if d8 == 0x23:
            return I('braf', rn, cls='jump', delay=True, reg_src=n)
        if d8 == 0x03:
            return I('bsrf', rn, cls='call', delay=True, reg_src=n)
        if d8 in _ZERO_N:
            mn, tmpl = _ZERO_N[d8]
            return I(mn, tmpl.format(n=rn), reg_dst=n)
        return _illegal(word, pc)

    if top == 0x1:
        return I('mov.l', f'{rm},@({_disp(low * 4)},{rn})', reg_src=m)
    if top == 0x2:
        if low in _TWO_NM:
            mn, tmpl, wr = _TWO_NM[low]
            return I(mn, tmpl.format(n=rn, m=rm), reg_dst=n if wr else None,
                     reg_src=m)
        return _illegal(word, pc)
    if top == 0x3:
        if low in _THREE_NM:
            mn, tmpl, wr = _THREE_NM[low]
            return I(mn, tmpl.format(n=rn, m=rm), reg_dst=n if wr else None,
                     reg_src=m)
        return _illegal(word, pc)
    if top == 0x4:
        if low == 0xF:
            return I('mac.w', f'@{rm}+,@{rn}+', regs_written=(n, m), reg_src=m)
        if d8 == 0x0B:
            return I('jsr', f'@{rn}', cls='call', delay=True, reg_src=n)
        if d8 == 0x2B:
            return I('jmp', f'@{rn}', cls='jump', delay=True, reg_src=n)
        if d8 in _FOUR_N:
            mn, tmpl, wr = _FOUR_N[d8]
            return I(mn, tmpl.format(n=rn), reg_dst=n if wr else None,
                     reg_src=None if wr else n)
        return _illegal(word, pc)
    if top == 0x5:
        return I('mov.l', f'@({_disp(low * 4)},{rm}),{rn}', reg_dst=n, reg_src=m)
    if top == 0x6:
        mn, tmpl, wr_m = _SIX_NM[low]
        return I(mn, tmpl.format(n=rn, m=rm), reg_dst=n,
                 regs_written=(n, m) if wr_m else (n,), reg_src=m)
    if top == 0x7:
        v = _s8(d8)
        return I('add', f'{_imm(v)},{rn}', reg_dst=n, imm=v)
    if top == 0x8:
        sub = (word >> 8) & 0xF
        if sub == 0x0:
            return I('mov.b', f'r0,@({_disp(low)},{rm})', reg_src=0)
        if sub == 0x1:
            return I('mov.w', f'r0,@({_disp(low * 2)},{rm})', reg_src=0)
        if sub == 0x4:
            return I('mov.b', f'@({_disp(low)},{rm}),r0', reg_dst=0, reg_src=m)
        if sub == 0x5:
            return I('mov.w', f'@({_disp(low * 2)},{rm}),r0', reg_dst=0, reg_src=m)
        if sub == 0x8:
            v = _s8(d8)
            return I('cmp/eq', f'{_imm(v)},r0', imm=v)
        if sub in (0x9, 0xB, 0xD, 0xF):
            tgt = (pc + 4 + _s8(d8) * 2) & 0xFFFFFFFF
            mn = {0x9: 'bt', 0xB: 'bf', 0xD: 'bt/s', 0xF: 'bf/s'}[sub]
            return I(mn, f'0x{tgt:08x}', cls='cbranch', delay=(sub >= 0xD),
                     target=tgt)
        return _illegal(word, pc)
    if top == 0x9:
        addr = (pc + 4 + d8 * 2) & 0xFFFFFFFF
        return I('mov.w', f'@({_disp(d8 * 2)},pc),{rn}', reg_dst=n,
                 litref=addr, litsize=2)
    if top in (0xA, 0xB):
        tgt = (pc + 4 + _s12(word & 0xFFF) * 2) & 0xFFFFFFFF
        if top == 0xA:
            return I('bra', f'0x{tgt:08x}', cls='branch', delay=True, target=tgt)
        return I('bsr', f'0x{tgt:08x}', cls='call', delay=True, target=tgt)
    if top == 0xC:
        if n == 0x3:
            return I('trapa', _imm(d8), cls='trap', imm=d8)
        if n == 0x7:
            addr = ((pc & ~3) + 4 + d8 * 4) & 0xFFFFFFFF
            return I('mova', f'@({_disp(d8 * 4)},pc),r0', reg_dst=0,
                     litref=addr, litsize=4)
        mn, tmpl, scale, dst = _C_FORMS[n]
        ops = tmpl.format(d=_disp(d8 * scale) if scale else '', i=_imm(d8))
        return I(mn, ops, reg_dst=dst, imm=None if scale else d8)
    if top == 0xD:
        addr = ((pc & ~3) + 4 + d8 * 4) & 0xFFFFFFFF
        return I('mov.l', f'@({_disp(d8 * 4)},pc),{rn}', reg_dst=n,
                 litref=addr, litsize=4)
    if top == 0xE:
        v = _s8(d8)
        return I('mov', f'{_imm(v)},{rn}', reg_dst=n, imm=v)
    return _illegal(word, pc)     # 0xF...: FPU, not on the SH-2


def _illegal(word, pc):
    return Insn(word, pc, '.word', f'0x{word:04x}', cls='illegal')


# --- self tests ----------------------------------------------------------------

def _load_program(argv_bin=None):
    """A00.BIN via saturn_disc (the disc) or a --bin path -> Program."""
    from saturn_disc import Program, Disc, LOAD_BASE, REPO
    if argv_bin:
        with open(argv_bin, 'rb') as fh:
            return Program(fh.read(), LOAD_BASE)
    cached = os.path.join(REPO, 'build', 'disc', 'A00.BIN')
    if os.path.isfile(cached):
        with open(cached, 'rb') as fh:
            return Program(fh.read(), LOAD_BASE)
    return Disc.open().program()


def selftest(prog):
    """The C-runtime stub at the head of A00.BIN, decoded and resolved."""
    base = prog.base
    for off in range(0, 0x60, 2):
        decode(prog.u16(base + off), base + off)      # must not raise
    i = decode(prog.u16(base + 0x00), base + 0x00)
    assert i.text() == 'mov.l @(0x0c,pc),r0', i.text()
    assert i.litref == 0x06010010 and i.litsize == 4 and i.reg_dst == 0, i
    assert prog.u32(i.litref) == 0x06100000, hex(prog.u32(i.litref))   # SP
    i = decode(prog.u16(base + 0x02), base + 0x02)
    assert i.text() == 'mov r0,r15' and i.reg_dst == 15, i
    i = decode(prog.u16(base + 0x04), base + 0x04)
    assert i.text() == 'mov.l @(0x04,pc),r0' and i.litref == 0x0601000C, i
    assert prog.u32(i.litref) == 0x06010014, hex(prog.u32(i.litref))   # entry
    i = decode(prog.u16(base + 0x06), base + 0x06)
    assert i.text() == 'jmp @r0' and i.cls == 'jump' and i.delay, i
    i = decode(prog.u16(base + 0x08), base + 0x08)
    assert i.text() == 'nop', i
    # _start: bsr into the bss/data loop and the jsr to main
    i = decode(prog.u16(base + 0x16), base + 0x16)
    assert i.mnemonic == 'bsr' and i.target == 0x0601002A, i
    i = decode(prog.u16(base + 0x20), base + 0x20)
    assert i.litref == 0x06010064 and prog.u32(i.litref) == 0x060219B4, i
    i = decode(prog.u16(base + 0x26), base + 0x26)
    assert i.mnemonic == 'bra' and i.target == base + 0x26, i         # hang
    i = decode(prog.u16(base + 0x40), base + 0x40)
    assert i.mnemonic == 'bf' and i.target == base + 0x36, i
    # a few table corners
    assert decode(0x0F0F, 0).text() == 'mac.l @r0+,@r15+'
    assert decode(0x4F0F, 0).text() == 'mac.w @r0+,@r15+'
    assert decode(0x9003, 0x100).litref == 0x10A
    assert decode(0xC703, 0x102).litref == 0x110
    assert decode(0x8DF9, 0x100).target == 0xF6 and decode(0x8DF9, 0).delay
    assert decode(0xC3FF, 0).cls == 'trap'
    assert decode(0xFFFF, 0).cls == 'illegal' and decode(0x0000, 0).cls == 'illegal'
    assert decode(0x7CF0, 0).text() == 'add #-0x10,r12'
    assert decode(0x1F23, 0).text() == 'mov.l r2,@(0x0c,r15)'
    assert decode(0x8512, 0).text() == 'mov.w @(0x04,r1),r0'
    assert decode(0xC212, 0).text() == 'mov.l r0,@(0x48,gbr)'
    assert decode(0x6442, 0).regs_written == (4,)
    assert decode(0x6446, 0).regs_written == (4, 4) or set(decode(0x6446, 0).regs_written) == {4}
    print('sh2_decode selftest: ok')


def _capstone():
    try:
        import capstone as cs
    except ImportError:
        return None
    md = cs.Cs(cs.CS_ARCH_SH, cs.CS_MODE_SH2 | cs.CS_MODE_BIG_ENDIAN)
    md.detail = True
    return md


def capstone_compare(md, word, pc):
    """-> (ok, ours_text, theirs_text, note).  Compares mnemonics and, for
    PC-relative forms, the resolved address."""
    ours = decode(word, pc)
    theirs = list(md.disasm(word.to_bytes(2, 'big'), pc))
    if not theirs:
        if ours.cls == 'illegal':
            return True, ours.text(), '<none>', ''
        return False, ours.text(), '<none>', 'capstone rejects'
    t = theirs[0]
    ttext = f'{t.mnemonic} {t.op_str}'.rstrip()
    if ours.cls == 'illegal':
        return False, ours.text(), ttext, 'we reject'
    if ours.mnemonic.lower() != t.mnemonic.lower():
        return False, ours.text(), ttext, 'mnemonic'
    # operand addresses for PC-relative forms: capstone's sh_op_mem.address
    # is the addressing-mode enum (8 = SH_OP_MEM_PCR); the resolved absolute
    # address is in .disp for that mode.
    want = ours.target if ours.target is not None else ours.litref
    if want is not None:
        got = None
        for o in t.operands:
            if o.type == 3 and o.mem.address == 8:
                got = o.mem.disp
        if got is None:
            return False, ours.text(), ttext, 'address missing in capstone detail'
        if (got & 0xFFFFFFFF) != want:
            return False, ours.text(), ttext, f'address {got:#x} != {want:#x}'
    return True, ours.text(), ttext, ''


# Opcodes capstone accepts in CS_MODE_SH2 that the SH7604 does not have
# (they are SH-2A additions).  A word that decodes to one of these is a
# rendering difference of the reference, not a decoder bug.
SH2A_ONLY = frozenset(
    'movua.l movmu.l movml.l movrt rtv/n rts/n jsr/n mulr clipu.b clipu.w '
    'clips.b clips.w divu divs stbank ldbank resbank nott synco'.split())


def is_sh2a_only(t):
    """t: a capstone instruction.  stc/ldc tbr, the 32-bit 0x3nm1-prefixed
    mov @(disp12) forms and mov @-Rm,r0 / mov r0,@Rn+ (0x4mCB..0x4nAB) are
    SH-2A too."""
    import re
    return (t.mnemonic in SH2A_ONLY or 'tbr' in t.op_str or t.size == 4
            or re.fullmatch(r'@-r\d+,r0|r0,@r\d+\+', t.op_str) is not None)


def capstone_check(prog, limit=30):
    md = _capstone()
    if md is None:
        print('capstone not installed; skipping')
        return 0
    mism = 0
    shown = 0
    kinds = {}
    for off in range(0, len(prog.data) - 1, 2):
        pc = prog.base + off
        word = prog.u16(pc)
        ok, ours, theirs, note = capstone_compare(md, word, pc)
        if ok:
            continue
        theirs_i = list(md.disasm(word.to_bytes(2, 'big'), pc))
        if theirs_i and ours.startswith('.word') and is_sh2a_only(theirs_i[0]):
            kinds['sh2a-only'] = kinds.get('sh2a-only', 0) + 1
            continue
        mism += 1
        kinds[note.split()[0]] = kinds.get(note.split()[0], 0) + 1
        if shown < limit:
            print(f'  {pc:08X} {word:04X}  ours={ours!r:36} capstone={theirs!r}  ({note})')
            shown += 1
    print(f'capstone check: {mism} mismatches over {len(prog.data) // 2} words; '
          f'{kinds.get("sh2a-only", 0)} words are SH-2A-only opcodes that capstone '
          f'accepts in SH2 mode (not counted); kinds={kinds}')
    return mism


def main(argv):
    import argparse
    ap = argparse.ArgumentParser(description=__doc__.split('\n')[0])
    ap.add_argument('--bin', help='A00.BIN path (default: build/disc/A00.BIN, else the disc)')
    ap.add_argument('--selftest', action='store_true')
    ap.add_argument('--capstone-check', action='store_true')
    ap.add_argument('--all-words', action='store_true',
                    help='with --capstone-check: also compare all 65536 opcodes')
    ap.add_argument('--decode', metavar='HEXWORD[@HEXPC]', nargs='*',
                    help='decode the given words')
    a = ap.parse_args(argv)
    if a.decode:
        for spec in a.decode:
            w, _, p = spec.partition('@')
            i = decode(int(w, 16), int(p, 16) if p else 0)
            print(f'{i.word:04X}  {i.text():32} cls={i.cls} delay={i.delay} '
                  f'target={i.target} litref={i.litref} reg_dst={i.reg_dst}')
    if a.selftest or a.capstone_check:
        prog = _load_program(a.bin)
        if a.selftest:
            selftest(prog)
        if a.capstone_check:
            n = capstone_check(prog)
            if a.all_words:
                md = _capstone()
                bad = 0
                for w in range(0x10000):
                    ok, ours, theirs, note = capstone_compare(md, w, 0x1000)
                    if not ok:
                        bad += 1
                        if bad <= 40:
                            print(f'  {w:04X} ours={ours!r:30} capstone={theirs!r} ({note})')
                print(f'all-words check: {bad} mismatches')
            return 1 if n else 0
    return 0


if __name__ == '__main__':
    sys.exit(main(sys.argv[1:]))
