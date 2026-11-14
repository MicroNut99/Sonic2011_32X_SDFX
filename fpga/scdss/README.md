# fpga/scdss (R7FP) – the special stages' floor on the Mega EverDrive PRO's FPGA

The owner's request (13 Nov 2026): the special stages are unplayable on the console; the EverDrive's FPGA should
make them playable, as the first priority.

**Status (14 Nov 2026):**
- Runs in ares (the `scdss` model, below).
- The RTL matches the model in Verilator.
- The core builds and meets timing in Quartus on the owner's PC.
- Not yet run on a console.

## Why the special stages are slow

Measured in the owner's ares (`ARES_32X_TIMING=console`, R6ED):
- Special stage 1 runs at 16-17 pictures a second, about 12-13 on the console by the owner's rule for now (ares ÷ 1.3).
- The master SH2 spends a quarter of its time in `sd_cmd()` (waiting for the Sub-CPU) and a sixth in `pm_present()`
  (waiting for the 68000 to take the picture's record). The slave SH2 is idle 97 % of the time.

The cause is the R5 floor:
- The Sega CD's graphics chip draws the floor into Word RAM.
- The 68000 then copies it into video RAM by DMA: 16.6 KB every picture.
- Special stage 1's swirl went the same way: 7.5 KB a picture, while the screen was being drawn (18 bytes a line).
- A DMA holds the 68000. The listener the Sub-CPU talks through stops, and every command the SH2 sends waits
  behind it.

## What R7FP does

**The floor.** The cart's FPGA draws it itself:
- It is the engine's own `Draw3DSkyLayer`: all 100 rows, every pixel the last non-zero one of its four samples,
  with the engine's arithmetic and all 256 colours.
- That is better than both earlier floors. The SH2's own floor samples every other row (`PM_SKY_ROWS2`); the chip's
  has 13 bits and 15 colours.

**What the FPGA keeps.** The engine has the cart's 512 KB SRAM, which krikzz's SSF mapper never uses. In it:
- the stage's tiles, read from the scene image in the cart by the FPGA itself;
- the 256 × 256 map;
- two pictures of 100 × 320 pixels.

**The copy.** The SH2 copies the finished picture into its frame buffer:
- The rows the layers drew behind go through the 32X's overwrite image, which does not write 0 bytes.
- Below the floor's first row inside the map, nothing of the 32X is behind the floor (the R5H arrangement). Those
  rows are written whole: see-through is colour 0 and the Genesis shows, as it showed through the chip's floor.
  Nothing has to be cleared there for the next picture.

**The Sub-CPU and the 68000.** They leave the floor alone. Special stage 1's swirl goes into video RAM in parts of at
most 60 cells, one part each vertical blank, started inside the blank (205 bytes a line there). The 68000 is never
held while the screen is drawn.

**Unchanged from R5G/R5H:** the sky on the Genesis planes, the swirl on plane B, the layers' behind colours, the
picture's record to the 68000.

## Speed in ares

`ARES_32X_TIMING=console`, the same disc with and without the core.

**Special stage 1** (pictures a second, one figure per second of play):

| | the title card, then play |
|---|---|
| without the rbf (the chip, as R6ED) | 15 13 13 12 16 17 17 17 18 18 17 |
| with the core (the FPGA) | 19 15 15 15 20 20 20 20 28 30 30 |

**Special stage 2:**

| | |
|---|---|
| the chip | 27 28 28 29 24 30 30 30 ... |
| the FPGA | 21 30 30 30 27 30 30 30 ... |

**The engine's time for one picture** (Verilator, the RTL; the eight special stages' own floors on a camera path
recorded in ares):
- Opaque floors (1, 4, 5, 8): 5-6.4 ms.
- See-through floors (2, 3, 6, 7): 6.4-9 ms, most of them 6.5-7.5 ms. Before the block masks below they took
  11-12 ms (19 ms the worst).

**Where special stage 1's time goes now.** About 6 ms of each picture is the SH2 reading the picture from the cart:
32 KB at the console's measured 17.4 clocks a 32-bit read. That cannot be made shorter without losing rows. The
rest is the game's own work: its scripts, the sprites, the record.

