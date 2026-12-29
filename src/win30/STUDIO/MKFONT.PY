#!/usr/bin/env python3
"""Turn MINIFONT.ART into MINIFONT.H: letters five rows high and pictures seven rows high.

  python3 MKFONT.PY           write MINIFONT.H
  python3 MKFONT.PY --check   only compare
"""
from pathlib import Path
import sys
HERE = Path(__file__).resolve().parent


def main():
    glyphs = {}
    for block in (HERE/'MINIFONT.ART').read_text(encoding='ascii').replace('\r', '').split('\n\n'):
        rows = [r for r in block.split('\n') if r and not (r.startswith("; "))]
        if not rows:
            continue
        key, rows = rows[0].split()[0], rows[1:]
        code = int(key[1:]) if key[0] == '\\' and len(key) > 1 else ord(key)
        wide = max(len(r) for r in rows)
        assert wide <= 16 and len(rows) == (7 if code < 32 else 5), key
        glyphs[code] = (wide, [int(r.ljust(wide, '.').ljust(16, '.').replace('#', '1').replace('.', '0'), 2) for r in rows])
    letters = [glyphs.get(c, glyphs[ord('?')]) for c in range(33, 96)]
    pics = [glyphs[c] for c in range(1, 1+sum(c < 32 for c in glyphs))]
    out = ['/* Made by MKFONT.PY from MINIFONT.ART. Bit 15 is the left pixel. */',
           '#define MINI_PICS %d' % len(pics),
           'static BYTE miniWide[63] = {%s};' % ','.join(str(w) for w, _ in letters),
           'static WORD miniRow[63][5] = {']
    out += [' {%s},' % ','.join('0x%04x' % r for r in rows) for _, rows in letters]
    out += ['};', 'static BYTE picWide[MINI_PICS] = {%s};' % ','.join(str(w) for w, _ in pics), 'static WORD picRow[MINI_PICS][7] = {']
    out += [' {%s},' % ','.join('0x%04x' % r for r in rows) for _, rows in pics] + ['};', '']
    data = '\r\n'.join(out).encode('ascii')
    if '--check' in sys.argv:
        sys.exit(0 if (HERE/'MINIFONT.H').read_bytes() == data else 'MINIFONT.H is out of date')
    (HERE/'MINIFONT.H').write_bytes(data)


main()
