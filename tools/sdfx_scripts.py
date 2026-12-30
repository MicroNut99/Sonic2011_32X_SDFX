#!/usr/bin/env python3
"""SDFX R21: the game's own scripts, changed in two places. For the scenes' images only: the engine and the owner's
Data.rsdk stay as they are.

  sdfx_scripts.py <Data.rsdk> <out .rsdk>       the pack with these in it: for tools/build_game_data.py

1. The Main Menu's SOUNDTRACK page (PS001.bin, its last object) with all four soundtracks. The owner (29 Dec 2026, on the
   console): "there are only two choices for music" - the 2011 game's page has JP and US; the 1993 pair could only be
   reached in the Options Menu. Two rows, 2011 and 1993, JP and US in each. Up / down: the year, left / right: the
   country, A or START: play it and keep it (the save's slots 38 and 46), then EngineCallback 63 (the cart is told the
   year). Its year labels are drawn into the menu sheet's free part.
2. The title's Sonic (PS000.bin, object 2): EngineCallback 64 before his finger is drawn, and his raised brow only if that
   asks for it (cd32x/engine/scd_menus.cpp mn_title_finger has why).

A sub that changes is written again behind the scene's own code, and its object's address with it. Holds the game's data:
never the repository."""
import io, os, re, struct, sys
HERE = os.path.dirname(os.path.abspath(__file__)); sys.path.insert(0, HERE)
import rsdk_pack as rp, scan_bytecode as sb
SCRIPT = os.path.join(HERE, '..', 'engine', 'Script.cpp'); NAME = 'Data/Scripts/ByteCode/PS001.bin'; OBJ = 10; TITLE = 'Data/Scripts/ByteCode/PS000.bin'
FUNCS = {n: (i, a) for i, (n, a) in reversed(list(enumerate(f[:2] for f in sb.function_table(SCRIPT))))}
VARS = {n: i for i, n in reversed(list(enumerate(sb.variable_table(SCRIPT))))}
T = ['VAR_TEMPVALUE%d' % i for i in range(8)]

class Sub:
    """one script sub: a line an instruction, If.. / else / endif nested as the engine reads them"""
    def __init__(self): self.code, self.jumps, self.open = [], [], []
    def word(self, a):
        if re.fullmatch(r'-?\d+', str(a)): return [2, int(a)]
        m = re.fullmatch(r'(\w+)(?:\[([+-]?)(\d+)\])?', a)
        return [1, 0, VARS[m[1]]] if m[3] is None else [1, {'': 1, '+': 2, '-': 3}[m[2]], 0, int(m[3]), VARS[m[1]]]
    def line(self, s):
        f, _, a = s.strip().partition(' '); a = [x.strip() for x in a.split(',')] if a else []
        if f.startswith('If'): self.open.append(len(self.jumps)); self.jumps += [None, None]; a.insert(0, self.open[-1])
        i, n = FUNCS[f]; assert n == len(a), s
        self.code.append(i)
        for x in a: self.code += self.word(x)
        here = len(self.code)                              # (a jump's place counts from the sub's start)
        if f == 'else': self.jumps[self.open[-1]] = here
        if f == 'endif':
            k = self.open.pop()
            if self.jumps[k] is None: self.jumps[k] = here - 1    # (a false If goes to its endif: that one takes it off the stack)
            self.jumps[k + 1] = here                              # (an else has done that already)
    def text(self, s):
        for l in s.strip().split('\n'):
            if l.strip(): self.line(l)
        return self

