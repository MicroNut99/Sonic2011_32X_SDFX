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
  MOV/MOV0.BIN             the opening movie (R18)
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

## R8 (28 Dec 2026): the time warp's own scene

The owner's video of R7 (19:56): the white is held through the load as meant, but (1) in the middle of it the screen was
black for 6 frames, and (2) before it the picture stood still for 4.2 s - white shapes on the level's sky colour - where
the 2011 game shows Sonic rising with stars over green noise. His question: "Why cant the player just go up and fade into
white? Isnt that what it suppose to happen?" - it is, and R8 draws it.

**The 6 black frames.** The 68000's planes-off (command 68, op 2) set the text mode up (`md_init_hw`: its own colours,
VRAM cleared) and only then wrote the hold colour into the palette. With a hold colour it now writes the palette and
nothing else: colours 1-63 the hold colour, colour 0 black so the border stays dark (the picture covers the screen).

**The still picture.** The game's script (Time Warp, draw) fades to (208, 255, 224), then turns every tile layer off,
clears the objects and fills the screen with 90 sprites of noise, 32 x 32 (14 pictures in `Global/Items3.gif`, two game
frames each, 4 pixels down a frame, flipped at random), Warp Sonic and his stars in front, for 32 + 120 + 40 frames;
then it fades to the same white for 180 frames and loads. `planes_frame` sent no record when no tile layer was on: the
act's last picture stayed, in the colours of the fade's last step. Now (`plat_mars.cpp`, `warp_frame`, cart code):

- the noise is plane A: 8 rows of 10 blocks of 4 x 4 cells, each block the picture and flip of the script's own tile
  entity, written every frame (1,280 name words), the plane's vertical scroll from the entities' y. 90 sprites of
  32 x 32 are more than the VDP shows (80 sprites, 320 pixels a line);
- its cells are made at build time (`tools/sdfx_warp.py` -> `engine/WarpCells.inc`, 7 KB in the cart): the act's sprite
  pack has the 14 pictures only in the nearest colours its palette lines had left (olive and grey in Palmtree Panic).
  They go over the act's first tile cells in the scene's first record - the scene ends in a load;
- its 8 colours (engine palette indices 6, 32-38, with the fade) go into the palette line no sprite of the frame uses;
- the noise's own sprite draws are taken out of the frame's sprite list (**a script frame's sheet is its object's,
  `spriteSheetID` - the frame's own `sheetID` field is not it**); Warp Sonic and the stars are the record's sprites.

SDRAM is full, so nothing new is kept between frames but `sgbBLayer = -28` ("the cells are in VRAM"). The plane wraps at
256 lines where the script's tiles wrap at 288, and shows the first 8 of the script's 9 rows: noise either way.

Tested in the emulator only: a warp forced in Palmtree Panic 1 (a local `--poke` in ares-headless: Warp.Destination 1,
Warp.Timer 219) - white, the noise with Sonic and the stars as in the 2011 clip, white through the load with no dark
frame, the past fading in from white. Not on the console when this was written.

**The title's speed** (10 pictures a second): measured, not changed in R8. A picture is 45 sprites (about 150,000
pixels: 7 big ones the two SH2s share by rows, 36 water strips of 512 x 4 and the planet on the first SH2 alone), the
sky's rectangle (32,000) and the core's clouds copied in (32,000). `PM_DEFER` (written, off): small sprites to the second
SH2 while the first goes on with the next one clear of it - the two SH2s' sprite time came out even (41 % / 46 % from
49 % / 35 %) and the picture still took 6 vertical blanks. What would move it: the water, the mountains and the sky on
the Genesis planes (line scroll), where they cost the SH2s nothing.

## R9 (28 Dec 2026): the Options Menu

- The owner: "put space between these lines" - a blank row after each of the header's lines (OPTIONS MENU, Sonic CD
  2011, SEGA 32X SDFX, Version); the rows below are 3 further down (`engine/Debug.cpp`, the `SCD_MENU_` numbers).
