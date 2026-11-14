/* ssx.h - Sonic CD 2011 CD32X: the special stages' floor drawn by the Mega EverDrive PRO's FPGA ("SSX")
 *
 * The definition of the engine, to the bit. ssx.c is the reference model: the same C runs in the ares model (a
 * branch of ares_android, never its main), in the Verilator check of the RTL (sim/) and in the PC check against the
 * engine's own Draw3DSkyLayer (test/). The RTL (rtl/ssx_core.sv) is checked against it.
 *
 * WHAT IT DRAWS: the engine's Draw3DSkyLayer (RSDKv3 Drawing.cpp, the software renderer without drawStageGFXHQ):
 * the floor's 100 screen rows (lines 124-223), 320 pixels each, every pixel the last non-zero one of its four
 * samples, as the engine writes them - all 100 rows (the SH2's own floor samples every other row, PM_SKY_ROWS2), no
 * 13-bit limit (the Sega CD's chip's), the flips as the port's PM_SKY_FLIPY 0xF0. A pixel whose four samples are all
 * 0 (see-through, or outside the map) is 0 in the picture: the SH2 copies the picture through the 32X's overwrite
 * image, which does not write a 0 byte, so what was drawn there before stays (as in the engine).
 *
 * THE CART (as the SH2 sees it at 0x02000000 + / cache-through 0x22000000 +):
 *  - Off (power-on, the EverDrive menu's reset, and after OFF): the cart is krikzz's SSF mapper exactly. The
 *    engine only watches the command port's reads for the key.
 *  - On: the engine answers every console read of cart window 7, 0x380000-0x3FFFFF (whatever bank CTRL7 maps):
 *    0x380000-0x3EFFFF its SRAM byte (address - 0x380000), 0x3F0000-0x3FFFFF the command port (the status).
 *    Sonic's EDCD build never reads window 7 during a special stage (no act file there; the scene image ends
 *    below 0x260000; the game data pack is at 0x300000).
 *
 * THE COMMAND PORT: the SH2 cannot write the cart. A 16-bit cache-through read of cart 0x3F0000 + 2 w sends the
 * 15-bit word w and returns the status. w = 0 sends nothing (a status read only).
 *  - The key (when off): w = SSX_KEY0, SSX_KEY1, SSX_KEY2 in a row. Then the game PINGs twice with different nibbles
 *    and waits for each in the status (random cart contents cannot follow them): no answer = no core, the SH2 draws
 *    the floor itself as before.
 *  - A command: SSX_OP(op, arg) (bit 14 set), then its argument words SSX_ARG(v) (bit 13 set: never 0, never a
 *    command). A word that is neither while no command waits for arguments is dropped.
 *  - Commands are queued (1024 words) and run in order; while the queue is nearly full the status's FULL bit is set
 *    and the game waits before sending more. Nothing is ever dropped while the queue has room.
 *
 * THE STATUS (every command port read): bits 15-8 SSX_ID, 7-4 the last PING's nibble, 3 the frame toggle (flips
 * when a picture is finished), 2 the buffer that picture is in, 1 FULL, 0 BUSY (a command queued or running).
 *
 * MIT licence (as krikzz's mega-ed-pub, which the RTL sits beside); Sonic CD 2011 CD32X, 2026. */
#ifndef SSX_H
#define SSX_H
#include <stdint.h>

#define SSX_ID 0xC5
#define SSX_KEY0 0x5343
#define SSX_KEY1 0x4446
#define SSX_KEY2 0x0F5C

#define SSX_WIN 0x380000          /* cart window 7: the engine's while on */
#define SSX_CMD 0x3F0000          /* the command port */
#define SSX_PIC(b) (0x3E0000 + (b) * 0x8000) /* picture b (0 / 1) as the console reads it: SRAM 0x60000 / 0x68000 */

/* the SRAM (512 KB, 16-bit words: byte 2n is the word's high byte, as the 68000 and the SH2 see it) */
#define SSX_SRAM_WORDS 0x40000
#define SSX_TILES 0x00000         /* 1024 tiles x 256 bytes: the tile's 16 rows of 16 pixels */
#define SSX_MAP 0x40000           /* 256 x 256 words: entry (my, mx) at + 2 (my * 256 + mx) */
#define SSX_PIC0 0x60000
#define SSX_ROWS 100              /* screen lines 124 - 223 */
#define SSX_COLS 320

/* a map entry: the logical tile (bits 0-9), its direction (bits 10-11: the engine's FLIP_NONE 0, FLIP_X 1, FLIP_Y 2,
   FLIP_XY 3); bit 12 unused (0) */