def main_sub():
    return Sub().text('''
IfEqual VAR_OBJECTSTATE, 3
  IfGreater VAR_OBJECTVALUE0, 0
    Equal VAR_OBJECTALPHA, VAR_OBJECTVALUE0
    Sub VAR_OBJECTVALUE0, 8
  else
    Equal VAR_OBJECTTYPE, 0
    Equal VAR_OBJECTSTATE[-1], 3
''' + ''.join('    Equal VAR_OBJECTSTATE[%d], 1\n' % i for i in (34, 35, 36, 37, 38, 39, 40, 41, 42, 33)) + '''
    Equal VAR_OBJECTPROPERTYVALUE[33], 5
  endif
endif
IfEqual VAR_OBJECTSTATE, 2
  IfLower VAR_OBJECTANIMATIONTIMER, 30
    Inc VAR_OBJECTANIMATIONTIMER
  else
    Equal VAR_OBJECTANIMATIONTIMER, 0
    Equal VAR_OBJECTSTATE, 3
    PlayMusic VAR_GLOBAL[109]
  endif
endif
IfEqual VAR_OBJECTSTATE, 1
  Equal VAR_TEMPVALUE0, 0
  IfEqual VAR_KEYPRESSLEFT, 1
    Xor VAR_TEMPVALUE0, 1
  endif
  IfEqual VAR_KEYPRESSRIGHT, 1
    Xor VAR_TEMPVALUE0, 1
  endif
  IfEqual VAR_KEYPRESSUP, 1
    Xor VAR_TEMPVALUE0, 2
  endif
  IfEqual VAR_KEYPRESSDOWN, 1
    Xor VAR_TEMPVALUE0, 2
  endif
  IfGreater VAR_TEMPVALUE0, 0
    Xor VAR_OBJECTVALUE1, VAR_TEMPVALUE0
    PlaySfx 23, 0
  endif
  Equal VAR_CHECKRESULT, 0
  IfEqual VAR_KEYPRESSSTART, 1
    Equal VAR_CHECKRESULT, 1
  endif
  IfEqual VAR_KEYPRESSBUTTONA, 1
    Equal VAR_CHECKRESULT, 1
  endif
  IfEqual VAR_CHECKRESULT, 1
    Equal VAR_TEMPVALUE0, VAR_OBJECTVALUE1
    And VAR_TEMPVALUE0, 1
    Equal VAR_GLOBAL[109], VAR_TEMPVALUE0
    Equal VAR_SAVERAM[38], VAR_TEMPVALUE0
    Equal VAR_TEMPVALUE0, VAR_OBJECTVALUE1
    ShR VAR_TEMPVALUE0, 1
    Equal VAR_SAVERAM[46], VAR_TEMPVALUE0
    Inc VAR_OBJECTSTATE
    StopMusic
    PlaySfx 27, 0
    WriteSaveRAM
    EngineCallback 63
  else
    IfEqual VAR_KEYPRESSBUTTONB, 1
      Equal VAR_OBJECTVALUE0, 248
      Equal VAR_OBJECTSTATE, 3
      PlayStageSfx 1, 0
    endif
  endif
endif
IfEqual VAR_OBJECTSTATE, 0
  Equal VAR_OBJECTVALUE1, 0
  IfNotEqual VAR_SAVERAM[46], 0
    Equal VAR_OBJECTVALUE1, 2
  endif
  Add VAR_OBJECTVALUE1, VAR_GLOBAL[109]
  IfLower VAR_OBJECTVALUE0, 256
    Equal VAR_OBJECTALPHA, VAR_OBJECTVALUE0
    Add VAR_OBJECTVALUE0, 6
  else
    Equal VAR_OBJECTVALUE0, 0
    Equal VAR_OBJECTALPHA, 255
    Inc VAR_OBJECTSTATE
  endif
endif
End
''')

LABEL, JP, US, ROW = -92, -14, 62, (3, 32)      # from the screen's middle: the year's left edge, the buttons', the rows
SHEET = 'Data/Sprites/Menu/MenuGfx2_EN.gif'; FREE = (170, 620)         # nothing of the game's is there
def draw_sub():
    s = '''
Equal VAR_TEMPVALUE0, VAR_OBJECTVALUE2
ShR VAR_TEMPVALUE0, 5
DrawSpriteScreenFX VAR_TEMPVALUE0, 3, VAR_SCREENCENTERX, VAR_SCREENCENTERY
Inc VAR_OBJECTVALUE2
And VAR_OBJECTVALUE2, 63
Sin VAR_TEMPVALUE0, VAR_OBJECTVALUE3
ShR VAR_TEMPVALUE0, 6
Add VAR_TEMPVALUE0, VAR_SCREENCENTERY
DrawSpriteScreenFX 6, 3, VAR_SCREENCENTERX, VAR_TEMPVALUE0
Sin VAR_TEMPVALUE0, VAR_OBJECTVALUE3
ShR VAR_TEMPVALUE0, 6
FlipSign VAR_TEMPVALUE0
Add VAR_TEMPVALUE0, VAR_SCREENCENTERY
DrawSpriteScreenFX 7, 3, VAR_SCREENCENTERX, VAR_TEMPVALUE0
Add VAR_OBJECTVALUE3, 2
And VAR_OBJECTVALUE3, 511
Equal VAR_TEMPVALUE4, VAR_OBJECTANIMATIONTIMER
And VAR_TEMPVALUE4, 3
ShR VAR_TEMPVALUE4, 1
Equal VAR_TEMPVALUE5, 0
IfNotEqual VAR_SAVERAM[46], 0
  Equal VAR_TEMPVALUE5, 2
endif
Add VAR_TEMPVALUE5, VAR_GLOBAL[109]
Equal VAR_TEMPVALUE6, VAR_OBJECTVALUE1
ShR VAR_TEMPVALUE6, 1
'''
    for r in (0, 1):
        s += 'Equal VAR_TEMPVALUE3, VAR_SCREENCENTERY\nAdd VAR_TEMPVALUE3, %d\n' % ROW[r]
        s += 'Equal VAR_TEMPVALUE1, VAR_SCREENCENTERX\nAdd VAR_TEMPVALUE1, %d\n' % LABEL
        s += '''Equal VAR_TEMPVALUE2, %d
IfEqual VAR_TEMPVALUE6, %d
  Add VAR_TEMPVALUE2, 2
endif
DrawSpriteScreenFX VAR_TEMPVALUE2, 3, VAR_TEMPVALUE1, VAR_TEMPVALUE3
''' % (9 + r, r)                             # the year: white, the chosen row's yellow
        for c, x in ((0, JP), (1, US)):
            s += '''Equal VAR_TEMPVALUE1, VAR_SCREENCENTERX
Add VAR_TEMPVALUE1, %d
Equal VAR_TEMPVALUE2, %d
IfEqual VAR_OBJECTVALUE1, %d
  Equal VAR_TEMPVALUE2, VAR_TEMPVALUE4
  Add VAR_TEMPVALUE2, %d
endif
DrawSpriteScreenFX VAR_TEMPVALUE2, 3, VAR_TEMPVALUE1, VAR_TEMPVALUE3
IfEqual VAR_TEMPVALUE5, %d
  DrawSpriteScreenFX 8, 3, VAR_TEMPVALUE1, VAR_TEMPVALUE3
endif
''' % (x, 3 + 2 * c, 2 * r + c, 2 + 2 * c, 2 * r + c)
    return Sub().text(s + 'End')