- **The menu was black in the emulator from R6 on**, found when a picture of it was asked for: R6 made command 68's act
  set-up start with the palette black (the act's first record brings its colours), and the menu's records carry no
  colours - it showed the font file's own. Command 68's COMM2 bit 4 now asks for the file's colours; the menu sets it.
  Every test run since R6 went through the menu blind (the level select reached its act), so nothing caught it:
  **a screen is looked at after a change to what it is set up by.**
- Open: in the emulator START GAME in the Options Menu opens STAGE SELECT's lists. The runs of R8 are timed as if it
  did the same there; not known for the console.

## R10 (29 Dec 2026): the time warp's timing

The owner's video of R9 (28 Dec 23:24) against the 2011 clip, every frame: the warp's scene 6.7 s on the console (2011:
3.4 s), the white after it 6.6 s (2.8 s). R8 wrote the plane's 1,280 name words every frame and the game ran at half
speed for it. Now the plane is written once (8 rows of 16 blocks, each a tile entity's picture and flip, in the palette
line no sprite uses - kept in `sgbBLayer`, written again if a sprite comes to need the line) and the noise changes by
where the plane stands: 4 lines down a game frame, and a jump of whole blocks every second frame, when the script gives
each tile its next picture. The white: the script's 180 frames, less 95 once it is full - this port's load takes about
1.4 s where the 2011 game's takes none. Emulator: the scene 4.4 s, the white 2.6 s.

## R11 (29 Dec 2026): the title, step 1 - its still parts on the Genesis

The owner, 28 Dec: "the title screen animation still needs work"; "We need to get the title screen moving as smoothly as
possible. Whatever it takes"; "Its going to need to be at least 30 to fool the human eye". **Measured at every frame of
both videos (60 a second): the 2011 game shows 60 new pictures a second on the title, the console (R9) 10.2**; the
clouds come round in 384 frames in both - the motion's speed is right, the picture rate is not; the fade after the
flash is 31 pictures in 31 frames in 2011, 4 pictures in 20 frames on the console. **A comparison with the footage is
made on every frame, not on samples** (the owner: "I hope you are using all 60fps to measure").

A title picture was 214,000 pixels for the two SH2s: the sky's rectangle 32,000, the core's clouds copied in 32,000,
36 water strips and two mountains 56,000, the emblem's halves 39,500, Sonic 12,500, the banner 17,600, the planet, the
hand, PRESS START. Step 1 (15 pictures a second in the emulator):

- the sky is the 32X's colour 0 (no priority bit: it shows where the Genesis shows its backdrop); the mountains and
  the water are the Genesis's plane B, the water's 14 strips by its line scroll, the planet 8 Genesis sprites
  (`FLR/SKY9.BIN`: `tools/sdfx_title.py --sky9`, from FLOOR9.BIN's 'TTL2' part) - REV R5F's way on the Sega CD, without
  its chip. `sky_begin` takes stage 9; the SH2 skips those draws and sends the strips' scroll and the planet's height
  in the picture's record (`title_hw_frame`);
- the clouds' rows go into the frame buffer itself, 0s too (not its overwrite image): nothing is under them;
- **the Genesis's colours are faded by the 68000, every vertical blank** (`sonic_sd.c` `ttl_step`). The 32X's palette
  fades at every blank; colours sent in the record came once a picture and a picture late - at the flash the mountains
  stood in full colour on a white screen. The SH2 gives each colour once, unfaded (command 80 op 10), and the fade as
  the master SH2's byte of COMM14 whenever it sets its own colours (0x40 | white << 5 | amount; never the parking
  handshake's A5, and a 0 after a park is no news). The 68000 has no multiply routine: the blend is a table of the 32
  levels made by adding. The Genesis's backdrop stays black: the border.

What is left for the 32X each picture: the clouds, the emblem, Sonic, the banner, the hand, PRESS START. Next: the
emblem (plane A) and Sonic's body (two layers of sprites: 20 colours, no cell-by-cell split into lines exists) to the
Genesis, the clouds behind the Genesis by their colours' priority bit, the banner kept in the frame buffer (nothing
moves over it); then the clouds' copy shared by the two SH2s. The Options-side main menu (the turning wedges) is 10.9
pictures a second on the console and is its own job.

## R12 (29 Dec 2026): the title, step 2 - 30 pictures a second and more

The owner's list, 29 Dec: "1. Title Screen. at 30fps+". In the emulator (console timing) the steady title is now **38
new pictures a second, never more than 2 frames on one picture** (R11: 15; R9 on the console: 10). Not yet on the
console.

- **The emblem is the Genesis's plane A, Sonic's body 20 Genesis sprites in two palette lines** (`FLR/SKY9.BIN`, now
  made from `Data.rsdk` too: `tools/sdfx_title.py --sky9 <Data.rsdk> <FLOOR9.BIN> <out>`; its table 'T3' at 0xB0 says
  where the names, the sprites' heights, the clouds' edge and the palette table are). The SH2 reads the file where the
  68000 loaded it (cart 0x380000) and sends the names and the sprites' heights in its records when the game first
  draws the three pieces, takes them away when it stops. **Under the flash's white they all go at once, a vertical
  blank each** - a step a picture made the eight pictures that come out of the white the slow ones.
- **The banner stays in the frame buffer**: drawn into both buffers once, then skipped; drawn again when anything but
  PRESS START goes over it.
- **The clouds are behind the Genesis by colour, not by drawing order.** The core's tiles (`FLR/TTLC.BIN`) use copies
  of the four cloud colours (colour | 0x40: 200, 203, 204, 215 - free in the title's palette) without the 32X's
  priority bit; right of the emblem, where the planet is, the copy loop turns them back into the colours themselves,
  which have it. **The colours themselves stay in front**: the flash's white rectangle is colour 151 - when 151 was
  the one behind, the mountains showed through the flash's first frame.
- **The clouds' picture is asked for a picture ahead**: after rows 0-79 are copied the core is told the next scroll
  (this one plus the last step), and draws while the SH2 finishes; a wrong guess draws again. Sharing the copy between
  the two SH2s was slower (both wait on the cart's bus) and is not in.
- **The Genesis's colours are the record's again, and R11's fade on the 68000 is gone** (`ttl_step`, command 80 op 10,
  COMM14's byte): it ran a blank behind the 32X's. `ttl_gen` makes the colours for the record from this frame's fade;
  a frame of logic alone sends a record too, a blank ahead, as a picture's is.
- **A record's colours as its first group** (`hw_md.s` `sgb_vblank`: an odd address is CRAM's, the words go in a row):
  63 colours among the palette changes at the record's end were written in the top border - dots there at every step
  of the fade. Read off every frame of the flash (`tmeas.py`: lit pixels in the border's first lines).
- State with no room in SDRAM (8 bytes left) lives in the Genesis sprite list's array, unused in picture mode (`TTG`).

Why not 60: 32,000 cloud pixels are read over the cart's bus every picture; that copy and the wait for the blank are
the master SH2's time now.

**The 2011 game's videos** (R18 has the opening; the owner, 29 Dec: "Why doesnt the Sega Atrack video play?"): the port has no video
player (`engine/Video.cpp` logs and skips). The opening and the endings are `.ogv` files beside `Data.rsdk`, not in
it. The plan when it is taken up: a stream converted at build time and played from the card with commands 38 / 46,
240 x 150 unstretched, 620 kbps or less, the sound 0.3 s early - the settings the owner found on his console with
another port's player.

## R13 (29 Dec 2026): special stage 1's sky - no flash of the other colour

The owner's list, 29 Dec: "3. special stage backgrounds. same as footage". **Read off all 60 frames a second of the
2011 footage and of two console videos (28 Dec 17:00 and 19:06): the sky's colour cycle has the right length (about
192 frames, red and blue 96 each), but on the console the whole sky stood in the other colour for 4-9 frames in the
middle of every phase - blue in the middle of red, red in the middle of blue. The 2011 game never does.** The emulator
showed the same, frame for frame.

What the game does (the host model, the palette calls logged a frame at a time): the swirl is 16 pictures, a new one
every 6 frames, and every 96 frames - at the swirl's brightest - it switches the whole screen's palette between banks 0
and 1 in the same frame as a picture change. A picture in the other bank is the other colour.

Three things kept the picture and its colours apart:

- the colours in a record were the picture before's: `pm_colours` made them after the record was sent. `sky_gen` makes
  them before it, from this frame's palette (as `ttl_gen` for the title);
- the colours went into the VDP in the next blank, the picture when its 240 cells were loaded: five blanks later, and a
  request or two behind when the SH2 is quick. Now the sky's colours (CRAM 1-47) are marked 0x40 in the record,
  `sgb_vblank` keeps them (`sky_pend`: the palette as of that record), `sd_step` files the palette under the picture
  that frame asked for, and writes it in the blank it switches plane B to that picture - which waits for it;
- the stage's first two records are black: the game's fade from black starts a frame in, and with the colours now on
  time the sky stood at full brightness for six frames while the 32X's part was still dark.

**A change that seems to do nothing is first checked for being in the build at all**: the first two tries marked the
colours in the wrong function (a text replace that found the forward declaration), and three builds were measured
before the Genesis's CRAM was dumped and showed it.

Still to compare against the footage: the sky's scroll when Sonic turns, stages 2-8, the fade in and out.

## R14 (29 Dec 2026): the main menu - 20 to 29 pictures a second, a true blend

The owner's list, 29 Dec: "4. menu animation. smoother, faster". Measured in the emulator with the console's timing: 8
new pictures a second before, **20-29 now** (mean about 25, the longest wait 4 frames); the console video of R9 showed
10.9. Not yet on the console.

The game draws three whole screens a frame here: four turning wedges (flat faces) and Sonic's picture over them twice
at half alpha.

- **One picture instead of three** (`tools/sdfx_menu.py` -> `FLR/MENU.BIN`, 73,728 bytes; the 68000 loads it into the
  cart, command 80 op 11): a pixel is kw x wedge + K, and the 102 pairs of the picture's colours fall into 36 classes,
  each with four CRAM slots, one a wedge. `menu_bg_colours` mixes them from the frame's palette and fade. The dither
  it replaces showed only one of the two Sonics.
- **The picture stays in the buffer.** Each buffer keeps the faces' spans a line and the frame's draw calls; a frame
  sets only the pixels that changed owner (`mb_resolve_part`, both SH2s) and draws a call again only where it changed
  or lies on a changed place. The dividing line, two 8 x 240 sprites that scroll, only at its notch.
- What cannot be done that way is drawn whole, and a spoilt picture is never shown (`bad`, `cool`, `unsafe`).
- **`pm_colours` never writes the plain palette into a class's slots**: it did, and put the blend back after; when it
  ran late the top lines showed it - a green band for one frame, 3 times in 335 frames. Contact sheets every 20 frames
  caught it by luck; `mnav.sh` now looks at every frame for a pixel that differs from both neighbours while they agree
  (it finds those three in the faulty build, none now).
- Records in the frame buffer are slow to read: moving the lists and the edge scan into SDRAM gave as much as the
  drawing changes. SDRAM is full, so they live in the Genesis sprite list's memory, unused in the picture mode.

## R15 (29 Dec 2026): the time warp's colours and pattern

The owner's list, 29 Dec: "2. time-warp. clean color and pattern transitions". Read off every frame of the 2011 footage,
the console's R9 (one warp) and R13 (two): **R13 on the console** - the static scene 261 frames (2011: 213; R9: 6.7 s),
49 new pictures a second of it (60), the white after it 171 and 175 (172), about 175 frames of white with a blue tint
(0), one torn frame a warp (0).

- **The blue white**: the script fades to (208, 255, 224); 224 is just over the edge of the Genesis's highest blue, so
  the last step of the fade turned blue. `sgb_fade565` takes 216 for it: level 6 (206), nearer than 7 (255). The
  screen that changed colour half way down (white to static, load to level) was the same fault.
- **The torn frame**: the noise's palette line was picked while the scene was empty; Warp Sonic came 24 frames later,
  needed that line, and the plane was written again in another - 1,280 words, more than a blank - under the new
  colours. The line is now one that neither Warp Sonic's nor his stars' frames use (looked up in the act's pack).
- **The speed**: the 90 noise tiles were still looked up and queued as sprites, then thrown away. Only the first is
  drawn now (`engine/Script.cpp`, DrawSpriteFX). The scripts' extraction did not know SCD_SDFX: the first build had the
  change preprocessed away - `SCD_AOT_DEFS` in `tools/build_native.sh`. Look at the generated code, not the source.

Emulator, R14 -> R15: the static 255 -> 218 frames, 51 -> 58 new pictures a second, blue frames 163 -> 0, torn 1 -> 0.

**R13 on the console, the rest** (videos of 29 Dec 11:42, 11:48, 11:50): the title 30 new pictures a second, steady
(two gaps of 3 frames in 16 s, all others 2; the emulator had said 38); special stage 1's sky, 24 s, no flash of the
other colour.

## R16 (29 Dec 2026): the Time Attack menu at 30 pictures a second

The owner, 29 Dec 12:32: "The Time Attack Menu needs serious work. ... The tiles in the windows should move smoothly.
30 fps". It had 4 new pictures a second. A frame of it is about 170 draw calls, 62 of them below the screen; from one
frame to the next the art in seven windows (64 x 67 each) and two strips move.

- **Kept pictures** (`KeepPic`, `kp_*`): each frame buffer keeps the list of its picture's calls (`KP_AT`). A call that
  is in the old list is left out, or drawn again only where something under it changed; a changed one is drawn only
  where no solid call after it covers it.
- **The second SH2 draws, the first goes on**: the first only writes the calls down (`kp_draw`); the second reads the
  list as it grows (`kp_slave`) while the first runs the game's next frame. The picture is shown when the second is
  through (`held`, `kp_held`). What the second reads must not change from frame to frame: no `pmSkip`, `pmPend`,
  palette - rectangles' colours are looked up by the first.
- **Frames that are not shown draw nothing**: the scenes' native scripts pass over their draw instructions
  (`SCD_DRAW_SKIP`, `scdDrawSkip`). The game's logic alone took more than a vertical blank, so ten pictures in a row
  were always skipped.
- **When nearly everything moves** (the panels slide in): the whole picture, each call only where it is seen
  (`kp_whole`).
- Anything the list cannot hold (scaled or turned sprites, flat faces, tile layers): the frame as before.

What cost the most on the way, each found in the profile: 8 places for "has this sprite a see-through pixel" when the
menu needs about 20 (scanned again every picture); the cursor's hollow frame read over a whole window; a strip that
moved one line put back over its whole old place, windows and all, instead of where it was seen.

Emulator (console timing): **4 -> 30 new pictures a second, one every second frame without a gap** in the steady menu;
panels sliding 5-9 -> 10-30; the first slide in after the load 8-15.

**The check** (`tools/kept_check.py`): every shown picture drawn again on the PC from its own list and compared: cursor
moves, two zones opened (the locks poked away), acts turned, back - 433 pictures, no wrong pixel. Also run: the other
scenes of list 0, a time warp, the demo loop, 0 traps.

**R14 on the console** (the owner's videos of 29 Dec 12:07-12:21; R14 by its main menu and the warp's blue white): the
title 29.9 new pictures a second, one gap of 3 frames in each 6 s measured; the main menu 20-32; special stage 2's sky
20, evenly.

## R17 (29 Dec 2026): the D.A. Garden, the credits, the Help's text; Time Attack at the cartridge's real speed

The owner's videos of R16 (29 Dec 14:13, 14:17), read at 60 pictures a second: Time Attack **20 new pictures a second**
(gaps of 2 and 3; the emulator had said 30), the Garden 3-5, the credits 5.5 with black text, the Help's text broken.
His words: "The windowed time attack tiles look better but need more work", "Select a stage: these need a lot of help",
"there is zero reason why the txt cannot be super clear", "I havent found where to change the CDDA between jpn and eng".

- **Use `ARES_32X_TIMING=everdrive`**, not `console`: it is fitted to the owner's console with this cartridge (its cart
  reads are 20 % slower). It gives the Garden of R16 the 4-5 his video shows. It is still a little fast for Time Attack.
- **Time Attack**: at that speed the first SH2 was the limit. `scd_pm_quick`: a script's plain sprite straight into the
  list (2,000 cycles a sprite before, 170 a picture); panels below the screen and `Draw3DScene` of frames that are not
  shown are passed over; and the first SH2, when it waits, takes rows of what the second is drawing (`KpShare`,
  `ks_run`, `kp_help`: one from the top, one from the bottom). 30 a second at `everdrive`.
- **The Garden's planet** (`tools/sdfx_globe.py` -> FLR/GLOBE.BIN, `gl_rows`): it was turned by one SH2 from the sprite
  sheet, a cache line a pixel. Now from blocks of 4 x 4 pixels, three sizes, both SH2s, and only what it uncovers is put
  back (`kp_globe`). The plane, birds and stars are calls of the list too (`rz_draw`). 4-5 -> 20-30; 5-12 while the sky
  fades. 237 pixels at the planet's furthest tips are left out. The track's name is drawn 9 lines higher (cut in half before).
- **The credits**: the text was black since R6 (the 68000 starts a screen with black colours, the first record brings
  them: this screen never sent any). I saw it in R16's emulator run and took it for the test's doing. Its plasma is half
  size each way, both SH2s.
- **The Help** (`tools/sdfx_help.py` -> FLR/HELP.BIN): the 2011 game shrinks 45-pixel letters by leaving out pixels.
  Now letters made for this size: Liberation Sans, 9 and 16 pixels, whole pixels only (SIL OFL). Japanese as the game's,
  averaged.
- **MUSIC** in the Options Menu: the same switch as Main Menu -> SOUNDTRACK (global Options.Soundtrack, save slot 38),
  which is below the visible part of the list. The short stage lists have room between their rows.
- `sdfx/build.sh` stops when a scene's script did not link: it had gone on with a slow interpreted one.

Emulator only. Time Attack: 401 pictures redrawn on the PC from their lists, no wrong pixel (`tools/kept_check.py`; it
does not know the Garden's and the Help's calls - those were looked at). Time warp, demo loop, all scenes of list 0: 0 traps.

## R18 (29 Dec 2026): the opening movie

The owner, 29 Dec: "Why doesnt the Sega Atrack video play?", "That was for the 1x cdrom. Lets bump that up for the SDCard
speed.", "please convert the video".

**Where it plays.** The 2011 game's scripts ask for `Opening` when a new game starts (an empty save slot, Sonic) and in
the Extras; its title only ever shows demos. Here the title does it too, as the owner expects of the Sega CD game: left
alone, the title shows the movie, the next time a demo, and so on in turn. A, B, C or START ends it.

**The file** (`tools/sdfx_movie.py`, `tools/sdfx_movie_enc.c`; made from `videos/Opening.ogv`, for the card only):
320 x 184, all 2,727 pictures at 30 a second, both soundtracks, 107 MB, 1.2 MB a second.

| | |
|---|---|
| a picture | 255 colours of its own (15 bits), four codebooks of 256 pixel pairs - 46 lines each -, a byte a pair: 32 KB |
| sound | the sound core's 8-bit code, stereo 44,100 Hz, 4 KB pieces |
| a record | 40 KB: a piece of the Japanese sound, the picture, a piece of the US sound. The MCU reads on from where it is: a place far away in a 107 MB file costs a walk along the file system's chain |

**The player** (`cd32x/engine/scd_movie.cpp`; commands 61 and 62 in `sdfx/md/sonic_sd.c`). The MCU copies a record in one
go, the picture to cart 0x380000 (14 places), the sound into the core's ring; 13 pictures are kept ahead. Both SH2s
decode a picture, one from the top line, one from the bottom, until they meet: 11 ms. It is shown at a vertical blank, its
colours in the same one. The clock is the core's place in the sound.

**Why the player is a file of its own.** Written into `plat_mars.cpp` it moved the menus' drawing code in the cart, and the
Time Attack menu's even 30 pictures a second (gaps 2, 2, 2) became 2, 3, 1, 2, 3, 1: which code shares a line of the SH2's
4 KB cache changed. The player is now behind everything else (`engine_sdfx.ld` `.movie`), uses `plat_mars.o`'s own names
by `objcopy`, and the engine before it is R17's byte for byte but for two calls' addresses. **A later change to
`plat_mars.cpp` can do the same to the menus: compare the gaps, not only the mean.**

Emulator only, at the everdrive timing with the card at 5,000 KB/s (the console's measured 32 KB in 7 ms): all pictures
in order, two blanks each (one blank now and then: 59.92 blanks against 30 pictures a second), pixels and colours of 180
frames in a row checked, the sound within a frame of the picture from 3 s to 84 s, the US soundtrack too. The card may be
slower than measured: 3,000 KB/s still shows every picture on time, 2,000 is uneven, 1,500 leaves pictures out. Title ->
movie -> title -> demo -> title, a skip, a new game with the movie: 0 traps. Time Attack as R17.

`Good_Ending`, `Bad_Ending` and `Pencil_Test` are not made yet (their numbers are 2, 3 and 1; `sdfx/build.sh` makes those
it finds in `videos/`); without its file a movie is passed over as before.

**R18 on the console** (the owner's videos of 29 Dec 17:17, 17:18, 17:20, read at 60 frames a second): the movie plays
from start to end - 2,703 of the 2,705 pictures looked at are there, 2 left out, most of them 2 frames each - and its
sound runs without a gap (the same place against the film's own within 3 ms from the 2nd second to the 82nd). In the
recording every sound is 0.6 s behind the picture, the menus' button sounds too (the highlight moves at 7.72 and 8.02 s,
the sounds are heard at 8.34 and 8.63): the recording's, not the movie's. Title 30-33 new pictures a second, Time Attack
about 30 (R16: 20), acts and the time warp 60, the main menu 24-35.

## R19 (29 Dec 2026): the menus' dead entries, the Help's pages, the title's music later

**What the videos of R18 showed**: in the game's Main Menu LEADERBOARDS did nothing; HOW TO PLAY, CONTROLS and SETTINGS
went dark and came back; EXIT GAME ended the program ("MAIN RETURNED" on black, until the power switch). The 2011 game
hands these to its PC or phone, and the engine has nothing behind them. `cd32x/engine/scd_menus.cpp`:

| Entry | Now |
|---|---|
| LEADERBOARDS | the Time Attack screen - the best times are there |
| ACHIEVEMENTS | a page with the game's twelve and those that are done; kept in the save (its slot 47, unused by the game), written at the next scene load, never in play; the title's demos earn none |
| HOW TO PLAY | the game's Help screen (in the engine, commented out) |
| CONTROLS | the Help screen, opened at its controls page |
| SETTINGS | the Options Menu; B there goes to the Main Menu (it did nothing) |
| EXIT GAME | the title screen |

**The Help's pages 5 to 9** kept page 4's text. A scene's data pack is what a 900-frame run on the PC opened, and that run
had turned to page 4: the engine's `LoadFile` fails without a word and the old text stays. All nine are in now
(`tools/build_game_data.py`). `tools/check_packs.py` walks every scene's bytecode for the texts, palettes and animations it
can ask for and lists what its pack lacks: nothing else that an English game asks for (left: the other languages' Help,
other acts' demos, palettes and players).

**The title's music** starts half a second later (`TTL_HOLD` 17 -> 47 vertical blanks). R12's 17 was measured from the
2011 game's recording; the owner, on the console, 29 Dec 17:41: "it still feels early". His ear decides.

As R18: the new code is behind the engine, and the engine's own is the same to the byte but for calls' addresses and that
constant (`cd32x/Makefile`, `--redefine-sym`). RAM: the last word but one before the stack (`MN_WORD`).

Emulator only: each entry there and back, all nine pages, two achievements over a power-off, Time Attack at 30, 0 traps.

**R19 on the console** (the owner's videos of 29 Dec 20:20, 20:26, 20:28, 20:33): SETTINGS, ACHIEVEMENTS, HOW TO PLAY with
all its pages, CONTROLS and LEADERBOARDS open and come back; the time warp is clean (about 2.6 s of white while the zone
loads); the movie plays from the title and returns to it. "88 Miles Per Hour" was not given: the game's scripts give
achievements to Sonic only, and Tails was played.

## R20 (29 Dec 2026): four soundtracks

**The owner:** "Would it be possible to add the original SonicCD soundtracks?" - "So that means there would be 4 choices of
cdda audio". Options Menu > MUSIC goes through JAPAN 2011, US 2011, JAPAN 1993, US 1993, right and left. The Main Menu's
SOUNDTRACK (JP / US) switches inside the chosen year (R21: it has the four).

| Choice | Folder | Made from |
|---|---|---|
| JAPAN 2011, US 2011 | `MUS`, `MUSU` | the 2011 game, as before |
| US 1993 | `MUSS`, 30 tracks | the tracks of the Sega CD disc (the owner's MP3 set, 22 kHz) |
| JAPAN 1993 | `MUSJ`, 37 tracks | the Japanese soundtrack (the owner's set, named by titles) |

`tools/sdfx_discmusic.py` makes both. Every file is checked by its sound against the 2011 track of its number.

- **The US music is the same recording in both games** (likeness 0.87 - 1.00). 1993's differs in its sound quality only.
- **The Japanese music is not** (0.15 - 0.92): other mixes. A real choice.
- The Japanese files play an act's loop two or three times and fade. The loop is found by the sound (62.7 - 122.0 s,
  likeness 0.93 and up) and the file cut to one. What comes before a loop is played again with it, as with the 2011 tracks.
- **The Past** has one mix for both countries (the 2011 game too marks no US version): US 1993 plays `MUSJ`'s.
- **Time Attack's menu** is the 2011 game's own: its track plays in all four. A track or a folder that is not on the card
  falls back to the 2011 one of the same country.

**The opening** in JAPAN 1993 is `MOV4.BIN`: the film with "Sonic - You Can Do Anything" as it was sung (`sdfx_movie.py
--song`; the song starts 0.15 s into its file, by its onsets against the film's own Japanese track). No such file: `MOV0`.

**How**: command 63 tells the 68000 the year; `c_music` picks the folder. The year is the save's slot 46 (free in the 2011
game), the country the game's own slot 38. The switch is in `scd_menus.cpp`, behind the engine: the engine's own bytes are
R19's but for calls' addresses. New: the title right after power-on plays the saved choice; up to R19 it was Japan's until
the menu had been opened once.

Emulator only (everdrive timing): the four at power-on, in Palmtree Panic's Present, Past, Good and Bad Future and in the
special stage, each heard and matched against its own file; the menus' two switches; the save over a power-off; the card
without the two folders; the movie in both 1993 choices (2,716 of 2,727 pictures seen from the first look, two blanks each);
Time Attack at 30; 0 traps. Not heard there: the bosses, the short tracks, zones 3 to 8 (their files are checked, the
way they are asked for is the same).

**R20 on the console** (the owner's video of 29 Dec 21:39; its sound held against the files): the title and the menu played
JAPAN 2011, the SOUNDTRACK page's US the US 2011 track, Palmtree Panic too. The 1993 pair was not reached: "there are only
two choices for music" - the page he used had the 2011 game's two.

## R21 (29 Dec 2026): the SOUNDTRACK page's four, the line beside Sonic's eye, Time Attack's even 30

**The page.** Two rows, 2011 and 1993, JP and US in each; up / down the year, left / right the country, A or START plays and
keeps it. It is an object of the menu scene's own script: `tools/sdfx_scripts.py` writes it again behind the scene's code (a
small assembler for the engine's bytecode) into a copy of `Data.rsdk` that only the scenes' images are made from. Its two
year labels are drawn into the menu sheet's free part, with a 3 of their own: the game's reads as an 8 on a TV. The Options
Menu's MUSIC row stays.

**The line beside the eye.** The owner: "There is a glitch in Sonics eye that could only be seen after the encoder was
removed" - his phone's videos of the TV, the last four 4K at 60 pictures a second. While the finger wags, a broken white
line, one pixel wide, stands right of the eye for 8 pictures.

- The game lifts Sonic's brow then: a 56 x 48 picture at 117, 48. The Genesis draws Sonic, the 32X drew the brow over him.
- **At the right edge of what the 32X has in front, his console shows the next 32X pixel for a part of a pixel.** There the
  next pixels are the clouds, under Sonic and unseen: white where a cloud is, nothing where the sky is. The glove's right
  edge shows it too: white dots on the clouds' lines, black ones (colour 0) below them. Neither the emulator nor his
  capture device shows it.
- Now the Genesis draws the brow: Sonic's sprites, six of them with other cells for those pictures (`FLR/SKY9.BIN`, the
  68000's command 64). The brow's duller rectangle (the two chips' colours differ) is gone with it.
- Beside the finger the clouds under Sonic are made colour 0 (`EngineCallback 64` in the title's script; `scd_menus.cpp`
  `mn_title_finger`).
- **The rule for later:** nothing bright in the 32X's picture, behind the Genesis, right of a front 32X edge.

**Time Attack.** Its pictures need 96 % of two vertical blanks, and the music's next 8 KB from the card stop both SH2s for
more than the rest. Whether it showed was luck: R21's first build had 15 long and 15 short pictures in 124, R20 one or two.
Now a single piece is 4 KB (`MS_SMALL`), and 8 KB only when one follows the other (the ring is filling): 403 to 407 pictures
of two blanks each, no long, no short one, from three start times.

Emulator only: the page's four by sound, the save, the title's stray pixels counted in every picture (R20: up to 51, the
line in 10; R21: 0), the brow, 45 s of music without a break in an act, a special stage and the Garden, 0 traps.

Open: an act's load is 110 vertical blanks dark, and one time in three 134 (R20 the same).