#define SSX_ENTRY(tile, dir) ((uint16_t)(((tile) & 1023) | ((dir) & 3) << 10))

#define SSX_OP(op, arg) ((uint16_t)(0x4000 | ((op) & 15) << 10 | ((arg) & 1023)))
#define SSX_ARG(v) ((uint16_t)(0x2000 | ((v) & 0x1FFF)))
enum {
    SSX_SIZE  = 1,  /* arg = xsize (1-32: the layer's width in 128-pixel chunks); 1 word: ysize (1-32) */
    SSX_MAPR  = 2,  /* arg = map row my (0-255); then 256 words: the row's entries mx 0-255 (SSX_ENTRY) */
    SSX_TILE  = 3,  /* arg = count - 1 (0-1023); 2 words: the cart byte address of tile 0's pixels (bits 21-11, 10-0;
                       even): count x 256 bytes into the SRAM's tiles 0 .. count - 1, read as the console would read
                       them now (the SSF banks) */
    SSX_REMAP = 4,  /* arg = logical tile; 1 word: the physical tile (0-1023) whose pixels it shows (Copy16x16Tile;
                       TILE first: ssx.h Ssx's tmask) */
    SSX_IDENT = 5,  /* every logical tile shows its own pixels (TILE first: ssx.h Ssx's tmask) */
    SSX_FRAME = 6,  /* 13 words: X (3 words: bits 0-12, 13-25, 26-31), Z (3), Y (3), sin (2: bits 0-12, 13-15), cos
                       (2) - the engine's layerXPos (XPos >> 4), layerZPos (ZPos >> 4), layerYPos, sinM / cosM of the
                       angle: the picture into the buffer the last picture is not in */
    SSX_PING  = 14, /* arg = a nibble: the status shows it */
    SSX_OFF   = 15  /* off: krikzz's SSF mapper exactly, until the key */
};

/* the RTL's costs in clocks (the Verilator check measures them: sim/), for the time the ares model holds BUSY */
#define SSX_CLK_SRAMRD 7  /* an SRAM read the pixel loop waits for (asked, 5 clocks, taken) */
#define SSX_CLK_PAIR 5    /* a pixel pair's write (it takes the SRAM port 5 clocks) */
#define SSX_CLK_ROW 3     /* a row's start */
#define SSX_CLK_TILEW 11  /* a TILE word: a PSRAM read and an SRAM write */

typedef struct Ssx {
    uint16_t sram[SSX_SRAM_WORDS];
    uint16_t remap[1024];
    /* each tile's 4 x 4-pixel blocks that have a pixel (bit by * 4 + bx; TILE works them out, all set after a reset):
       IDENT / REMAP copy the shown tile's into rmask, and a sample in a block with no pixel is 0 at once - no SRAM
       read (the see-through floors twice as fast). So TILE goes before IDENT and REMAP, as the game sends them */
    uint16_t tmask[1024];
    uint16_t rmask[1024];
    int on, key;
    int xsize, ysize;               /* 1-32 */
    int ping, toggle, buf;          /* status: the last ping, the frame toggle, the last picture's buffer */
    int op, arg, n, need;           /* the command being gathered: its op, its arg, words so far, words it needs */
    uint32_t w[16];
    int maprow, mapn;               /* MAP: the row, its entries so far */
    uint32_t sramReads, sramWrites, psramReads; /* (the work done) */
    uint64_t clocks;                /* the RTL's time for the work so far (50 MHz clocks, the console off the cart): its
                                       caches emulated - the ares model holds BUSY this long (SSX_CLOCKS_* below) */
} Ssx;

/* a 16-bit word of the cart as the console would read it now (the SSF banks): for TILE */
typedef uint16_t (*SsxCart)(void *ctx, uint32_t cartByte);

#ifdef __cplusplus
extern "C" {
#endif
void ssx_reset(Ssx *s);                                        /* power-on / map_rst: off */
void ssx_port(Ssx *s, uint16_t w, SsxCart cart, void *ctx);    /* a console read of the command port sent word w */
uint16_t ssx_status(const Ssx *s);
int ssx_answers(const Ssx *s, uint32_t cart);                  /* the engine answers this console read (cart 0-0x3FFFFF) */
uint16_t ssx_read(const Ssx *s, uint32_t cart);                /* ... with this */
void ssx_frame(Ssx *s, int buf, int32_t X, int32_t Z, int32_t Y, int32_t sn, int32_t cs); /* the picture */
#ifdef __cplusplus
}
#endif
#endif
