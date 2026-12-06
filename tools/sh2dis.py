#!/usr/bin/env python3
"""Minimal SH-2 disassembler for reverse-engineering the game binary.

Usage: sh2dis.py <binary> <load_addr> <start_addr> [count]
Example: sh2dis.py extracted/0 0x06010000 0x06075f50 64
"""
import struct
import sys


def s8(v):
    return v - 0x100 if v & 0x80 else v


def s12(v):
    return v - 0x1000 if v & 0x800 else v


def dis(op, pc, rd32):
    n = (op >> 8) & 0xF
    m = (op >> 4) & 0xF
    i8 = op & 0xFF
    d4 = op & 0xF
    hi = op >> 12
    lo = op & 0xF
    R = lambda r: "r%d" % r
    if op == 0x0009: return "nop"
    if op == 0x000B: return "rts"
    if op == 0x002B: return "rte"
    if op == 0x001B: return "sleep"
    if op == 0x0008: return "clrt"
    if op == 0x0018: return "sett"
    if op == 0x0028: return "clrmac"
    if op == 0x0019: return "div0u"
    if hi == 0x0:
        t = op & 0xFF
        tbl = {0x02: "stc sr,%s", 0x12: "stc gbr,%s", 0x22: "stc vbr,%s", 0x29: "movt %s",
               0x0A: "sts mach,%s", 0x1A: "sts macl,%s", 0x2A: "sts pr,%s", 0x03: "bsrf %s", 0x23: "braf %s"}
        if (t & 0x0F) in (0x2, 0x3, 0x9, 0xA) and t in tbl:
            return tbl[t] % R(n)
        if lo == 4: return "mov.b %s,@(r0,%s)" % (R(m), R(n))
        if lo == 5: return "mov.w %s,@(r0,%s)" % (R(m), R(n))
        if lo == 6: return "mov.l %s,@(r0,%s)" % (R(m), R(n))
        if lo == 7: return "mul.l %s,%s" % (R(m), R(n))
        if lo == 0xC: return "mov.b @(r0,%s),%s" % (R(m), R(n))
        if lo == 0xD: return "mov.w @(r0,%s),%s" % (R(m), R(n))
        if lo == 0xE: return "mov.l @(r0,%s),%s" % (R(m), R(n))
        if lo == 0xF: return "mac.l @%s+,@%s+" % (R(m), R(n))
    if hi == 0x1: return "mov.l %s,@(%d,%s)" % (R(m), d4 * 4, R(n))
    if hi == 0x2:
        names = {0: "mov.b %s,@%s", 1: "mov.w %s,@%s", 2: "mov.l %s,@%s", 4: "mov.b %s,@-%s", 5: "mov.w %s,@-%s",
                 6: "mov.l %s,@-%s", 7: "div0s %s,%s", 8: "tst %s,%s", 9: "and %s,%s", 0xA: "xor %s,%s",
                 0xB: "or %s,%s", 0xC: "cmp/str %s,%s", 0xD: "xtrct %s,%s", 0xE: "mulu.w %s,%s", 0xF: "muls.w %s,%s"}
        if lo in names: return names[lo] % (R(m), R(n))
    if hi == 0x3:
        names = {0: "cmp/eq", 2: "cmp/hs", 3: "cmp/ge", 4: "div1", 5: "dmulu.l", 6: "cmp/hi", 7: "cmp/gt", 8: "sub",
                 0xA: "subc", 0xB: "subv", 0xC: "add", 0xD: "dmuls.l", 0xE: "addc", 0xF: "addv"}
        if lo in names: return "%s %s,%s" % (names[lo], R(m), R(n))
    if hi == 0x4:
        if lo == 0xF: return "mac.w @%s+,@%s+" % (R(m), R(n))
        t = op & 0xFF
        names = {0x00: "shll", 0x01: "shlr", 0x02: "sts.l mach,@-", 0x03: "stc.l sr,@-", 0x04: "rotl", 0x05: "rotr",
                 0x06: "lds.l @+mach", 0x07: "ldc.l @+sr", 0x08: "shll2", 0x09: "shlr2", 0x0A: "lds mach", 0x0B: "jsr @",
                 0x0E: "ldc sr", 0x10: "dt", 0x11: "cmp/pz", 0x12: "sts.l macl,@-", 0x13: "stc.l gbr,@-", 0x15: "cmp/pl",
                 0x16: "lds.l @+macl", 0x17: "ldc.l @+gbr", 0x18: "shll8", 0x19: "shlr8", 0x1A: "lds macl", 0x1B: "tas.b @",
                 0x1E: "ldc gbr", 0x20: "shal", 0x21: "shar", 0x22: "sts.l pr,@-", 0x23: "stc.l vbr,@-", 0x24: "rotcl",
                 0x25: "rotcr", 0x26: "lds.l @+pr", 0x27: "ldc.l @+vbr", 0x28: "shll16", 0x29: "shlr16", 0x2A: "lds pr",
                 0x2B: "jmp @", 0x2E: "ldc vbr"}
        if t in names:
            nm = names[t]
            if nm.endswith("@-"): return nm + R(n)
            if "@+" in nm: return nm.replace("@+", "@%s+," % R(n)).replace(", ", ",")
            if nm.endswith("@"): return nm + R(n)
            if nm.startswith(("lds ", "ldc ")): return "%s %s,%s" % (nm.split()[0], R(n), nm.split()[1])
            return "%s %s" % (nm, R(n))
    if hi == 0x5: return "mov.l @(%d,%s),%s" % (d4 * 4, R(m), R(n))
    if hi == 0x6:
        names = {0: "mov.b @%s,%s", 1: "mov.w @%s,%s", 2: "mov.l @%s,%s", 3: "mov %s,%s", 4: "mov.b @%s+,%s",
                 5: "mov.w @%s+,%s", 6: "mov.l @%s+,%s", 7: "not %s,%s", 8: "swap.b %s,%s", 9: "swap.w %s,%s",
                 0xA: "negc %s,%s", 0xB: "neg %s,%s", 0xC: "extu.b %s,%s", 0xD: "extu.w %s,%s", 0xE: "exts.b %s,%s",
                 0xF: "exts.w %s,%s"}
        return names[lo] % (R(m), R(n))
    if hi == 0x7: return "add #%d,%s" % (s8(i8), R(n))
    if hi == 0x8:
        if n == 0: return "mov.b r0,@(%d,%s)" % (d4, R(m))
        if n == 1: return "mov.w r0,@(%d,%s)" % (d4 * 2, R(m))
        if n == 4: return "mov.b @(%d,%s),r0" % (d4, R(m))
        if n == 5: return "mov.w @(%d,%s),r0" % (d4 * 2, R(m))
        if n == 8: return "cmp/eq #%d,r0" % s8(i8)
        tgt = pc + 4 + s8(i8) * 2
        if n == 9: return "bt 0x%08x" % tgt
        if n == 0xB: return "bf 0x%08x" % tgt
        if n == 0xD: return "bt/s 0x%08x" % tgt
        if n == 0xF: return "bf/s 0x%08x" % tgt
    if hi == 0x9:
        a = pc + 4 + i8 * 2
        return "mov.w @(0x%08x),%s" % (a, R(n))
    if hi == 0xA: return "bra 0x%08x" % (pc + 4 + s12(op & 0xFFF) * 2)
    if hi == 0xB: return "bsr 0x%08x" % (pc + 4 + s12(op & 0xFFF) * 2)
    if hi == 0xC:
        names = {0: "mov.b r0,@(%d,gbr)" % i8, 1: "mov.w r0,@(%d,gbr)" % (i8 * 2), 2: "mov.l r0,@(%d,gbr)" % (i8 * 4),
                 3: "trapa #%d" % i8, 4: "mov.b @(%d,gbr),r0" % i8, 5: "mov.w @(%d,gbr),r0" % (i8 * 2),
                 6: "mov.l @(%d,gbr),r0" % (i8 * 4), 7: "mova @(0x%08x),r0" % (((pc + 4) & ~3) + i8 * 4),
                 8: "tst #%d,r0" % i8, 9: "and #%d,r0" % i8, 0xA: "xor #%d,r0" % i8, 0xB: "or #%d,r0" % i8,
                 0xC: "tst.b #%d,@(r0,gbr)" % i8, 0xD: "and.b #%d,@(r0,gbr)" % i8, 0xE: "xor.b #%d,@(r0,gbr)" % i8,
                 0xF: "or.b #%d,@(r0,gbr)" % i8}
        return names[n]
    if hi == 0xD:
        a = ((pc + 4) & ~3) + i8 * 4
        v = rd32(a)
        return "mov.l @(0x%08x),%s    ; =0x%08x" % (a, R(n), v if v is not None else 0)
    if hi == 0xE: return "mov #%d,%s" % (s8(i8), R(n))
    return ".word 0x%04x" % op


def main():
    path, load, start = sys.argv[1], int(sys.argv[2], 0), int(sys.argv[3], 0)
    count = int(sys.argv[4], 0) if len(sys.argv) > 4 else 32
    data = open(path, "rb").read()

    def rd32(a):
        o = a - load
        return struct.unpack_from(">I", data, o)[0] if 0 <= o <= len(data) - 4 else None

    pc = start & ~1
    for _ in range(count):
        o = pc - load
        if o < 0 or o + 2 > len(data):
            break
        op = struct.unpack_from(">H", data, o)[0]
        print("%08x: %04x  %s" % (pc, op, dis(op, pc, rd32)))
        pc += 2


if __name__ == "__main__":
    main()
