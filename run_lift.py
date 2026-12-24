#!/usr/bin/env python3
"""Extreme Pinball (DOS CD, Digital Extremes / Epic MegaGames 1995) lift driver, the 32-bit half.

MAIN.EXE is a Watcom C program for DOS/4GW. The four tables are programs of
their own, TABLE_A.O32 to TABLE_D.O32, that MAIN loads and links at run time:
an image, the names it needs from MAIN, its fixups, and the names it offers
(MAIN's loader is at 0x413D90). MAIN and the tables are lifted together, each
table at an address of its own (OVL_BASE), and the host has MAIN's loader put
it there.

pcrecomp's LE front end lays MAIN out at LOAD_BASE with every fixup applied;
disasm32 finds the functions, lift32 lifts them with dos=True (int, port I/O,
cli/sti and segment loads call the DOS host, runtime/dos32), and generate.py
writes the chunks. The 16-bit half, EXTREME.EXE and its sound drivers, is
tools/lift16bit.py.

Output goes to src/recomp/gen/, which is gitignored: it is derived from the
game and never distributed.

    py -3 run_lift.py [--game game]
"""
import argparse
import bisect
import hashlib
import json
import os
import struct
import subprocess
import sys
import time

_HERE = os.path.dirname(os.path.abspath(__file__))
_PC = os.path.join(os.environ.get('PCRECOMP') or os.path.join(_HERE, '..', 'pcrecomp'), 'tools')
sys.path.insert(0, os.path.join(_PC, 'lift'))
sys.path.insert(0, os.path.join(_PC, 'le'))

from capstone import Cs, CS_ARCH_X86, CS_MODE_32            # noqa: E402
from generate import (LinearInstruction,                     # noqa: E402
                      linear_disassemble_function, lift_function_linear, write_chunk)
from le_parse import LEImage, _plausible_code, code_pointers, to_pe          # noqa: E402
from lift32 import Lifter                                   # noqa: E402
from recover import recover_functions                       # noqa: E402

# Where the LE objects go in guest memory: above conventional memory and the
# VGA window, as in Theme Park.
LOAD_BASE = 0x400000

# The files this lift knows, byte for byte: the US CD of 1995-10-31.
FILES = {
    'MAIN.EXE': '979b8c8f45963696ad83e973409d8ccbf9e3f85f',
    'TABLE_A.O32': 'c831d32c3b9858ed2787f7928b6f28f3c5100aa2',
    'TABLE_B.O32': '9c99cab5bfb106a3f429f880831f17f745614c7f',
    'TABLE_C.O32': '27b417f9178371d7cb4bc4d582e568f6a8967504',
    'TABLE_D.O32': '09455405530ea8d994f2bc4a539f511b6dc99786',
}
# Where each table's image goes (src/runtime/main.c, ovl_base, agrees): past MAIN and its stack.
OVL_BASE = {'A': 0x500000, 'B': 0x540000, 'C': 0x580000, 'D': 0x5C0000}

# Entries nothing static points at, found by the host's ICALL/ITAIL reports.
FORCED = []

# Functions the host takes over (src/runtime): address -> C name. The host's
# function gets the lifted one, to call or not.
OVERRIDES = {
    0x41A80C: 'xp_entry',           # MAIN's entry: EXTREME.EXE runs first
    0x413D90: 'xp_overlay_load',    # loads TABLE_x.O32
    0x40A940: 'xp_malloc',          # MYMalloc_
    0x40A980: 'xp_free',            # MYFree_
    0x405A2C: 'xp_event',           # takes the next event, or none
    0x40B0B8: 'xp_wait',            # its waits for the beam, timed
    0x40B0CA: 'xp_wait',            # and for the retrace
}


def head_disassemble_function(md, code, cs, start, end, heads):
    """Decode only at disasm32's instruction heads in [start, end): Watcom
    keeps switch tables in the code object, which a linear sweep would decode."""
    lo, hi = bisect.bisect_left(heads, start), bisect.bisect_left(heads, end)
    insns, leaders = [], {start}
    for h in heads[lo:hi]:
        i = next(md.disasm(code[h - cs:h - cs + 16], h, count=1), None)
        if i is None:
            continue
        li = LinearInstruction(i)
        if insns and insns[-1].end_address != h:
            leaders.add(h)
        insns.append(li)
        if li.is_cond_jump or li.is_uncond_jump:
            t = li.get_branch_target()
            if t and start <= t < end:
                leaders.add(t)
            leaders.add(li.end_address)
    return insns, leaders


