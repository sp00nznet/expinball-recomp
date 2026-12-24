#!/usr/bin/env python3
"""Disassemble MAIN.EXE, or a table's program, as linked: disas.py ADDR [COUNT]."""
import os, sys
sys.path.insert(0, os.path.join(os.path.dirname(os.path.abspath(__file__)), '..'))
from capstone import Cs, CS_ARCH_X86, CS_MODE_32
import run_lift as r


def units():
    """{base: (image, fixups, {address: name})}"""
    game = os.path.join(r._HERE, 'game', 'cd')
    img, b, _, rel, _, _ = r.load_main(game)
    names = r.main_names(img, b)
    out = {b: (bytes(img), rel, dict(names))}
    for t in r.OVL_BASE:
        i, tb, _, trel, ex = r.load_table(game, t, {n: a for a, n in names})
        out[tb] = (bytes(i), trel, dict(ex))
    return out


if __name__ == '__main__':
    a, n = int(sys.argv[1], 16), int(sys.argv[2]) if len(sys.argv) > 2 else 40
    u = units()
    names = {k: v for _, _, x in u.values() for k, v in x.items()}
    b = max(x for x in u if x <= a)
    for i in Cs(CS_ARCH_X86, CS_MODE_32).disasm(u[b][0][a - b:], a, count=n):
        if i.address in names:
            print('%s:' % names[i.address])
        t = [names[int(w, 16)] for w in i.op_str.replace('[', ' ').replace(']', ' ').replace(',', ' ').split()
             if w.startswith('0x') and int(w, 16) in names]
        print('%08X  %s %s%s' % (i.address, i.mnemonic, i.op_str, '   ; ' + t[0] if t else ''))
