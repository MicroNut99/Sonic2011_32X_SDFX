#!/usr/bin/env python3
"""sdfx_rom.py <boot.bin> <engine.bin> <game data dir> <out .32x> <version text> [--engine-at 0x8000]
       sdfx_rom.py --sav <SONICCD.SAV>      an empty save file (1 KB)

Sonic2011_32X_SDFX: the game as ONE cartridge file for the Mega EverDrive PRO, started from its menu - no Sega CD.
4 MB, the cart laid out as the disc game's loader left the RAM cart:
    0x000000  the cart's head (sdfx/sh2: headers, the 68000's program, the SH2s' resident loader)
    0x007FE0  'SDFX', the engine's, the first scene's and the data pack's lengths, the first scene's fingerprint
    0x008000  the engine (cd32x make ENGINE=1 SDFX=1)
    0x080000  the first scene's image (L0S000.IMG: where the game starts) - later whichever scene is played
    0x300000  the data pack (SCDDATA.PAK) with the loading picture
    0x380000  the acts' Genesis files, from the SD card
    0x3FFC00  the sound core's window: never written, never read as data
The EverDrive puts the whole file into its memory before the console starts, so the game starts without a load; every
other scene comes from the SD card (IMG/, MDG/), copied by the cart's MCU.

The header: "SEGA SSF" (the EverDrive's SSF mapper: its MCU and bank registers), the I/O field and no save RAM entry
as the SD probes that ran on the console (SDCard-DeepStorage, medpro/), and the ROM's end set to the data's own end, so
the 32X's start-up checksum never reads into the sound core's window (a read there is a command)."""
import struct, sys

SCENE, DATA, MDG, CORE = 0x080000, 0x300000, 0x380000, 0x3FFC00

def fnv_words(b, n):
    h = 0x811C9DC5
    for w in struct.unpack('>%dI' % n, b[:4 * n]):
        h = ((h ^ w) * 0x01000193) & 0xFFFFFFFF
    return h

def main():
    if sys.argv[1] == '--sav':
        open(sys.argv[2], 'wb').write(b'\xFF' * 1024)
        return
    a = sys.argv[1:]
    at = 0x8000
    if '--engine-at' in a:
        i = a.index('--engine-at'); at = int(a[i + 1], 0); del a[i:i + 2]
    boot, eng, gd, dst, ver = a
    boot = open(boot, 'rb').read()
    eng = open(eng, 'rb').read()
    scene = open(gd + '/L0S000.IMG', 'rb').read()
    scene += bytes(-len(scene) % 4096)          # as the card's copy (sdfx/build.sh): the MCU's copy takes 4 KB units
    data = open(gd + '/SCDDATA.PAK', 'rb').read()
    if boot[0x100:0x108] != b'SEGA SSF' or boot[0x3C0:0x3CD] != b'SONIC CD SDFX':
        sys.exit('*** %s is not the cart\'s head (sdfx/sh2)' % sys.argv[1])
    if len(boot) > at - 32:
        sys.exit('*** the cart\'s head is %d bytes: over %d' % (len(boot), at - 32))
    if at + len(eng) > SCENE:
        sys.exit('*** the engine is %d bytes: it reaches the scene image (0x080000)' % len(eng))
    if len(scene) > DATA - SCENE or len(scene) < 4096 or scene[:4] != b'SCCB':
        sys.exit('*** L0S000.IMG: %d bytes - not a scene image, or over 2.5 MB' % len(scene))
    if len(data) > MDG - DATA:
        sys.exit('*** SCDDATA.PAK is %d bytes: over 512 KB' % len(data))
    rom = bytearray(0x400000)
    rom[0:len(boot)] = boot
    rom[at - 32:at] = struct.pack('>4s7I', b'SDFX', len(eng), len(scene), len(data), fnv_words(scene, 1024), 0, 0, 0)
    rom[at:at + len(eng)] = eng
    rom[SCENE:SCENE + len(scene)] = scene
    rom[DATA:DATA + len(data)] = data
    end = (DATA + len(data) + 0xFFFF) & ~0xFFFF
    assert end <= MDG
    name = ('SONIC 2011 32X SDFX ' + ver).encode()[:48].ljust(48)
    rom[0x120:0x150] = name
    rom[0x150:0x180] = name
    rom[0x190:0x1A0] = b'J6              '
    rom[0x1A0:0x1A8] = struct.pack('>2I', 0, end - 1)
    rom[0x1B0:0x1BC] = b' ' * 12
    s = 0
    for i in range(0x200, end, 2):
        s += rom[i] << 8 | rom[i + 1]
    rom[0x18E:0x190] = struct.pack('>H', s & 0xFFFF)
    open(dst, 'wb').write(rom)
    print('    %s: 4 MB - head %d, engine %d KB at 0x%X, first scene %d KB, data pack %d KB; ROM end 0x%06X; "%s"'
          % (dst, len(boot), len(eng) >> 10, at, len(scene) >> 10, len(data) >> 10, end - 1, name.decode().strip()))

main()
