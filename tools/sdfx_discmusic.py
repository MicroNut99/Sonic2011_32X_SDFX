#!/usr/bin/env python3
"""SDFX R20: the 1993 game's own music for the card, beside the 2011 game's two soundtracks.

  sdfx_discmusic.py us <folder> <music dir> <out dir MUSS>   the Sega CD disc's tracks (US): "* NN.mp3|wav|flac|ogg"
  sdfx_discmusic.py pc <folder> <music dir> <out dir>        the 1996 PC disc's: "*(Track NN).bin" (same order)
  sdfx_discmusic.py jp <folder> <music dir> <out dir MUSJ>   the Japanese music, from files named by their titles
                                                             ("1-04 Palmtree Panic JP.mp3", 'P' 'G' 'B' Mix ...)

<music dir> is <game data dir>/music (tools/build_audio.py: TrackNN.wav, TrackNNU.wav): the numbers a track gets, and
where its music starts. The discs: 3-25 the acts' and bosses', 26 the title, 28-33 the short ones, the special stage
and D.A. Garden; the PC's 36-42 are the zones' Past (the Sega CD plays those from its sound chip: the game takes the
2011 ones). A track starts where the 2011 one does (the disc's two silent seconds before it are left out), ends as on
the disc with its silence cut to 0.2 s, and is as loud as the 2011 one. The Japanese files play an act's loop twice and
fade: cut to one loop, found by the sound itself, so the core's repeat has no seam. MUSnn.BIN as tools/sdfx_audio.py's.
Made from the owner's files: for the SD card only, never the repository."""
import os, re, struct, subprocess, sys, tempfile, wave
import numpy as np
HERE = os.path.dirname(os.path.abspath(__file__))
GAME = {t: t + 6 for t in range(3, 26)}
GAME.update({26: 37, 28: 35, 29: 33, 30: 32, 31: 34, 32: 36, 33: 39})
PAST = {36 + k: 2 + k for k in range(7)}
JP = {k: v for z, (n, *g) in {'Palmtree Panic': (2, 9, 10, 11), 'Collision Chaos': (3, 12, 13, 14), 'Tidal Tempest': (4, 15, 16, 17),
      'Quartz Quadrant': (5, 18, 19, 20), 'Wacky Workbench': (6, 21, 22, 23), 'Stardust Speedway': (7, 24, 25, 26),
      'Metallic Madness': (8, 27, 28, 29)}.items() for k, v in ((z + " 'P' Mix", n), (z + ' JP', g[0]), (z + " 'G' Mix JP", g[1]), (z + " 'B' Mix JP", g[2]))}
JP.update({'Boss!!!': 30, 'Final Fever': 31, 'Invincible!!! JP': 32, 'Speed Up!!! JP': 33, 'Game Over JP': 34, 'Zone Clear JP': 35,
           'Special Stage JP': 36, 'Main Title - Sonic ~ You Can Do Anything': 37, 'Little Planet': 39})
ONCE = (32, 33, 34, 35, 37)                                  # (no act's loop)
LOW = 11025

def like_at(a, b):
    a, b = a - a.mean(), b - b.mean()
    return float((a * b).sum() / (np.sqrt((a * a).sum() * (b * b).sum()) + 1))

def loop_of(x):
    """(first sample of the loop, its length, likeness) of a track that plays its loop twice, or None"""
    a = low(x); found = []
    for t in (8, 20, 33, 47, 60, 72):
        lo = int(.34 * len(a)); s = a[t * LOW:(t + 4) * LOW]; y = a[t * LOW + lo:t * LOW + int(.56 * len(a)) + 4 * LOW]
        if len(y) < 6 * LOW or len(s) < 4 * LOW: continue    # (two loops and a fade: one is .34 - .56 of it all)
        n = 1 << int(np.ceil(np.log2(len(y) + len(s)))); s = s - s.mean()
        c = np.fft.irfft(np.fft.rfft(y, n) * np.conj(np.fft.rfft(s, n)), n)[:len(y) - len(s)]
        e = np.cumsum(np.r_[0.0, y.astype(np.float64) ** 2]); e = np.sqrt(np.maximum(e[len(s):] - e[:-len(s)], 1))[:len(c)]
        r = c / np.maximum(e, e.max() * .2) / np.sqrt((s ** 2).sum() + 1); i = int(r.argmax()); found.append((i + lo, float(r[i]), t))
    found = [f for f in found if f[1] > .9]                   # (an intro of half a minute does not come back)
    if len(found) < 2: return None
    L = int(np.median([f[0] for f in found]))
    if sum(abs(f[0] - L) < 30 for f in found) < 2: return None
    m = x.mean(1); at = [f for f in found if abs(f[0] - L) < 30][-1][2] * 44100; w = m[at:at + 4 * 44100]     # to the sample
    k = max(range(L * 4 - 200, L * 4 + 201), key=lambda q: like_at(w, m[at + q:at + q + len(w)]) if at + q + len(w) <= len(m) else -1)
    q = like_at(w, m[at + k:at + k + len(w)])
    if q < .9: return None
    s0 = 0                                                       # what comes before the loop and only once
    while s0 < 45 * 44100 and like_at(m[s0:s0 + 11025], m[s0 + k:s0 + k + 11025]) < .8: s0 += 11025
    return s0, k, q

