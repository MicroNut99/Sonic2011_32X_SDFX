#!/usr/bin/env python3
"""SDFX R17: the Help pages' font, made small on the PC.

The 2011 game keeps one font of 45-pixel letters and shrinks it on the fly to 114/512 (the text) and 192/512 (the
titles) by leaving out pixels: at 320 x 224 a stroke is there or not by chance and the text cannot be read - on the PC's
original at this size too. The owner, 29 Dec: "there is zero reason why the txt cannot be super clear". So the letters are
made for this size: Liberation Sans (SIL Open Font License), whole black pixels, no greys, one clear pixel between two
letters. A character it does not have (the Japanese pages') is the game's own, averaged down, its edges in greys.

  sdfx_help.py <Data.rsdk> <out FLR/HELP.BIN>

File: 'HF01', word letters, 10 bytes 0; then for 114 and for 192: a letter 12 bytes - long the pixels' offset, signed
bytes its place from the pen, bytes width and height, word the pen's step x 512, word 0; the pixels: palette indices (HelpPal1/2: 17-21), 0 see-through.
Holds the game's font: not for the repository (the card's folder only).
"""
import sys, struct, os
sys.path.insert(0, os.path.dirname(__file__))
import scd_report as sr, rsdk_pack as rp
GREYS = ((255, 0), (224, 17), (160, 18), (128, 19), (64, 20), (0, 21))
N, BOLD = 6, 1.35                                  # samples a pixel each way; a little more ink (thin strokes stay dark)
FONT = '/usr/share/fonts/truetype/liberation/LiberationSans-Regular.ttf'
SIZE = {114: (9, 8, 3), 192: (16, 13, 5)}          # letters' size, the base line below the pen, a space's step

def crisp(font, ch, base):                         # -> x0, y0, w, h, step, pixels (or None)
    from PIL import Image, ImageDraw
    im = Image.new('1', (48, 48), 0)
    d = ImageDraw.Draw(im)
    d.fontmode = '1'
    d.text((12, 24), ch, font=font, fill=1, anchor='ls')
    b = im.getbbox()
    if not b:
        return None
    x0, y0, x1, y1 = b
    px = bytes(21 if im.getpixel((x, y)) else 0 for y in range(y0, y1) for x in range(x0, x1))
    return 0, y0 - 24 + base, x1 - x0, y1 - y0, x1 - x0 + 1, px

def main():
    from PIL import ImageFont
    data = sr.Data(sys.argv[1])
    w, h, _, pix = rp.gif_decode(data.read('Data/Sprites/Menu/HelpText.gif'))
    d = data.read('Data/Game/HelpText.bin')
    cs = [struct.unpack('<IHHHHhhh', d[o:o + 18]) for o in range(0, len(d) - 19, 20)]
    head, body, own = b'', b'', 0
    base = 16 + 2 * 12 * len(cs)
    for s in (114, 192):
        f = s / 512.0
        size, line, space = SIZE[s]
        font = ImageFont.truetype(FONT, size)
        none = crisp(font, '\ufffe', line)
        for cid, x, y, cw, ch, px, py, adv in cs:
            u = chr(cid) if 32 < cid < 0x2100 else ''
            g = crisp(font, u, line) if u else None
            if cid in (32, 0xA0):
                g = (0, 0, 1, 1, space, b'\0')
            if g and (cid in (32, 0xA0) or not none or g[5] != none[5]):
                x0, y0, gw, gh, step, bits = g
                head += struct.pack('>IbbBBHH', base + len(body), x0, y0, gw, gh, step * 512, 0)
                body += bits
                continue
            own += 1
            cw += 1; ch += 1                       # (as LoadFontFile)
            x0, y0 = int((px * f) // 1), int((py * f) // 1)
            x1, y1 = -int((-(px + cw) * f) // 1), -int((-(py + ch) * f) // 1)
            gw, gh = min(255, max(1, x1 - x0)), min(255, max(1, y1 - y0))
            xs = [int((((i + .5) / N + x0) / f - px) // 1) for i in range(gw * N)]
            ys = [int((((i + .5) / N + y0) / f - py) // 1) for i in range(gh * N)]
            sm = [[0] * gw for _ in range(gh)]
            for j, v in enumerate(ys):
                if 0 <= v < ch and y + v < h:
                    r, row = (y + v) * w + x, sm[j // N]
                    for i, u in enumerate(xs):
                        if 0 <= u < cw and x + u < w and pix[r + u] == 21:
                            row[i // N] += 1
            head += struct.pack('>IbbBBHH', base + len(body), max(-128, min(127, x0)), max(-128, min(127, y0)), gw, gh, max(0, adv) * s, 0)
            for row in sm:
                for c in row:
                    l = 255 * (1 - min(1.0, BOLD * c / (N * N)))
                    body += bytes([min(GREYS, key=lambda g: abs(g[0] - l))[1]])
    out = b'HF01' + struct.pack('>H', len(cs)) + bytes(10) + head + body
    out += bytes(-len(out) % 4096)
    open(sys.argv[2], 'wb').write(out)
    print('    HELP.BIN: %d letters (%d of the game\'s own), %d KB' % (len(cs), own // 2, len(out) >> 10))
main()
