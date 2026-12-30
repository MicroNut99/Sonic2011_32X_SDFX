#!/usr/bin/env python3
"""SDFX R19: does every scene's image hold the files its scripts can ask for?
  tools/check_packs.py Data.rsdk <game data dir>
A scene's data pack (part 17 of L<list>S<nnn>.IMG) is what a 900-frame run on the PC opened. A file asked for later - the
Help's pages 5-9 - was in none: the engine's LoadFile fails and the old text or palette stays, without a word. This walks
every scene's bytecode (its own and the global one) for the names given to LoadTextFile, LoadPalette, LoadAnimation and
lists those the pack lacks. In the R19 list only what its scene never asks for in English: the other languages' Help, the
other acts' demos and palettes, the players' files of other acts. (Sprite sheets and effects are other parts of the image: they load at the scene's start.)"""
import os, re, sys, tempfile, glob
sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
import rsdk_pack as rp, scd_report as sr, scan_bytecode as sb, build_game_data as bg
NAMES = {"LoadTextFile": "%s", "LoadPalette": "Data/Palettes/%s", "LoadAnimation": "Data/Animations/%s"}

def strings(code, funcs):
    p, out = 0, []
    while p < len(code):
        op = code[p]; p += 1
        for _ in range(funcs[op][1]):
            t = code[p]; p += 1
            if t == 1:
                m = code[p]; p += 1 + (2 if m else 0) + 1
            elif t == 2: p += 1
            else:
                n = code[p]; p += 1
                b = b''.join((w & 0xFFFFFFFF).to_bytes(4, 'big') for w in code[p:p + n // 4 + 1])[:n]
                p += n // 4 + 1
                out.append((funcs[op][0], b.decode('latin-1').rstrip('\0')))
    return out

def asked(data, scene, cache={}):
    """{(function, path)} of a scene's scripts (scene: its bytecode file's name), the global ones too"""
    funcs = cache.setdefault('f', sb.function_table(os.path.join(os.path.dirname(os.path.abspath(__file__)), '..', 'engine', 'Script.cpp')))
    r = set()
    for f in ('GS000', scene):
        if f not in cache:
            d = data.read('Data/Scripts/ByteCode/%s.bin' % f) if data.has('Data/Scripts/ByteCode/%s.bin' % f) else None
            cache[f] = {(a, NAMES[a] % b) for a, b in strings(sb.decode_ints(d), funcs) if a in NAMES} if d else set()
            assert cache[f] is not None and d, f
        r |= cache[f]
    return r

def pack_names(img):
    d = bg.read_image(img)[17][0]
    with tempfile.NamedTemporaryFile() as t:
        t.write(d); t.flush()
        return {n.lower(): size for n, _, size in rp.Pack(t.name).files}

def main():
    data, gd = sr.Data(sys.argv[1]), sys.argv[2]
    bad = 0; seen = {}
    for img in sorted(glob.glob(os.path.join(gd, 'L*.IMG'))):
        m = re.match(r'L(\d)S(\d+)', os.path.basename(img)); l, p = int(m[1]), int(m[2])
        have = pack_names(img)
        for fn, path in sorted(asked(data, '%sS%03d' % ('PRBS'[l], p & 127))):
            if not data.has(path): continue                       # not in the game either
            full = data.size(path)
            if have.get(path.lower(), -1) < full:
                seen.setdefault((fn, path, 'short' if path.lower() in have else 'missing'), []).append(os.path.basename(img)[:-4]); bad += 1
    for (fn, path, how), v in sorted(seen.items()): print('%-14s %-45s %-8s %3d scenes: %s' % (fn, path, how, len(v), ' '.join(v[:6]) + (' ...' if len(v) > 6 else '')))
    print('%d files lacking' % len(seen))
    return 1 if bad else 0
if __name__ == '__main__': sys.exit(main())