def load(f, raw):
    a = ['ffmpeg', '-v', 'error'] + (['-f', 's16le', '-ar', '44100', '-ac', '2'] if raw else []) + ['-i', f, '-ar', '44100', '-ac', '2', '-f', 's16le', '-']
    return np.frombuffer(subprocess.run(a, stdout=subprocess.PIPE, check=True).stdout, '<i2').reshape(-1, 2).astype(np.float32)

def low(x):
    n = len(x) // 4 * 4
    return x[:n].mean(1).reshape(-1, 4).mean(1)

def start_of(x, ref):
    """(samples of x before the ref's first, likeness, loudness ref / x)"""
    a, b = low(x), low(ref)
    best = (None, 0.0, 1.0)
    for t in (3.0, 5.0, 1.5):
        s = b[int(t * LOW):int((t + 2.5) * LOW)]
        if len(s) < 1.5 * LOW: continue
        s = s - s.mean(); y = a[:int((t + 9) * LOW)]
        n = 1 << int(np.ceil(np.log2(len(y) + len(s))))
        c = np.fft.irfft(np.fft.rfft(y, n) * np.conj(np.fft.rfft(s, n)), n)[:max(1, len(y) - len(s))]
        e = np.cumsum(np.r_[0.0, y.astype(np.float64) ** 2]); e = np.sqrt(np.maximum(e[len(s):] - e[:-len(s)], 1))[:len(c)]
        r = c / np.maximum(e, e.max() * .05) / np.sqrt((s ** 2).sum() + 1)
        i = int(r.argmax())
        if r[i] > best[1]:
            z = y[i:i + len(s)]
            best = (int(round((i / LOW - int(t * LOW) / LOW) * 44100)), float(r[i]), float(np.sqrt((s ** 2).mean() / max(1.0, (z ** 2).mean()))))
    return best

def main():
    if len(sys.argv) != 5 or sys.argv[1] not in ('us', 'pc', 'jp'): sys.exit(__doc__)
    kind, src, mus, out = sys.argv[1:]
    enc = os.path.join(tempfile.mkdtemp(), 'a8'); subprocess.check_call(['cc', '-O2', '-o', enc, os.path.join(HERE, 'sdfx_a8_enc.c')])
    os.makedirs(out, exist_ok=True)
    files = {}
    for f in os.listdir(src):
        m = re.search(r'\(Track (\d\d)\)\.bin$' if kind == 'pc' else r' (\d\d)\.(?:mp3|wav|flac|ogg)$', f, re.I)
        if m and kind != 'jp': files[int(m[1])] = os.path.join(src, f)
        m = re.match(r'\d-\d\d (.*)\.(?:mp3|wav|flac|ogg)$', f, re.I)
        if m and kind == 'jp' and m[1] in JP: files[JP[m[1]]] = os.path.join(src, f)
    want = dict(GAME); want.update(PAST if kind == 'pc' else {})
    if kind == 'jp': want = {g: g for g in JP.values()}
    total = 0
    for t, g in sorted(want.items()):
        if t not in files: print('    disc track %02d: not there' % t); continue
        x = load(files[t], kind == 'pc')
        ref = load(next(p for p in ((os.path.join(mus, 'Track%02dU.wav' % g),) if kind != 'jp' else ()) + (os.path.join(mus, 'Track%02d.wav' % g),) if os.path.exists(p)), False)
        at, like, gain = start_of(x, ref)
        loud = np.where(np.abs(x).max(1) > 40)[0]
        if like < .8:                                        # another recording: from its first sound
            at = max(0, int(loud[0]) - 200)
            k = min(len(ref), len(x) - at, 60 * 44100)
            gain = float(np.sqrt((ref[:k] ** 2).mean() / max(1.0, (x[at:at + k] ** 2).mean())))
        x = x[max(0, at):min(len(x), int(loud[-1]) + 8820)]
        lp = loop_of(x) if kind == 'jp' and g not in ONCE else None
        if lp: x = x[:lp[0] + lp[1]]
        gain = min(gain, 32000.0 / max(1.0, float(np.percentile(np.abs(x), 99.99))))
        y = np.clip(np.round(x * gain), -32768, 32767).astype('<i2')
        f = min(2205, len(y))
        if not lp: y[len(y) - f:] = (y[len(y) - f:] * np.linspace(1, 0, f)[:, None]).astype('<i2')
        n = len(y)
        side = [np.frombuffer(subprocess.run([enc, '8'], input=np.ascontiguousarray(y[:, c]).tobytes(), stdout=subprocess.PIPE, check=True).stdout, np.uint8)[:n] for c in (0, 1)]
        d = struct.pack('>HHI', 0x4D55, 1 | 2 | 4, n) + np.stack(side, 1).reshape(-1).tobytes()
        d += bytes(-len(d) % 4096)
        open(os.path.join(out, 'MUS%02d.BIN' % g), 'wb').write(d); total += len(d)
        print('    disc %02d -> MUS%02d  %6.1f s  like the 2011 one %.2f  start %.2f s  gain %.2f%s' % (t, g, n / 44100, like, at / 44100, gain, '  loop %.3f s after %.2f (%.3f)' % (lp[1] / 44100, lp[0] / 44100, lp[2]) if lp else ''), flush=True)
    print('    %s: %.0f MB' % (os.path.basename(out.rstrip('/')), total / 1048576))
main()