def close_targets(md, code, cs, ce, fns, heads):
    """Entries for every branch or call target no function covers. disasm32 cuts a function where
    another entry starts, and a jump over the cut (the join after a switch) then has
    nothing to land on. Such an entry runs to the end of the function it lies in."""
    known, headset, work = {a for a, _ in fns}, set(heads), list(fns)
    added = []
    while work:
        new = set()
        for a, e in work:
            insns = head_disassemble_function(md, code, cs, a, e, heads)[0]
            if insns and insns[-1].mnemonic not in ('ret', 'retf', 'iretd', 'jmp'):
                t = insns[-1].end_address                 # runs on past where it was cut
                if t >= e and t not in known and t in headset:
                    new.add(t)
            for i in insns:
                t = i.get_branch_target() if i.mnemonic[0] == 'j' or i.mnemonic == 'call' else None
                if t and cs <= t < ce and t not in known and t in headset and (i.mnemonic == 'call' or not a <= t < e):
                    new.add(t)
        allf = sorted(set(fns) | set(added))
        work = [(t, min([e for a, e in allf if a < t < e] or [min([a for a, _ in allf if a > t] or [ce])])) for t in sorted(new)]
        added += work
        known |= new
    return added


def read_known(game, name):
    data = open(os.path.join(game, name), 'rb').read()
    if hashlib.sha1(data).hexdigest() != FILES[name]:
        sys.exit('run_lift: this is not the %s this lift knows (%s)' % (name, FILES[name]))
    return data


def load_main(game):
    """MAIN.EXE laid out: (image, base, objects, fixups, entry, stack)."""
    le = LEImage(read_known(game, 'MAIN.EXE'))
    img, lo, objs, relocs = le.build(LOAD_BASE)
    return img, lo, objs, relocs, le.entry(objs), le.stack(objs)


def main_names(img, b):
    """[(address, name)] MAIN registers for its tables (0x4086C0-0x408FA0); a name that starts with
    `<- ` is a table's function MAIN looks up, at the variable it keeps it in."""
    img = bytes(img)
    s = lambda a: img[a - b:img.index(b'\0', a - b)].decode('latin1')
    regs, out, want = {}, [], None
    for i in Cs(CS_ARCH_X86, CS_MODE_32).disasm(img[0x4086C0 - b:0x408FA0 - b], 0x4086C0):
        a, _, v = i.op_str.partition(', ')
        if i.mnemonic == 'mov' and v.startswith('0x'):
            regs[a] = int(v, 16)
        elif i.mnemonic == 'mov' and want and v == 'eax':
            out.append((int(a[a.index('0x'):-1], 16), '<- ' + want))
            want = None
        elif i.mnemonic == 'call' and i.op_str == '0x4140fc':
            want = s(regs['edx'])
        elif i.mnemonic == 'call' and i.op_str == '0x414194':
            out.append((regs['ebx'], s(regs['edx'])))
    return out


def load_table(game, t, publics):
    """TABLE_t.O32 linked at OVL_BASE[t], as MAIN's loader (0x413D90) and linker (0x414220) do it:
    u32 image size, u32 image offset, then counted lists: imported names, their fixups (offset, u16
    import | 8000h for absolute), the image's own fixups (offset), and exported names with offsets.
    Returns (image, base, objects, fixups, exports)."""
    d = read_known(game, 'TABLE_%s.O32' % t)
    base = OVL_BASE[t]
    size, at = struct.unpack_from('<II', d, 0)
    img, p = bytearray(d[at:at + size]), 8

    def count():
        nonlocal p
        p += 4
        return struct.unpack_from('<I', d, p - 4)[0]

    imports, relocs, exports = [], [], []
    for _ in range(count()):
        n = d[p]
        imports.append(d[p + 1:p + 1 + n].decode('latin1'))
        p += 1 + n
    for _ in range(count()):
        off, imp = struct.unpack_from('<IH', d, p)
        p += 6
        to = publics[imports[imp & 0x7FFF]]
        v = struct.unpack_from('<I', img, off)[0] + to if imp & 0x8000 else to - (base + off) - 4
        struct.pack_into('<I', img, off, v & 0xFFFFFFFF)
        if imp & 0x8000:
            relocs.append(dict(at=base + off, type=7, target=v))
    for _ in range(count()):
        off = struct.unpack_from('<I', d, p)[0]
        p += 4
        v = struct.unpack_from('<I', img, off)[0] + base
        struct.pack_into('<I', img, off, v)
        relocs.append(dict(at=base + off, type=7, target=v))
    for _ in range(count()):
        n = d[p]
        exports.append((base + struct.unpack_from('<I', d, p + 1 + n)[0], d[p + 1:p + 1 + n].decode('latin1')))
        p += 5 + n
    if p != at:
        sys.exit('run_lift: TABLE_%s.O32: lists end at 0x%X, image at 0x%X' % (t, p, at))
    # Watcom's names: a function ends in _, a variable starts with it. Code first, then strings and
    # data; every function is named, so the code ends with the last one's last ret.
    split = max(a for a, n in exports if not n.startswith('_'))
    ahead = 0
    for i in Cs(CS_ARCH_X86, CS_MODE_32).disasm(bytes(img[split - base:]), split):
        split = i.address + i.size
        if i.mnemonic[0] == 'j' and i.op_str.startswith('0x'):
            ahead = max(ahead, int(i.op_str, 16))
        if i.mnemonic in ('ret', 'jmp') and split > ahead:
            break
    objs = [dict(index=1, addr=base, vsize=split - base, flags=0x2005),
            dict(index=2, addr=split, vsize=base + size - split, flags=0x2003)]
    relocs.sort(key=lambda r: r['at'])
    return img, base, objs, relocs, exports


