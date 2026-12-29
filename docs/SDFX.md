# Sonic2011_32X_SDFX: how the SD + FPGA version works

One `.32x` started from the Mega EverDrive PRO's menu and one folder on the SD card. No Sega CD.
R1 and R2 ran on the owner's console on 27 Dec 2026 (title, acts, special stages 1 and 6, fast loads, FPGA clouds, effects in time). R4 (28 Dec 2026) is the release: on the console the owner confirmed the Tidal Tempest fix and saw no real issues.

## The folder on the card

```
Sonic2011_32X_SDFX/
  Sonic2011_32X_SDFX.32x   4 MB: 68000 program, SH2 loader, engine, first scene, data pack
  mega-pro.rbf             the core (fpga/sonicfx)
  IMG/L<n>S<nnn>.IMG       the scenes     MDG/G<n>S<nnn>.MDG   the acts' Genesis-layer data
  FLR/SKY<n>.BIN           the special stages' skies      FLR/TTLC.BIN   the title's clouds as tiles for the core
  SFXBANK.BIN              72 effects, 22,050 Hz        MUS/MUSnn.BIN   38 tracks, 44,100 Hz stereo
  MUSU/MUSnn.BIN           the US soundtrack's 30 tracks (Main Menu -> SOUNDTRACK)
  SONICCD.SAV              the save
```

`sdfx/build.sh <Data.rsdk> [out]` makes all of it from the owner's own game data; none of it is in this repository.

## Who does what

- **68000** (`sdfx/md/`): takes the place of the Sega CD's Sub-CPU. It answers the engine's commands on COMM0
  itself and talks to the PRO's MCU for files. Every routine that touches the MCU runs from work RAM with
  interrupts off and both SH2s parked in SDRAM, because the cart cannot be read while the MCU's registers are
  switched in. `tools/sdfx_lint.py` checks the linked program for this.
- **SH2s**: the engine, unchanged in what it draws. Scenes come from the card straight into cart memory in runs of up to 16 chunks.
- **MCU**: reads the files (about 5 MB/s) into the PSRAMs and the SRAM.
- **FPGA**: music and effects, and the special stages' floor.

## The special stages

