#!/bin/bash
# Sonic2011_32X_SDFX - the whole build: the game as a cartridge for the Mega EverDrive PRO with no Sega CD.
#   bash sdfx/build.sh <Data.rsdk> [<out dir>]         -> <out dir>/Sonic2011_32X_SDFX/  (copy this folder to the SD card's root)
#   RBF=<mega-pro.rbf>   the FPGA core to put beside the .32x (the sound core: SDCard-DeepStorage rbf/kit7, or this
#                        game's own - fpga/); without it the folder has no core and the game is silent
#   VERSION="V1"         the name's version text;  GD=game_data  the game data folder;  JOBS=2
#   SKIP="audio data"    leave out steps whose results are there already: audio (the music's WAVs and the effects'
#                        names), data (the scenes' images and the acts' files), music (MUS/ on the card)
# Needs: the toolchain (ROOTDIR or /opt/toolchains/sega: sh-elf, m68k-elf), python3 with numpy, ffmpeg, a C compiler,
# RSDKv3-Decompilation-master/ beside this repository's files (tools/setup_engine.sh), your own Data.rsdk.
# docs/SDFX.md says what each part is.
set -e
HERE="$(cd "$(dirname "$0")" && pwd)"; ROOT="$(dirname "$HERE")"
DATA="$(readlink -f "${1:?Data.rsdk}")"; OUT="$(readlink -f "${2:-$ROOT/out_sdfx}")"
[ -f "$DATA" ] || { echo "*** no $1"; exit 1; }
export GENDEV="${ROOTDIR:-${GENDEV:-/opt/toolchains/sega}}"; ROOTDIR="$GENDEV"
[ -x "$ROOTDIR/sh-elf/bin/sh-elf-gcc" ] && [ -x "$ROOTDIR/m68k-elf/bin/m68k-elf-gcc" ] || { echo "*** no toolchain at $ROOTDIR"; exit 1; }
GD="$(readlink -f "${GD:-$ROOT/game_data}")"; JOBS="${JOBS:-2}"; VERSION="${VERSION:-V1}"; ENG_AT=0x8000
CARD="$OUT/Sonic2011_32X_SDFX"; B="$ROOT/cd32x/build_engine_sdfx"
skip() { case " $SKIP " in *" $1 "*) return 0;; esac; return 1; }
cd "$ROOT"
mkdir -p "$OUT/log" "$CARD/IMG" "$CARD/MDG" "$CARD/MUS" "$CARD/MUSU" "$CARD/FLR" "$CARD/MOV"

echo "== 1. the engine's source (original + patches/engine.patch)"
[ -d engine ] || sh tools/setup_engine.sh > "$OUT/log/setup.log" 2>&1
sh tools/check_patch.sh | tail -1

echo "== 2. the effects' names and the music's tracks (tools/build_audio.py), the global scripts as native code"
if skip audio && [ -f engine/SFXBank.inc ] && [ -f engine/CDTracks.inc ]; then echo "    (skipped)"; else
    SDFX_US=1 python3 tools/build_audio.py "$DATA" "$GD" > "$OUT/log/audio.log" 2>&1 || { tail -5 "$OUT/log/audio.log"; exit 1; }
    tail -1 "$OUT/log/audio.log"
fi
SCD_AOT_DEFS=-DSCD_SDFX=1 sh tools/build_native.sh "$DATA" > "$OUT/log/native.log" 2>&1 || { tail -5 "$OUT/log/native.log"; exit 1; }
python3 tools/sdfx_warp.py "$DATA" engine/WarpCells.inc

echo "== 3. the engine for the cartridge (cd32x: make ENGINE=1 SDFX=1)"
rm -rf "$B"       # (the Makefile does not know engine/*.inc: always from clean - the same sources give the same bytes)
make -C cd32x ENGINE=1 SDFX=1 START="0 0" build_engine_sdfx/engine.bin -j"$JOBS" > "$OUT/log/engine.log" 2>&1 || { tail -20 "$OUT/log/engine.log"; exit 1; }
grep -E "cart:|sdram:|RAM end" "$OUT/log/engine.log" || true

echo "== 4. the scenes' images (their own scripts linked for THIS engine) and the acts' Genesis files"
if skip data && [ -f "$GD/L0S000.IMG" ] && [ -f "$GD/native/engine.sum" ] && [ "$(cat "$GD/native/engine.sum")" = "$(md5sum < "$B/engine.bin")" ]; then echo "    (skipped: made for this engine)"; else
    python3 tools/sdfx_scripts.py "$DATA" "$GD/Data_sdfx.rsdk"        # R21: the SOUNDTRACK page's four choices, the title's finger
    SCD_BLOB_DEFS="-DSCD_SDFX=1 -DSCD_DRAW_SKIP=1" SCD_SPLASH_NOBAR=1 python3 tools/build_game_data.py "$GD/Data_sdfx.rsdk" "$GD" --scenes "0:*,1:*,1:*@1,3:*,3:*@1" --start 0:0 --native "$B" -j "$JOBS" > "$OUT/log/data.log" 2>&1 || { tail -20 "$OUT/log/data.log"; exit 1; }
    ! grep -q "ld returned" "$OUT/log/data.log" || { echo "*** a scene's native script did not link (log/data.log): it would run interpreted, slowly"; exit 1; }
    md5sum < "$B/engine.bin" > "$GD/native/engine.sum"
    sh tools/build_mdg.sh "$DATA" "$GD" "1:*,1:*@1" > "$OUT/log/mdg.log" 2>&1 || { tail -20 "$OUT/log/mdg.log"; exit 1; }
