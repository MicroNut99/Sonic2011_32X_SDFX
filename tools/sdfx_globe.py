#!/usr/bin/env python3
"""SDFX R17: Little Planet (the D.A. Garden) for turning.

The planet's three pictures (LittlePlanet.gif, 252 x 252 each) are turned and scaled every frame. Read straight from
the sprite sheet a turned row meets a new cache line at nearly every pixel. Here each is kept in blocks of 4 x 4
pixels - a cache line each -, whole and at half and quarter size (averaged: the port's far planet had pixels dropped).

  sdfx_globe.py <Data.rsdk> <out FLR/GLOBE.BIN>

File: 'GL01', words: Ro, Ri (texels x 4: no pixel further out than Ro from the centre 126, 126; none see-through nearer
than Ri), longs: 3 levels' offsets; then level by level the three planets, 256 / 128 / 64 pixels a side: pixel u, v of
one at (v >> 2) * side * 4 + (u >> 2) * 16 + (v & 3) * 4 + (u & 3).
Holds the picture's shapes: not for the repository (the card's folder only).
"""
import sys, struct, os
sys.path.insert(0, os.path.dirname(__file__))
import scd_report as sr, rsdk_pack as rp

def main():
    data = sr.Data(sys.argv[1])
    w, h, pal, pix = rp.gif_decode(data.read('Data/Sprites/DAGarden/LittlePlanet.gif'))
    assert (w, h) == (512, 512)
    ro, ri, lost, lev = 127.5, 1e9, 0, [[], [], []]
    for ox, oy in ((0, 0), (256, 0), (0, 256)):
        a = [[pix[(oy + y) * w + ox + x] if x < 252 and y < 252 else 0 for x in range(256)] for y in range(256)]
        used = sorted({p for r in a for p in r if p})
        for y in range(256):
            for x in range(256):
                d = ((x + .5 - 126) ** 2 + (y + .5 - 126) ** 2) ** .5
                if a[y][x] and d > ro - 1:
                    a[y][x] = 0; lost += 1
                elif not a[y][x]:
                    ri = min(ri, d)
        lev[0].append(a)
        for k in (1, 2):
            s, n, b = lev[k - 1][-1], 256 >> k, []
            for y in range(n):
                row = []
                for x in range(n):
                    q = [s[2 * y + j][2 * x + i] for j in (0, 1) for i in (0, 1)]
                    q = [p for p in q if p]
                    if len(q) < 2:
                        row.append(0); continue
                    c = [sum(pal[p][i] for p in q) / len(q) for i in range(3)]
                    # (one of the block's own colours or the nearest of all: the block's keep the picture's edges clear)
                    def e(p): return sum((pal[p][i] - c[i]) ** 2 * f for i, f in ((0, 3), (1, 4), (2, 2)))
                    m = min(used, key=e); o = min(q, key=e)
                    row.append(o if e(o) < 2.0 * e(m) + 600 else m)
                b.append(row)
            lev[k].append(b)
    body, off = b'', []
    for k in range(3):
        n = 256 >> k
        off.append(32 + len(body))
        for a in lev[k]:
            out = bytearray(n * n)
            for v in range(n):
                for u in range(n):
                    out[(v >> 2) * n * 4 + (u >> 2) * 16 + (v & 3) * 4 + (u & 3)] = a[v][u]
            body += bytes(out)
    hd = b'GL01' + struct.pack('>HHIII', int(ro * 4), int(ri * 4), *off)
    out = hd + bytes(32 - len(hd)) + body
    out += bytes(-len(out) % 4096)
    open(sys.argv[2], 'wb').write(out)
    print('    GLOBE.BIN: %d KB, Ro %.1f Ri %.1f, %d pixels past Ro left out' % (len(out) >> 10, ro, ri, lost))
main()
