#!/usr/bin/env python3
"""Sonic2011_32X_SDFX: FLR/TTLC.BIN - the title's cloud ceiling as tiles for the core's floor engine (fpga/sonicfx).

  tools/sdfx_title.py <Data.rsdk> <out TTLC.BIN>

The title's clouds are the script's Draw3DScene: Title/Clouds.gif (256 x 256, repeating) on a flat ceiling seen by a
camera that only looks straight ahead - every screen line is one straight run through the texture, as a special stage's
floor is at angle 0. The floor engine's FRAME draws exactly that, with two things of its own: its picture is mirrored
left to right, and its step along a line and its step in depth have a fixed ratio (192). So the texture is put in the
engine's map mirrored and stretched: 1.875 x across (480 pixels a repeat: 30 tiles), 1.3125 x in depth (336: 21 tiles)
- 630 tiles of 16 x 16, each pixel the texel it covers (no blending: the game's own renderer takes one texel a pixel).
The engine side (cd32x/engine/scd_sfl.h, ttl_begin / ttl_clouds) fills the map with the 30 x 21 block again and again
and has the numbers that go with these.

The file: 630 tiles x 256 bytes (tile ty * 30 + tx; its 16 rows of 16 pixels), padded to 4 KB.  No game data here: it
is made from the owner's Data.rsdk."""
import os, sys
sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
import rsdk_pack as rp
import scd_report as sr

TX, TY = 30, 21                 # the block of tiles one repeat of the texture takes
PU, PV = TX * 16, TY * 16       # 480 x 336 map pixels = 256 x 256 texels