fi
# the special stages' skies for the Genesis planes (tools/build_floor.py: FLOORn.BIN - its sky part goes to the card)
[ -f "$GD/FLOOR8.BIN" ] || python3 tools/build_floor.py "$DATA" "$GD" > "$OUT/log/floor.log" 2>&1 || { tail -20 "$OUT/log/floor.log"; exit 1; }
echo "    $(ls "$GD"/L*.IMG | wc -l) scene images, $(ls "$GD"/G*.MDG | wc -l) act files"

echo "== 5. the cart's head: the 68000's program, the SH2s' resident loader"
make -C sdfx/sh2 clean > /dev/null
make -C sdfx/sh2 ROOTDIR="$ROOTDIR" SDFX_ENGINE=$ENG_AT > "$OUT/log/head.log" 2>&1 || { tail -20 "$OUT/log/head.log"; exit 1; }
tail -1 "$OUT/log/head.log"
python3 tools/sdfx_lint.py sdfx/md/build/m68k.elf sdfx/md/build/sonic_sd.o sdfx/sh2/build/boot.elf

echo "== 6. the cartridge file"
python3 tools/sdfx_rom.py sdfx/sh2/build/boot.bin "$B/engine.bin" "$GD" "$CARD/Sonic2011_32X_SDFX.32x" "$VERSION" --engine-at $ENG_AT

echo "== 7. the SD card's folder"
python3 - "$GD" "$CARD" <<'PY'
import glob, os, sys
gd, card = sys.argv[1:3]
n = 0
for pat, sub, lim in (("L*.IMG", "IMG", 0x280000), ("G*.MDG", "MDG", 0x070000)):
    for old in glob.glob(os.path.join(card, sub, "*")):
        os.remove(old)
    for f in sorted(glob.glob(os.path.join(gd, pat))):
        d = open(f, "rb").read()
        d += bytes(-len(d) % 4096)              # the MCU's copy takes whole 4 KB units
        if len(d) > lim:
            sys.exit("*** %s: %d bytes, over its place in the cart (%d)" % (os.path.basename(f), len(d), lim))
        open(os.path.join(card, sub, os.path.basename(f)), "wb").write(d)
        n += len(d)
print("    IMG/ and MDG/: %d MB" % (n >> 20))
# FLR/SKYn.BIN: FLOORn.BIN without its first 0x40000 bytes (the Sega CD graphics chip's stamps and map: no chip here)
os.makedirs(os.path.join(card, "FLR"), exist_ok=True)
for k in range(1, 9):
    d = open(os.path.join(gd, "FLOOR%d.BIN" % k), "rb").read()[0x40000:]
    if d[:4] != b"SKY2" or len(d) > 0x60000:
        sys.exit("*** FLOOR%d.BIN: no sky part" % k)
    open(os.path.join(card, "FLR", "SKY%d.BIN" % k), "wb").write(d + bytes(-len(d) % 4096))
print("    FLR/: the 8 special stages' skies")
PY
python3 tools/sdfx_title.py "$DATA" "$CARD/FLR/TTLC.BIN"
python3 tools/sdfx_title.py --sky9 "$DATA" "$GD/FLOOR9.BIN" "$CARD/FLR/SKY9.BIN"
python3 tools/sdfx_menu.py "$DATA" "$CARD/FLR/MENU.BIN"
python3 tools/sdfx_globe.py "$DATA" "$CARD/FLR/GLOBE.BIN"
python3 tools/sdfx_help.py "$DATA" "$CARD/FLR/HELP.BIN"
# R18: the game's movies (videos/ beside Data.rsdk) - minutes of work each: made once
k=0; for v in Opening Pencil_Test Good_Ending Bad_Ending; do
    V="$(dirname "$DATA")/videos/$v.ogv"
    if [ -f "$V" ] && [ ! -f "$CARD/MOV/MOV$k.BIN" ]; then python3 tools/sdfx_movie.py "$V" "$CARD/MOV/MOV$k.BIN"; fi
    k=$((k + 1))
done
[ -f "$CARD/SONICCD.SAV" ] || python3 tools/sdfx_rom.py --sav "$CARD/SONICCD.SAV"
if skip music && [ -f "$CARD/MUS/MUS02.BIN" ]; then python3 tools/sdfx_audio.py "$DATA" "$GD" "$CARD" --no-music
else python3 tools/sdfx_audio.py "$DATA" "$GD" "$CARD"; fi
if [ -n "$RBF" ]; then cp "$RBF" "$CARD/mega-pro.rbf"; echo "    mega-pro.rbf: $(md5sum < "$RBF" | cut -c1-32)"
else echo "    (no RBF=: no mega-pro.rbf in the folder - the game is silent without the sound core)"; fi
du -sh "$CARD" | sed 's/^/    /'
echo "==> copy $CARD to the SD card's root; start Sonic2011_32X_SDFX.32x from the EverDrive's menu (32X attached, no disc)."
