#!/usr/bin/env python3
"""sfloor_floor.py <Data.rsdk> <special stage 1-8> <out.bin> - a special stage's floor as the floor engine holds it
(model/sfloor.h), for the Verilator check and the PC check with the game's own data: the layer's size, the 256 x 256 map
(Init3DFloorBuffer(0): each 16 x 16 tile's entry - the tile, its direction) and the tiles' pixels (the stage's
16x16Tiles.gif, 8 bits a pixel, as the engine's tilesetGFXData). Made from the owner's Data.rsdk at test time: the
output is game data - never commit it.

out.bin: 'SFLF', u8 xsize, u8 ysize, u16 tiles (big-endian), then 65536 u16 map entries (row by row, big-endian),
then tiles x 256 bytes."""
import os, struct, sys

sys.path.insert(0, os.path.join(os.path.dirname(os.path.abspath(__file__)), '..', '..', '..', 'tools'))
import rsdk_pack as rp
import scd_report as sr
from build_floor import chunks, act_layout


def main():
    data = sr.Data(sys.argv[1])
    n = int(sys.argv[2])
    gc = sr.parse_gameconfig(data.read('Data/Game/GameConfig.bin'))
    folder, act = gc['lists'][3][n - 1][0], gc['lists'][3][n - 1][1]
    ch = chunks(data.read(f'Data/Stages/{folder}/128x128Tiles.bin'))
    xs, ys, lay = act_layout(data.read(f'Data/Stages/{folder}/Act{act}.bin'))
    gw, gh, pal, pix = rp.gif_decode(data.read(f'Data/Stages/{folder}/16x16Tiles.gif'))
    ntiles = gh // 16
    out = bytearray(b'SFLF' + struct.pack('>BBH', min(xs, 255), min(ys, 255), ntiles))
    for ey in range(256):
        for ex in range(256):
            row = ey >> 3
            c = lay.get((ex >> 3, row), 0) if row < ys and (ex >> 3) < xs else 0
            e = (c << 6) + (ex & 7) + ((ey & 7) << 3)
            t, d = ch[e] if e < len(ch) else (0, 0)
            out += struct.pack('>H', (t & 1023) | (d & 3) << 10)
    for t in range(ntiles):
        for y in range(16):
            out += bytes(pix[(t * 16 + y) * gw + x] for x in range(16))
    open(sys.argv[3], 'wb').write(out)
    print(f'special stage {n} ({folder}): {xs} x {ys} chunks, {ntiles} tiles')


if __name__ == '__main__':
    main()
