# Sonic CD (2011) on the Sega 32X - player's guide

For build R21, 29 Dec 2026. This is the version **without a Sega CD**: one `.32x` and a folder on the SD card.
The version on a disc, with a Sega CD, has its own guide: [PLAYERS_README_CD32X.md](PLAYERS_README_CD32X.md).
How it is built and how it works inside is in [README.md](README.md) and [docs/SDFX.md](docs/SDFX.md).

R4 is the last build called a release. R19 and R20 have been seen on the console since; R21 has run in the
emulator only so far.

## What you need

| | |
|---|---|
| Console | A Sega Genesis / Mega Drive with a **32X** attached. No Sega CD. |
| Flash cart | A **Mega EverDrive PRO**. No other cart will run it: the game reads its files through the PRO's processor and gets its sound and its special-stage floor from the PRO's FPGA. |
| SD card | About 1.5 GB free for the game's folder. |
| Controller | A three-button or six-button pad in port 1. |
| The game | **Your own copy of Sonic CD (2011)** from Steam. Its `Data.rsdk` is what the game folder is made from. Nothing of the game is in this repository. |

## Making the game folder

On a PC with the toolchains listed in the main README:

```
sh sdfx/build.sh /path/to/Data.rsdk out
```

That makes `out/Sonic2011_32X_SDFX/`. It takes about ten minutes.

The 1993 game's music is not in the 2011 game. From your own copies (`<data>` is the build's game data folder), if you want it:

```
python3 tools/sdfx_discmusic.py us "<the Sega CD disc's tracks, ... 02.mp3 to 35.mp3>" <data>/music out/Sonic2011_32X_SDFX/MUSS
python3 tools/sdfx_discmusic.py jp "<the Japanese soundtrack, named by its titles>"    <data>/music out/Sonic2011_32X_SDFX/MUSJ
python3 tools/sdfx_movie.py --song out/Sonic2011_32X_SDFX/MOV/MOV0.BIN "<the song>" 0.15 out/Sonic2011_32X_SDFX/MOV/MOV4.BIN
```

## Putting it on the card

Copy the whole folder `Sonic2011_32X_SDFX` to the SD card, anywhere you like. Keep everything in it together:

```
Sonic2011_32X_SDFX/
  Sonic2011_32X_SDFX.32x    the game - this is what you start
  mega-pro.rbf              the core for the PRO; it must stay beside the .32x
  IMG/  MDG/  FLR/          the scenes, the levels, the special stages
  MUS/  MUSU/               the 2011 game's two soundtracks (Japan, US)
  MUSJ/  MUSS/              the 1993 game's two (Japan, US); may be left out
  MOV/                      the opening movie
  SFXBANK.BIN               the sound effects
  SONICCD.SAV               your save
```

Do not rename the folder's files and do not move `mega-pro.rbf` away: the PRO loads it by itself because it
sits next to the `.32x`.

## Starting

1. Put the card in the PRO, the PRO in the 32X, switch on.
2. In the PRO's menu open the folder and start `Sonic2011_32X_SDFX.32x`.
3. The title appears after a few seconds. Press **Start**.

## Controls

| Button | In a level | In the menus |
|---|---|---|
| D-pad | move, look up, crouch | move the cursor |
| A, B or C (X, Y, Z too) | jump; down + jump is the spin dash | choose |
| Start | pause | choose / start |

In a special stage: left and right steer, a jump button jumps.

## The game's own menus

From the title, **Start** opens the Main Menu:

| Entry | What it is |
|---|---|
| START GAME | four save files; begin a new game or go on with one |
| TIME ATTACK | race the zones you have reached |
| LEADERBOARDS | your own best times |
| ACHIEVEMENTS | the 2011 game's list. The game gives them to **Sonic** only |
| HELP & OPTIONS | HOW TO PLAY, the CONTROLS, SETTINGS |
| SOUNDTRACK | the music (below) |
| EXTRAS, EXIT GAME | as in the 2011 game |

**The opening movie.** Leave the title alone and it plays the opening movie, the next time a demo, and so on in turn.
**A**, **B**, **C** or **Start** ends it.

**The soundtrack.** Main Menu -> **SOUNDTRACK** has four: the 2011 and the 1993 game's music, each Japanese / European (JP) or
US. Up and down choose the year, left and right the country, **A** or **Start** plays it. The choice is kept in your save. With
JP of 1993 the opening movie has its song sung. (Main Menu -> **HELP & OPTIONS** -> **SETTINGS** -> **MUSIC** is the same choice.)

**Saving.** The game saves by itself into `SONICCD.SAV` in the folder. To keep a backup, copy that one file.
To start over, replace it with the one from a fresh build.

## The Options Menu (this port's own)

At the title, hold **A + B + C** and press **Start**. Or open it from the Main Menu: HELP & OPTIONS, then
SETTINGS. **B** goes to the Main Menu.

| Row | What it does |
|---|---|
| PLAYER | Sonic or Tails |
| START GAME | begins the game with the choices below |
| STAGE SELECT | any act, any time period, any special stage |
| LIVES | how many you start with |
| DEMO PAD | off for play (on: the console plays by itself, for testing) |
| DEBUG MODE | the 2011 game's debug mode |
| UNDERWATER | the underwater colours in Tidal Tempest, on or off |
| MUSIC | the same four soundtracks as the Main Menu's SOUNDTRACK |
| CREDITS | who made this possible |

## What to expect

- **The levels run at 60 frames a second.** They are drawn by the Genesis itself, the way the 1993 game was.
- **The special stages are slower** - 20 pictures a second, 30 in places. They are playable; they are not as smooth as the levels.
- **The picture is 320 x 224** with the Genesis' colours in the levels. It is not the widescreen picture of
  the 2011 release.
- **Loading is short**: a second or two between scenes, a black screen with no loading picture.
- **Music that loops starts again from its beginning** instead of from the loop point inside the track.
- **Sound effects come from the centre** - they are not panned left and right.

## If something goes wrong

| What you see | What to check |
|---|---|
| A black screen after starting the `.32x` | `mega-pro.rbf` is not beside the `.32x`, or the folder is incomplete. Copy the whole folder again. |
| The game starts but there is no sound | The core did not load: the same check. The stock PRO core plays no music for this game. |
| It stops at a black screen between scenes | A file is missing or the card had a read error. Copy the folder again; try another card. There is no error message on screen yet. |
| The save is gone | `SONICCD.SAV` was replaced when you copied a new build over the folder. Copy your backup of it back. |
| An update | Copy the new files over the old folder. `MUS`, `MUSU`, `MUSJ`, `MUSS`, `MOV` and `SONICCD.SAV` only need copying again if the update says so. |

## Thanks

SEGA and Sonic Team for the game. Christian Whitehead for the 2011 remaster. Rubberduckycooly and RMGRich for
the decompilation of its engine. Chilly Willy and Victor Luchits (viciious) for the 32X tools this stands on.
krikzz for the Mega EverDrive PRO and for publishing its core. Port: MicroNut99, with Claude (Anthropic).
