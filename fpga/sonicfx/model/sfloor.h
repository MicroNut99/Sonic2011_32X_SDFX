/* sfloor.h - Sonic2011_32X_SDFX: the special stages' floor drawn by the Mega EverDrive PRO's FPGA
 *
 * The definition of the floor engine of the game's core (fpga/sonicfx), to the bit.  sfloor.c is the reference model:
 * the same C runs in the ares model (a local branch of ares, never its main), in the Verilator check of the RTL (sim/)
 * and in the PC check against the engine's own Draw3DSkyLayer (test/).  The RTL (rtl/sfloor_core.sv) is checked
 * against it.  It is the 'scdss' engine of Sonic CD 2011 CD32X (R7FP) on other memories:
 *
 * WHAT IT DRAWS: the engine's Draw3DSkyLayer (RSDKv3 Drawing.cpp, the software renderer without drawStageGFXHQ): the
 * floor's 100 screen rows (lines 124-223), 320 pixels each, every pixel the last non-zero one of its four samples, as
 * the engine writes them.  A pixel whose four samples are all 0 (see-through, or outside the map) is 0.
 *
 * ITS MEMORIES - none of them is one the console uses, so no access of the engine can meet one of the console's:
 *  - the cart's second PSRAM (banks 16-31; the sound core's bank is at its start): the stage's tiles at cart
 *    SFL_TILES (1024 x 256 bytes, copied there by the cart's MCU from the scene image's file on the SD card: the
 *    68000's command 82) and the 256 x 256 map at SFL_MAP (written by the engine itself from the MAPR commands).
 *    The sound core reads the same chip: it comes first, and the engine does its access again (both run on the one
 *    clock: nothing here is asynchronous).
 *  - the picture: 16,000 words of the FPGA's block RAM.  One picture: FRAME draws it, the status's toggle flips when it
 *    is whole, the SH2 copies it, then the next FRAME.
 *
 * THE CART (as the SH2 sees it at 0x02000000 + / cache-through 0x22000000 +), always - there is no key and no off:
 *    0x3F0000 - 0x3F7CFF  the picture: row k's pixel p at byte 320 k + p (above 0x3F7CFF to 0x3F7FFF: 0)
 *    0x3F8000 - 0x3FBFFF  the command port: a 16-bit read of 0x3F8000 + 2 w sends the 13-bit word w, and returns the
 *                         status
 *    0x3FC000 - 0x3FFBFF  the status (a read sends nothing)
 *    (0x3FFC00 - 0x3FFFFF: the sound core's commands and status words)
 *    The game keeps nothing from 0x3F0000 on (sdfx/build.sh, tools/sdfx_rom.py check it).
 *  - A command: SFL_OP(op, arg) (bit 12 set), then its data words SFL_DATA(v) (bit 12 clear, 12 bits).  A data word
 *    while no command waits for data is dropped.
 *  - Commands are queued (1024 words) and run in order; while the queue is nearly full the status's FULL bit is set
 *    and the game waits before sending more.
 *
 * THE STATUS: bits 15-8 SFL_ID, 7-4 the last PING's nibble, 3 the frame toggle (flips when a picture is finished),
 * 2 always 0, 1 FULL, 0 BUSY (a command queued or running).
 *
 * MIT licence (as krikzz's mega-ed-pub, which the RTL sits beside); Sonic2011_32X_SDFX, 2026. */
#ifndef SFLOOR_H
#define SFLOOR_H
#include <stdint.h>

#define SFL_ID 0xC6

#define SFL_PIC 0x3F0000          /* the picture as the console reads it */
#define SFL_CMD 0x3F8000          /* the command port */
#define SFL_STAT 0x3FC000         /* the status alone */
#define SFL_END 0x3FFC00          /* (the sound core's window from here) */

/* the second PSRAM (cart addresses; the chip's own byte address is this - 0x800000) */
#define SFL_TILES 0xD00000        /* 1024 tiles x 256 bytes: the tile's 16 rows of 16 pixels (bank 26) */
#define SFL_MAP 0xD40000          /* 256 x 256 words: entry (my, mx) at + 2 (my * 256 + mx) */
#define SFL_ROWS 100              /* screen lines 124 - 223 */
#define SFL_COLS 320
#define SFL_PIC_WORDS 16000

