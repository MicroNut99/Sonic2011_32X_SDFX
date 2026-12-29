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
                    out.append(pix[v * 256 + u])
    return bytes(out)


def main():
    if len(sys.argv) != 3:
        sys.exit(__doc__)
    t = tiles(sr.Data(sys.argv[1]))
    t += bytes(-len(t) % 4096)
    open(sys.argv[2], 'wb').write(t)
    print('    FLR/TTLC.BIN: the title\'s clouds, %d tiles, %d bytes' % (TX * TY, len(t)))


def sky9(floor9, out):
    """R11: FLR/SKY9.BIN - the title's mountains and water for the Genesis's plane B, in the special stages' sky format
    ('SKY2': sdfx/md/sonic_sd.c sky_begin), from FLOOR9.BIN's 'TTL2' part (tools/build_floor.py title_file: the plane's
    names for rows 12-27, its cells, their 15 palette indices - palette line 1) and the planet as 8 sprites (65 cells,
    palette line 2; cd32x/sub_main.c floor_begin's table: columns 0-3 and 4, rows 0-3, 4-7, 8-11, 12). The game draws the
    planet before its clouds - behind them; the Genesis's sprites are behind the 32X's clouds too."""
    import struct
    e = open(floor9, 'rb').read()[0x40000:]
    assert e[:4] == b'TTL2', 'FLOOR9.BIN: no TTL2 part'
    ns = struct.unpack_from('>H', e, 8)[0]
    scol = struct.unpack_from('>15H', e, 42)
    pcol = struct.unpack_from('>15H', e, 12)
    pcells = e[0xB00:0xB00 + 32 * 65]
    sat = b''
    for i in range(8):
        w, h = (4 if i < 4 else 1), (1 if (i & 3) == 3 else 4)
        sat += struct.pack('>4H', 128 - 16 + 32 * (i & 3), (w - 1) << 10 | (h - 1) << 8 | (i + 1 if i < 7 else 0),
                           0x4000 | (1 + ns + (0, 16, 32, 48, 52, 56, 60, 64)[i]), 128 + 280 + (0 if i < 4 else 32))
    names = e[0x300:0x300 + 2 * 16 * 64]
    cells = e[0x1340:0x1340 + 32 * ns]
    f = bytearray(0x8000)
    f[0:4] = b'SKY2'
    for j in range(15):
        struct.pack_into('>H', f, 2 * (32 + 17 + j), scol[j])
        struct.pack_into('>H', f, 2 * (32 + 33 + j), pcol[j])
    at = 0x100
    for addr, data in ((0x0020, cells + pcells), (0xE000 + 12 * 128, names), (0xF800, sat)):   # cell 1 on: the names count from 1
        struct.pack_into('>HH', f, at, addr, len(data) // 2)
        f[at + 4:at + 4 + len(data)] = data
        at += 4 + len(data)
    assert at + 4 <= 0x8000, at
    open(out, 'wb').write(bytes(f))
    print('    FLR/SKY9.BIN: the title\'s mountains and water, %d cells' % ns)


if __name__ == '__main__':
    if len(sys.argv) == 4 and sys.argv[1] == '--sky9':
        sky9(sys.argv[2], sys.argv[3])
    else:
        main()
