#!/usr/bin/env python3
"""SDFX R18: a movie of the 2011 game (videos/*.ogv, 640 x 368, 30 a second) -> the card's MOV/MOVn.BIN.

  sdfx_movie.py <movie.ogv> <out MOVn.BIN>      (n: 0 Opening, 1 Pencil_Test, 2 Good_Ending, 3 Bad_Ending)
  sdfx_movie.py --song <MOV0.BIN> <audio file> <seconds of it before the film starts> <out MOV4.BIN>
                                                (R20: the 1993 opening, "You Can Do Anything" as it was sung: the
                                                 Japanese soundtrack's place in a copy of the film)

320 x 184, every one of the movie's 30 pictures a second; both soundtracks (the .ogv has two), stereo 44,100 Hz in the
sound core's 8-bit code. Movies for a 1x CD drive are held to some 620 kbit/s; the owner, 29 Dec: "Lets bump that up for
the SDCard speed": here 1.2 MB a second of the 5 the cart's MCU copies.

File: a 4 KB header - 'MOV1', long: the pictures' number -, then a 40 KB record a picture: 4 KB of the Japanese
soundtrack, the picture (32 KB, tools/sdfx_movie_enc.c), 4 KB of the US one - in this order the cart's MCU reads on
from where it is in either language (a file system finds a place far away in a 100 MB file by walking its chain).
A soundtrack is a track as in MUS/ ('MU', flags, frames, a byte a sample, 1,470 stereo frames a picture) in 4 KB pieces:
record k has one when ceil((8 + 2940 (k + 1)) / 4096) is one more than for k - 1, else its place is empty.
Made from the game's movies: for the SD card only, never the repository.
"""
import os, struct, subprocess, sys, tempfile
import numpy as np
HERE = os.path.dirname(os.path.abspath(__file__))
FB = 320 * 184 * 3

def song(mov, audio, skip, out):
    m = bytearray(open(mov, 'rb').read()); n = struct.unpack('>I', m[4:8])[0]
    t = tempfile.mkdtemp(); a8 = os.path.join(t, 'a8'); subprocess.check_call(['cc', '-O2', '-o', a8, os.path.join(HERE, 'sdfx_a8_enc.c')])
    x = np.frombuffer(subprocess.run(['ffmpeg', '-v', 'error', '-ss', skip, '-i', audio, '-ac', '2', '-ar', '44100', '-f', 's16le', '-'], stdout=subprocess.PIPE, check=True).stdout, '<i2').reshape(-1, 2)
    y = np.zeros((1470 * n, 2), np.float32); k = min(len(x), len(y)); y[:k] = x[:k]
    y *= min(1.0, 4600.0 / max(1.0, float(np.sqrt((y ** 2).mean()))))      # (as loud as the film's own)
    y[-4410:] *= np.linspace(1, 0, 4410)[:, None]; y = np.round(y).astype('<i2')
    side = [np.frombuffer(subprocess.run([a8, '8'], input=np.ascontiguousarray(y[:, c]).tobytes(), stdout=subprocess.PIPE, check=True).stdout, np.uint8) for c in (0, 1)]
    d = b'MU\0\7' + struct.pack('>I', len(y)) + np.stack(side, 1).reshape(-1).tobytes() + bytes(8192)
    need = lambda k: (8 + 2940 * k + 4095) // 4096 if k else 0
    for k in range(n):
        a = need(k)
        if need(k + 1) > a: m[4096 + 40960 * k:8192 + 40960 * k] = d[a * 4096:a * 4096 + 4096]
    open(out, 'wb').write(m); print('    %s: the film with %s' % (os.path.basename(out), os.path.basename(audio)))

def main():
    if sys.argv[1:2] == ['--song']: return song(*sys.argv[2:6])
    src, out = sys.argv[1:3]
    t = tempfile.mkdtemp()
    enc, a8 = os.path.join(t, 'menc'), os.path.join(t, 'a8')
    subprocess.check_call(['cc', '-O3', '-march=native', '-ffast-math', '-o', enc, os.path.join(HERE, 'sdfx_movie_enc.c'), '-lm'])
    subprocess.check_call(['cc', '-O2', '-o', a8, os.path.join(HERE, 'sdfx_a8_enc.c')])
    raw = os.path.join(t, 'v')
    subprocess.check_call(['ffmpeg', '-v', 'error', '-y', '-i', src, '-an', '-vf', 'fps=30,scale=320:184:flags=lanczos,format=rgb24', '-f', 'rawvideo', raw])
    n = os.path.getsize(raw) // FB
    cpu = max(1, os.cpu_count() or 1)
    jobs = []
    for k in range(cpu):
        a, b = n * k // cpu, n * (k + 1) // cpu
        o = open(os.path.join(t, 'p%d' % k), 'wb')
        c = subprocess.Popen('tail -c +%d "%s" | head -c %d | "%s" %d' % (a * FB + 1, raw, (b - a) * FB, enc, a), shell=True, stdout=o)
        jobs.append(c)
    snd = []
    want = 1470 * n
    for s in (0, 1):
        r = subprocess.run(['ffmpeg', '-v', 'error', '-i', src, '-map', '0:a:%d' % s, '-ac', '2', '-ar', '44100', '-f', 's16le', '-'], stdout=subprocess.PIPE)
        x = np.frombuffer(r.stdout, '<i2').reshape(-1, 2)
        if not len(x):                                       # (one soundtrack only: both the same)
            snd.append(snd[0]); continue
        y = np.zeros((want, 2), np.int16)
        m = min(want, len(x)); y[:m] = x[:m]
        if m == want: y[-2048:] = (y[-2048:] * np.linspace(1, 0, 2048)[:, None]).astype(np.int16)
        side = [np.frombuffer(subprocess.run([a8, '8'], input=np.ascontiguousarray(y[:, c]).tobytes(), stdout=subprocess.PIPE, check=True).stdout, np.uint8)[:want] for c in (0, 1)]
        d = np.stack(side, 1).reshape(-1).tobytes()
        snd.append(b'MU\0\7' + struct.pack('>I', want) + d + bytes(8192))
    for c in jobs:
        if c.wait(): sys.exit('*** the encoder failed')
    need = lambda k: (8 + 2940 * k + 4095) // 4096 if k else 0
    pics = [open(os.path.join(t, 'p%d' % k), 'rb') for k in range(cpu)]
    with open(out, 'wb') as f:
        f.write((b'MOV1' + struct.pack('>I', n)).ljust(4096, b'\0'))
        part = 0
        for k in range(n):
            pic = pics[part].read(32768)
            if not pic:
                part += 1; pic = pics[part].read(32768)
            assert pic[:4] == b'MVF1' and struct.unpack('>I', pic[4:8])[0] == k
            a = need(k); has = need(k + 1) > a
            f.write(snd[0][a * 4096:a * 4096 + 4096] if has else bytes(4096))
            f.write(pic)
            f.write(snd[1][a * 4096:a * 4096 + 4096] if has else bytes(4096))
    assert os.path.getsize(out) == 4096 + 40960 * n
    subprocess.call(['rm', '-rf', t])
    print('    %s: %d pictures (%.1f s), %.0f MB' % (os.path.basename(out), n, n / 30.0, os.path.getsize(out) / 1048576))
main()