def write_image(path, img, base, stack):
    with open(path, 'w', newline='\n') as f:
        f.write('/* Extreme Pinball recomp - AUTO-GENERATED from the game: never distribute */\n'
                '#include <stdint.h>\n'
                'const uint32_t recomp_image_base = 0x%08Xu;\n'
                'const uint32_t recomp_image_size = %du;\n'
                'const uint32_t recomp_image_stack = 0x%08Xu;\n'
                'const uint8_t recomp_image[] = {\n' % (base, len(img), stack))
        for i in range(0, len(img), 32):
            f.write(','.join(str(b) for b in img[i:i + 32]) + ',\n')
        f.write('};\n')


def functions(unit, img, lo, objs, relocs, entry, named):
    """One program's functions: ([(start, end)], instruction heads, code bytes, code start, code end)."""
    code_obj = next(o for o in objs if o['flags'] & 0x4)
    cs, ce = code_obj['addr'], code_obj['addr'] + code_obj['vsize']
    code = bytes(img[cs - lo:ce - lo])
    seeds = sorted(set(code_pointers(objs, relocs, img, lo)) | {a for a in named if cs <= a < ce})
    print('[*] %s: %d fixups, code 0x%08X-0x%08X, %d seeds' % (unit, len(relocs), cs, ce, len(seeds)))
    catalog = os.path.join(_HERE, 'analysis', unit + '_funcs.json')
    os.makedirs(os.path.dirname(catalog), exist_ok=True)
    if not os.path.exists(catalog):
        work = os.path.join(_HERE, 'work')
        os.makedirs(work, exist_ok=True)
        pe_path, seed_path = os.path.join(work, unit + '_pe.exe'), os.path.join(work, unit + '_seeds.json')
        open(pe_path, 'wb').write(to_pe(img, lo, objs, relocs, entry))
        json.dump(['0x%x' % s for s in seeds], open(seed_path, 'w'))
        subprocess.run([sys.executable, os.path.join(_PC, 'disasm', 'disasm32.py'), pe_path,
                        '--full', '--seed-functions', seed_path, '--output', catalog],
                       check=True, stdout=subprocess.DEVNULL)
    cat = json.load(open(catalog, encoding='utf-8'))
    fns = sorted((f['address'], min(f['end'], ce)) for f in cat['functions'] if cs <= f['address'] < ce)
    heads = sorted({i['address'] for f in cat['functions'] for b in f['blocks'] for i in b['instructions']})
    del cat
    starts = {a for a, _ in fns}
    # code_pointers keeps only fixups in tables; Watcom code registers
    # callbacks with `mov [x], offset fn` operands, which it leaves out. Take an
    # operand's target too when it starts right after a ret or padding.
    imms = {r['target'] for r in relocs if r['type'] == 7 and cs <= r['at'] < ce and cs < r['target'] < ce
            and code[r['target'] - cs - 1] in (0xC3, 0x90, 0x00, 0xCB)
            and _plausible_code(img, lo, r['target'])}      # the tables' strings lie among their code
    forced = [a for a in FORCED if cs <= a < ce]
    extra = recover_functions(code, cs, ce, fns, forced=sorted(s for s in set(seeds) | imms | set(forced) if s not in starts))
    md = Cs(CS_ARCH_X86, CS_MODE_32)
    md.detail = True
    interior, inside = set(), set()
    for h in heads:
        i = next(md.disasm(code[h - cs:h - cs + 16], h, count=1), None)
        if i is not None:
            interior.update(range(h + 1, h + i.size))
            if h not in starts:
                inside.update(range(h + 1, h + i.size))
    extra = [e for e in extra if e[0] not in interior]
    # disasm32 itself can start a function inside another's instruction: such an entry is
    # dropped, and a function it cut short runs on to where the dropped one ended.
    bogus = {a: e for a, e in fns if a in inside and a not in forced}
    fns = sorted({(a, bogus.get(e, e)) for a, e in fns if a not in bogus} | set(extra))
    joins = close_targets(md, code, cs, ce, fns, heads)
    print('[*] %s: %d functions, %d dropped, %d recovered, %d joins'
          % (unit, len(fns) + len(joins), len(bogus), len(extra), len(joins)))
    return sorted(set(fns) | set(joins)), heads, code, cs, ce


