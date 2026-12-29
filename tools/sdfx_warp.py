#!/usr/bin/env python3
"""Sonic2011_32X_SDFX: engine/WarpCells.inc - the time warp's noise as Genesis cells (cd32x/engine/plat_mars.cpp,
warp_frame).

  tools/sdfx_warp.py <Data.rsdk> <out WarpCells.inc>

The Time Warp object fills the screen with 32 x 32 pictures of noise: 14 of them in Global/Items3.gif, at (83, 0) down
to (83, 224) and (115, 0) down to (115, 160) - the script's own frames. The acts' sprite packs hold them too, but in
whatever colours the act's palette lines had left (the nearest ones: olive and grey in Palmtree Panic); here they get
their own colours. Each picture becomes 16 cells in a sprite's order (down the columns), pixel value 1 + the place of
its palette index in the list of the indices the 14 pictures use (at most 15; the pictures have no see-through pixel).

The file: WARP_NIDX, warpIdx[] (the engine palette indices), warpCells[] (14 x 16 cells x 16 words). Made from the
owner's Data.rsdk: not published (the engine/ folder is not in the repository)."""
import os, sys
sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
import rsdk_pack as rp
import scd_report as sr

FRAMES = [(83, 32 * k) for k in range(8)] + [(115, 32 * k) for k in range(6)]


def main():
    if len(sys.argv) != 3:
        sys.exit(__doc__)
    gw, gh, pal, pix = rp.gif_decode(sr.Data(sys.argv[1]).read('Data/Sprites/Global/Items3.gif'))
    idx = sorted({pix[(sy + y) * gw + sx + x] for sx, sy in FRAMES for y in range(32) for x in range(32)})
    assert 0 not in idx and len(idx) <= 15, idx
    words = []
    for sx, sy in FRAMES:
        for cx in range(4):
            for cy in range(4):
                for y in range(8):
                    row = [1 + idx.index(pix[(sy + cy * 8 + y) * gw + sx + cx * 8 + x]) for x in range(8)]
                    words.append(row[0] << 12 | row[1] << 8 | row[2] << 4 | row[3])
                    words.append(row[4] << 12 | row[5] << 8 | row[6] << 4 | row[7])
    with open(sys.argv[2], 'w') as f:
        f.write('// made by tools/sdfx_warp.py from the game\'s data. Do not edit, do not publish.\n')
        f.write('#define WARP_NIDX %d\n' % len(idx))
        f.write('static const unsigned char warpIdx[WARP_NIDX] = { %s };\n' % ', '.join(map(str, idx)))
        f.write('static const unsigned short warpCells[%d] = {\n' % len(words))
        for i in range(0, len(words), 16):
            f.write('    ' + ', '.join('0x%04X' % w for w in words[i:i + 16]) + ',\n')
        f.write('};\n')
    print('    engine/WarpCells.inc: %d pictures, %d colours, %d words' % (len(FRAMES), len(idx), len(words)))


if __name__ == '__main__':
    main()
