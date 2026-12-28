# sonicfx: the FPGA core of Sonic2011_32X_SDFX

`mega-pro.rbf` for the Mega EverDrive PRO, loaded by the PRO's menu when it stands beside the `.32x`.
Three parts in one core:

| Part | File | What it does |
|---|---|---|
| Mapper | `mapper/map_sonicfx.sv`, `mapper/hub.sv` | krikzz's SSF mapper (unchanged, MIT: `LICENSE-krikzz.md`) with the two parts below behind it |
| Sound | `rtl/sonicfx_snd.sv` | Six effect voices from a bank in the second PSRAM and music streamed from the SD card through the SRAM ring. The sound core of SDCard-DeepStorage (kit 7) without the reverb line; it reports kit 0x20 |
| Floor | `rtl/sfloor_core.sv` | The special stages' floor: tiles and map in the second PSRAM, the picture (320 x 100 as 16,000 words) in block RAM, read by the 32X through the cart |

## Status

Checked in simulation and built with Quartus:

- `rbf/mega-pro.rbf`, SHA-256 `75c436b09f95e89d5f251bd038b7861ea349a867dbaedf19aa75abe13d591716`,
  Quartus Prime 25.1 Lite, EP4CE15F23C8, fitter seed 1: 14,570 of 15,408 logic elements,
  433,152 of 516,096 memory bits, every slack positive (`rbf/fit_timing.txt`; worst setup 5.057 ns).
  The build before it (FRAME without its arg, SHA-256 `8bb31361...f6bd4`) ran on the owner's console: title, acts,
  special stages 1 and 2 in the demos. This one has not run there yet.
- `test/sfloor_test`: the model against the engine's own floor routine, 400 pictures, 12,800,000 pixels, 0 differ.
- `sim/`: the sound core against its model sample for sample (0 differ), and the whole mapper through the
  console's pins with console reads and MCU copies in the way (0 floor differences, 0 samples differ, 0 PSRAM
  write faults). A picture takes the engine 6.7 to 9 ms.

## Cart addresses (always on, all below the game's own 4 MB)

| Address | Use |
|---|---|
| `0x3F0000`-`0x3F7CFF` | the floor's picture, read only |
| `0x3F8000`-`0x3FBFFF` | the floor's command port: a read of `base + 2w` sends the 13-bit word `w` (bit 12 set: a command, op in bits 11-8, argument in bits 7-0; clear: 12 bits of data) |
| `0x3FC000`-`0x3FFBFF` | the floor's status: `0xC6` in the high byte, then PING, a toggle, FULL and BUSY |
| `0x3FFC00`, `0x3FFE00` | the sound core's commands and status (SDCard-DeepStorage `docs/`) |

Floor commands: SIZE 1, MAPR 2, TMASK 3, REMAP 4, IDENT 5, FRAME 6 (13 data words; its arg moves the first sample row out, for the title's clouds: `tools/sdfx_title.py`), PING 14.
The MCU's addresses: tiles at `0xD00000`, map at `0xD40000`, the effects bank from `0x800000`, the music ring in the SRAM chip.

The two rules the core is built on: an MCU copy takes a memory chip ahead of everything else, and the core decides
"again or done" only from synchronised signals, two clocks after it took the data. The sound has the second PSRAM
ahead of the floor; the floor redoes any access the sound or the MCU cut into.

## Building

`quartus\build_sonicfx.bat 1 3 5` on Windows (paths at its top: Quartus Lite and a clone of krikzz's `mega-ed-pub`).
It copies the core into krikzz's tree as `map_sonicfx`, builds each seed and keeps the first that meets timing.

`make -C sim KRIKZZ=<mega-ed-pub>/fpga/mapper` builds the two Verilator benches; the model test is `test/sfloor_test.c` (how to build it is at its top).

A smaller build if room is ever needed: the music queue (`mfifo_a/b`, 4,096 flip-flops) as one M9K block.

## Credits

krikzz (Mega EverDrive PRO, `mega-ed-pub`, MIT), Chilly Willy (32X tool chain and start-up code),
Victor Luchits "viciious" (the 32X work this engine port leans on).
