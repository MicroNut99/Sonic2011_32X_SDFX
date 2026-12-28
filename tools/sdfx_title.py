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


if __name__ == '__main__':
    main()
