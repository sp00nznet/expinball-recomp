#!/usr/bin/env python3
"""Who refers to an address or a string, in MAIN.EXE and the tables: xref.py ADDR|"text" ..."""
import sys
from disas import units
us = units()
for what in sys.argv[1:]:
    try:
        targets = [int(what, 16)]
    except ValueError:
        targets = []
        for b, (img, _, _) in us.items():
            p = img.find(what.encode())
            while p >= 0:
                targets.append(b + img.rfind(b'\0', 0, p) + 1)      # the whole string's start
                p = img.find(what.encode(), p + 1)
    for t in targets:
        hits = []
        for b, (img, rel, _) in us.items():
            hits += ['%X' % r['at'] for r in rel if r['target'] == t]
            hits += ['%s %X' % ('call' if img[p] == 0xE8 else 'jmp', b + p) for p in range(len(img) - 5)
                     if img[p] in (0xE8, 0xE9) and b + p + 5 + int.from_bytes(img[p + 1:p + 5], 'little', signed=True) == t]
        print('%X: %s' % (t, ', '.join(hits)))
