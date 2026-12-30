#!/usr/bin/env python3
"""Turn a text drawing into a Windows 3.0 icon.

  python3 -B src/win30/STUDIO/MKICON.PY BEATS.ART BEATS.ICO [--preview OUT.PNG]

The drawing is 32 lines of 32 characters. '.' is transparent; 0-F are the
sixteen standard colors: 0 black 1 navy 2 green 3 teal 4 maroon 5 purple
6 olive 7 light gray 8 gray 9 blue A lime B aqua C red D fuchsia E yellow F white.
Lines that start with ';' are comments. An optional second drawing after a line
'-- mono' uses only 0, F and '.', for two-color screens; without it one is made
from the brightness of the colors. The icon holds 32x32 and 32x16 images in
sixteen and two colors, because 200-line screens show icons 32 by 16.
"""
from pathlib import Path
import argparse
import struct

RGB = [(0, 0, 0), (0, 0, 128), (0, 128, 0), (0, 128, 128), (128, 0, 0), (128, 0, 128), (128, 128, 0), (192, 192, 192),
       (128, 128, 128), (0, 0, 255), (0, 255, 0), (0, 255, 255), (255, 0, 0), (255, 0, 255), (255, 255, 0), (255, 255, 255)]


def read(path):
    parts, rows = [], []
    for line in path.read_text().replace('\r', '').split('\n'):
        if line.startswith(';') or not line.strip():
            continue
        if line.strip().lower() == '-- mono':
            parts.append(rows)
            rows = []
            continue
        rows.append(line)
    parts.append(rows)
    for r in parts:
        if len(r) != 32 or any(len(x) != 32 or set(x.upper())-set('.0123456789ABCDEF') for x in r):
            raise SystemExit(f'{path}: need 32 lines of 32 characters, got {len(r)} lines, widths {sorted({len(x) for x in r})}')
    art = [[None if c == '.' else int(c, 16) for c in x.upper()] for x in parts[0]]
    if len(parts) > 1:
        mono = [[None if c == '.' else 15 if int(c, 16) else 0 for c in x.upper()] for x in parts[1]]
    else:
        mono = [[None if c is None else 15 if sum(RGB[c]) >= 384 else 0 for c in r] for r in art]
    return art, mono


def half(art):
    """32x16 version: of each pair of rows keep the pixel that carries the outline."""
    out = []
    for y in range(0, 32, 2):
        row = []
        for a, b in zip(art[y], art[y+1]):
            row.append(b if a is None else a if b is None else min((a, b), key=lambda c: sum(RGB[c])))
        out.append(row)
    return out


def image(art, bits):
    h = len(art)
    pal = RGB if bits == 4 else [RGB[0], RGB[15]]
    xor = b''
    mask = b''
    for row in reversed(art):
        v = [(0 if c is None else c) if bits == 4 else (0 if c in (None, 0) else 1) for c in row]
        if bits == 4:
            xor += bytes(v[i] << 4 | v[i+1] for i in range(0, 32, 2))
        else:
            xor += struct.pack('>I', int(''.join(map(str, v)), 2))
        mask += struct.pack('>I', int(''.join('1' if c is None else '0' for c in row), 2))
    head = struct.pack('<IiiHHIIiiII', 40, 32, h*2, 1, bits, 0, len(xor)+len(mask), 0, 0, 0, 0)
    return head+b''.join(struct.pack('BBBB', b, g, r, 0) for r, g, b in pal)+xor+mask


def main():
    p = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    p.add_argument('art', type=Path)
    p.add_argument('ico', type=Path)
    p.add_argument('--preview', type=Path, help='also write an enlarged PNG (needs Pillow)')
    a = p.parse_args()
    art, mono = read(a.art)
    images = [(32, 16, image(art, 4)), (16, 16, image(half(art), 4)), (32, 2, image(mono, 1)), (16, 2, image(half(mono), 1))]
    at = 6+16*len(images)
    head = struct.pack('<HHH', 0, 1, len(images))
    for h, colors, data in images:
        head += struct.pack('<BBBBHHII', 32, h, colors, 0, 1 if colors == 16 else 1, 4 if colors == 16 else 1, len(data), at)
        at += len(data)
    a.ico.write_bytes(head+b''.join(d for _, _, d in images))
    if a.preview:
        from PIL import Image
        im = Image.new('RGB', (4*40, 40), (0, 128, 128))
        for k, g in enumerate((art, [r for r in half(art) for _ in (0, 1)], mono, [r for r in half(mono) for _ in (0, 1)])):
            for y, r in enumerate(g):
                for x, c in enumerate(r):
                    if c is not None:
                        im.putpixel((k*40+4+x, 4+y), RGB[c])
        im.resize((640, 160), Image.NEAREST).save(a.preview)


if __name__ == '__main__':
    main()