## The files

| File | What it is |
|---|---|
| `ssx.h` | The engine's definition, to the bit: the cart window, the command port, the commands, the status. |
| `ssx.c` | The reference model. The same C runs in the ares model, the Verilator check and the PC check. |
| `test/ssx_test.c` | The PC check: the model, loaded through its commands, against a line-for-line copy of the engine's `Draw3DSkyLayer`. |
| `test/ssx_floor.py` | A special stage's floor from the owner's `Data.rsdk`, for the checks. Its output is game data: never commit it. |
| `rtl/ssx_core.sv` | The engine in SystemVerilog. |
| `mapper/map_scdss.sv` | krikzz's `map_ssf.sv`, unchanged, with the engine beside it. |
| `mapper/hub.sv` | krikzz's `hub.sv` with `map_scdss` in place of `map_ssf`. |
| `sim/` | The Verilator check of the RTL against the model, through the console's pins. |
| `cd32x/engine/scd_ssx.h` | The game's side (the SH2). |
| `cd32x/sub_main.c` | Command 80's op 9 and the swirl's parts, in the launcher's Sub-CPU program only (`SCD_MODE1` + `SCD_FPGA`). |

## How the game uses it (`SCD_FPGA=1`)

- **The cart while off.** At power-on, after the EverDrive menu's reset and after OFF, the cart is krikzz's SSF
  mapper exactly. The game, the launcher and the menu cannot tell the difference.
- **A special stage begins** (`floor_hw_begin`):
  1. The SH2 sends the key and two PINGs. If there is no answer, the floor is drawn as before (line 10 `5CF0`).
  2. It sends TILE. The FPGA reads the tiles from the scene image in the cart.
  3. It sends the tile map (IDENT, REMAP), the layer's size and the 256 × 256 map, the engine's
     `Init3DFloorBuffer(0)` as `pm_sky_fill` reads it. This takes about 0.1 s.
  4. Then the Sub-CPU's floor begins as before (op 0: the sky's planes). Op 9 tells it there is no chip floor:
     - The launcher's Sub-CPU program answers 9. It turns the Genesis display on at the next vertical blank.
     - An older program does not answer 9. The core is turned off again and the chip draws the floor (line 10 `5CF3`).
- **Each picture:**
  - FRAME goes out at the picture's first draw call (`pad_service`): the floor layer's X, Z, height and angle. The
    logic is done by then.
  - At the floor's own place in the drawing order the SH2 waits for the picture and copies its 100 rows.
  - Op 9 goes out without waiting, as op 4 did. If its answer is 0, the Sub-CPU ended the floor: the SH2 draws the
    sky again and the FPGA still draws the floor.
  - Op 8 (the swirl's picture) is not waited for either.
  - If the floor layer moved between FRAME and the floor's draw, FRAME is sent again (line 10 `5CF5`).
- **Copy16x16Tile** sends REMAP.
- **The stage ends** (`pm_end` → `floor_hw_end`): the SH2 sends OFF before the next scene loads anything into the cart.
- **If the core stops answering** (its status is not `0xC5nn`, or no picture within 4 vertical blanks), the SH2 draws
  the floor itself from then on (line 10 `5CF2`).
- **Line 10 `5CF4`:** the floor's lines use another palette than line 0. The 32X has only one palette, so the floor
  would show line 0's colours. Special stage 1 uses palette 1 on every line (checked in ares).

**What stays the same:**
- Without `SCD_FPGA`, every file builds exactly as before. Checked: the engine is R6ED's byte for byte (md5
  `58a09643…`), and so is the launcher's Sub-CPU program (`61b6e9ab…`).
- With `SCD_FPGA` and without `SCD_MODE1`, `sub_main.c` builds as before: the disc's own `APP.BIN` is still
  `29ea95b2…`.

**The SH2's memory is full.** R7FP takes 24 bytes of SDRAM. The engine's data now ends 8 bytes below the stack's
area (`0x0603D3F8`; the limit is `0x0603D400`).

## The engine's speed-up: the 4 × 4-block masks