The 32X used to draw floor and sky in software: 5-6 pictures a second. Now the floor comes from the FPGA
(the SH2 sends 13 words a picture and copies the result) and the sky is a Genesis plane the 68000 sets up.
Emulator with console timing: 20-22 pictures a second in stage 1, 15 in its water part.
**On the console (the owner's videos of stages 2-8, 28 Dec 2026): a steady 20 pictures a second, 30 in stretches**
(stage 6 up to 45) - the "emulator less 30 %" estimate was too low here. The skies and the floors are clean in all seven.

## Not done

Loop points (a looping track restarts from its beginning), effect panning, text on screen
when the card fails. Not exercised even in the emulator: reset, time warps.

## R4 (28 Dec 2026): two fixes

### The strip of tiles in Tidal Tempest - a byte of 0 written to the 32X frame buffer is not written

**What the owner saw** (R2 on the console, the second demo, Tidal Tempest Zone 3 at 0'11"): a row of vine pieces
8 pixels high in the wall, moving with the background for a while. The 2011 game does not show it there.

**What it was.** The engine keeps each scene's layouts in the 32X frame buffer (the SDRAM is full): a layer's
tiles and its line scroll table - one byte a layer line, the number of the parallax band that line belongs to.
The frame buffer has a hardware rule: **a byte written as 0 is not written** (0 is "no pixel"; a 16-bit 0 is
written). The engine cleared the tables with `memset()`, and newlib's SH `memset()` stores the last 8 bytes of
every 256 one at a time. Those 8 bytes kept what the scene before had left. After special stage 1 (its sky's
second band) they held 1, so the background's layer lines 248-255 and 504-511 took another band's scroll
position: 8 lines of the wall drawn some 55 pixels to the side.

**How it was found.** The PC check of the planes showed 0 differing pixels (its layouts are in ordinary memory),
the 32X layer hidden in the emulator left the strip (so: the Genesis side), a dump of the Genesis VDP at that frame
had plane B's horizontal scroll at 870 on every line but 196-203 (303), the deformation tables in SDRAM were all
0, and a watch on writes to the frame buffer showed the table's last load leaving 8 words of every 256 unwritten.

**The fix** (`engine/Scene.cpp`, `scd_zero16`; confirmed on the console, 28 Dec 2026): the tiles and the line scroll tables are cleared with 16-bit
stores. After it plane B's scroll is one value on all 224 lines at that frame. Any act loaded after a scene
that left other values there could have shown the same strip.

**The rule for this port:** nothing in the frame buffer is cleared or set to 0 a byte at a time - not by
`memset()`, not by a `byte` field. (The menus are in SDRAM, so their byte fields are safe.)

### The title's music

On a recording of the 2011 game Sonic's turn begins 16 frames before the white flash and the music is first
heard 7 frames into it. Ours started 29 frames before the flash, before the turn. Now the track is opened and
its ring filled when the script asks (the picture stands still then: the stall is not in the turn) and the sound
core starts it `TTL_HOLD` (17) vertical blanks later (`plat_mars.cpp`, `sdfx_go`). Emulator: 10 frames into
the turn, 13 before the flash, at the same proportion (our turn takes 23 frames).

### The special stages against the 2011 game

All eight stages run in the emulator; their skies set beside the owner's recordings of the 2011 game show the
same pictures and colours, and the sky's objects move when Sonic turns. How far they move for a given turn was
not compared.

## Credits

Victor Luchits (viciious), Chilly Willy, krikzz; the decompilation of the 2011 engine by Rubberduckycooly and RMGRich.

## R5 and R6 (28 Dec 2026): the flash between levels

**What the owner saw** (R4 on the console, every level change; his video of Palmtree Panic 2 into 3 at 1:50): in the
black gap before the new level, the level shows for one game frame at full brightness - half drawn, the HUD's words
without their numbers - then black again for half a second, then the fade-in.

**R5 was wrong.** It set the engine's fade to black at the scene's start, on the reading that the first picture went
out before the scene's own fade. On the console the flash was still there at every level started from the title or a
menu (the owner's videos of 17:00 and 17:06). A watch on the engine's memory in the emulator showed why: the first
record's colours WERE black. The fade was never the fault.

**What it was.** When an act starts, the 68000 (`sdfx/md/sonic_sd.c` `c_planes`) wrote the act file's 64 colours into
the video chip at full. The act's first record is the largest there is - both planes whole and the sprites - and its
colour changes are its last part. The 68000 was still writing cells when the picture began, so the level was on
screen for a frame in the file's colours before the record's own colours (black) were written.

**The fix (R6).** `c_planes` starts the act with all 64 colours black; the SH2 sends all 64 with the first record
(`plat_mars.cpp`, `cramSync`). Also kept from the R5 work, corrected: a new scene holds the colour the last one
faded to for its first 12 engine frames (`engine/Scene.cpp`; black, or white after a time warp's flash).

**How it was found.** By the brightness of every frame of the owner's video (two frames at 38 in a run of 0), then
the same count on the emulator's frames - the emulator shows the same flash, at the demo's first level - and with R6
it is gone there. A recording is read frame by frame at its transitions: a contact sheet at one frame in five seconds
does not show a fault that lasts a thirtieth of a second.

**Open (the owner's video of a time warp, 17:06):** after the warp's first white flash the picture is frozen for 4.7
seconds - white shapes on blue - where the warp sequence should play; then white, a hard cut to black for the load,
and a hard cut back to white.

## R7 (28 Dec 2026): the screen's colour through a load; the title's speed measured

**R6 on the console** (the owner's videos of 19:06 and 19:12, every frame's brightness): nine black gaps in the demo
loop and one level started from the menu, none with a bright frame in it. The flash is gone.

**The time warp's fade.** The 2011 game (the owner's recording): fade to a pale white, the warp sequence (about 2 s),
fade to white, white while the new period loads, fade from white into it. Here: white, a hard cut to black for the
load, a hard cut back to white. R7: the colour the last scene faded to (`engine/Scene.cpp` `scdLoadRGB`) is what the
Genesis shows while the scene loads (`planes_off`: one colour in all 64 entries, the display left on) and what the
next act starts in (`c_planes`, the colour in COMM2's upper bits). Black for a level change, as before.
**Not run in the emulator** - no time warp can be made there yet.

**Open: the warp sequence itself.** Where the 2011 game shows its warp sequence, the port shows the level frozen as
pale shapes on blue for 2.5-4.7 s.

**Open: the title.** 10 pictures a second on the console and in the emulator (one every 6 vertical blanks). The
emulator's profile of it: 42 % of both SH2s' time in `pm_sprite_row` (the master 24.6, the slave 17.6), the slave idle
30 %, `scd_pm_draw3dscene` 8.5 %, `pm_present` 4.3 %, `scd_pm_rect` 4.2 %. The master is the limit; the sprites'
rows are not shared evenly.