def main():
    ap = argparse.ArgumentParser()
    ap.add_argument('--game', default=os.path.join(_HERE, 'game'))
    ap.add_argument('--split', type=int, default=400)
    args = ap.parse_args()
    game, out = os.path.join(args.game, 'cd'), os.path.join(_HERE, 'src', 'recomp', 'gen')

    img, lo, objs, relocs, entry, stack = load_main(game)
    publics = {n: a for a, n in main_names(img, lo)}
    units = [functions('main', img, lo, objs, relocs, entry, [a for n, a in publics.items() if not n.startswith('<-')])]
    for t in sorted(OVL_BASE):
        timg, tlo, tobjs, trelocs, exports = load_table(game, t, publics)
        units.append(functions('table_' + t.lower(), timg, tlo, tobjs, trelocs, tlo, [a for a, _ in exports]))

    known = {a for fns, *_ in units for a, _ in fns}
    call_pop = {a for fns, _, code, cs, _ in units for a, _ in fns if 0x58 <= code[a - cs] <= 0x5F}
    lifter = Lifter(lifted=known, dos=True, call_pop=call_pop)
    md = Cs(CS_ARCH_X86, CS_MODE_32)
    md.detail = True
    os.makedirs(out, exist_ok=True)
    for fn in os.listdir(out):
        if fn.startswith('recomp_') and fn.endswith('.c'):
            os.remove(os.path.join(out, fn))
    entries, chunk, idx, errors, t0, seen = [], [], 0, 0, time.time(), set()
    for fns, heads, code, cs, ce in units:
        for addr, end in fns:
            if addr in seen:
                continue
            seen.add(addr)
            name = 'sub_%08X' % addr
            try:
                insns, leaders = head_disassemble_function(md, code, cs, addr, end, heads)
                if not insns:
                    insns, leaders = linear_disassemble_function(md, code, cs, addr, end)
                body = (lift_function_linear(lifter, name, insns, leaders, addr) if insns
                        else 'void %s(void) { }\n' % name)
                fn = OVERRIDES.get(addr)
                if fn:
                    body = body.replace('void %s(void)' % name, 'void %s_lifted(void)' % name, 1)
                    body += ('\nvoid %s(void (*lifted)(void));\nvoid %s(void) { %s(%s_lifted); }\n' % (fn, name, fn, name))
                chunk.append((body, addr, name))
            except Exception as e:                              # noqa: BLE001 -- counted
                chunk.append(('/* ERROR %s: %s */\nvoid %s(void) {}\n' % (name, e, name), addr, name))
                errors += 1
            entries.append((addr, name))
            if len(chunk) >= args.split:
                write_chunk(out, idx, chunk)
                idx += 1
                chunk = []
    if chunk:
        write_chunk(out, idx, chunk)
        idx += 1

    with open(os.path.join(out, 'recomp_funcs.h'), 'w', newline='\n') as f:
        f.write('/* Extreme Pinball recomp - AUTO-GENERATED */\n#pragma once\n#include <stdint.h>\n\n')
        for n in sorted({n for _, n in entries}):
            f.write('void %s(void);\n' % n)
    with open(os.path.join(out, 'recomp_dispatch.c'), 'w', newline='\n') as f:
        f.write('/* Extreme Pinball recomp - AUTO-GENERATED */\n'
                '#include "recomp_types.h"\n#include "recomp_funcs.h"\n\n'
                'const recomp_dispatch_entry_t recomp_dispatch_table[] = {\n')
        for a, n in sorted(entries):
            f.write('    { 0x%08Xu, %s },\n' % (a, n))
        f.write('};\nconst uint32_t recomp_dispatch_count = %d;\n' % len(entries))
        f.write('const uint32_t recomp_entry_va = 0x%08Xu;\n' % entry)
    write_image(os.path.join(out, 'image_data.c'), img, lo, stack)

    lines = sum(sum(1 for _ in open(os.path.join(out, fn), encoding='utf-8', errors='replace'))
                for fn in os.listdir(out) if fn.startswith('recomp_'))
    print('=' * 60)
    print('  functions %d   errors %d   files %d   lines %s   %.1fs'
          % (len(entries), errors, idx, format(lines, ','), time.time() - t0))
    print('=' * 60)


if __name__ == '__main__':
    main()
