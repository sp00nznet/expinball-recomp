#!/usr/bin/env python3
"""Disassemble a 16-bit image: disas16.py xt|mlpr|sb ADDR [COUNT] (image-relative, hex)."""
import os, sys
sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
import lift16bit as l
im = l.Image(sys.argv[1], os.path.join(l.DATA, l.IMAGES[sys.argv[1]]))
a, n = int(sys.argv[2], 16), int(sys.argv[3]) if len(sys.argv) > 3 else 40
while n and a < len(im.img):
    i = im.decode(0, a)
    if i is None:
        print('%04X  ?? %02X' % (a, im.img[a])); a += 1; n -= 1; continue
    ops = ', '.join(repr(o) for o in (i.op1, i.op2) if o is not None)
    print('%04X  %s %s%s' % (a, i.mnemonic, ops, '  ;reloc' if any(a <= r < a + i.length for r in im.reloc_at) else ''))
    a += i.length; n -= 1