def frames():
    """the startup's new frames, 9 - 12: 2011 and 1993 white, the same yellow (sheet() draws them)"""
    return Sub().text('\n'.join('SpriteFrame 0, -8, 32, 16, %d, %d' % (FREE[0] + 40 * r, FREE[1] + 20 * lit) for lit in (0, 1) for r in (0, 1)) + '\nEnd')

THREE = ('FFFFFs..', 'FFFFFFs.', 'ssssFFs.', '....FFs.', '....FFs.', '.FFFFs..', '.FFFFFs.', '.sssFFs.', '....FFs.', '....FFs.', 'FFFFFFs.', 'FFFFFss.', 'ssssss..', '........', '........', '........')
def sheet(gif):
    """the menu's sheet with the four labels in its free part: the game's digits, but for the 3 - its own is an 8 on a TV"""
    from PIL import Image
    w, h, pal, pix = rp.gif_decode(gif); pix = bytearray(pix); place = {0: (469, 0), 1: (478, 0), 2: (487, 0), 9: (478, 34)}
    for lit, top in ((0, 183), (1, 234)):
        fill, dark = pix[(top + 1) * w + 497], pix[(top + 1) * w + 502]        # (the game's 3: its colour, its shadow's)
        for r, year in enumerate((2011, 1993)):
            for i, c in enumerate(str(year)):
                for y in range(16):
                    for x in range(8):
                        v = {'F': fill, 's': dark, '.': 0}[THREE[y][x]] if c == '3' else pix[(top + place[int(c)][1] + y) * w + place[int(c)][0] + x]
                        pix[(FREE[1] + 20 * lit + y) * w + FREE[0] + 40 * r + 8 * i + x] = v
    im = Image.frombytes('P', (w, h), bytes(pix)); im.putpalette([c for t in pal for c in t] if not isinstance(pal[0], int) else list(pal))
    f = io.BytesIO(); im.save(f, 'GIF', optimize=False, interlace=False); q = rp.gif_decode(f.getvalue())
    assert (q[0], q[1]) == (w, h) and bytes(q[3]) == bytes(pix) and list(q[2]) == list(pal)
    return f.getvalue()

def blocks(v):
    """the file's packing: runs of up to 127, a byte each where the values fit (the console reads this at the scene's load)"""
    d = bytearray(struct.pack('<i', len(v))); i = 0
    while i < len(v):
        small = 0 <= v[i] < 256; n = 1
        while n < 127 and i + n < len(v) and (0 <= v[i + n] < 256) == small: n += 1
        d += bytes([n]) + bytes(v[i:i + n]) if small else bytes([0x80 | n]) + struct.pack('<%di' % n, *v[i:i + n]); i += n
    return bytes(d)

