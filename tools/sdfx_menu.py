#!/usr/bin/env python3
"""SDFX R14: the menus' background as one picture.

The 2011 game's menus draw four turning wedges of colour (flat faces) and over them the picture of Sonic twice at
half alpha (MenuGfx1 0,0 320x224, at x -4 and x +4, y 8): three whole screens a frame, 215,000 pixels. Every pixel of
the result is  kw * wedge + K : kw 1, 1/2 or 1/4 and K a mix of two of the picture's 10 colours - a static picture
times the wedge. This tool makes that picture: a byte a pixel, the first of four CRAM slots (one a wedge) of the
pixel's class. The 32X then fills a wedge with  map | wedge  and sets the classes' colours (plat_mars.cpp pm_colours)
from the frame's palette: a true blend (the port's dither showed only one of the two Sonics), one pass.

  sdfx_menu.py <Data.rsdk> <out FLR/MENU.BIN>

File: 'MT01', word classes, word stride (328), word lines (224); from 16: a class 4 bytes - first CRAM slot, the two
palette indices (0: none), 0; from 0x100: the map, lines * stride bytes (the stride's last 8 a line: the 320th's).
Holds the picture's shapes: not for the repository (the card's folder only).
"""
import sys, struct
sys.path.insert(0, __import__('os').path.dirname(__file__))
import scd_report as sr, rsdk_pack as rp

STRIDE, LINES, W = 328, 224, 320

def main():
    data = sr.Data(sys.argv[1])
    w, h, pal, pix = rp.gif_decode(data.read('Data/Sprites/Menu/MenuGfx1_EN.gif'))
    used = set()
    for y in range(h):
        for x in range(w):
            if not (x < 320 and y < 224):
                used.add(pix[y * w + x])
    for n in data.names('Data/Sprites/Menu/'):
        if 'MenuGfx2' in n:
            used |= set(rp.gif_decode(data.read(n))[3])
    quads = [q for q in range(4, 256, 4) if not any((q + k) in used for k in range(4))]

    def S(x, y):
        return pix[y * w + x] if 0 <= x < 320 and 0 <= y < 224 else 0
    pairs = {}
    cell = []
    for y in range(LINES):
        for x in range(W):
            p = (S(x + 4, y - 8), S(x - 4, y - 8))      # the first at x -4, the second (on top) at x +4
            pairs[p] = pairs.get(p, 0) + 1
            cell.append(p)

    def feat(p):                                         # (wedge's share, the rest's colour)
        a, b = p
        kw, k = 1.0, (0.0, 0.0, 0.0)
        if a:
            kw, k = 0.5, tuple(c * 0.5 for c in pal[a])
        if b:
            kw, k = kw * 0.5, tuple(c * 0.5 + d * 0.5 for c, d in zip(k, pal[b]))
        return (kw * 255.0,) + k
    cls = [{'members': [p], 'n': n, 'rep': p} for p, n in pairs.items()]
    def dist(a, b):
        fa, fb = feat(a['rep']), feat(b['rep'])
        return sum((x - y) ** 2 for x, y in zip(fa, fb))
    while len(cls) > len(quads):                         # the two closest become one: the commoner's pair stands
        best = None
        for i in range(len(cls)):
            for j in range(i + 1, len(cls)):
                c = dist(cls[i], cls[j]) * min(cls[i]['n'], cls[j]['n'])
                if best is None or c < best[0]:
                    best = (c, i, j)
        _, i, j = best
        a, b = cls[i], cls[j]
        if b['n'] > a['n']:
            a['rep'] = b['rep']
        a['members'] += b['members']
        a['n'] += b['n']
        del cls[j]
    of = {}
    for k, c in enumerate(cls):
        for p in c['members']:
            of[p] = quads[k]
    out = bytearray(b'MT01' + struct.pack('>HHH', len(cls), STRIDE, LINES))
    out += bytes(16 - len(out))
    for k, c in enumerate(cls):
        out += bytes((quads[k], c['rep'][0], c['rep'][1], 0))
    assert len(out) <= 0x100
    out += bytes(0x100 - len(out))
    for y in range(LINES):
        row = bytes(of[cell[y * W + x]] for x in range(W))
        out += row + bytes([row[-1]]) * (STRIDE - W)
    open(sys.argv[2], 'wb').write(out)
    print('menu picture: %d pairs of colours in %d classes (%d free CRAM quads), %d bytes' % (len(pairs), len(cls), len(quads), len(out)))

main()