- TILE works out, for each tile, which of its 16 blocks of 4 × 4 pixels have a pixel.
- IDENT and REMAP copy the shown tile's mask into the remap table, next to the tile number.
- A sample that falls in an empty block is 0 at once, with no SRAM read.
- So TILE must come before IDENT and REMAP, which is the order the game sends them in.
- This halves the see-through floors' time and changes no pixel. The PC check gave 96 million pixels, 0 differing.

## Building the game

The R6ED EDCD build (`docs/R6_EVERDRIVE.md`, the README's steps), with `SCD_FPGA=1` added to step 5 (the engine), the
launcher's MODE1 Sub-CPU program and step 11 (the data track). The engine changed, so step 6 (the scenes' native
scripts, linked against it) is run again and the disc is new.

```bash
cd /mnt/s/KoboPort/sega-toolchain-12.1/sega/Sonic2011CD32X
# 5. the engine
rm -rf cd32x/build_engine && make -C cd32x ENGINE=1 START="0 0" CART_ED=1 SCD_FPGA=1 build_engine/engine.bin
# 6. every scene's cart image, linked against that engine
python3 tools/build_game_data.py /mnt/s/KoboPort/sega-toolchain-12.1/sega/SonicCD32X/Sonic_CD/Data.rsdk game_data --scenes "0:*,1:*,1:*@1,3:*,3:*@1" --start 0:0 --native cd32x/build_engine
# 9. the page table
python3 tools/build_preload.py game_data cd32x/build_engine/engine.bin
# 10. the files the Makefile does not copy
mkdir -p cd32x/build_engine/disc && cp game_data/KOBOSFX.BIN game_data/SFX*.BIN game_data/IMAGE.RAW game_data/FLOOR*.BIN cd32x/build_engine/disc/ && python3 tools/make_cart_test.py cd32x/build_engine/disc/KOBOGFX.BIN
# the launcher's Sub-CPU program (op 9, the swirl's parts)
make -B -C cd32x ENGINE=1 START="0 0" ROUND=R7FP CART_ED=1 SCD_MODE1=1 SCD_FPGA=1 build_engine/disc/APP.BIN
cp cd32x/build_engine/disc/APP.BIN APP_mode1.bin
# 11. the data track (the disc's own APP.BIN: the normal program)
rm -f cd32x/build_engine/*.o cd32x/build_engine/crt.bin cd32x/build_engine/disc/APP.BIN && make -C cd32x ENGINE=1 START="0 0" ROUND=R6ED CART_ED=1 SCD_FPGA=1
# the launcher
EDCD_SAVE=1 bash <CD32X-BootCamp>/edboot/build_edcd.sh APP_mode1.bin cd32x/build_engine/SCDSH2.BIN EDCD_SONICCD.32X
# 12. the disc with its music
cp cd32x/build_engine/SCDENG.bin discs/SONICCD_R7FP_NOMUSIC.bin
python3 tools/build_audio_disc.py discs/SONICCD_R7FP_NOMUSIC.bin game_data/music --out discs/SONICCD_R7FP
md5sum APP_mode1.bin cd32x/build_engine/disc/APP.BIN cd32x/build_engine/engine.bin EDCD_SONICCD.32X
```

Steps 1-4, 7 and 8 are R6ED's: unchanged.

The md5s from this build:

| File | md5 |
|---|---|
| `APP_mode1.bin` | `0e38b06917482332d3e09c529d0e6e93` |
| `cd32x/build_engine/disc/APP.BIN` | `29ea95b2d52c50d15613d7b5ca9b415a` (R6ED's) |
| `cd32x/build_engine/engine.bin` | `bb02bfd18a6ec42e0a71fb9cd2d72e4c` |
| `EDCD_SONICCD.32X` | `65ed74075151859e9fee7a01fbd4fa3a` |

## Building the core (Quartus, the owner's PC)

The core is krikzz's `mega-ed-pub` (MIT) `fpga_pro` project with `map_scdss` in place of `map_ssf`, in
`fpga_work\mega-ed-pub\fpga\fpga_pro\map_scdss` (`mega-pro.qsf` lists `hub.sv`, `map_ssf.sv`, `ssx_core.sv` and
`map_scdss.sv` from `..\..\mapper\map_scdss\`).

**Step 1 (13 Nov):** the copied project builds to krikzz's own `mega-pro.rbf` byte for byte (md5
`3ea59e17f1c34f322da2ffb68f0aa3ec`).

**Step 2 (14 Nov):** the engine without the block masks. Five seeds, all fit and meet timing. 5,180 of 15,408 logic
elements (34 %), 3,182 registers, setup slack +5.3 to +6.1 ns at 50 MHz.

The first try did not fit: Quartus 25.1 built the remap table into 10,240 registers. It is now its own module
written to Quartus's dual-port RAM template, with `ramstyle = "M9K"`.

**Step 3 (14 Nov):** with the block masks. All five seeds fit and meet timing. 5,279 logic elements (34 %), 3,243
registers, 173,056 memory bits (34 %).

| seed | setup slack (50 MHz) | hold slack | `scdss3_seedN.rbf` SHA-256 |
|---|---|---|---|
| 3 | +4.688 ns | +0.390 ns | `5ee42e07b3bba0475a817467a27f246c209b70dcc4c16b43144f90859919cd0c` |
| 5 | +5.271 ns | +0.408 ns | `8cd649b17e69ef0fc22a3304909236235ddff533ba0788e5f9a39000a9e56661` |
| 7 | +4.863 ns | +0.397 ns | `8b949a864201f0aa1c3b3d41d2a6a3ab9ae6013906d8cb578781893af367a8f9` |
| 11 | **+5.529 ns** | +0.409 ns | `7adbbac4e468ab9427b9eca5fa977faa4739737fb417d982f3ad161497c2568e` |
| 13 | +4.614 ns | +0.410 ns | `3fc58173aab94032f797b3c4a00937f00dbcfa51eae3ccd449946648e992a733` |

Seed 11 has the most margin: it is the one to try first.

**Notes on the bats:**
- `build_scdss_step2_seeds.bat` / `build_scdss_step3_seeds.bat` add a line break before the seed's line, because
  krikzz's project file ends without one.
- They stop at the first seed that does not fit.
- They keep each seed's summaries and rbf (`scdss_seedN.rbf` / `scdss3_seedN.rbf`, with SHA-256s in
  `done_scdss_step2.txt` / `done_scdss_step3.txt`).
- A seed with a negative slack failed timing: do not flash it.

## Trying it on the console

The disc and launcher come from the build above. Step 3's `scdss3_seed11.rbf` goes next to the launcher on the SD
card, named `mega-pro.rbf`.

What to look for in special stage 1:
- the floor with all its rows and colours;
- the swirl moving;
- how many pictures a second you get.

Without the rbf, the same disc and launcher play the R6ED way (the chip's floor). That is the comparison.

## Testing in ares

The model is on a local branch of ares_android (`fpga-scdss`, the board's `scdss` configuration). It is never on
main and is not pushed without the owner. Put a `mega-pro.rbf` and a `mega-pro.rbf.ares` with the line `scdss` beside
the launcher. ares cannot run a bitstream: it runs the model.

- The engine's time runs on the cart's thread at 50 MHz. The status shows BUSY for as long as the RTL would take
  (the model's estimate, 5-10 % above the RTL's own in Verilator).
- With the engine off, special stage 1 runs byte for byte as in ares v1.9 (screenshot and SDRAM).
- ares cannot show the cart's bus timing (README-FPGA-FINDINGS.md). A green ares run is not a console pass.

## Checked so far

- **PC check:** 3,000 random frames (96 million pixels) through the commands, and all 8 special stages' own floors
  on a camera path recorded in ares: 0 pixels differ from the engine's `Draw3DSkyLayer`.
- **Verilator:** the console takes its data 60 ns into a read, the memories return garbage until they settle, and
  random console traffic runs alongside.
  - Random floors and the eight real floors: 0 words differ.
  - The core turned off and on again (a second special stage): 0 words differ.
- **Quartus:** steps 2 and 3, above.
- **Not yet:** the console.