def parts(d):
    p = 0; out = []
    for _ in range(2):
        q = p; c, = struct.unpack_from('<i', d, p); p += 4
        while c > 0: n = d[p] & 127; p += 1 + n * (4 if d[p] >= 128 else 1); c -= n
        out.append(sb.decode_ints(d[q:p]))
    n, = struct.unpack_from('<H', d, p)
    return out[0], out[1], n, list(struct.unpack_from('<%di' % (8 * n), d, p + 2)), d[p + 2 + 32 * n:]
def whole(code, jump, n, ptr, rest): return blocks(code) + blocks(jump) + struct.pack('<H', n) + struct.pack('<%di' % len(ptr), *ptr) + rest

def patch_menu(d):
    code, jump, n, ptr, rest = parts(d); assert n == OBJ + 1
    start = ptr[4 * OBJ + 3]; j0 = ptr[4 * n + 4 * OBJ + 3]; old = code[start:]; js = jump[j0:]; assert old[-1] == FUNCS['End'][0]
    m, w = main_sub(), draw_sub(); assert not m.open and not w.open and None not in m.jumps + w.jumps
    # the startup: the old one, then the new frames
    for field, body, jumps in ((0, m.code, m.jumps), (2, w.code, w.jumps), (3, old[:-1] + frames().code, js)):
        ptr[4 * OBJ + field] = len(code); ptr[4 * n + 4 * OBJ + field] = len(jump); code += body; jump += jumps
    return whole(code, jump, n, ptr, rest)

def patch_title(d):
    code, jump, n, ptr, rest = parts(d); o = 2
    at, end = ptr[4 * o + 2], ptr[4 * o + 3]; j0, j1 = ptr[4 * n + 4 * o + 2], ptr[4 * n + 4 * o + 3]
    body, js = code[at:end], jump[j0:j1]; assert body[-1] == FUNCS['End'][0]
    find = lambda text, k=0: [i for i in range(len(body)) if body[i:i + len(text)] == text][k]
    call = Sub().text('EngineCallback 64').code
    # the brow's "frame over 7" is now "the callback asks for it" (of the same size; "under 13" stays)
    old = [FUNCS['IfGreater'][0], 2, 9] + Sub().word('VAR_OBJECTFRAME') + [2, 7]
    new = [FUNCS['IfEqual'][0], 2, 9] + Sub().word('VAR_CHECKRESULT') + [2, 1]
    brow = find(old); body[brow:brow + len(old)] = new
    # the three states' pictures: white going, the wag (before the brow), after it (from its first line on)
    first = Sub().text('Equal VAR_OBJECTDIRECTION, 0').code
    places = sorted([find(first, 0), brow, find(first, 2)], reverse=True)
    for p in places:
        body[p:p] = call
        js = [x + len(call) if x > p else x for x in js]     # (a case that begins there begins with the call)
    ptr[4 * o + 2], ptr[4 * n + 4 * o + 2] = len(code), len(jump); code += body; jump += js
    return whole(code, jump, n, ptr, rest)

def splice(raw, pk, name, new):
    """the pack with one file's bytes changed: the folders after it move"""
    head, nd = struct.unpack_from('<IH', raw, 0); _, off, size = next(f for f in pk.files if f[0].lower() == name.lower())
    out = bytearray(raw[:off - 4] + struct.pack('<I', len(new)) + rp.encrypt(new) + raw[off + size:]); p = 6
    for _ in range(nd):
        p += 1 + raw[p]; o, = struct.unpack_from('<I', raw, p)
        if head + o > off: struct.pack_into('<I', out, p, o + len(new) - size)
        p += 4
    return bytes(out)

def main():
    if len(sys.argv) != 3: sys.exit(__doc__)
    pk = rp.Pack(sys.argv[1]); new = {NAME: patch_menu(pk.read(NAME)), SHEET: sheet(pk.read(SHEET)), TITLE: patch_title(pk.read(TITLE))}
    for f in (NAME, TITLE): o = sb.decode_ints(pk.read(f)); assert sb.decode_ints(new[f])[:len(o)] == o, f        # (the scene's own code: as it was)
    was = pk; out = sys.argv[2]
    for name, d in new.items():
        raw = splice(was.raw, was, name, d); open(out, 'wb').write(raw); was = rp.Pack(out)
    assert len(was.files) == len(pk.files) and all(was.read(n) == d for n, d in new.items())
    assert all(a[0] == b[0] and (a[0] in new or pk.raw[a[1]:a[1] + a[2]] == was.raw[b[1]:b[1] + b[2]]) for a, b in zip(pk.files, was.files))
    print('    the SOUNDTRACK page and the title: ' + ', '.join('%s %d -> %d bytes' % (n.rsplit('/', 1)[1], len(pk.read(n)), len(d)) for n, d in new.items()))
if __name__ == '__main__': main()