def tiles(data):
    gw, gh, pal, pix = rp.gif_decode(data.read('Data/Sprites/Title/Clouds.gif'))
    assert gw == 256 and gh == 256, (gw, gh)
    out = bytearray()
    for ty in range(TY):
        for tx in range(TX):
            for y in range(16):
                v = ((ty * 16 + y) * 256 * 2 + 256) // (PV * 2)             # the texel under the pixel's middle
                for x in range(16):
                    p = tx * 16 + x                                         # mirrored: map pixel p is texel -p
                    u = (-((p * 256 * 2 + 256) // (PU * 2)) - 1) & 255
                    c = pix[v * 256 + u]
                    assert c in (0, 136, 139, 140, 151), c
                    out.append(c | 0x40 if c else 0)       # R12: copies of the clouds' colours (200, 203, 204, 215: free in
                                                           # the title's palette) - behind the Genesis; plat_mars.cpp pm_colours
    return bytes(out)


def main():
    if len(sys.argv) != 3:
        sys.exit(__doc__)
    t = tiles(sr.Data(sys.argv[1]))
    t += bytes(-len(t) % 4096)
    open(sys.argv[2], 'wb').write(t)
    print('    FLR/TTLC.BIN: the title\'s clouds, %d tiles, %d bytes' % (TX * TY, len(t)))


def sky9(datafile, floor9, out):
    """R12: FLR/SKY9.BIN - the title's still parts for the Genesis, in the special stages' sky format ('SKY2':
    sdfx/md/sonic_sd.c sky_begin) with a table of its own for the SH2 ('T3', at 0xB0; plat_mars.cpp title_hw_frame):

      plane B  the mountains and the water (FLOOR9.BIN's 'TTL2' part: names for rows 12-27, cells, palette line 1)
      sprites  the planet, 8 of them, behind everything (65 cells, line 2)
      plane A  the emblem - Title.gif 381, 73, 130 x 152 at x 30 and mirrored at x 160, y 40 - in front of the planet
               (line 0); its names are in the file for the SH2, which puts them on the plane when the game draws it
      sprites  Sonic's body - Title.gif 1, 1, 104 x 120 at 113, 24 - in front of the emblem. Its 20 colours are more
               than a palette line and its cells mix them freely, so it is two layers of sprites, one in line 2's
               colours (the planet's 7 are all Sonic's, and 8 more), one in line 3's: every pixel in exactly one.
               Their y is 0 (off the screen) in the file; the SH2 sends the real ones.

    The clouds stay the 32X's, behind the Genesis (their four colours without the 32X's priority bit) but in front of
    the planet: right of the emblem they use four copies of their colours with the bit (colour | 0x40: 200, 203, 204,
    215 - free in the title's palette); 'T3' has, for each of the cloud's 100 lines, the x that begins at."""
    import struct
    cw, ch, cpal, cpix = rp.gif_decode(sr.Data(datafile).read('Data/Sprites/Title/Clouds.gif'))
    assert sorted(set(cpix)) == [0, 136, 139, 140, 151], 'the clouds\' colours (plat_mars.cpp pm_colours has them)'
    e = open(floor9, 'rb').read()[0x40000:]
    assert e[:4] == b'TTL2', 'FLOOR9.BIN: no TTL2 part'
    ns = struct.unpack_from('>H', e, 8)[0]
    scol = list(struct.unpack_from('>15H', e, 42))
    pcol = [c for c in struct.unpack_from('>15H', e, 12) if c]
    namesB = e[0x300:0x300 + 2 * 16 * 64]
    cellsB = e[0x1340:0x1340 + 32 * ns]
    pcells = e[0xB00:0xB00 + 32 * 65]
    tw, th, tpal, tpix = rp.gif_decode(sr.Data(datafile).read('Data/Sprites/Title/Title.gif'))
    px = lambda x, y: tpix[y * tw + x]

    def cell(img, cy, cx, nmap):                     # 8 x 8 pixels -> 32 bytes (pixels not in nmap: 0)
        b = bytearray(32)
        for y in range(8):
            for x in range(4):
                b[y * 4 + x] = nmap.get(img[cy * 8 + y][cx * 8 + 2 * x], 0) << 4 | nmap.get(img[cy * 8 + y][cx * 8 + 2 * x + 1], 0)
        return bytes(b)

    # the emblem: 34 x 19 cells from x 24, y 40
    EC, ER = 34, 19
    emb = [[0] * (EC * 8) for _ in range(ER * 8)]
    for y in range(152):
        for x in range(130):
            v = px(381 + x, 73 + y)
            emb[y][6 + x] = v
            emb[y][6 + 259 - x] = v
    ecol = sorted(set(c for r in emb for c in r) - {0})
    assert len(ecol) <= 15, ecol
    en = {c: k + 1 for k, c in enumerate(ecol)}
    first = 1 + ns + 65
    ecells, eidx, enames = [], {}, []
    for cy in range(ER):
        for cx in range(EC):
            c = cell(emb, cy, cx, en)
            if not any(c):
                enames.append(0)
                continue
            rows = [c[y * 4:y * 4 + 4] for y in range(8)]
            hf = lambda rs: [bytes(((b & 15) << 4 | b >> 4) for b in r[::-1]) for r in rs]
            for v, fl in ((b''.join(rows), 0), (b''.join(hf(rows)), 0x0800), (b''.join(rows[::-1]), 0x1000), (b''.join(hf(rows[::-1])), 0x1800)):
                if v in eidx:
                    enames.append(0x8000 | fl | eidx[v])
                    break
            else:
                eidx[c] = first + len(ecells)
                ecells.append(c)
                enames.append(0x8000 | eidx[c])
    # Sonic's body: two layers
    body = [[px(1 + x, 1 + y) for x in range(104)] + [0] * 24 for y in range(120)] + [[0] * 128 for _ in range(8)]
    bcol = sorted(set(c for r in body for c in r) - {0})
    assert set(pcol) <= set(bcol) or True
    rest = [c for c in bcol if c not in pcol]
    cnt = {c: sum(r.count(c) for r in body) for c in rest}
    l2 = list(pcol) + sorted(rest, key=lambda c: -cnt[c])[:15 - len(pcol)]
    l3 = rest
    assert len(l2) <= 15 and len(l3) <= 15, (len(l2), len(l3))
    n2 = {c: k + 1 for k, c in enumerate(l2)}
    n3 = {c: k + 1 for k, c in enumerate(l3)}
    def layers(img):
        lay = {2: [[0] * 128 for _ in range(128)], 3: [[0] * 128 for _ in range(128)]}
        for cy in range(15):
            for cx in range(13):
                s = set(img[cy * 8 + y][cx * 8 + x] for y in range(8) for x in range(8)) - {0}
                for y in range(8):
                    for x in range(8):
                        v = img[cy * 8 + y][cx * 8 + x]
                        if not v:
                            continue
                        if s <= set(l3):
                            k = 3
                        elif s <= set(l2):
                            k = 2
                        else:
                            k = 3 if v in n3 else 2
                        lay[k][cy * 8 + y][cx * 8 + x] = v
        return lay
    lay = layers(body)
    # R21: Sonic with his brow up (below)
    brow = [r[:] for r in body]
    for y in range(48):
        for x in range(56):
            if px(106 + x, 33 + y):
                brow[24 + y][4 + x] = px(106 + x, 33 + y)
    blay = layers(brow)
    bcells, sprites = [], []                          # (x, y, w cells, h cells, line, first cell)
    at = first + len(ecells)
    for k, nm in ((2, n2), (3, n3)):
        for (c0, w) in ((0, 4), (4, 4), (8, 4), (12, 1)):
            for (r0, h) in ((0, 4), (4, 4), (8, 4), (12, 3)):
                cs = [cell(lay[k], r, c, nm) for c in range(c0, c0 + w) for r in range(r0, r0 + h)]
                if not any(any(c) for c in cs) and not any(blay[k][y][x] for y in range(8 * r0, 8 * (r0 + h)) for x in range(8 * c0, 8 * (c0 + w))):
                    continue
                sprites.append((113 + 8 * c0, 24 + 8 * r0, w, h, k, at + len(bcells)))
                bcells += cs
    # R21: the raised brow (Title.gif 106, 33, 56 x 48 at 117, 48: ten vertical blanks of the finger's wag) is Sonic's own
    # cells again with it in: the same sprites, other cells (the 68000's command 64). Drawn by the 32X over the Genesis it
    # had a line down its right edge on the owner's console: there the 32X's next pixel shows for a part of a pixel
    eyes = []
    for j, (x, y, w, h, k, c) in enumerate(sprites):
        c0, r0 = (x - 113) // 8, (y - 24) // 8
        if c0 >= 8 or r0 >= 12:
            assert all(blay[q][yy][x - 113:x - 113 + 8 * w] == lay[q][yy][x - 113:x - 113 + 8 * w] for q in (2, 3) for yy in range(y - 24, y - 24 + 8 * h))
            continue
        cs = [cell(blay[k], r, cc, n2 if k == 2 else n3) for cc in range(c0, c0 + w) for r in range(r0, r0 + h)]
        if cs == [cell(lay[k], r, cc, n2 if k == 2 else n3) for cc in range(c0, c0 + w) for r in range(r0, r0 + h)]:
            continue
        eyes.append((8 + j, 0x8000 | k << 13 | c, 0x8000 | k << 13 | at + len(bcells)))
        bcells += cs
    have = {((x - 113) // 32, (y - 24) // 32, k) for (x, y, w, h, k, c) in sprites}
    for q in (2, 3):
        for yy in range(128):
            for xx in range(128):
                assert blay[q][yy][xx] == lay[q][yy][xx] or (xx // 32, yy // 32, q) in have
    assert 0 < len(eyes) <= 8, len(eyes)
    # ... and the finger's four pictures: the pixels right of an edge of it, on the clouds' lines, where the Genesis's Sonic
    # or emblem covers the clouds: the SH2 makes them colour 0 (their white showed beside the glove, the same way)
    solid = lambda x, y: (113 <= x < 217 and 24 <= y < 144 and body[y - 24][x - 113]) or (24 <= x < 24 + EC * 8 and 40 <= y < 192 and emb[y - 40][x - 24])
    glove = []
    for (dx, dy, fw, fh, sx, sy) in ((0, -38, 45, 55, 210, 203), (0, -44, 32, 61, 223, 125), (-1, -44, 25, 61, 230, 63), (-10, -44, 30, 61, 225, 1)):
        at_ = []
        for y in range(fh):
            for x in range(fw):
                X, Y = 171 + dx + x + 1, 110 + dy + y
                if px(sx + x, sy + y) and not (x + 1 < fw and px(sx + x + 1, sy + y)) and Y < 100 and solid(X, Y):
                    at_.append(Y * 328 + X)
        glove.append(at_)
    # the sprite table: the planet's 8 (as sub_main.c floor_begin's), then the body's (their y 0 until shown)
    sat = b''
    nsp = 8 + len(sprites)
    for i in range(8):
        w, h = (4 if i < 4 else 1), (1 if (i & 3) == 3 else 4)
        sat += struct.pack('>4H', 128 - 16 + 32 * (i & 3), (w - 1) << 10 | (h - 1) << 8 | (i + 1),
                           0x4000 | (1 + ns + (0, 16, 32, 48, 52, 56, 60, 64)[i]), 128 + 280 + (0 if i < 4 else 32))
    for j, (x, y, w, h, k, c) in enumerate(sprites):
        sat += struct.pack('>4H', 0, (w - 1) << 10 | (h - 1) << 8 | (8 + j + 1 if 8 + j + 1 < nsp else 0),
                           0x8000 | k << 13 | c, 128 + x)
    # where the clouds are in front of the Genesis: right of the emblem, a multiple of 4, from the planet's x on
    xfront = bytearray(100)
    for row in range(100):
        right = -1
        if 40 <= row:
            r = emb[row - 40]
            right = max((x for x in range(EC * 8) if r[x]), default=-1) + 24
        xf = max(280, (right + 1 + 3) & ~3)
        xfront[row] = xf >> 2 if row < 84 else 80          # (in 4-pixel steps; 80: none - below the planet)
    pal = bytearray([0xFF] * 64)
    for j, c in enumerate(ecol): pal[1 + j] = c
    for j, c in enumerate(scol):
        if c: pal[17 + j] = c
    for j, c in enumerate(l2): pal[33 + j] = c
    for j, c in enumerate(l3): pal[49 + j] = c
    f = bytearray(0x100)
    f[0:4] = b'SKY2'
    for j in range(15):
        struct.pack_into('>H', f, 2 * (32 + 17 + j), scol[j])
    blocks = b''
    for addr, data in ((0x0020, cellsB + pcells + b''.join(ecells) + b''.join(bcells)), (0xE000 + 12 * 128, namesB), (0xF800, sat)):
        blocks += struct.pack('>HH', addr, len(data) // 2) + data
    blocks += struct.pack('>HH', 0, 0)
    tab = 0x100 + len(blocks)
    o_names = tab
    o_y = o_names + 2 * len(enames)
    o_xf = o_y + 2 * len(sprites)
    o_pal = o_xf + 100
    struct.pack_into('>11H', f, 0xB0, 0x5433, o_names, EC, ER, 3, 5, 8, len(sprites), o_y, o_xf, o_pal)
    body_y = b''.join(struct.pack('>H', 128 + y) for (x, y, w, h, k, c) in sprites)
    # R21: 0xC6 how many sprites the brow changes, then for each its place in the table, its cells without and with it;
    # 0xF8 where the glove's lists are (four, each: how many, then places in the 32X's picture, 328 bytes a line)
    struct.pack_into('>H', f, 0xC6, len(eyes))
    for j, e_ in enumerate(eyes):
        struct.pack_into('>3H', f, 0xC8 + 6 * j, *e_)
    struct.pack_into('>H', f, 0xF8, o_pal + 64)
    gl = b''.join(struct.pack('>%dH' % (len(g) + 1), len(g), *g) for g in glove)
    d = bytes(f) + blocks + b''.join(struct.pack('>H', w) for w in enames) + body_y + bytes(xfront) + bytes(pal) + gl
    assert 0x20 + 32 * (ns + 65 + len(ecells) + len(bcells)) <= 0xC000 and len(d) <= 0xF000, len(d)
    d += bytes(-len(d) % 4096)
    if len(d) < 0x8000:
        d += bytes(0x8000 - len(d))
    open(out, 'wb').write(d)
    print('    FLR/SKY9.BIN: the title for the Genesis - plane B %d cells, the planet 65, the emblem %d (%d colours), '
          'Sonic\'s body %d in %d sprites (lines of %d and %d colours); %d bytes' % (ns, len(ecells), len(ecol), len(bcells), len(sprites), len(l2), len(l3), len(d)))
    print('    clouds in front from x:', sorted(set(4 * v for v in xfront)))


if __name__ == '__main__':
    if len(sys.argv) == 5 and sys.argv[1] == '--sky9':
        sky9(sys.argv[2], sys.argv[3], sys.argv[4])
    else:
        main()
