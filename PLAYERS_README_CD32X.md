# Sonic CD (2011) on the Sega CD + 32X - player's guide

For the disc builds **R7AP** and **R7CD**, 14 Nov 2026. This is the version **on a disc**: the levels and the music come
from a CD in the Sega CD. The version without a Sega CD is newer and has its own guide:
[PLAYERS_README.md](PLAYERS_README.md).

> **Read this first.** Both builds have run in an emulator only; there is no record of a console run of either. A packed
> build before them (R6ED AP, 1 Nov 2026) stopped on the console before the title. A test launcher for it did start,
> with stuttering sound and a slow game. If you want the version that is known to run on real hardware, play the one
> without the Sega CD.

## What you need

| | |
|---|---|
| Console | A Sega Genesis / Mega Drive with a **Sega CD** and a **32X**. |
| Flash cart | A **Mega EverDrive PRO**. The disc is started from its menu, and it takes the place of the RAM cart. |
| Disc | A blank CD-R, 74 or 80 minutes. The disc is 56:52 long. |
| Controller | A three-button or six-button pad in port 1. |
| The game | **Your own copy of Sonic CD (2011)** from Steam. The disc is made from its `Data.rsdk`. Nothing of the game is in this repository. |

## Which build

| Build | Launcher | Disc | The difference |
|---|---|---|---|
| **R7AP** | `EDCD_SONICCD_AP.32X` (14 MB) | `SONICCD_R7AP.cue` + `.bin` | the title and Palmtree Panic 1, in all its times, are inside the launcher: they start sooner |
| **R7CD** | `EDCD_SONICCD.32X` (small) | `SONICCD_R7CD.cue` + `.bin` | everything is loaded from the disc |

**A launcher and its disc belong together.** Do not mix the two builds, and do not use an older launcher with these discs.

## Setting it up

1. Burn the build's `.cue` (with its `.bin` beside it) to the CD-R. It holds the game's data and 38 music tracks.
2. Copy the launcher **and** `mega-pro.rbf` into one folder on the EverDrive's SD card. `mega-pro.rbf` is the core that
   draws the special stages' floor. Without it the game still draws the floor, the old and slower way.
3. The files with `NOMUSIC` in their names are not needed for playing.

## Starting

1. Put the disc in the Sega CD and the EverDrive in the 32X, switch on.
2. In the EverDrive's menu start the launcher (`.32X`).
3. A loading picture with a bar comes first, then the title. Press **Start**.

Loading times, measured in the emulator:

| | R7AP | R7CD |
|---|---|---|
| Title | about 33 seconds after power-on | about 40 seconds |
| Palmtree Panic 1 | about 6 seconds | about 18 seconds |
| Main menu | | about 10 seconds |
| Special stage 1 | about 16 seconds | about 16 seconds |

## Controls

| Button | In a level | In the menus |
|---|---|---|
| D-pad | move, look up, crouch | move the cursor |
| A, B or C (X, Y, Z too) | jump; down + jump is the spin dash | **A** chooses |
| Start | pause | choose / start |

In a special stage: left and right steer, a jump button jumps.

## The game's own menus

From the title, **Start** opens the main menu. **START GAME** has four save files, then the choice of the player: Sonic,
and Tails once the game unlocks him. **TIME ATTACK** opens a zone once you have played it in the game.

**Saving.** The game saves by itself. Started from the EverDrive, the save goes to the EverDrive's battery memory, which its
menu keeps on the SD card under the launcher's name. A launcher with another name starts with an empty save.

## The Options Menu (this port's own)

Hold **A + B + C** and press **Start**, at any time: at the title, in the menus, in a level.

| Row | What it does |
|---|---|
| PLAYER | Sonic or Tails |
| START GAME | begins at Palmtree Panic 1 with the choices below |
| STAGE SELECT | any act, any time period, any special stage |
| LIVES | how many you start with |
| DEMO PAD | off for play (on: the console plays by itself, for testing) |
| DEBUG MODE | the 2011 game's debug mode |
| 2ND SH2 | the 32X's second processor helps draw the menus and special stages |
| STAGE SFX | each stage's own sound effects |
| UNDERWATER | the underwater colours in Tidal Tempest |
| CREDITS | who made this possible |
| BIG CART | for a 16 MB RAM cart; leave it off on the EverDrive |

## What to expect

- **Loading between scenes**: everything that is not in the launcher comes from the disc.
- **The music is CD audio.** It loops at the game's own loop point, stops and goes on with the pause, and fades. There may be
  a short gap at the loop while the drive looks for the place.
- **The special stages** run at 20 to 30 pictures a second in the emulator with `mega-pro.rbf`.
- **The picture is 320 x 224** with the Genesis' colours in the levels, not the 2011 release's widescreen.

## If something goes wrong

| What you see | What to check |
|---|---|
| Green text that stops at `OPENING IMAGE.RAW` | This is the stop seen on the console with R6ED AP. Switch off and try again; it is a known open fault, not your disc. |
| The title comes, the stages do not load | The launcher and the disc are from different builds. |
| `NOT ON THE DISC` in the Options Menu | The disc does not hold that stage: burn the build's own `.cue`. |
| The special stages are slow | `mega-pro.rbf` is not beside the launcher. |
| No music | The disc was burned from the `NOMUSIC` file. |
| The save is empty | You started a launcher with another name. |

## Thanks

SEGA and Sonic Team for the game. Christian Whitehead for the 2011 remaster. Rubberduckycooly and RMGRich for the
decompilation of its engine. Chilly Willy and Victor Luchits (viciious) for the Sega CD and 32X tools this stands on. The
Kobo / OpenLara CD32X framework for the boot code. krikzz for the Mega EverDrive PRO and for publishing its core. Port:
MicroNut99, with Claude (Anthropic).
