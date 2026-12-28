#!/usr/bin/env python3
"""sdfx_audio.py <Data.rsdk> <game data dir> <card folder> [--no-music]

Sonic2011_32X_SDFX: the game's sound for the SD card, in the formats of the Mega EverDrive PRO's FPGA sound core
(SDCard-DeepStorage: fpga/doomsfx - model/doomsfx.h).

  <card folder>/SFXBANK.BIN   every effect of the game, whole: 'SB', the count, 4 words an entry (the first sample's
                              word, the length), then the samples - signed 16-bit, mono, 22,050 Hz (the engine plays
                              them at pitch 2048: twice the core's 11,025 Hz).  Entry k is effect name k of
                              engine/SFXBank.inc's scdSfxNames (tools/build_audio.py wrote it: the names in every
                              scene's list) - the number the engine already keeps for each effect it loads; entry 0
                              is empty.  Padded to 4 KB: the MCU's copy takes whole units.
  <card folder>/MUS/MUSnn.BIN the music: track nn of <game data dir>/music/TrackNN.wav (tools/build_audio.py: the
                              game's own tracks, the numbers of engine/CDTracks.inc) - 'MU', flags (stereo, 44,100 Hz,
                              8-bit codes: kit 7), the frames' count, then a byte a sample, left then right.  The whole
                              track, streamed by the game.

Made from the game's data: the outputs go to the SD card, never into a repository."""
import os, re, struct, subprocess, sys, tempfile, wave
import numpy as np

HERE = os.path.dirname(os.path.abspath(__file__))
ROOT = os.path.abspath(os.path.join(HERE, '..'))
sys.path.insert(0, HERE)
import rsdk_pack as rp
import build_audio as ba

RATE = 22050


def sfx_names():
    t = open(os.path.join(ROOT, 'engine', 'SFXBank.inc')).read()
    m = re.search(r'scdSfxNames\[SCD_SFX_NAMES\]\s*=\s*\{(.*?)\};', t, re.S)
    if not m:
        sys.exit('*** engine/SFXBank.inc has no scdSfxNames (run tools/build_audio.py first)')
    return re.findall(r'"([^"]+)"', m.group(1))


def bank(pk, out):
    names = sfx_names()
    if len(names) > 126:
        sys.exit('*** %d effects: the core\'s sound number is 7 bits' % len(names))
    sounds = [[]]
    for nm in names:
        d = pk.read('Data/SoundFX/' + nm)
        if d is None:
            print('    (no Data/SoundFX/%s: silent)' % nm)
            sounds.append([])
            continue
        x, rate = ba.samples_of(d)
        if rate != RATE:
            x = ba.resample(x, rate, RATE)
        y = np.clip(np.round(np.array(x) * 32767.0), -32768, 32767).astype(np.int32)
        k = len(y)                               # the silent tail off
        while k > 1 and abs(int(y[k - 1])) < 48:
            k -= 1
        y = y[:k]
        f = min(64, len(y))                      # a few samples' fade at the end: no click
        if f:
            y[len(y) - f:] = (y[len(y) - f:] * np.linspace(1.0, 0.0, f)).astype(np.int32)
        sounds.append([int(v) & 0xFFFF for v in y])
    count = len(sounds)
    first = 2 + 4 * count
    hdr, body = [0x5342, count], []
    for x in sounds:
        w = first + len(body)
        hdr += [w >> 16, w & 0xFFFF, len(x) >> 16, len(x) & 0xFFFF]
        body += x
    words = hdr + body
    words += [0] * (-len(words) % 2048)
    if 2 * len(words) > 0x600000:
        sys.exit('*** SFXBANK.BIN would be %d bytes: over 6 MB (the cart\'s second chip less banks 28-31)' % (2 * len(words)))
    open(os.path.join(out, 'SFXBANK.BIN'), 'wb').write(struct.pack('>%dH' % len(words), *words))
    print('    SFXBANK.BIN: %d effects, %.1f s at %d Hz, %d KB' % (count - 1, len(body) / RATE, RATE, 2 * len(words) >> 10))


def music(gd, out):
    src = os.path.join(gd, 'music')
    files = sorted(f for f in os.listdir(src) if re.fullmatch(r'Track\d\dU?\.wav', f)) if os.path.isdir(src) else []
    if not files:
        sys.exit('*** no %s/TrackNN.wav (tools/build_audio.py makes them)' % src)
    enc = os.path.join(tempfile.gettempdir(), 'sdfx_a8_enc')
    subprocess.check_call(['cc', '-O2', '-o', enc, os.path.join(HERE, 'sdfx_a8_enc.c')])
    os.makedirs(os.path.join(out, 'MUS'), exist_ok=True)
    os.makedirs(os.path.join(out, 'MUSU'), exist_ok=True)   # the US soundtrack's twins (TrackNNU.wav), the same numbers
    total = 0
    for f in files:
        t = int(f[5:7])
        w = wave.open(os.path.join(src, f), 'rb')
        ch, rate, width = w.getnchannels(), w.getframerate(), w.getsampwidth()
        if width != 2 or rate != 44100 or ch != 2:
            sys.exit('*** %s: not 16-bit stereo 44,100 Hz' % f)
        x = np.frombuffer(w.readframes(w.getnframes()), '<i2').reshape(-1, 2)
        w.close()
        frames = len(x)
        sides = [np.frombuffer(subprocess.run([enc, '8'], input=np.ascontiguousarray(x[:, c]).tobytes(), stdout=subprocess.PIPE,
                                              check=True).stdout, np.uint8)[:frames] for c in (0, 1)]
        body = np.stack(sides, axis=1).reshape(-1).astype(np.uint8).tobytes()
        data = struct.pack('>HHI', 0x4D55, 1 | 2 | 4, frames) + body
        data += bytes(-len(data) % 4096)
        open(os.path.join(out, 'MUSU' if f[7] == 'U' else 'MUS', 'MUS%02d.BIN' % t), 'wb').write(data)
        total += len(data)
    nus = sum(1 for f in files if f[7] == 'U')
    print('    MUS/: %d tracks (MUS%02d - MUS%02d), MUSU/: %d US tracks; %.0f MB, stereo 44,100 Hz 8-bit' % (len(files) - nus, int(files[0][5:7]), int(files[-1][5:7]), nus, total / 1048576))


def main():
    a = [x for x in sys.argv[1:] if x != '--no-music']
    if len(a) != 3:
        sys.exit(__doc__)
    pk = rp.Pack(os.path.abspath(a[0]))
    os.makedirs(a[2], exist_ok=True)
    bank(pk, a[2])
    if '--no-music' not in sys.argv:
        music(a[1], a[2])

main()