/* a map entry (12 bits): the logical tile (bits 0-9), its direction (bits 10-11: the engine's FLIP_NONE 0, FLIP_X 1,
   FLIP_Y 2, FLIP_XY 3) */
#define SFL_ENTRY(tile, dir) ((uint16_t)(((tile) & 1023) | ((dir) & 3) << 10))

#define SFL_OP(op, arg) ((uint16_t)(0x1000 | ((op) & 15) << 8 | ((arg) & 255)))
#define SFL_DATA(v) ((uint16_t)((v) & 0x0FFF))
enum {
    SFL_SIZE  = 1,  /* arg = xsize (1-32: the layer's width in 128-pixel chunks); 1 word: ysize (1-32) */
    SFL_MAPR  = 2,  /* arg = map row my (0-255); then 256 words: the row's entries mx 0-255 (SFL_ENTRY) */
    SFL_TMASK = 3,  /* 1 word: count - 1 (0-1023) - the tiles 0 .. count - 1 are in the PSRAM (the MCU's copy is done):
                       which of each one's 16 blocks of 4 x 4 pixels have a pixel (Sfl's tmask) */
    SFL_REMAP = 4,  /* 2 words: the logical tile, the physical tile (0-1023) whose pixels it shows (Copy16x16Tile;
                       TMASK first) */
    SFL_IDENT = 5,  /* every logical tile shows its own pixels (TMASK first) */
    SFL_FRAME = 6,  /* arg = the first sample row's number above 8 (0: the special stages' floor, rows i = 8, 9, ...;
                       the title's clouds start further out: output row k samples rows 8 + arg + 2 k and the next);
                       13 words: X (3 words: bits 0-11, 12-23, 24-31), Z (3), Y (3), sin (2: bits 0-11, 12-15), cos
                       (2) - the engine's layerXPos (XPos >> 4), layerZPos (ZPos >> 4), layerYPos, sinM / cosM of the
                       angle: the picture */
    SFL_PING  = 14  /* arg = a nibble: the status shows it */
};

/* the RTL's costs in clocks (the Verilator check measures them: sim/), for the time the ares model holds BUSY */
#define SFL_CLK_RD 9      /* a PSRAM read the pixel loop waits for (asked, 7 clocks, taken) */
#define SFL_CLK_PAIR 1    /* a pixel pair's write (block RAM) */
#define SFL_CLK_ROW 3     /* a row's start */
#define SFL_CLK_MASKW 9   /* a TMASK word: a PSRAM read */

typedef struct Sfl {
    uint16_t pic[SFL_PIC_WORDS];
    uint16_t remap[1024];
    /* each tile's 4 x 4-pixel blocks that have a pixel (bit by * 4 + bx; TMASK works them out, all set after a reset):
       IDENT / REMAP copy the shown tile's into rmask, and a sample in a block with no pixel is 0 at once - no memory
       read (the see-through floors twice as fast). So TMASK goes before IDENT and REMAP, as the game sends them */
    uint16_t tmask[1024];
    uint16_t rmask[1024];
    int xsize, ysize;               /* 1-32 */
    int ping, toggle;               /* status: the last ping, the frame toggle */
    int op, arg, n, need;           /* the command being gathered: its op, its arg, words so far, words it needs */
    uint32_t w[16];
    int maprow;
    uint32_t reads, writes;         /* (the work done: PSRAM reads, PSRAM writes) */
    uint64_t clocks;                /* the RTL's time for the work so far (50 MHz clocks, the sound core silent): the
                                       ares model holds BUSY this long */
    uint16_t *chip;                 /* the host's: the second PSRAM's words (word n = cart 0x800000 + 2 n), 4 M of them */
} Sfl;

#ifdef __cplusplus
extern "C" {
#endif
void sfl_reset(Sfl *s);                                        /* power-on / map_rst (s->chip kept) */
void sfl_port(Sfl *s, uint16_t w);                             /* a console read of the command port sent word w */
uint16_t sfl_status(const Sfl *s);
int sfl_answers(uint32_t cart);                                /* the engine answers this console read (cart 0-0x3FFFFF) */
uint16_t sfl_read(const Sfl *s, uint32_t cart);                /* ... with this */
void sfl_frame(Sfl *s, int32_t X, int32_t Z, int32_t Y, int32_t sn, int32_t cs, int first); /* the picture */
#ifdef __cplusplus
}
#endif
#endif
