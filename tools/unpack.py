#!/usr/bin/env python3
"""unpack.py CD [GAMEDIR]: lay out your Extreme Pinball CD (Epic MegaGames, 1995).

CD is an image (.cue with its .bin, a .bin, an .iso), or the drive or a folder with the disc's files.
GAMEDIR/cd gets the game's files, the ones a full installation copies. The BONUS folder holds demos of
other games and stays on the disc.
"""
import os
import re
import sys

_PC = os.environ.get('PCRECOMP') or os.path.join(os.path.dirname(os.path.abspath(__file__)), '..', '..', 'pcrecomp')
sys.path.insert(0, os.path.join(_PC, 'tools', 'assets'))
from iso_peek import Reader, walk                           # noqa: E402

NEEDED = ['EXTREME.EXE', 'MAIN.EXE', 'MDRV000R.MUS', 'MDRV004R.MUS', 'MENU.GFX', 'USER.TXT'] + \
         ['%s_%s.%s' % (n, t, e) for t in 'ABCD' for n, e in (('TABLE', 'O32'), ('TABLE', 'DAT'), ('TABLE', 'PCX'), ('MUSIC', 'PSM'), ('SND', 'BND'))]


class BinReader:
    """iso_peek's Reader on a raw BIN: 2352-byte sectors (mode 1, or mode 2 form 1) holding 2048 of data."""

    def __init__(self, path):
        self.fh = open(path, 'rb')
        self.head = 24 if self.fh.read(16)[15] == 2 else 16

    def read(self, off, size):
        first, last = off // 2048, (off + size + 2047) // 2048
        self.fh.seek(first * 2352)
        raw = self.fh.read((last - first) * 2352)
        data = b''.join(raw[i + self.head:i + self.head + 2048] for i in range(0, len(raw), 2352))
        return data[off - first * 2048:][:size]


def files(src):
    """{NAME: function that reads it} for the files in the disc's root."""
    if os.path.isdir(src):
        return {n.upper(): (lambda p=os.path.join(src, n): open(p, 'rb').read())
                for n in os.listdir(src) if os.path.isfile(os.path.join(src, n))}
    if src.lower().endswith('.cue'):
        m = re.search(r'FILE\s+"([^"]+)"', open(src, encoding='utf-8', errors='replace').read())
        if not m:
            sys.exit('unpack: %s names no BIN' % src)
        src = os.path.join(os.path.dirname(src), os.path.basename(m[1]))
    with open(src, 'rb') as f:
        raw = f.read(12) == b'\0' + b'\xff' * 10 + b'\0'
    r = BinReader(src) if raw else Reader(src)
    return {p.upper(): (lambda o=o, s=s: r.read(o, s)) for p, o, s in walk(r) if '/' not in p and '\\' not in p}


def main():
    src, game = sys.argv[1], sys.argv[2] if len(sys.argv) > 2 else 'game'
    have = files(src)
    missing = [n for n in NEEDED if n not in have]
    if missing:
        sys.exit('unpack: %s is not the Extreme Pinball CD (no %s)' % (src, ', '.join(missing[:4])))
    out = os.path.join(game, 'cd')
    os.makedirs(out, exist_ok=True)
    for n, read in have.items():
        with open(os.path.join(out, n), 'wb') as f:
            f.write(read())
    print('%d files in %s' % (len(have), out))


if __name__ == '__main__':
    main()
