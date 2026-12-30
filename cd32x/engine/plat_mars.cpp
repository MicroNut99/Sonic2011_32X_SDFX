// PORT32X S7b: the SH2 platform layer of the engine (engine/plat.hpp) - running from the cart.
// What the boot loader (cd32x/sh2_engboot.c) left: the engine image at cart 0x000000, the stage's
// console cart image at 0x080000, its mini data pack at 0x180000, and a boot record (lengths) at
// SDRAM 0x06001F00. The frame buffer (SH2-owned): record area 12 KB (here: the status box and its
// line table) | menus 34 KB | layout pool 82 KB.
#include "../../engine/RetroEngine.hpp"
#include "32x.h"
extern "C" {
#include "../../md/cart_verify.h"
#if SCD_PLANES
#include "../../md/md_planes.h"
#include "../../md/sgb.h"
#include "../../md/md_sprites.h"
#include "../../md/md_sprites.c" /* REV R3: compiled here (no Makefile change) */
#endif
}

/* Sonic2011_32X_SDFX (make SDFX=1): the game as a cartridge on the Mega EverDrive PRO with no Sega CD.  The engine is
   the disc game's; what the Sub-CPU did is done by the 68000 (sdfx/md/sonic_sd.c: the same commands, answered from
   the SD card) and by the PRO's FPGA sound core (the music: a stream; the effects: its six voices) - the SH2 gives
   the core its commands itself (below: "the sound core").  The engine's image starts at scd_image_start (the cart's
   head, sdfx/sh2, is before it); the scene image, the data pack and the acts' files are where the disc game has
   them.  No Sega CD graphics chip: the special stages' floor is the SH2's (command 80 is answered "none"). */
#if defined(SCD_SDFX)
extern "C" const char scd_image_start[]; /* cd32x/engine/engine_sdfx.ld */
#undef SCD_FPGA
#define SCD_FPGA 1 /* the special stages' floor by the game's FPGA core (engine/scd_sfl.h; the lines marked SONIC CD32X
                      FPGA are the disc game's R7FP hooks) */
#endif
#define CART_STAGE ((const unsigned char *)0x02080000) /* cached: the cart is read-only */
#define CART_PACK ((const unsigned char *)0x02300000) /* S7e: the data pack at 3 MB (the scene slot grew) */
#define SCD_BOOT_RECORD ((volatile unsigned int *)0x06001F00) /* "SCDB", engine, stage, pack bytes */
#define SCD_HEAP_LIMIT 0x0603D400u                            /* the master stack (8 KB, R1W) starts here (S7b3) */
#define SC_VDP_FBCTL (*(volatile unsigned short *)0x2000410A)
#define SC_CRAM ((volatile unsigned short *)0x20004200)
#define SC_FB ((volatile unsigned short *)0x24000000)
#define VBLANK_COUNT (*(volatile unsigned int *)0x06001F10) /* S7b5: counted by the loader's VBI */
#ifndef SCD_SCENE_CHECK
#define SCD_SCENE_CHECK 0 /* R1D */
#endif
#ifndef SCD_DEVMENU
#define SCD_DEVMENU 1 /* REV R4: the game starts in the dev menu (engine/Debug.cpp: level select, test switches) */
#endif
/* R1C: the loader's PC sampler (sh2_engboot.c, boot record [7] = &scdSampling). On, every 30 vertical
   blanks line 10 shows where the SH2 is: 8xxx = cart code 0x02000000 + xxx * 16, 7xxx = SDRAM. Only on
   while nothing waits for a COMM12 reply (scene loads and SH2 command 68 use COMM12). */
static void scd_sampling(unsigned int on)
{
    unsigned int a = SCD_BOOT_RECORD[7];
    if (a >= 0x06000000u && a < 0x06002000u)
        *(volatile unsigned int *)a = on;
}
static unsigned int scd_sampling_now() /* REV R4C: the sampler on (1) - it writes COMM8's high word and COMM12 */
{
    unsigned int a = SCD_BOOT_RECORD[7];
    return (a >= 0x06000000u && a < 0x06002000u) ? *(volatile unsigned int *)a : 0;
}
#define STATE(code) (*(volatile unsigned short *)0x2000402C = (unsigned short)(code)) /* Kobo's STATE (COMM12) */

void scd_status(int row, const char *t, int color);
void scd_text_on(); /* REV R4B: the Genesis display on (the loading picture off) - below */
// S7e7: defined HERE, before its first use in plat_present (S7e4-S7e6 defined it further down, so
// plat_present's readings block was silently compiled out)
#ifndef SCD_DRAW_DIAG
#define SCD_DRAW_DIAG 1 /* the drawing test disc - Genesis text stays on, line 10 shows the readings */
#endif
static unsigned int diagUntouched = 0; // S7e7: here too (used in plat_present)

// ---------------------------------------------------------------- the status box (32X layer)
// Line table: rows 0-207 show one transparent line, rows 208-223 the box - all inside the first
// 6 KB of the frame buffer (the record area), so menus and the layout pool are never touched.
// Kobo's 3x5 font, 16-bit writes (Kobo rule 4). The box sits bottom right (x >= 208) so Chilly's
// white and Kobo's green start-up lines stay readable.
static const unsigned char font3x5[][5] = {
    { 7, 5, 5, 5, 7 }, { 2, 6, 2, 2, 7 }, { 7, 1, 7, 4, 7 }, { 7, 1, 7, 1, 7 }, { 5, 5, 7, 1, 1 },
    { 7, 4, 7, 1, 7 }, { 7, 4, 7, 5, 7 }, { 7, 1, 1, 1, 1 }, { 7, 5, 7, 5, 7 }, { 7, 5, 7, 1, 7 },
    { 2, 5, 7, 5, 5 }, { 6, 5, 6, 5, 6 }, { 3, 4, 4, 4, 3 }, { 6, 5, 5, 5, 6 }, { 7, 4, 7, 4, 7 },
    { 7, 4, 7, 4, 4 }, { 5, 5, 6, 5, 5 }, { 4, 4, 4, 4, 7 }, { 5, 7, 7, 5, 5 }, { 6, 5, 6, 5, 5 },
    { 5, 5, 5, 5, 2 }, { 0, 0, 0, 0, 0 }, { 7, 2, 2, 2, 2 }, { 5, 5, 2, 5, 5 }, { 5, 5, 2, 2, 2 },
    { 7, 4, 5, 5, 7 }, { 5, 5, 7, 5, 5 }, { 7, 2, 2, 2, 7 }, { 5, 7, 7, 5, 5 }, { 7, 5, 5, 5, 7 },
    { 7, 5, 7, 4, 4 }, { 5, 5, 5, 5, 7 }, { 5, 5, 7, 7, 5 }
};
static int glyph(char c)
{
    if (c >= 'a' && c <= 'z')
        c = (char)(c - 32);
    if (c >= '0' && c <= '9')
        return c - '0';
    if (c >= 'A' && c <= 'F')
        return 10 + (c - 'A');
    switch (c) {
        case 'K': return 16; case 'L': return 17; case 'N': return 18; case 'R': return 19; case 'S': return 5;
        case 'V': return 20; case 'T': return 22; case 'X': return 23; case 'Y': return 24; case 'G': return 25;
        case 'H': return 26; case 'I': return 27; case 'M': return 28; case 'O': return 29; case 'P': return 30;
        case 'U': return 31; case 'W': return 32;
    }
    return 21;
}
enum { PX_CLEAR = 0, PX_BOX = 1, PX_GREEN = 2, PX_RED = 3, PX_WHITE = 4 };
#define BOX_X 208
#define BOX_Y 196        /* S7b4: double-size text - two lines of 10 pixels, 14 characters each */
#define BOX_ROWS (224 - BOX_Y)
#define TEXT_WORDS 0x100 /* rows 196-223: 28 x 160 words */
#define CLEAR_LINE (TEXT_WORDS + BOX_ROWS * 160)
static bool statusReady = false;
static void status_frame()
{
    volatile unsigned short *fb = SC_FB;
    for (int y = 0; y < 224; ++y) fb[y] = (unsigned short)(y < BOX_Y ? CLEAR_LINE : TEXT_WORDS + (y - BOX_Y) * 160);
    for (int i = 0; i < 160; ++i) fb[CLEAR_LINE + i] = 0;
    for (int r = 0; r < BOX_ROWS; ++r)
        for (int i = 0; i < 160; ++i) fb[TEXT_WORDS + r * 160 + i] = (unsigned short)((i * 2 >= BOX_X) ? (PX_BOX << 8 | PX_BOX) : 0);
}
static void flip_wait()
{
    unsigned short cur = SC_VDP_FBCTL & 1;
    SC_VDP_FBCTL       = cur ^ 1;
    while ((SC_VDP_FBCTL & 1) == cur) {
    }
}
static void status_init()
{
    if (statusReady)
        return;
    statusReady = true;
    MARS_VDP_DISPMODE = (MARS_VDP_DISPMODE & 0x8000); /* REV R4B: blank first (a picture may be up): the palette can be
                                                        written at any time then */
    SC_CRAM[PX_CLEAR] = 0x0000; /* see-through */
    SC_CRAM[PX_BOX]   = 0x0400; /* black (Kobo: never 0x0000) */
    SC_CRAM[PX_GREEN] = 0x03E0;
    SC_CRAM[PX_RED]   = 0x001F;
    SC_CRAM[PX_WHITE] = 0x7FFF;
    status_frame();
    flip_wait();
    status_frame();
    MARS_VDP_DISPMODE = (MARS_VDP_DISPMODE & 0x8000) | MARS_VDP_MODE_256;
}
static void put_text(int x, int y, const char *t, int c) /* S7b4: each font pixel 2 x 2 */
{
    volatile unsigned short *fb = SC_FB;
    for (int n = 0; n < 13; ++n, x += 8) {
        const unsigned char *g = font3x5[*t ? glyph(*t) : 21];
        for (int r = 0; r < 10; r++) {
            int bits              = g[r / 2];
            int p0 = (bits & 4) ? c : PX_BOX, p1 = (bits & 2) ? c : PX_BOX, p2 = (bits & 1) ? c : PX_BOX;
            int w                 = TEXT_WORDS + (y + r) * 160 + x / 2;
            fb[w]                 = (unsigned short)(p0 << 8 | p0);
            fb[w + 1]             = (unsigned short)(p1 << 8 | p1);
            fb[w + 2]             = (unsigned short)(p2 << 8 | p2);
            fb[w + 3]             = (unsigned short)(PX_BOX << 8 | PX_BOX);
        }
        if (*t)
            t++;
    }
}
void scd_status(int row, const char *t, int color) /* row 0 / 1, 13 characters; into both frame buffers */
{
    status_init();
    for (int k = 0; k < 2; ++k) {
        put_text(BOX_X + 4, 2 + row * 13, t, color);
        flip_wait();
    }
}
static char *hex(char *p, unsigned v, int digits)
{
    for (int i = digits - 1; i >= 0; i--) {
        int n = v & 15;
        p[i]  = (char)(n < 10 ? '0' + n : 'A' + n - 10);
        v >>= 4;
    }
    p[digits] = 0;
    return p + digits;
}

// ---------------------------------------------------------------- the platform API
// S7b5: time = frames counted by the vertical-blank interrupt (as Kobo: interrupts on)
unsigned int plat_ticks_ms() { return VBLANK_COUNT * 1000 / 60; }
static unsigned int presented = 0;
int scdDemoPad                    = 0; /* REV R4: the dev menu's DEMO PAD switch (engine/plat.hpp) */
static unsigned int scdDemoFrom   = 0; /* the frame the stage started: the scripted pad starts from it */

#if SCD_PLANES
// ---------------------------------------------------------------- REV R1: the Genesis planes
// The Genesis VDP draws the level (both tile layers, per-line parallax); the 32X layer is blank.
// Each scene with a G<list>S<pos>.MDG on the disc (the act's Genesis data, md/sgb.h) is loaded into
// cart 0x380000; the Sub-CPU sets the VDP up from it (SH2 command 68). Each frame the engine's own
// layer scroll (plat_layer_*) is streamed by md_planes.c (the code proven against the engine on the
// PC) into a record in the frame buffer's record area; the 68000 takes it (COMM4 id / COMM6 answer,
// Kobo's frame-buffer pattern: only the SH2 switches FM) and writes it into the VDP in vertical blank.
// Status codes: 5C61 no MDG for this scene (the 32X/text as before), 5C62 MDG header bad, 5C63 the
// Sub-CPU refused it, 5C64 the 68000 did not take a record (planes switched off).
static unsigned int sgbOff = 0x380000u; /* REV R4G: where the act file is, in window 1: 0x380000 (page 1, the 4 MB
                                           cart's place), or a slot of the 16 MB cart's page 7 (THE PRELOAD, below) */
#define SGB_CART_OFFSET sgbOff
#define SGB_FILE ((const unsigned char *)(0x02000000u + sgbOff)) /* cached: purged after every load and page switch */
#define SGB_FB_REC ((unsigned short *)0x24000000)  /* the frame buffer's 12 KB record area */
#define SC_COMM0 (*(volatile unsigned short *)0x20004020)
#define SC_COMM2 (*(volatile unsigned short *)0x20004022)
#define SC_COMM4 (*(volatile unsigned short *)0x20004024)
#define SC_COMM6 (*(volatile unsigned short *)0x20004026)
#define SC_COMM8_32 (*(volatile unsigned int *)0x20004028)
#define SC_COMM12 (*(volatile unsigned short *)0x2000402C)
#define SC_ADAPTER_B (*(volatile unsigned char *)0x20004000)
typedef int (*ScdLoadFile)(unsigned short number, unsigned int *bytes); /* the loader's resident routine */
static bool planesOn = false;
/* REV R4C: the act's animated tiles (the scripts' Copy16x16Tile; md/sgb.h 'ANI1'): the planes show tile t with the name
   words of the tile (as loaded) whose pixels it has now - pmTileMap, the picture mode's own map (scd_pm.h); a tile
   that changed (aniDirty) has its cells the planes hold written again (planes_frame, md_plane_refresh) */
static unsigned short pmTileMap[TILE_COUNT];
#define PM_TILE_MAP_OWN 1
static const unsigned char *aniTiles = 0; /* the act file's section: 128 bytes the tiles with name words, 64 the chunks
                                             that hold an animated tile (0: the act has none / not a planes act) */
static unsigned int aniDirty[32];         /* 1024 bits (md_planes.h tileBits) */
static bool aniDirtyAny = false;
static MdPlane sgbA, sgbB;
static int sgbBLayer = -1;
static bool slotUsed[4];
static unsigned char slotLayer[4];
static int tileYA, tileYB, frameBg;
/* REV R4C: the planes' scroll arrays share their SDRAM with the 32X picture mode's (below): never used together */
static union {
    struct {
        int xA[SCREEN_YSIZE], xB[SCREEN_YSIZE];
        int16_t hsA[SCREEN_YSIZE], hsB[SCREEN_YSIZE];
    } pl;
    struct {
        int lines[SCREEN_YSIZE];      /* a tile layer's x per line (DrawHLineScrollLayer's own) */
        DrawListEntry3D list[0xA0];   /* the 3D scene's faces, sorted */
        unsigned short fIdx[64], fGen[64], fSent[64]; /* REV R5E: the Genesis's colours, CRAM 0-63 (R5: the floor's 16;
                                                         R5F: the title's lines 0-2; R5G: the special stages' all 4) */
        short sRA, sRB, sVA, sVB, sStage; /* REV R5G: the special stage's sky - h-scroll runs (planes A, B) this picture,
                                             v-scroll, the stage (1-8) */
        short tStrip[14], tPY, tPYSent; /* REV R5F: the title's water strips' x (lines 168-223), the planet's y */
        int tV32;                       /* REV R5E: the clouds' scroll */
    } pm;
} scdShared;
#define xA scdShared.pl.xA
#define xB scdShared.pl.xB
#define hsA scdShared.pl.hsA
#define hsB scdShared.pl.hsB
#define pmLines scdShared.pm.lines
#define pmList scdShared.pm.list
#define flrIdx scdShared.pm.fIdx
#define flrGen scdShared.pm.fGen
#define flrSent scdShared.pm.fSent
#define ttlStrip scdShared.pm.tStrip
#define ttlPY scdShared.pm.tPY
#define ttlPYSent scdShared.pm.tPYSent
#define ttlV32 scdShared.pm.tV32
#define skyRA scdShared.pm.sRA
#define skyRB scdShared.pm.sRB
#define skyVA scdShared.pm.sVA
#define skyVB scdShared.pm.sVB
#define skyStage scdShared.pm.sStage
/* REV R5G: the special stage's sky's h-scroll runs ({lines, value} pairs), built while the picture is drawn, and the
   frame buffer's first words kept while the record is there - in this buffer's pool area's unused end (the special
   stages' layouts use 24 KB of it at most: stages_report.md) */
#define SKY_RUNS_A ((volatile unsigned short *)(0x24000000 + 0x1F000))
#define SKY_RUNS_B ((volatile unsigned short *)(0x24000000 + 0x1F400))
#define SKY_SAVE ((volatile unsigned short *)(0x24000000 + 0x1D800))
#define SKY_POOL_MAX (0x1D800 - PM_FB_POOL)
#define SKY_ROW 120 /* the Genesis's sky: lines 0-119 (the window's rows from 15 on) */
static unsigned short cramSent[64];
static unsigned short recId = 0;
/* REV R4D: the UNDERWATER switch (scdWaterSwitch) - the records' water trailer (md/sgb.h): the water colours the 68000
   has (waterSent; 0xFFFF: none yet), and the first record of an act with all 64 normal colours (cramSync: the 68000's
   shadow of CRAM, which it writes back after the water line) */
static unsigned short waterSent[64];
static bool cramSync = false;
static uint16_t wIdx[64], wCol[64];
static int wN = 0;
/* the first line drawn with another palette bank than line 0's, if every line below it has that bank (one water line);
   0: none - a frame with more than one change (as R4C: line 0's colours everywhere) */
static int water_line()
{
    const int b0 = gfxLineBuffer[0];
    int y        = 1;
    while (y < SCREEN_YSIZE && gfxLineBuffer[y] == b0) ++y;
    if (y >= SCREEN_YSIZE)
        return 0;
    const int wb = gfxLineBuffer[y];
    for (int k = y + 1; k < SCREEN_YSIZE; ++k)
        if (gfxLineBuffer[k] != wb)
            return 0;
    return y;
}
/* the trailer: the water line and the water colours that changed (the CRAM slots' engine colours in the water line's
   bank, faded as the normal ones; a slot without one: its normal colour). dim: the pause menu's (lines 0-2 at 40 %) */
static int water_out(SgbOut *o, const unsigned short *slots, bool dim)
{
    wN    = 0;
    int W = water_line();
    if (W) {
        const unsigned short *pal = fullPalette[gfxLineBuffer[W]];
        for (int i = 0; i < 64; ++i) {
            uint16_t c = cramSent[i];
            if (slots[i] != 0xFFFF) {
                uint16_t c565 = pal[slots[i]];
                if (dim) {
                    if (i < 48)
                        c565 = sgb_fade565(c565, 0, 0, 0, 150);
                }
                else if (fadeMode > 0)
                    c565 = sgb_fade565(c565, fadeR, fadeG, fadeB, fadeA);
                c = sgb_md_color(c565);
            }
            if (c != waterSent[i]) {
                wIdx[wN]     = (uint16_t)i;
                wCol[wN++]   = c;
                waterSent[i] = c;
            }
        }
    }
    return sgb_out_water(o, W, wIdx, wCol, wN);
}
/* a record that did not fit (not sent): its colour changes again next frame (REV R4D - R4C lost them until the colour
   changed again) */
static void colours_lost(const unsigned short *slots, const uint16_t *idx, int n)
{
    for (int k = 0; k < n; ++k)
        if (slots[idx[k]] != 0xFFFF)
            cramSent[idx[k]] = 0xFFFF;
    for (int k = 0; k < wN; ++k) waterSent[wIdx[k]] = 0xFFFF;
    wN = 0;
}
static MdSprites sprites; /* REV R3: the act's sprites as Genesis hardware sprites (md/md_sprites.h) */
#if defined(SCD_SDFX)
/* R12: THE TITLE'S EMBLEM AND SONIC'S BODY ON THE GENESIS, ITS BANNER KEPT (the owner, 29 Dec: "Title Screen. at 30fps+").
   FLR/SKY9.BIN (tools/sdfx_title.py) has the emblem as plane A cells and names and the body as two layers of sprites,
   and a table for this side at 0xB0 ('T3': the names' place in the file, the body's sprites and their y, where the
   clouds are in front, the palette indices of the 64 colours). The file is in the cart at 0x380000 (the sky's place).
   - While the game draws both emblem halves and the body where the file has them, the picture's record puts the
     emblem's names on plane A, 3 rows a picture, then gives the body's sprites their y; the 32X goes on drawing them
     until that is done (the same pixels, on top), then leaves them out. If the game stops, the same way back.
   - The clouds are behind the Genesis: their four colours without the 32X's priority bit. Right of the emblem (the
     file's x for each line) they are in front - of the planet - by four copies of the colours with the bit.
   - The banner is the 32X's (it is in front of the body) and nothing moves over it (PRESS START's rectangle has no
     banner pixel under it): drawn once into each frame buffer without being listed for clearing, then left alone.
   The state is in the Genesis sprite list's memory (no act's sprites in a scene the 32X draws; SDRAM is full). */
struct TtlGen {
    const unsigned char *file; /* 0: no table - R11's way */
    unsigned char seen;        /* this picture: 1, 2 the emblem's halves, 4 the body */
    unsigned char show;        /* 0 .. ttl_steps(): how far the Genesis has them; ttl_steps(): all - the 32X leaves them out */
    unsigned char ban;         /* the banner is in this many of the two buffers */
    unsigned char pre;         /* the core was asked for the next picture's clouds, at preScroll (scd_sfl.h ttl_clouds) */
    unsigned short last, preScroll;
};
#define TTG ((TtlGen *)(void *)sprites.draw)
#define TTL_FILE ((const unsigned char *)0x02380000u)
static inline const unsigned short *ttl_t3() { return (const unsigned short *)(TTG->file + 0xB0); }
static inline int ttl_steps() { return (ttl_t3()[3] + 2) / 3 + 1; }
/* R14 (the owner, 29 Dec: "4. menu animation. smoother, faster" - 10.9 pictures a second on the console): the menus'
   background - four turning wedges (faces) and Sonic's picture over them twice at half alpha, three whole screens a
   frame - is one pass: a face's rows are filled from a picture of classes (FLR/MENU.BIN, tools/sdfx_menu.py; the
   68000 loads it into the cart, command 80 op 11) | the wedge's number, and the classes' colours are mixed from the
   frame's palette (menu_bg_colours). On for a frame when the frame before drew both of Sonic's pictures and no sprite
   of another sheet than the menus' two (their colours are where the classes' are). Its state, like TTG, in the
   Genesis sprite list's array (unused in the 32X picture mode), cleared by pm_begin. */
struct MenuBg {
    const unsigned char *map; /* the file in the cart, or 0 */
    unsigned char on, seen, tried, nw, foreign, sheetA, sheetB, next;
    unsigned int wcol[4];     /* the wedges' colours (0xRRGGBB) */
    /* the picture kept from frame to frame (below: MB_HD) */
    unsigned short gen;       /* this scene's mark in a buffer's record */
    unsigned char store, fast, bad, cool, faceN, callN, unsafe, faces;
    unsigned char qm[8];      /* the classes' quads of colours, a bit each (pm_w_span) */
    unsigned char resolved;   /* this frame's faces are in the picture (menu_bg_resolve) */
    unsigned char rowH;       /* rowChg is of a sprite this high (0: none), from rowAt */
    const unsigned char *rowAt;
    unsigned char rowChg[32]; /* a bit a row of that sprite: it differs from the row above (menu_bg_call) */
};
/* R14, step 2: THE PICTURE STAYS IN THE BUFFER. A buffer the SH2 draws into holds its picture of two frames ago: the
   classes are the same, only the wedges turned a little and the sprites were drawn over it. So each buffer keeps a
   record in its own spare room (the layout pool's end, when the scene's pool leaves it: store) - each face's span a
   line, and the frame's draw calls (place, size, what) - and a frame then
     - draws no face: their spans are kept, and after the last one each line's pixels that changed owner - the last
       face over a pixel has it, as when they are drawn - get their wedge's two bits (menu_bg_resolve, both SH2s;
       pm_w_span: no read from the cart, a sprite's pixel left alone);
     - puts the picture back (from the cart, by the faces' spans) under a draw call that moved or changed, before it is
       drawn again;
     - leaves out a draw call that is where and what it was in this buffer, unless it lies on one of this frame's
       changed places (the touched list: it is drawn again there, in its turn).
   Where a changed call's old place lies under calls drawn earlier this frame, their parts there are drawn again after
   the picture is put back (the record has each call's own arguments). What cannot be done so - a flipped sprite's part,
   more calls than the record holds - makes the frame not shown (bad) and the next ones whole for a while (cool).
   Scaled and turned sprites and textured faces: whole frames. */
#define MB_AT 0x1C000
/* (the records but the spans are in SDRAM - the Genesis sprite list's memory again, 4 KB, all of it unused in the
   picture mode: a read from the frame buffer costs several times one from SDRAM, and the calls' list is read whole
   every frame) */
#define MB_CALLS 32
#define PM_LINES_N 224
#define MB_LW 10
#define MB_TMAX 7
struct MbBuf {
    unsigned short hd[44];              /* [0] gen, [1] faces, [2] calls, [4+f] 0x100 | wedge; the lines face f's spans are
                                           within: [12+f] top, [20+f] bottom now, [28+f], [36+f] before */
    unsigned short ls[MB_CALLS][MB_LW]; /* x, y, w, h, kind (0 sprite, 1 rectangle), then sprX, sprY, sheet << 8 | direction, alpha - or R, G, B, A */
};
struct MbStore {
    MbBuf b[2];
    unsigned short tc[1 + 4 * MB_TMAX + 3]; /* [0] touched places this frame (8: more), then x, y, w, h each */
    unsigned char cur;                      /* the buffer drawn into */
    short ls[PM_LINES_N], le[PM_LINES_N];   /* a face's edges, scanned (pm_menu_face_fast) */
    unsigned char chg[PM_LINES_N / 8];      /* this frame: a bit a line - a face's span moved there */
};

#define MBS ((MbStore *)(void *)((unsigned char *)&sprites + 1024))
#define MB_HD (MBS->b[MBS->cur].hd)
#define MB_LS (&MBS->b[MBS->cur].ls[0][0])
#define MB_TC (MBS->tc)
#define MB_SP ((volatile unsigned short *)(0x24000000 + MB_AT)) /* 8 faces, a line: first x, last x, and the buffer's before this frame */
struct PmFaceJob;
static bool pm_menu_face(PmFaceJob *j, int top, int bottom);
static bool pm_menu_face_fast(const Vertex *v, int vA, int vB, int vC, int vD, int top, int bottom, unsigned int rgb);
#define MNB ((MenuBg *)(void *)((unsigned char *)sprites.draw + 64))
#define PM_MENU_T() (MNB->on ? MNB->map + 0x100 : (const unsigned char *)0)
/* R16 (the owner, 29 Dec: "The Time Attack Menu needs serious work ... The tiles in the windows should move smoothly.
   30 fps" - it had 4 pictures a second): KEPT PICTURES for the other scenes the 32X draws. That menu is 170 draw calls
   a frame, and from one frame to the next its seven windows and two strips change. As R14's menu without its wedges:
   each frame buffer keeps the list of its picture's calls (KP_AT, the pool's spare end); a frame's call that is in it
   is left out - or, where it lies on a place this frame changed, drawn again there only -, a changed one is drawn, but
   not where a solid call of the old list will lie over it, and the calls before it are drawn again where it was. The
   list may gain and lose calls (looked for a few places on and back). The first SH2 only writes the calls down; the
   second reads the list as it grows and does all of the drawing, while the first goes on with the game's next frame -
   the picture is shown when the second is through (pm_present: held). Turned, scaled and textured draws other than an
   upright 1:1 rectangle, flat faces and tile layers: the frame whole, as before. */
#define KP_AT 0x1EB00
#define KP_MAX 128
#define KP_TMAX 28
#define KP_OPQ 28
#define KP_HD ((volatile unsigned short *)(0x24000000 + KP_AT)) /* gen, calls, which list */
#define KP_LIST(l) ((volatile unsigned int *)(0x24000000 + KP_AT + 32 + (l) * KP_MAX * 16)) /* a call: x | y, w | h, two words more, what (4 longs) */
struct KeepPic {
    unsigned short gen, n, j, oldn;
    unsigned char store, use, fast, unsafe, bad, cool, list, ins, all, tn, fn, opqNext;
    unsigned char own, back; /* (kp_whole) the solid calls are this frame's own; places put back this frame */
    unsigned char busy, closed, held; /* the second SH2 draws this picture; its list is complete; the display waits for it */
    unsigned char pchk, rn, en; /* the palette looked at this frame; the next places in rk, ek */
    unsigned int pal, rk[8];    /* rectangles' colours: rgb << 8 | the palette's nearest, for the palette of this sum */
    unsigned int ek[4][2];      /* parts of sprites with nothing in them (the cursor's frame over a window) */
    unsigned int sol[4], solN[4]; /* the old list's solid calls, a bit each; the new one's */
    short opqSheet, opqRows;    /* the sheet looked at last: its first rows with no see-through pixel */
    unsigned int opqA[KP_OPQ];  /* sprites looked at: x, y, width */
    unsigned short opqB[KP_OPQ]; /* height, sheet, solid or not */
    short t[KP_TMAX][4];        /* the places changed so far: x0, y0, x1, y1 */
    short f[KP_TMAX][4];        /* the parts to draw of the call in hand */
};
typedef char kp_fits[sizeof(KeepPic) <= 768 ? 1 : -1];
#define KPS ((KeepPic *)(void *)((unsigned char *)&sprites + 256))
#define KPU ((volatile KeepPic *)((unsigned long)KPS | 0x20000000)) /* past the cache: what the two SH2s tell each other */
static bool kp_join(unsigned int vbls);
static void kp_unsafe() __attribute__((noinline));
static void kp_unsafe() /* something the list cannot hold is drawn: what is in it first, then the rest directly */
{
    KeepPic *k = KPS;
    if (k->use) {
        k->use = 0;
        kp_join(30);
        k->unsafe = 1;
        if (k->fast)
            k->bad = 1; /* (calls were left out already: the frame again, whole) */
    }
}
static bool kp_texface(const Vertex *v, int sheetID);
static int pm_menu_w(unsigned int rgb) __attribute__((noinline));
static int pm_menu_w(unsigned int rgb)
{
    MenuBg *m = MNB;
    for (int i = 0; i < m->nw; ++i)
        if (m->wcol[i] == rgb)
            return i;
    const int i = m->nw < 4 ? m->nw++ : (m->next++ & 3);
    m->wcol[i]  = rgb;
    return i;
}
#endif
static void sgb_pause()
{
    for (volatile int k = 0; k < 64; ++k) {
    } /* Kobo HW6: pause between COMM reads */
}
static void comm_idle();
static bool genesisOff = true; /* REV R4B: the Genesis display may be off (command 52; at power-on the boot loader's) */
#if defined(SCD_SDFX)
/* SDFX R7: the colour the screen keeps while a scene loads - the colour the last scene faded to (engine/Scene.cpp
   scdLoadRGB: black, or the time warp's white), as a Genesis colour. The owner's videos of 28 Dec 2026: a time warp
   went white, cut to black for the load and cut back to white; the 2011 game stays white. 0 = black, as before. */
extern unsigned char scdLoadRGB[3];
static unsigned short load_colour() __attribute__((noinline));
static unsigned short load_colour()
{
    return sgb_md_color(sgb_fade565(0, scdLoadRGB[0], scdLoadRGB[1], scdLoadRGB[2], 255)); /* (R15: with its tint) */
}
#else
#define load_colour() 0
#endif
static int sgb_cmd(unsigned short op, unsigned int arg) __attribute__((noinline));
static int sgb_cmd(unsigned short op, unsigned int arg) /* SH2 command 68 -> reply (COMM12) */
{
    if (op == 1)
        op = (unsigned short)(op | load_colour() << 4); /* R7: an act starts in that colour (c_planes) */
    comm_idle(); /* REV R4: the pad request answered first */
    SC_COMM2    = op;
    SC_COMM8_32 = arg;
    SC_COMM12   = 0xFFFF;
    SC_COMM0    = 68;
    for (unsigned int n = 0; n < 2000000u && SC_COMM0 != 0; ++n) sgb_pause();
    int r = SC_COMM12;
    op &= 15; /* (SDFX R7: an act's start carries its first colour in the bits above) */
    if ((op == 1 && r == 1) || op == 2)
        genesisOff = false; /* REV R4B: both leave the Genesis display on (cd32x/sub_main.c) */
    return r;
}
static void sgb_give_fb() /* Kobo give_fb: FM = 0, wait until it reads 0 */
{
    SC_ADAPTER_B = 0;
    while ((MARS_SYS_INTMSK & 0x8000) != 0) {
    }
}
static void sgb_take_fb() /* Kobo take_fb */
{
    SC_ADAPTER_B = 0x80;
    while ((MARS_SYS_INTMSK & 0x8000) == 0) {
    }
}
static bool menuOn = false; /* REV R4: the dev menu's text on plane A (below) */
static void fb_clear(unsigned int at, int bytes);
/* REV R4B: layout entries the scripts changed (plat_layout_set, from SetTileLayerEntry): after the frame's plane update
   their cells that the planes show now are written again (md_plane_chunk); more than the queue holds in one frame -
   both planes from scratch. A tile trigger changes four entries at once. */
#define LAYOUT_QUEUE 8 /* (SDRAM: 24 bytes) */
static unsigned char layoutQ[LAYOUT_QUEUE][3];
static int layoutQn          = 0;
static bool layoutQLost      = false;
void plat_layout_set(int layer, int x, int y)
{
    if (layoutQn >= LAYOUT_QUEUE)
        layoutQLost = true;
    else {
        layoutQ[layoutQn][0] = (unsigned char)layer;
        layoutQ[layoutQn][1] = (unsigned char)x;
        layoutQ[layoutQn][2] = (unsigned char)y;
        layoutQn++;
    }
}
// ---------------------------------------------------------------- REV R4B: the 32X sky
// An act whose file has a sky section (md/sgb.h 'SKY1', host/md_check.cpp): its background's sky colour is see-through
// in the Genesis tiles, and the 32X layer behind the Genesis picture shows a gradient there. The frame buffer the 32X
// shows holds a fixed picture: screen line pair g in colours 16 + 2g and 17 + 2g, a 2 x 2 checkerboard; the engine
// keeps its data in the other buffer (the one the SH2 and the 68000 use) as before. Each vertical blank the SH2 sets
// the 112 pairs' colours from the background row at the top of the screen - the gradient moves with the background.
// The colours have no bit 15: behind the Genesis (32X priority bit clear), seen where its planes and sprites are
// see-through. The engine's fade and changes of the sky colour itself apply to them as to the Genesis palette.
#define SKY_BASE 16 /* 32X colours 16-239 (0-15: the status box) */
static const unsigned short *skyPairs = 0; /* the act file's table (the cart): pairs x { A, B } */
static int skyPairsN = 0, skyLayer = -1, skyIdx = 144, skyY = -1;
static unsigned short sky565  = 0;     /* the sky colour (RGB565) the table was made for */
static bool skyPicture        = false; /* the shown frame buffer holds the sky picture */
static bool skyShown          = false; /* the 32X layer shows it */
static unsigned int skyLastRow = 0, skyLastFade = 0; /* what the 32X colours hold now (row and sky colour, fade);
                                                        skyLastFade 0: to be written */
static void sky_picture() /* the picture into the other frame buffer: swap, write, swap back */
{
    MARS_VDP_DISPMODE = (unsigned short)(MARS_VDP_DISPMODE & 0x8000); /* blank while the engine's buffer is shown */
    flip_wait();
    volatile unsigned short *fb = SC_FB;
    for (int y = 0; y < 256; ++y) fb[y] = (unsigned short)(0x100 + (y < 224 ? y : 223) * 160);
    for (int y = 0; y < 224; ++y) {
        unsigned short a = (unsigned short)(SKY_BASE + 2 * (y >> 1)), b = (unsigned short)(a + 1);
        unsigned short w            = (y & 1) ? (unsigned short)(b << 8 | a) : (unsigned short)(a << 8 | b);
        volatile unsigned short *ln = fb + 0x100 + y * 160;
        for (int x = 0; x < 160; ++x) ln[x] = w;
    }
    flip_wait(); /* the engine's buffer is the SH2's again; the sky picture is the shown one */
    skyPicture = true;
}
static void sky_off()
{
    if (skyShown)
        MARS_VDP_DISPMODE = (unsigned short)(MARS_VDP_DISPMODE & 0x8000);
    skyShown    = false;
    skyY        = -1;
    skyLastFade = 0;
}
static void sky_load(const unsigned char *f) /* from planes_load: the act file's sky, its picture ready */
{
    sky_off();
    skyPairs = 0;
    if (*(const unsigned int *)(f + 48) != SGB_SKY_TAG)
        return;
    const unsigned short *k = (const unsigned short *)(f + *(const unsigned int *)(f + 52));
    if (k[3] < 112 || k[2] != 2 * k[3]) /* (a background of 224 rows at least: one wrap a frame) */
        return;
    skyLayer  = k[0];
    skyIdx    = k[1];
    skyPairsN = k[3];
    sky565    = k[4];
    skyPairs  = k + 6;
    if ((unsigned int)(unsigned long)skyPairs & 3) { /* (md_check.cpp aligns it: sky_vblank reads a pair at a time) */
        skyPairs = 0;
        return;
    }
    if (!skyPicture)
        sky_picture();
}
static inline int sky_div255(int x) { return (x * 257 + 257) >> 16; } /* x / 255 (0 <= x <= 255 * 255) */
static void sky_vblank() __attribute__((noinline)); /* cart code: not inlined into plat_present (SDRAM is full) */
static void sky_vblank() /* in the vertical blank, after the frame's record went to the 68000 (plat_present) */
{
    if (!skyPairs || !skyPicture || skyY < 0) {
        if (skyShown)
            sky_off();
        return;
    }
    /* the sky colour's own changes (in 5-bit steps) and the engine's fade, for every colour */
    unsigned short cur = activePalette[skyIdx];
    int dr = (int)(cur >> 11) - (int)(sky565 >> 11), dg = (int)((cur >> 6) & 31) - (int)((sky565 >> 6) & 31),
        db = (int)(cur & 31) - (int)(sky565 & 31);
    int fa = fadeMode > 0 ? (fadeA > 255 ? 255 : fadeA) : 0;
    int fr = fadeR >> 3, fg = fadeG >> 3, fb = fadeB >> 3;
    if (stageMode == STAGEMODE_PAUSED) /* the pause menu: dimmed as the planes (pause_frame) */
        fa = 150, fr = fg = fb = 0;
    bool adjust = dr || dg || db || fa > 0;
    int fk      = 255 - fa;
    /* the colours of the frame before, again (no vertical move, the same sky colour and fade): nothing to write - most
       frames of most acts (2-3% of a frame each time: 224 colours from the cart's table to the 32X) */
    unsigned int row = (unsigned int)(skyY >> 1) | (unsigned int)cur << 16;
    unsigned int fad = 0x80000000u | (unsigned int)fa | (unsigned int)fr << 8 | (unsigned int)fg << 13 | (unsigned int)fb << 18;
    if (skyShown && row == skyLastRow && fad == skyLastFade)
        return;
    skyLastRow  = row;
    skyLastFade = fad;
    while (!(SC_VDP_FBCTL & MARS_VDP_PEN)) {
    } /* the palette can be written (blank) */
    volatile unsigned short *cram = SC_CRAM + SKY_BASE;
    const unsigned int *pairs     = (const unsigned int *)skyPairs; /* A and B in one read (the table is 4-aligned) */
    int k                         = skyY >> 1;
    for (int g = 0; g < 112; ++g, ++k) {
        if (k >= skyPairsN)
            k -= skyPairsN;
        unsigned int ab  = pairs[k];
        unsigned short A = (unsigned short)(ab >> 16), B = (unsigned short)ab;
        if (adjust)
            for (int j = 0; j < 2; ++j) {
                unsigned short c = j ? B : A;
                int r = (c & 31) + dr, gg = ((c >> 5) & 31) + dg, b = ((c >> 10) & 31) + db;
                r  = r < 0 ? 0 : r > 31 ? 31 : r;
                gg = gg < 0 ? 0 : gg > 31 ? 31 : gg;
                b  = b < 0 ? 0 : b > 31 ? 31 : b;
                if (fa > 0) {
                    r  = sky_div255(r * fk + fr * fa);
                    gg = sky_div255(gg * fk + fg * fa);
                    b  = sky_div255(b * fk + fb * fa);
                }
                c = (unsigned short)(b << 10 | gg << 5 | r);
                if (!c)
                    c = 0x0400; /* never 0x0000: a see-through 32X pixel */
                if (j)
                    B = c;
                else
                    A = c;
            }
        cram[2 * g]     = A;
        cram[2 * g + 1] = B;
    }
    if (!skyShown) { /* the first frame of the act with the picture: the 32X layer on (256 colours, priority bit clear) */
        MARS_VDP_DISPMODE = (unsigned short)((MARS_VDP_DISPMODE & 0x8000) | MARS_VDP_MODE_256);
        skyShown          = true;
    }
}
// ---------------------------------------------------------------- REV R4B: the loading picture
// At power-on the boot loader shows IMAGE.RAW (tools/scd_splash.py: the title screen with a loading bar) while it loads,
// the Genesis display off (cd32x/sh2_engboot.c). Between the scenes the engine does the same: the picture from its copy
// at the end of SCDDATA.PAK in the cart (tools/build_game_data.py: the footer 'SPL1', its offset, its size) into the
// frame buffer the 32X shows (swap, write, swap back - as the sky's picture: the engine's data stays in the other
// buffer), the Genesis display off (Sub-CPU command 52) - its loading lines are not seen - and the bar filled chunk by
// chunk: its segments are colours of their own, set to the full colour (nothing is drawn). The colours have bit 15: in
// front of the Genesis picture. The act's planes (command 68 op 1) switch the Genesis display on again, and the act's
// sky or a blank 32X layer replaces the picture. A reload of the scene already in the cart (a restart after a death)
// reads nothing from the disc: the screen just stays black. Something not loading brings the text back for its STATE.
#define SPLASH_PIXELS (320 * 224)
#define SPLASH_BYTES (SPLASH_PIXELS + 512 + 12) /* the pixels, 256 colours, 'BAR1' + 4 words */
static void sub_cmd(unsigned short cmd, unsigned short arg);
static bool splashUp = false; /* the 32X layer shows the loading picture */
static int splashFrom = 0, splashTo = 0, splashLit = 0, splashSegs = 0;
static unsigned short splashFirst = 0, splashFull = 0;
static unsigned int be32(const unsigned char *p) { return (unsigned int)p[0] << 24 | (unsigned int)p[1] << 16 | (unsigned int)p[2] << 8 | p[3]; }
static const unsigned char *splash_image() /* the picture after the data pack (cart 0x300000), or 0 */
{
    unsigned int n = SCD_BOOT_RECORD[2]; /* SCDDATA.PAK's length */
    if (n < SPLASH_BYTES + 16 || n > 0x80000)
        return 0;
    const unsigned char *t = CART_PACK + n - 16;
    unsigned int off       = be32(t + 4);
    if (be32(t) != 0x53504C31u || be32(t + 8) != SPLASH_BYTES || (off & 3) || off + SPLASH_BYTES > n - 16) /* 'SPL1' */
        return 0;
    if (be32(CART_PACK + off + SPLASH_PIXELS + 512) != 0x42415231u) /* 'BAR1' */
        return 0;
    return CART_PACK + off;
}
#if defined(CART_ED)
static void splash_ed_note(); /* (below splash_note) */
#endif
static void splash_show() __attribute__((noinline));
static void splash_show()
{
#if defined(SCD_SDFX)
    /* SDFX: no loading picture - a load from the SD card is a fraction of a second, and the picture only flashed up
       between the screens. Both layers dark instead (planes_off turns the Genesis off while splashUp is set); no bar */
    MARS_VDP_DISPMODE = (unsigned short)(MARS_VDP_DISPMODE & 0x8000);
    splashUp          = true;
    splashLit = splashFrom = splashTo = splashSegs = 0;
    return;
#endif
    const unsigned char *img = splash_image();
    if (!img)
        return; /* SCDDATA.PAK without the picture: the text stays, as before */
    const unsigned char *bar = img + SPLASH_PIXELS + 512;
    splashFirst              = (unsigned short)(bar[4] << 8 | bar[5]);
    splashSegs               = bar[6] << 8 | bar[7];
    splashFull               = (unsigned short)(bar[10] << 8 | bar[11]);
    if (splashSegs <= 0 || splashFirst + splashSegs > 256)
        return;
    MARS_VDP_DISPMODE = (unsigned short)(MARS_VDP_DISPMODE & 0x8000); /* blank while the engine's buffer is shown */
    flip_wait();
    volatile unsigned short *fb = SC_FB;
    for (int y = 0; y < 256; ++y) fb[y] = (unsigned short)(0x100 + (y < 224 ? y : 223) * 160);
    const unsigned int *src       = (const unsigned int *)img;
    volatile unsigned short *line = fb + 0x100;
    for (int i = 0; i < SPLASH_PIXELS / 4; ++i) { /* 16-bit writes (Kobo rule 4) */
        unsigned int w  = src[i];
        line[2 * i]     = (unsigned short)(w >> 16);
        line[2 * i + 1] = (unsigned short)w;
    }
    flip_wait(); /* the picture is the shown buffer, the engine's buffer the SH2's again */
    skyPicture                = false;
    const unsigned short *pal = (const unsigned short *)(img + SPLASH_PIXELS);
    while ((SC_VDP_FBCTL & 0x8000) == 0) { /* VBLK: the palette in the vertical blank */
    }
    for (int i = 0; i < 256; ++i) SC_CRAM[i] = pal[i];
    MARS_VDP_DISPMODE = (unsigned short)((MARS_VDP_DISPMODE & 0x8000) | MARS_VDP_MODE_256);
    splashUp          = true;
    splashLit         = 0;
    splashFrom        = 0;
    splashTo          = splashSegs;
#if defined(CART_ED)
    splash_ed_note(); /* EDCD: the loading picture says LOADING GAME */
#endif
}
static void splash_part(int from, int to) /* the bar's share of the next file: segments from - to of 32 */
{
    splashFrom = from * splashSegs >> 5;
    splashTo   = to * splashSegs >> 5;
}
static void splash_chunk(unsigned int done, unsigned int total) __attribute__((noinline)); /* cart code: between chunks */
static void splash_chunk(unsigned int done, unsigned int total) /* chunk `done` of `total` loaded: the bar up to there */
{
    if (!splashUp || !total)
        return;
    int n = splashFrom + (int)((unsigned int)(splashTo - splashFrom) * done / total);
    if (n <= splashLit)
        return;
    while ((SC_VDP_FBCTL & 0x8000) == 0) { /* VBLK */
    }
    for (; splashLit < n && splashLit < splashSegs; ++splashLit) SC_CRAM[splashFirst + splashLit] = splashFull;
}
/* REV R5C: a line of text under the loading picture's bar (the owner: "let the user know that the next level needs to load
   everything for the next level to the cart") - Kobo's 3 x 5 font, each pixel 2 x 2, the picture's lightest colour on its
   darkest. Into the shown buffer: the display blank while the buffers are swapped for it (two frames black) */
static void splash_note(const char *t, const char *above = 0) __attribute__((noinline));
static void splash_note(const char *t, const char *above)
{
    const unsigned char *img = splash_image();
#if defined(SCD_SDFX)
    img = 0; /* (no loading picture: nothing to write on) */
#endif
    if (!splashUp || !img)
        return;
    const unsigned short *pal = (const unsigned short *)(img + SPLASH_PIXELS);
    int hi = 1, lo = 1, hv = -1, lv = 1 << 30;
    for (int i = 1; i < 256; ++i) { /* (not the bar's colours: they change) */
        if (i >= splashFirst && i < splashFirst + splashSegs)
            continue;
        const unsigned int c = pal[i];
        const int v = (int)((c & 31) + (c >> 5 & 31) + (c >> 10 & 31));
        if (v > hv)
            hv = v, hi = i;
        if (v < lv)
            lv = v, lo = i;
    }
    const unsigned short d = MARS_VDP_DISPMODE;
    MARS_VDP_DISPMODE = (unsigned short)(d & 0x8000);
    flip_wait(); /* (the SH2 now writes the picture's buffer) */
    volatile unsigned short *line = SC_FB + 0x100;
    for (int l = 0; l < 2; ++l) { /* below the bar (rows 201-208 of IMAGE.RAW), then the line above it (REV R5D) */
        const char *u = l ? above : t;
        if (!u)
            continue;
        int n = 0;
        while (u[n]) ++n;
        const int x0 = (320 - n * 8) / 2 & ~1, y0 = l ? 188 : 212;
        for (int y = y0 - 2; y < y0 + 12; ++y)
            for (int x = x0 - 4; x < x0 + n * 8 + 4; x += 2) line[y * 160 + x / 2] = (unsigned short)(lo << 8 | lo);
        for (int k = 0; k < n; ++k) {
            const unsigned char *g = font3x5[glyph(u[k])];
            for (int r = 0; r < 10; ++r)
                for (int c = 0; c < 3; ++c)
                    if (g[r / 2] & (4 >> c))
                        line[(y0 + r) * 160 + (x0 + k * 8 + 2 * c) / 2] = (unsigned short)(hi << 8 | hi);
        }
    }
    flip_wait(); /* the picture shown again */
    MARS_VDP_DISPMODE = d;
}
#if defined(CART_ED)
static void splash_ed_note() { splash_note("LOADING GAME"); }
#endif
static void splash_fail() /* a file did not load: the picture off, the Genesis display on - line 10 shows the STATE */
{
    splashUp          = false;
    MARS_VDP_DISPMODE = (unsigned short)(MARS_VDP_DISPMODE & 0x8000);
    sub_cmd(52, 1);
    genesisOff = false;
}
enum { PLANES_OFF_TEXT, PLANES_OFF_PICTURE, PLANES_OFF_BLACK }; /* REV R4B: what shows while the next scene loads */
static void big_home_w1(); /* REV R4G (THE PRELOAD, below) */
static void planes_off(int show = PLANES_OFF_PICTURE)
{
    big_home_w1(); /* REV R4G: window 1 shows page 1 again - the loading picture, the menu's font slot */
    sky_off();     /* REV R4B */
    aniTiles = 0; /* REV R4C: the act file's slot may get another file (the menu's, the credits'): planes_load sets it */
    if (!planesOn && !menuOn)
        return;
    if (show == PLANES_OFF_PICTURE)
        splash_show(); /* REV R4B: in front of the planes, before they go */
    planesOn = false;
    menuOn   = false;
    const unsigned short hold = load_colour();
    sgb_cmd(2, hold); /* the listener's own picture back (text, for the loading lines); R7: or one colour everywhere */
    SC_COMM4 = 0;  /* REV R4: the last record id - the Sub-CPU took it for a start-up fault ("SH2 NEVER EVEN REACHED") */
    if (hold)
        ; /* (R7: the Genesis stays on - it is what shows the colour) */
    else if (splashUp || show == PLANES_OFF_BLACK) {
        sub_cmd(52, 0); /* REV R4B: the Genesis display off - its loading lines are not seen */
        genesisOff = true;
    }
}
/* REV R3: Tails. A scene played as Tails (the game's character choice: playerListPos 1) has files of its own,
   numbered 128 on: its scene image L<list>S<pos + 128>.IMG (the cart image holds the scene's animation files and
   sprite sheets in the order the scripts load them - Tails's) and its act file G<list>S<pos + 128>.MDG (its sprite
   pack has Tails's frames). tools/build_game_data.py and tools/build_mdg.sh make them ("1:0@1"). */
static unsigned int player_files()
{
    /* REV R4C: the presentation scenes (the title, the menus ...) are the same for both: Sonic's files */
    return (playerListPos == 1 && activeStageList != STAGELIST_PRESENTATION && stageListPosition >= 0 && stageListPosition < 0x80) ? 0x80u : 0u;
}
static unsigned int mdgInCart = 0; /* REV R4B: the act file in the cart's slot (0: none, or another file) - REV R4G: the
                                     slot window 1 shows (sgbOff) */
static unsigned int mdg_file() { return 0x1000 + (((unsigned int)activeStageList + 1) << 8) + (unsigned int)stageListPosition + player_files(); }
static int sd_load_whole(unsigned short number, unsigned int *bytes, unsigned int at = 0x380000u);
static unsigned char barImgTo = 20, barMdgFrom = 20; /* REV R4G: the loading bar's shares (32 segments): the scene's
                                                        image 0 - barImgTo, its act file barMdgFrom - 32 (a preload: the
                                                        rest between) */
static void planes_load() /* the scene's MDG: on the disc? then into the cart and the VDP */
{
    unsigned int file  = mdg_file();
    unsigned int bytes = 0;
    int bad            = 0;
    STATE(0x5C60); /* R1C: the MDG load starts */
    comm_idle();   /* REV R4: the pad request answered first */
    if (file == mdgInCart && *(const unsigned int *)SGB_FILE == SGB_MAGIC)
        bytes = *(const unsigned int *)(SGB_FILE + 8); /* REV R4B: the same act again (a restart): its file is in the cart
                                                          - REV R4G: or preloaded (its own length, in its header) */
    else {
        mdgInCart = 0;
        splash_part(barMdgFrom, 32); /* REV R4B: the bar's last part */
        bad = sd_load_whole((unsigned short)file, &bytes, sgbOff);
        if (bad < 0) {
            STATE(0x5C61);
            splash_fail();
            return;
        }
        *(volatile unsigned char *)0xFFFFFE92 = 0x11; /* purge the cache: the cart's contents changed */
    }
    const unsigned char *f = SGB_FILE;
#if defined(SCD_SDFX)
    /* SDFX: the card's copy of the file is filled up to 4 KB (the MCU's copies in whole units, sdfx/build.sh) - its
       own length is the header's */
    if (bad == 0 && *(const unsigned int *)f == SGB_MAGIC && *(const unsigned int *)(f + 8) <= bytes &&
        bytes - *(const unsigned int *)(f + 8) < 4096u)
        bytes = *(const unsigned int *)(f + 8);
#endif
    if (bad > 0 || *(const unsigned int *)f != SGB_MAGIC || *(const unsigned short *)(f + 4) != SGB_VERSION ||
        *(const unsigned int *)(f + 8) != bytes) {
        STATE(0x5C62);
        splash_fail();
        return;
    }
    mdgInCart = file;
    aniTiles  = 0; /* REV R4C: 'ANI1' - the file's last 8 bytes (the section's offset, the tag) */
    if (!(bytes & 3) && bytes >= 8 + 192 && *(const unsigned int *)(f + bytes - 4) == SGB_ANI_TAG) {
        unsigned int at = *(const unsigned int *)(f + bytes - 8);
        if (at <= bytes - 8 - 192)
            aniTiles = f + at;
    }
    if (aniTiles) /* a tile that shows a picture without name words (copied while no act file was in): its own again */
        for (int t = 0; t < TILE_COUNT; ++t) {
            unsigned int s = pmTileMap[t];
            if (!(aniTiles[s >> 3] >> (s & 7) & 1))
                pmTileMap[t] = (unsigned short)t;
        }
    for (int i = 0; i < 32; ++i) aniDirty[i] = 0;
    aniDirtyAny = false;
    STATE(0x5C65); /* R1C: the MDG is in the cart; command 68 next */
    SC_COMM4 = 0; /* R1S (R1P's line): COMM4 still held the Sub-CPU's start-up check 0x1234 - the 68000 took it as a
                     record id the moment command 68 switched the records on and copied junk from the frame buffer
                     (R1H: ID 1234, REC 0004 0004 0006 ...): R1G's and R1R's dot in every blank cell. Cleared here by
                     the SH2, before command 68. */
    if (sgb_cmd(1, SGB_CART_OFFSET) != 1) {
        STATE(0x5C63);
        splash_fail();
        return;
    }
    const unsigned short *cram0 = (const unsigned short *)(f + *(const unsigned int *)(f + 32));
    for (int i = 0; i < 64; ++i) cramSent[i] = cram0[i];
    for (int i = 0; i < 64; ++i) waterSent[i] = 0xFFFF; /* REV R4D */
#if defined(SCD_SDFX)
    cramSync = true; /* R6: the 68000 starts the act with black colours (sdfx/md/sonic_sd.c c_planes: no flash of the
                        level before its first record's colours are in) - the first record carries all 64 */
#else
    cramSync = scdWaterSwitch != 0;
#endif
    wN       = 0;
    /* REV R3: the sprite pack after the plane data ('SPRP' + offset in the header's last 8 bytes); its cells go
       after the act's plane cells, up to plane A's name table (0xC000) */
    mds_init(&sprites, *(const unsigned int *)(f + 56) == MDS_TAG ? f + *(const unsigned int *)(f + 60) : 0,
             *(const unsigned short *)(f + 6), 0xC000 / 32);
    md_plane_reset(&sgbA);
    md_plane_reset(&sgbB);
    sgbBLayer = -1;
    for (int s = 0; s < 4; ++s) slotUsed[s] = false;
    frameBg     = -1;
    layoutQn    = 0; /* REV R4B */
    layoutQLost = false;
    planesOn    = true;
    MARS_VDP_DISPMODE = (unsigned short)(MARS_VDP_DISPMODE & 0x8000); /* 32X layer blank: the Genesis shows */
    splashUp          = false;                                         /* REV R4B: the loading picture off */
    sky_load(f); /* REV R4B: the act's 32X sky (on from its first frame with a picture) */
}
static bool sgb_shows(int slots, bool front)
{
    for (int s = 0; s < 4; ++s)
        if ((slots >> s & 1) && (s >= tLayerMidPoint) == front)
            return true;
    return false;
}
/* the frame's record (built in the frame buffer) to the 68000: give_fb, COMM4 = id; the 68000 copies it and answers
   COMM6 = id; take_fb. REV R4: shared with the dev menu (inlined into both) */
static inline __attribute__((always_inline)) void rec_handover()
{
    recId = (unsigned short)(recId + 1);
    if (!recId)
        recId = 1;
    sgb_give_fb();
    SC_COMM4 = recId;
    unsigned int n = 0;
    for (; n < 400000u; ++n) { /* the same answer twice: a read during the 68000's write is undefined */
        if (SC_COMM6 == recId && SC_COMM6 == recId)
            break;
        sgb_pause();
    }
    sgb_take_fb();
    if (n >= 400000u) {
        planes_off(PLANES_OFF_TEXT); /* (REV R4B: the text, for line 10) */
        STATE(0x5C64);
    }
}
/* REV R4B: the pause menu. While the game is paused the engine draws no tile layer (the planes keep the last picture)
   but every draw list again: the pause menu's own sprites (CONTINUE, RESTART, EXIT, the PAUSE banner, the player's
   icon) go to the 68000 as a record of sprites only, with the planes' colours (lines 0-2) dimmed so the menu reads over
   them - the engine's version washes the picture out and draws a black panel (DrawRect), which the Genesis has no use
   for. Cart code (not every frame); the scroll the last frame sent. */
static uint16_t lastVA = 0, lastVB = 0;
static void pause_frame() __attribute__((noinline));
static void pause_frame()
{
    const unsigned char *f      = SGB_FILE;
    const unsigned short *slots = (const unsigned short *)(f + *(const unsigned int *)(f + 16));
    SgbOut o;
    sgb_out_begin(&o, SGB_FB_REC, SGB_REC_MAX);
    mds_record(&sprites, &o);
    uint16_t cIdx[64], cCol[64];
    int nc = 0;
    /* REV R4D: the UNDERWATER switch on - the colours of line 0's bank above the water line (the engine leaves
       activePalette at the last line's bank: R4C showed the water's colours on the whole screen) */
    const unsigned short *pal = scdWaterSwitch ? fullPalette[gfxLineBuffer[0]] : activePalette;
    for (int i = 0; i < 64; ++i) {
        if (slots[i] == 0xFFFF) {
            if (cramSync) /* REV R4D: the act's first record - all 64 (the 68000's shadow) */
                cIdx[nc] = (uint16_t)i, cCol[nc++] = cramSent[i];
            continue;
        }
        uint16_t c565 = pal[slots[i]];
        if (i < 48)
            c565 = sgb_fade565(c565, 0, 0, 0, 150); /* the planes at about 40 % */
        uint16_t c = sgb_md_color(c565);
        if (c != cramSent[i] || cramSync) {
            cIdx[nc]    = (uint16_t)i;
            cCol[nc++]  = c;
            cramSent[i] = c;
        }
    }
    int n = sgb_out_end(&o, lastVA, lastVB, hsA, hsB, SCREEN_YSIZE, cIdx, cCol, nc);
    if (n >= 0 && scdWaterSwitch)
        n = water_out(&o, slots, true); /* REV R4D */
    if (n < 0) {
        colours_lost(slots, cIdx, nc);
        mds_forget(&sprites);
        return;
    }
    cramSync = false;
    wN       = 0;
    rec_handover();
}
/* R8: the time warp's own scene (the owner's videos of 28 Dec: a still picture of white shapes for 2.5 - 4.7 s where the
   2011 game shows its warp). The script (Time Warp, draw) turns every tile layer off, clears the objects and fills the
   screen with 32 x 32 sprites of noise (14 pictures, 2 game frames each, moving down 4 pixels a frame, flipped at
   random), Warp Sonic and his stars in front. With no tile layer planes_frame sent no record: the act's last picture
   stayed. Here the noise goes on plane A (90 sprites of 32 x 32 are more than the VDP shows: 80, and 320 pixels a line),
   from the tiles' own entities - picture, flip. Its cells are the cart's (WarpCells.inc, tools/sdfx_warp.py: the act's
   sprite pack has the pictures only in the colours its palette lines had left), put over the act's first tile cells -
   the scene ends in a load, which brings the next act's - and its 8 colours go into the palette line no sprite of the
   frame uses. The plane wraps at 256 lines where the script wraps at 288, and its rows are the first 8 of the script's 9:
   noise either way. Warp Sonic and the stars are the record's sprites. Cart code; SDRAM is full: the one thing kept
   between frames (the cells are in VRAM) is sgbBLayer = WARP_UP, which no act's layer is. */
#include "../../engine/WarpCells.inc"
#define WARP_TYPE 28 /* the global object list's Time Warp (the script creates it by this number) */
#define WARP_UP (-28)
static bool warp_frame() __attribute__((noinline));
static bool warp_frame()
{
    if (objectEntityList[0].type != WARP_TYPE || stageMode != STAGEMODE_NORMAL)
        return false;
    const ObjectScript *os = &objectScriptList[WARP_TYPE];
    const SpriteFrame *sf  = &scriptFrames[os->frameListOffset];
    if (os->frameCount < 14 || sf->width != 32 || sf->height != 32)
        return false;
    /* R10: the white after the scene. The script holds it for 180 frames and then loads; the 2011 game's load takes
       no time (its white: 2.8 s), this one's about 1.4 s and the 12 frames of SCD_LOAD_HOLD - so the script's count
       (state 5, values[1] up to 1800 in tens) is moved on by 95 frames once the white is full */
    if (objectEntityList[0].state == 5 && objectEntityList[0].values[1] >= 840 && objectEntityList[0].values[1] < 1790)
        objectEntityList[0].values[1] = 1790;
    const unsigned char *f      = SGB_FILE;
    const unsigned short *slots = (const unsigned short *)(f + *(const unsigned int *)(f + 16));
    const uint8_t *pk           = sprites.pack;
    const uint8_t *sets         = pk + mds_rd32(pk + 20);
    /* the noise's own sprite draw out of the list (R15: one tile's only - engine/Script.cpp DrawSpriteFX); the palette
       lines the others use. The tile's frame went on by one after it was drawn */
    short set[2];
    for (int k = 0; k < 2; ++k) {
        const int f0 = (objectEntityList[1].frame + 28 - k) % 28 >> 1;
        const int fr = mds_find(&sprites, os->spriteSheetID, sf[f0].sprX, sf[f0].sprY, 32, 32); /* (a script's frames: its object's sheet) */
        set[k]       = (short)(fr < 0 ? -1 : mds_rd16(pk + mds_rd32(pk + 12) + 24 * fr + 10));
    }
    int n = 0, lines = 0;
    for (int i = 0; i < sprites.ndraw; ++i) {
        if (sprites.draw[i].set == (uint16_t)set[0] || sprites.draw[i].set == (uint16_t)set[1])
            continue;
        lines |= 1 << (sets[12 * sprites.draw[i].set + 9] & 3);
        sprites.draw[n++] = sprites.draw[i];
    }
    sprites.ndraw = n;
    /* the plane's palette line: one no sprite of the frame uses. It is in the plane's name words, which are written
       once - kept in sgbBLayer (WARP_UP - 1 - line), and the plane written again if a sprite comes to need that line */
    int line = sgbBLayer < WARP_UP && sgbBLayer >= WARP_UP - 4 ? WARP_UP - 1 - sgbBLayer : -1;
    const bool named = line >= 0 && !(lines >> line & 1);
    if (!named) {
        /* R15: nor any that Warp Sonic and his stars will use. They come 24 frames in: the line picked while the scene
           was empty was then theirs, and the plane was written again in another line - 1,280 words, more than a blank
           holds - under the new colours: half a picture of yellow and red blocks, on the console and here alike */
        int later = 0;
        for (int t = WARP_TYPE - 1; t <= WARP_TYPE + 1; t += 2) { /* 27 Warp Star, 29 Warp Sonic */
            const ObjectScript *ws = &objectScriptList[t];
            for (int k = 0; k < ws->frameCount; ++k) {
                const SpriteFrame *q = &scriptFrames[ws->frameListOffset + k];
                const int fr         = mds_find(&sprites, ws->spriteSheetID, q->sprX, q->sprY, q->width, q->height);
                if (fr >= 0)
                    later |= 1 << (sets[12 * mds_rd16(pk + mds_rd32(pk + 12) + 24 * fr + 10) + 9] & 3);
            }
        }
        line = -1;
        for (int l = 0; l < 4; ++l)
            if (!((lines | later) >> l & 1))
                line = l;
        for (int l = 0; l < 4 && line < 0; ++l)
            if (!(lines >> l & 1))
                line = l;
        if (line < 0)
            line = 3;
    }
    SgbOut o;
    sgb_out_begin(&o, SGB_FB_REC, SGB_REC_MAX);
    mds_record(&sprites, &o);
    /* R10 (the owner's video of R9, 28 Dec 23:24: the scene took 6.7 s and the white after it 6.6 s, the 2011 game 3.4
       and 2.8): R8 wrote the plane's 1,280 name words every frame and the game ran at half speed for it. The plane is
       now written once - 8 rows of 16 blocks, each a tile entity's picture and flip - and the noise changes by where
       the plane stands: 4 lines down a game frame as the script moves its tiles, and every second frame, when the
       script gives every tile its next picture, a jump of whole blocks across and down. Noise either way; the record
       is the sprites, the colours and the scroll. */
    const int step = named ? 3 : sgbBLayer <= WARP_UP && sgbBLayer >= WARP_UP - 4 ? 2 : 1;
    if (step == 1) /* the first record: the cells (every colour is the fade's white for the scene's first frames) */
        sgb_write_run(&o, 32, warpCells, 14 * 16 * 16);
    else if (step == 2) /* the second: the plane */
        for (int row = 0; row < 8; ++row)
            for (int cy = 0; cy < 4; ++cy) {
                uint16_t w[64];
                for (int col = 0; col < 16; ++col) {
                    const Entity *e = &objectEntityList[1 + (row * 16 + col) % 90];
                    unsigned b      = (unsigned)line << 13 | (1 + 16 * ((unsigned)(e->frame >> 1) % 14u));
                    unsigned fl     = e->direction & 3;
                    unsigned sy     = (fl & 2) ? 3 - cy : cy;
                    for (int cx = 0; cx < 4; ++cx) /* a sprite's cells go down its columns */
                        w[col * 4 + cx] = (uint16_t)((b + ((fl & 1) ? 3 - cx : cx) * 4 + sy) | fl << 11);
                }
                sgb_write_run(&o, (uint16_t)(SGB_NAME_A + (row * 4 + cy) * 128), w, 64);
            }
    const unsigned jump = (unsigned)(objectEntityList[1].frame >> 1) % 14u;
    const short hs      = (short)(-(int)(jump * 5 % 16) * 32);
    for (int i = 0; i < SCREEN_YSIZE; ++i) hsA[i] = hs, hsB[i] = 0;
    uint16_t cIdx[64], cCol[64];
    int nc = 0;
    for (int i = 0; i < 64; ++i) {
        int idx = slots[i];
        if (i >> 4 == line && (i & 15) >= 1 && (i & 15) <= WARP_NIDX)
            idx = warpIdx[(i & 15) - 1];
        if (idx == 0xFFFF)
            continue;
        uint16_t c565 = activePalette[idx];
        if (fadeMode > 0)
            c565 = sgb_fade565(c565, fadeR, fadeG, fadeB, fadeA);
        uint16_t c = sgb_md_color(c565);
        if (c != cramSent[i]) {
            cIdx[nc]    = (uint16_t)i;
            cCol[nc++]  = c;
            cramSent[i] = c;
        }
    }
    /* the plane 4 lines further down each game frame, as the script moves its tiles (their y: 16.16) */
    uint16_t vA = (uint16_t)((-(objectEntityList[1].YPos >> 16) + (int)(jump * 3 % 8) * 32) & 0xFF);
    if (sgb_out_end(&o, vA, 0, hsA, hsB, SCREEN_YSIZE, cIdx, cCol, nc) < 0) {
        for (int k = 0; k < nc; ++k) cramSent[cIdx[k]] = 0xFFFF; /* not sent: again next frame */
        mds_forget(&sprites);
        return true;
    }
    if (step < 3)
        sgbBLayer = step == 1 ? WARP_UP : WARP_UP - 1 - line;
    layoutQLost = true; /* plane A is no longer what the act's plane state says */
    wN          = 0;
    rec_handover();
    return true;
}
static void bare_frame() __attribute__((noinline));
static void bare_frame() /* a frame with no tile layer and sprites: the pause menu, the time warp */
{
    if (stageMode == STAGEMODE_PAUSED)
        pause_frame();
    else
        warp_frame();
}
static void planes_frame() SCD_HOT; /* PORT32X R1V: every frame - SDRAM (RetroEngine.hpp SCD_HOT) */
static void planes_frame() /* the frame's record -> the 68000 (as host/md_check.cpp sgb_frame) */
{
    int fgSlots = 0, bgLayer = -1, bgSlots = 0;
    bool unsupported = false;
    for (int s = 0; s < 4; ++s) {
        if (activeTileLayers[s] >= LAYER_COUNT)
            continue;
        if (stageLayouts[activeTileLayers[s]].type != LAYER_HSCROLL || !slotUsed[s]) {
            unsupported = true;
            continue;
        }
        if (slotLayer[s] == 0)
            fgSlots |= 1 << s;
        else if (bgLayer < 0 || bgLayer == slotLayer[s]) {
            bgLayer = slotLayer[s];
            bgSlots |= 1 << s;
        }
        else
            unsupported = true;
    }
    for (int s = 0; s < 4; ++s) slotUsed[s] = false;
    int bgSeen = frameBg;
    frameBg    = -1;
    if (unsupported || !fgSlots || bgLayer != bgSeen) {
        if (!fgSlots && sprites.ndraw) /* REV R4B: the pause menu; R8: the time warp (bare_frame, cart) */
            bare_frame();
        sprites.ndraw = 0; /* REV R3: the sprites keep the last picture too */
        return;            /* the planes keep the last picture */
    }
    const unsigned char *f = SGB_FILE;
    MdLayer LA, LB;
    LA.chunks       = (const uint16_t *)(f + *(const unsigned int *)(f + 24));
    LA.quads        = (const uint16_t *)(f + *(const unsigned int *)(f + 20));
    LA.tileMap      = aniTiles ? pmTileMap : 0; /* REV R4C: the act's animated tiles (Copy16x16Tile) */
    LB              = LA;
    LA.layout       = stageLayouts[0].tiles;
    LA.layoutStride = 0x100;
    LA.wChunks      = stageLayouts[0].xsize;
    LA.hChunks      = stageLayouts[0].ysize;
    LA.showBack     = sgb_shows(fgSlots, false);
    LA.showFront    = sgb_shows(fgSlots, true);
    SgbOut o;
    sgb_out_begin(&o, SGB_FB_REC, SGB_REC_MAX);
    mds_record(&sprites, &o); /* REV R3: the patterns and the sprite table first - vertical blank */
    uint16_t vA = 0, vB = 0;
    bool freshA = false, freshB = false; /* REV R4C: a plane written from scratch this frame (no refresh needed) */
    if (layoutQLost) { /* REV R4B */
        md_plane_reset(&sgbA);
        md_plane_reset(&sgbB);
        layoutQn    = 0;
        layoutQLost = false;
        freshA = freshB = true;
    }
    md_plane_update(&sgbA, &LA, SGB_NAME_A, tileYA, xA, SCREEN_YSIZE, SCREEN_XSIZE, hsA, &vA, sgb_write, &o);
    skyY = bgLayer >= 0 && bgLayer == skyLayer ? tileYB : -1; /* REV R4B: the sky follows the background's rows */
    if (bgLayer >= 0) {
        if (bgLayer != sgbBLayer) {
            md_plane_reset(&sgbB);
            sgbBLayer = bgLayer;
            freshB    = true;
        }
        LB.layout       = stageLayouts[bgLayer].tiles;
        LB.layoutStride = 0x100;
        LB.wChunks      = stageLayouts[bgLayer].xsize;
        LB.hChunks      = stageLayouts[bgLayer].ysize;
        LB.showBack     = sgb_shows(bgSlots, false);
        LB.showFront    = sgb_shows(bgSlots, true);
        md_plane_update(&sgbB, &LB, SGB_NAME_B, tileYB, xB, SCREEN_YSIZE, SCREEN_XSIZE, hsB, &vB, sgb_write, &o);
    }
    else
        for (int i = 0; i < SCREEN_YSIZE; ++i) hsB[i] = 0;
    for (int i = 0; i < layoutQn; ++i) /* REV R4B: the changed entries' cells the planes show */
        if (layoutQ[i][0] == 0)
            md_plane_chunk(&sgbA, &LA, SGB_NAME_A, layoutQ[i][1], layoutQ[i][2], sgb_write, &o);
        else if (layoutQ[i][0] == bgLayer)
            md_plane_chunk(&sgbB, &LB, SGB_NAME_B, layoutQ[i][1], layoutQ[i][2], sgb_write, &o);
    layoutQn = 0;
    if (aniDirtyAny) { /* REV R4C: the changed animated tiles' cells the planes hold (a plane written from scratch this
                          frame has them already - the record stays small) */
        if (!freshA)
            md_plane_refresh(&sgbA, &LA, SGB_NAME_A, aniTiles + 128, (const uint8_t *)aniDirty, sgb_write, &o);
        if (bgLayer >= 0 && !freshB)
            md_plane_refresh(&sgbB, &LB, SGB_NAME_B, aniTiles + 128, (const uint8_t *)aniDirty, sgb_write, &o);
        for (int i = 0; i < 32; ++i) aniDirty[i] = 0;
        aniDirtyAny = false;
    }
    const unsigned short *slots = (const unsigned short *)(f + *(const unsigned int *)(f + 16));
    uint16_t cIdx[64], cCol[64];
    int nc = 0;
    /* REV R4D: the UNDERWATER switch on - line 0's bank above the water line (activePalette: the last line's) */
    const unsigned short *pal = scdWaterSwitch ? fullPalette[gfxLineBuffer[0]] : activePalette;
    for (int i = 0; i < 64; ++i) {
        if (slots[i] == 0xFFFF) {
            if (cramSync) /* REV R4D: the act's first record - all 64 (the 68000's shadow) */
                cIdx[nc] = (uint16_t)i, cCol[nc++] = cramSent[i];
            continue;
        }
        uint16_t c565 = pal[slots[i]]; /* REV R4B: the active bank (Palmtree Panic's waterfalls cycle the banks) */
        if (fadeMode > 0) /* REV R3: the engine's fade rectangle, on the palette - planes and sprites fade with it */
            c565 = sgb_fade565(c565, fadeR, fadeG, fadeB, fadeA);
        uint16_t c = sgb_md_color(c565);
        if (c != cramSent[i] || cramSync) {
            cIdx[nc]    = (uint16_t)i;
            cCol[nc++]  = c;
            cramSent[i] = c;
        }
    }
    int recWords = sgb_out_end(&o, vA, vB, hsA, hsB, SCREEN_YSIZE, cIdx, cCol, nc);
    if (recWords >= 0 && scdWaterSwitch)
        recWords = water_out(&o, slots, false); /* REV R4D: the water line */
    if (recWords < 0) {
        colours_lost(slots, cIdx, nc); /* REV R4D */
        md_plane_reset(&sgbA); /* too big: both planes from scratch next frame */
        md_plane_reset(&sgbB);
        mds_forget(&sprites); /* REV R3: its pattern uploads never reached the VRAM */
        return;
    }
    lastVA = vA, lastVB = vB; /* REV R4B: the pause menu's records keep this scroll */
    cramSync = false;
    wN       = 0;
    rec_handover();
}
// ---------------------------------------------------------------- REV R4: the dev menu on plane A
// The engine's dev menu (engine/Debug.cpp) draws its text entries every frame (plat_menu_text). The SH2 keeps the
// frame's text as plane A name words (40 x 28) and the words plane A shows, both in the frame buffer's record area after
// the record (a menu record is small: at most a word per character), and sends what changed as a plane record
// (md/sgb.h), the act files' way. The font: G0S255.MDG (tools/build_game_data.py - the game's own 8 x 8 font,
// SystemText.gif, as Genesis cells: character c is cell 1 + c, highlighted 257 + c), loaded into the act file slot
// and set up by command 68 as an act file. Status codes: 5C70 font load, 5C71 not on the disc, 5C72 its header bad,
// 5C73 command 68 refused it, 5C74 the menu shows.
#define MENU_FILE 0x11FF /* G0S255.MDG */
#define MENU_COLS 40
#define MENU_ROWS 28
#define MENU_REC_MAX 3072 /* words: the record, before the two text copies */
#define MENU_CUR ((volatile unsigned short *)0x24001800)
#define MENU_SHOWN ((volatile unsigned short *)(0x24001800 + 2 * MENU_COLS * MENU_ROWS))
static bool menuDrawn = false, menuFailed = false;
static void pm_end(bool picture);
void plat_menu_clear()
{
    if (Engine.gameMode != ENGINE_DEVMENU)
        return;
    pm_end(false); /* REV R4C: from a scene in the 32X picture mode (A + B + C + START): its text is the menu's again */
    for (int i = 0; i < MENU_COLS * MENU_ROWS; ++i) MENU_CUR[i] = 0;
    menuDrawn = true;
}
void plat_menu_text(const unsigned short *t, int n, int x, int y, int highlight)
{
    if (!menuDrawn || y < 0 || (y >> 3) >= MENU_ROWS)
        return;
    volatile unsigned short *row = MENU_CUR + (y >> 3) * MENU_COLS;
    int col                      = (x + 4) >> 3; /* the menus' half-cell positions (centred, right-aligned): the nearest cell */
    for (int i = 0; i < n; ++i, ++col) {
        unsigned int c = t[i] & 0xFF;
        if (col >= 0 && col < MENU_COLS)
            row[col] = (unsigned short)(c == ' ' ? 0 : 1 + c + (highlight ? 256 : 0));
    }
}
static bool menu_on()
{
    if (menuFailed) {
        if (genesisOff)
            splash_fail(); /* REV R4B: the text back once (line 10: why the menu did not come) */
        return false;
    }
    planes_off(); /* a stage's planes (the A + B + C + START way back) */
    unsigned int bytes = 0;
    STATE(0x5C70);
    comm_idle();
    mdgInCart = 0; /* REV R4B: the menu's file takes the act file's cart slot */
    int bad = ((ScdLoadFile)SCD_BOOT_RECORD[6])((unsigned short)MENU_FILE, &bytes);
    *(volatile unsigned char *)0xFFFFFE92 = 0x11; /* purge the cache: the cart's contents changed */
    const unsigned char *f                = SGB_FILE;
#if defined(SCD_SDFX)
    /* SDFX: the card's copy is filled up to 4 KB (sdfx/build.sh) - the file's own length is its header's */
    if (bad == 0 && *(const unsigned int *)f == SGB_MAGIC && *(const unsigned int *)(f + 8) <= bytes &&
        bytes - *(const unsigned int *)(f + 8) < 4096u)
        bytes = *(const unsigned int *)(f + 8);
#endif
    if (bad != 0 || *(const unsigned int *)f != SGB_MAGIC || *(const unsigned short *)(f + 4) != SGB_VERSION ||
        *(const unsigned int *)(f + 8) != bytes) {
        STATE(bad < 0 ? 0x5C71 : 0x5C72);
        menuFailed = true; /* not again every frame: each try reads the disc */
        splash_fail();     /* REV R4B */
        return false;
    }
    SC_COMM4 = 0;
    /* R9: 0x10 - the file's own colours. The menu's records carry no colours; since R6 an act file starts with the
       palette black (the act's first record brings its colours) and the Options Menu was black text on black */
    if (sgb_cmd(0x11, SGB_CART_OFFSET) != 1) {
        STATE(0x5C73);
        menuFailed = true;
        splash_fail(); /* REV R4B */
        return false;
    }
    for (int i = 0; i < MENU_COLS * MENU_ROWS; ++i) MENU_SHOWN[i] = 0; /* command 68 cleared the planes */
    for (int i = 0; i < SCREEN_YSIZE; ++i) hsA[i] = hsB[i] = 0;
    menuOn            = true;
    MARS_VDP_DISPMODE = (unsigned short)(MARS_VDP_DISPMODE & 0x8000); /* 32X layer blank: the Genesis shows */
    splashUp          = false;                                         /* REV R4B: the loading picture off */
    STATE(0x5C74);
    return true;
}
static void menu_frame()
{
    menuDrawn = false;
    if (!menuOn && !menu_on())
        return;
    SgbOut o;
    sgb_out_begin(&o, SGB_FB_REC, MENU_REC_MAX);
    for (int r = 0; r < MENU_ROWS; ++r)
        for (int c = 0; c < MENU_COLS; ++c) {
            int i            = r * MENU_COLS + c;
            unsigned short w = MENU_CUR[i];
            if (w != MENU_SHOWN[i]) {
                MENU_SHOWN[i] = w;
                sgb_write(&o, (uint16_t)(SGB_NAME_A + 2 * (r * 64 + c)), w);
            }
        }
    if (sgb_out_end(&o, 0, 0, hsA, hsB, SCREEN_YSIZE, 0, 0, 0) < 0) {
        for (int i = 0; i < MENU_COLS * MENU_ROWS; ++i) MENU_SHOWN[i] = 0xFFFF; /* not sent: all of it next frame */
        return;
    }
    rec_handover();
}
void scd_text_on() { splash_fail(); } /* REV R4B: for the fatal screens (engine_start.cpp's exception screen, no_heap) */
// ---------------------------------------------------------------- REV R4C: the 32X picture mode (cd32x/engine/scd_pm.h)
// The scenes whose image carries the sprite sheets' and the tiles' pixels (tools/build_game_data.py: the presentation
// and the special stage lists - the title, the menus, time attack, the special stages ...) are drawn by the SH2 into the
// 32X frame buffer in 256 colours, the Genesis display off. The two frame buffers take turns: the SH2 draws a frame into
// one while the 32X shows the other; they swap in the vertical blank. Each holds the line table, the picture
// (PM_FB_PIXELS: 224 lines of 328), the 3D scene's vertices, the scene's layouts (PM_FB_POOL - the layout pool of these
// scenes: the engine reads its layouts from whichever buffer the SH2 has, so both hold the same - copied when the scene
// starts, a script's change written into the other buffer too, after the swap) and the engine's one-line buffer
// (SCD_FB_LINE). The colours are the engine's palette with its fade, written in each vertical blank after a swap. A
// frame that takes longer than its vertical blank makes the next ones logic only (pmSkip), up to PM_SKIP_MAX in a row,
// until the game is back on time: the game keeps its speed, the picture comes less often.
// Status codes: 5C90 the picture mode starts (both buffers set up), 5C91 done.
bool scdPicture = false;
static bool pmScene = false; /* the scene in the cart is drawn in the picture mode (plat_stage_loading) */
static bool pmReady = false; /* both frame buffers set up for it (pm_begin) */
static bool pmShown = false; /* the 32X shows its picture */
static bool pmDrew  = false; /* a draw call since the last frame shown */
static const unsigned char *pmGfx = 0, *pmTiles = 0;
static int pmTileY[4];
static unsigned int pmVbl0 = 0, pmLogic = 0;
static int pmSkipRun = 0;
#define PM_SKIP_MAX 10
#define PM_FB16 ((volatile unsigned short *)(0x24000000 + PM_FB_PIXELS))
#define PM_OV16 ((volatile unsigned short *)(0x24020000 + PM_FB_PIXELS)) /* the overwrite image: 0 bytes not written */
#define PM_W16(off, w) (PM_FB16[(off) >> 1] = (unsigned short)(w))
#define PM_O16(off, w) (PM_OV16[(off) >> 1] = (unsigned short)(w))
#define PM_O8(off, v) (PM_OV16[(off) >> 1] = ((off) & 1) ? (unsigned short)(unsigned char)(v) : (unsigned short)((unsigned char)(v) << 8))
#define PM_GFX pmGfx
#define PM_TILES pmTiles
/* the chunk table's arrays in the cart, read directly (the proxy, tiles128x128, only while a script has patched an
   entry: Set16x16TileInfo - none of these scenes does) */
static inline int pm_chunk_tile(int e)
{
    if (scdChunkPatchCount)
        return tiles128x128.gfxDataPos[e] >> 8;
    return (unsigned)e < (unsigned)scdChunkCount ? scdChunkIndex[e] : 0;
}
static inline int pm_chunk_dir(int e)
{
    if (scdChunkPatchCount)
        return tiles128x128.direction[e];
    return (unsigned)e < (unsigned)scdChunkCount ? scdChunkDir[e] : 0;
}
static inline int pm_chunk_plane(int e)
{
    if (scdChunkPatchCount)
        return tiles128x128.visualPlane[e];
    return (unsigned)e < (unsigned)scdChunkCount ? scdChunkPlane[e] : 0;
}
#define PM_CHUNK_TILE(e) pm_chunk_tile(e)
#define PM_CHUNK_DIR(e) pm_chunk_dir(e)
#define PM_CHUNK_PLANE(e) pm_chunk_plane(e)
/* the SH2's on-chip divider (32 / 32 bits, signed, 39 cycles): the library's __sdivsi3 is a loop. No interrupt handler
   of this program divides (the loader's vertical blank counts and samples only) */
static inline int pm_div(int a, int b)
{
    *(volatile int *)0xFFFFFF00 = b; /* DVSR */
    *(volatile int *)0xFFFFFF04 = a; /* DVDNT: starts the division */
    return *(volatile int *)0xFFFFFF04;
}
#define PM_DIV(a, b) pm_div((a), (b))
#define PM_BE16(p) (*(const unsigned short *)(p)) /* (big-endian: one read) */
#define PM_SKY_ROWS2 1 /* the special stages' floor: every other line sampled, shown twice (half its cost) */
static bool floorHW = false; /* REV R5: the special stage's floor on the Sega CD's graphics chip (below) */
static bool flrTitle = false;           /* REV R5E: ... the title's clouds instead (FLOOR9.BIN) */
static unsigned int ttlSky = 0x000060u; /* REV R5E: the title's sky (its full-screen rectangle): the Genesis backdrop */
static bool title_hw_frame(int v32);    /* REV R5E (below) */
static int sd_cmd(unsigned short cmd) SCD_HOT_NOINLINE; /* (below) */
static void sky_hw_record();            /* REV R5G (below) */
static void fb_picture_clear(); /* REV R5F / R5G (below) */
/* REV R5B: the floor's first row (0 - 100 from line 124) that lies inside the floor's map from its first pixel to its
   last - from there on, the chip's floor. The rows above it (the far ones, at the horizon) reach past the map's edge,
   where the engine's floor is see-through and shows the sky behind it: those rows the SH2 still draws itself, over the
   sky, as R4N did (pm_sky_rows), and the chip's picture of them stays hidden. The chip's arithmetic, on the values it
   gets (cd32x/sub_main.c floor_trace: sample 1 of the row below, 12 bits of fraction) */
static int flr_first_row(const TileLayer *layer)
{
    const int lw = (int)layer->xsize << 19, lh = (int)layer->ysize << 19; /* (the map's size, 12 bits of fraction) */
    int fx = layer->XPos >> 13, fz = layer->ZPos >> 13; /* (as sent: 13.3) */
    fx      = fx < -32768 ? -32768 : fx > 32767 ? 32767 : fx;
    fz      = fz < -32768 ? -32768 : fz > 32767 ? 32767 : fz;
    const int x = fx << 9, z = fz << 9, y = layer->YPos;
    const int sn = sinMLookupTable[layer->angle & 0x1FF], cs = cosMLookupTable[layer->angle & 0x1FF];
    for (int k = 0; k < 100; ++k) {
        int q  = pm_div(y, (9 + 2 * k) << 8);
        int xb = (q * -cs) >> 9, yb = (sn * q) >> 9;
        int X = x + ((3 * sn * q) >> 2) - xb * 320 + xb, Y = z + ((3 * cs * q) >> 2) - yb * 320 + yb;
        int X2 = X + 2 * 319 * xb, Y2 = Y + 2 * 319 * yb;
        if (!(xb > 32767 || xb < -32768 || yb > 32767 || yb < -32768) && X >= 0 && X < lw && Y >= 0 && Y < lh && X2 >= 0 &&
            X2 < lw && Y2 >= 0 && Y2 < lh)
            return k; /* (the map is a rectangle: both ends inside, the whole row inside) */
    }
    return 100;
}
/* REV R5H: the floor's first row (0 - 100 from line 124) the chip draws - the Sub-CPU's own test (cd32x/sub_main.c
   floor_trace): a row whose positions leave the chip's 13 bits of pixels (-4096 .. 8191) or whose step leaves 16 bits is
   see-through on the chip. Those rows (far ones, at the horizon) the SH2 still draws; from this row on the chip does,
   past the map's edge too (see-through there, as the engine's) - the layers behind it (behind colours, pm_layer_end) */
static int flr_chip_row(const TileLayer *layer)
{
    int fx = layer->XPos >> 13, fz = layer->ZPos >> 13; /* (as sent: 13.3) */
    fx      = fx < -32768 ? -32768 : fx > 32767 ? 32767 : fx;
    fz      = fz < -32768 ? -32768 : fz > 32767 ? 32767 : fz;
    const int x = fx << 9, z = fz << 9, y = layer->YPos, lo = -(4096 << 12), hi = 8192 << 12;
    const int sn = sinMLookupTable[layer->angle & 0x1FF], cs = cosMLookupTable[layer->angle & 0x1FF];
    for (int k = 0; k < 100; ++k) {
        int q  = pm_div(y, (9 + 2 * k) << 8);
        int xb = (q * -cs) >> 9, yb = (sn * q) >> 9;
        int X = x + ((3 * sn * q) >> 2) - xb * 320 + xb, Y = z + ((3 * cs * q) >> 2) - yb * 320 + yb;
        int X2 = X + 2 * 319 * xb, Y2 = Y + 2 * 319 * yb;
        if (!(xb > 32767 || xb < -32768 || yb > 32767 || yb < -32768 || X < lo || X >= hi || Y < lo || Y >= hi || X2 < lo ||
              X2 >= hi || Y2 < lo || Y2 >= hi))
            return k;
    }
    return 100;
}
/* REV R5B: with the chip's floor, the line-scroll layers (the sky, the horizon) only down to the floor's first row: the
   rows below are colour 0 in the 32X picture (floor_hw_frame), so what the layers drew there was never seen */
/* REV R5H: flr_first_row, and for each row above it (line 124 + k) the pixels that sample the map (PM_SKIP): there the
   floor is the chip's (or, above flr_chip_row, the SH2's - drawn in front) and covers the layers behind it, so they are
   not drawn. Pixel p samples X + 2 p xb (12 bits of fraction); inside: 0 <= it < the map's size, on both axes. Kept 2
   pixels inside (the engine's four samples, the chip's one), in steps of 2 pixels. sgbB's memory (acts only, as sgbA) */
#define PM_SKIP ((unsigned char *)&sgbB) /* [2 * 100]: line 124 + k's pixels from 2 a to 2 b not drawn (a >= b: none) */
static inline int pm_floor_divf(int n, int d) /* floor(n / d), d > 0 */
{
    int q = pm_div(n, d);
    if (q * d > n)
        --q;
    return q;
}
static void pm_axis(int A, int D, int hi, int *p0, int *p1) /* the p with 0 <= A + D p < hi, into [p0, p1) */
{
    int a, b;
    if (D == 0) {
        if (A < 0 || A >= hi)
            *p1 = *p0;
        return;
    }
    if (D > 0) /* p >= ceil(-A / D), p < ceil((hi - A) / D) */
        a = -pm_floor_divf(A, D), b = -pm_floor_divf(A - hi, D);
    else /* p >= floor((A - hi) / -D) + 1, p <= floor(A / -D) */
        a = pm_floor_divf(A - hi, -D) + 1, b = pm_floor_divf(A, -D) + 1;
    if (a > *p0)
        *p0 = a;
    if (b < *p1)
        *p1 = b;
}
static int pm_floor_scan(const TileLayer *layer, int kmax) /* (kmax: the rows wanted - stages 2-8: lines 124-127 only) */
{
    static_assert(sizeof(sgbB) >= 200, "REV R5H: the skip table in sgbB");
    const int lw = (int)layer->xsize << 19, lh = (int)layer->ysize << 19;
    int fx = layer->XPos >> 13, fz = layer->ZPos >> 13;
    fx      = fx < -32768 ? -32768 : fx > 32767 ? 32767 : fx;
    fz      = fz < -32768 ? -32768 : fz > 32767 ? 32767 : fz;
    const int x = fx << 9, z = fz << 9, y = layer->YPos;
    const int sn = sinMLookupTable[layer->angle & 0x1FF], cs = cosMLookupTable[layer->angle & 0x1FF];
    unsigned char *sk = PM_SKIP;
    for (int k = 0; k < kmax; ++k) {
        int q  = pm_div(y, (9 + 2 * k) << 8);
        int xb = (q * -cs) >> 9, yb = (sn * q) >> 9;
        int X = x + ((3 * sn * q) >> 2) - xb * 320 + xb, Y = z + ((3 * cs * q) >> 2) - yb * 320 + yb;
        int p0 = 0, p1 = 320;
        if (xb > 32767 || xb < -32768 || yb > 32767 || yb < -32768)
            p1 = 0; /* (far: as flr_first_row) */
        else {
            pm_axis(X, 2 * xb, lw, &p0, &p1);
            pm_axis(Y, 2 * yb, lh, &p0, &p1);
        }
        if (p0 <= 0 && p1 >= 320 && p1 > p0)
            return k; /* (the whole row inside: from here on the chip's floor - the layers stop above it) */
        p0 += 2, p1 -= 2;
        const int a = (p0 + 1) >> 1, b = p1 >> 1;
        sk[2 * k] = (unsigned char)(a > 0 ? (a < 164 ? a : 164) : 0), sk[2 * k + 1] = (unsigned char)(b > a && b > 0 ? (b < 164 ? b : 164) : 0);
    }
    return kmax;
}
static short pmRow0 = -1; /* REV R5H: pm_hline_lines' answer for this engine frame (-1: not yet - pm_present) */
/* REV R5H: command 80 without waiting - op 1 (the floor's X, Z) sent at the picture's first draw (the logic is done),
   op 4 (its angle: the chip starts) sent and left: its answer (COMM12) read before the next command (comm_idle) or at the
   picture's end (pm_present). Bit 0: op 1 sent this frame, bit 1: op 4's answer not read yet */
static unsigned char flrPost;
static void comm_idle();
static void flr_post_xz(const TileLayer *layer);
#if SCD_FPGA
static bool ssx_active();                        /* SONIC CD32X FPGA (scd_ssx.h): the cart's FPGA draws the floor */
static void ssx_frame_post(const TileLayer *layer);
#endif
static int pm_hline_lines()
{
    if (!floorHW)
        return SCREEN_YSIZE;
    if (pmRow0 >= 0)
        return pmRow0;
    int r = SCREEN_YSIZE;
    for (int s = 0; s < 4; ++s)
        if (activeTileLayers[s] < LAYER_COUNT && stageLayouts[activeTileLayers[s]].type == LAYER_3DSKY) {
            const TileLayer *layer = &stageLayouts[activeTileLayers[s]];
#if SCD_FPGA
            if (ssx_active())
                ssx_frame_post(layer); /* SONIC CD32X FPGA: FRAME - the cart's FPGA has it while the SH2 draws */
            else
#endif
            if (!flrTitle && !(flrPost & 1))
                flr_post_xz(layer); /* (REV R5H: the Sub-CPU has it while the SH2 draws) */
            r = (SCREEN_YSIZE / 2) + 12 + (flrTitle ? flr_first_row(layer) : pm_floor_scan(layer, skyStage == 1 ? 100 : 4));
            break;
        }
    pmRow0 = (short)r;
    return r;
}
#define PM_HLINE_LINES pm_hline_lines()
#define PM_VERTS ((Vertex *)(0x24000000 + PM_FB_VERTS))
#define PM_SCAN ((int *)(0x24000000 + PM_FB_SCAN))
#define PM_LIST pmList
/* REV R4D: the second SH2 (the Options Menu's 2ND SH2 switch, scdSh2Switch) - the floor, the tile layers and the big
   faces of the picture mode drawn half by it (scd_pm.h PM_SPLIT: every other row; the same picture). The loader's
   secondary() (cd32x/sh2_engboot.c) waits for a job in the mailbox after the boot record (cache-through): 'SLV1', a
   sequence number, the function, its argument; done = the sequence once it returned (its cache purged before each:
   this SH2 changed what it reads). Its half goes first, then this SH2 draws its own and waits for the other: at most 30
   vertical blanks - then it draws that half too and leaves the second SH2 alone. The first job is a test (none from a
   loader without the mailbox: boot record [11] 'SLV1'). Status codes: 5C1B the second SH2 answers, 5C1C it does not. */
#define SLAVE_BOX ((volatile unsigned int *)0x26001F40)
#define SLAVE_MAGIC 0x534C5631u
static int slaveState = 0; /* 0 not tried yet, 1 it answers, -1 not there */
static unsigned int slaveSeq = 0;
static void slave_post(void (*fn)(unsigned int), unsigned int arg)
{
    SLAVE_BOX[2] = (unsigned int)fn;
    SLAVE_BOX[3] = arg;
    SLAVE_BOX[0] = SLAVE_MAGIC;
    SLAVE_BOX[1] = ++slaveSeq; /* (last: the second SH2 starts when it sees it) */
}
static bool slave_wait(unsigned int vbls)
{
    const unsigned int v0 = VBLANK_COUNT;
    while (SLAVE_BOX[4] != slaveSeq) {
        if (VBLANK_COUNT - v0 > vbls)
            return false;
        unsigned int k = 64; /* about 250 cycles in registers only: the bus stays free for the second SH2 */
        __asm__ __volatile__("0:\n\tdt %0\n\tbf 0b" : "+r"(k) : : "t");
    }
    return true;
}
static void slave_nop(unsigned int) {}
static bool slave_ready()
{
    if (!scdSh2Switch || slaveState < 0)
        return false;
    if (slaveState == 0) {
        if (SCD_BOOT_RECORD[11] != SLAVE_MAGIC)
            slaveState = -1;
        else {
            slave_post(slave_nop, 0);
            slaveState = slave_wait(3) ? 1 : -1;
        }
        STATE(slaveState > 0 ? 0x5C1B : 0x5C1C);
    }
    return slaveState > 0;
}
#define PM_SPLIT_FN(fn, J)                                                                                              \
    static void fn##_slave(unsigned int a) { fn((const J *)a, 1, 2); }
#define PM_SPLIT(fn, job)                                                                                               \
    do {                                                                                                                \
        if (slave_ready()) {                                                                                            \
            slave_post(fn##_slave, (unsigned int)(job));                                                                \
            fn(job, 0, 2);                                                                                              \
            if (!slave_wait(30)) {                                                                                      \
                slaveState = -1;                                                                                        \
                fn(job, 1, 2);                                                                                          \
            }                                                                                                           \
        }                                                                                                               \
        else                                                                                                            \
            fn(job, 0, 1);                                                                                              \
    } while (0)
/* REV R5H: THE PICTURE CLEARED WHERE IT WAS DRAWN (the title, the special stages: the 32X draws only what is in front
   of the Genesis's picture, mostly see-through). Each frame buffer keeps, past its pools (PM_DIRTY_AT), what its last
   picture drew: for each band of 4 lines the x range drawn (in 4-pixel steps), and for each line two flags - bit 0: a
   layer wrote every pixel of it, bit 1: the clear before that picture left it (bit 0 of the picture before predicted
   it). A picture's first draw (PM_FRESH) clears what the buffer's record names, then starts a new record. The lines a
   layer will cover again (lines 120 to the floor's first in-map row, every pixel written last time) are not cleared;
   if the layer does not cover one after all, the picture's end (pm_dirty_check) puts that line in the record - it is
   cleared next time. Pool past PM_DIRTY_AT (not in the special stages: SKY_POOL_MAX): every picture cleared whole */
#define PM_DIRTY_AT 0x1F800
#define PM_BANDS (PM_LINES / 4)
/* (16-bit words: a byte write of 0 into the frame buffer does not happen - the 32X's rule, ares m32x/bus-internal.cpp)
   [0, 56) each band's x0 / 4 << 8 | x1 / 4 (0xFF00: none), [56, 280) each line's flags: bit 0 a layer wrote every pixel
   it covers (all but the floor's in-map part, pm_floor_scan), bit 1 the clear left it to the layer, bit 2 a layer drew */
#define PM_DB ((volatile unsigned short *)(0x24000000 + PM_DIRTY_AT))
#define PM_DB_NONE 0xFF00
static unsigned char pmDirtyOn, pmFresh, pmFullClears; /* the record kept; the picture not yet cleared; whole clears left */
#define PM_RM ((unsigned char *)&sgbA) /* REV R5H: [256] each colour's behind colour (itself: none) - pm_behind_init */
#define PM_RMSRC (PM_RM + 256)         /* [61] each slot's colour */
#define PM_RM_SLOTS 61
static unsigned char pmBehindOn, pmBehindN;
static unsigned char pmRowLo[4], pmRowHi[4]; /* REV R5H: each slot's layer: its tile rows (16 lines) with a pixel, lo - hi */
static unsigned char pmFloorOpaque; /* REV R5H: no see-through pixel in the floor's tiles: its in-map part hides the layers */
static void pm_behind_add(unsigned char c);
static void pm_behind_init();
static void pm_dirty(int x0, int y0, int x1, int y1);
static void pm_fresh_clear();
static void pm_dirty_reset();
#define PM_DIRTY(x0, y0, x1, y1)          \
    do {                                  \
        if (pmDirtyOn)                    \
            pm_dirty(x0, y0, x1, y1);     \
    } while (0)
#define PM_LINE_DREW(y, full)                                              \
    do {                                                                   \
        if (pmDirtyOn)                                                     \
            PM_DB[PM_BANDS + (y)] |= (unsigned short)((full) ? 5 : 4);     \
    } while (0)
#define PM_FRESH()                        \
    do {                                  \
        if (pmFresh)                      \
            pm_fresh_clear();             \
    } while (0)
#if SCD_FPGA
static bool ssx_sky(const TileLayer *layer, int rowEnd); /* SONIC CD32X FPGA (scd_ssx.h): pm_sky_rows' rows from the FPGA */
#define PM_SKY_HOOK(layer, rowEnd) ssx_sky((layer), (rowEnd))
#endif
/* #define PM_DEFER 1 */ /* R8: below - written and run in the emulator, NOT in the R8 build: it balanced the two SH2s on the title (41 % / 46 % of their time in sprite rows, from 49 % / 35 %) and the picture still took 6 vertical blanks */
unsigned char scdDrawSkip = 0; /* SDFX R16 (engine/plat.hpp) */
#include "scd_pm.h"
#ifdef PM_DEFER
/* R8: THE TITLE'S SPRITES ON BOTH SH2s (the owner, 28 Dec: "work on the speed and accuracy of the main title animation.
   Its slow. Needs to be smoother" - 10 pictures a second). The title draws 45 sprites a picture: 7 big ones, which the
   two SH2s already share by rows (PM_SPLIT), and 36 of 2,048 pixels and 2 smaller, which the first SH2 drew alone while
   the second waited - the first was the limit (the profile: the second idle 30 % of the time). Now a plain sprite too
   small to share by rows goes to the second SH2 whole and the first goes on: the next sprite it draws itself at once if
   its rectangle is clear of the one the second is drawing (two sprites that do not overlap can be drawn in either
   order; the writes are the 32X's overwrite image - a 0 byte is not written, so neighbours share no word), else it
   waits for the second first. Anything else that draws waits too: pmPend is set while a sprite is out, and every draw
   starts with PM_FLUSH -> pm_pending_draw -> pm_join; pm_frame_end joins before the picture is shown.
   The job and its rectangle are kept in the Genesis sprite list's memory (sprites.draw: no act's sprites in a scene the
   32X draws; SDRAM is full). A stale mark there is harmless: the join finds the second SH2 done. Cart code. */
struct PmDefer {
    PmSpriteJob j;
    short x0, y0, x1, y1;
    unsigned int busy;
};
#define PM_DEFER_MARK 0x50443831u
#define PM_DEFER_MIN 512 /* pixels: below this the hand-over costs more than it saves */
#define PMD ((PmDefer *)(void *)sprites.draw)
static_assert(sizeof(PmDefer) <= sizeof(sprites.draw), "R8: the deferred sprite in the sprite list's memory");
static bool pm_busy() { return PMD->busy == PM_DEFER_MARK; }
static void pm_sprite_whole_slave(unsigned int a) { pm_sprite_part((const PmSpriteJob *)a, 0, 1); }
static void pm_join() __attribute__((noinline));
static void pm_join()
{
    PmDefer *d = PMD;
    if (d->busy == PM_DEFER_MARK) {
        d->busy = 0;
        pmPend  = false;
        if (!slave_wait(30)) {
            slaveState = -1;
            pm_sprite_part(&d->j, 0, 1);
        }
    }
}
static bool pm_defer_sprite(const PmSpriteJob *j) __attribute__((noinline));
static bool pm_defer_sprite(const PmSpriteJob *j) /* true: the sprite is drawn, or on its way */
{
    PmDefer *d = PMD;
    const int x1 = j->x + j->width, y1 = j->y + j->height;
    /* blended, tiny, or big enough to share by rows: as before, once the second SH2 is free */
    const bool old = j->a16 >= 0 || j->width * j->height < PM_DEFER_MIN ||
                     (j->height >= PM_SPLIT_MIN && j->width * j->height >= PM_SPLIT_PIXELS);
    if (d->busy == PM_DEFER_MARK) {
        if (SLAVE_BOX[4] == slaveSeq) { /* done meanwhile */
            d->busy = 0;
            pmPend  = false;
        }
        else if (j->a16 < 0 && j->width * j->height < PM_SPLIT_PIXELS &&
                 (j->x >= d->x1 || x1 <= d->x0 || j->y >= d->y1 || y1 <= d->y0)) {
            pm_sprite_part(j, 0, 1); /* clear of it: beside it */
            return true;
        }
        else
            pm_join();
    }
    if (old || !slave_ready())
        return false;
    d->j  = *j;
    d->x0 = (short)j->x, d->y0 = (short)j->y, d->x1 = (short)x1, d->y1 = (short)y1;
    d->busy = PM_DEFER_MARK;
    pmPend  = true;
    slave_post(pm_sprite_whole_slave, (unsigned int)&d->j);
    return true;
}
#endif /* PM_DEFER */
#if SCD_FPGA
#include "scd_sfl.h" /* SONIC CD32X FPGA / SDFX: the special stages' floor drawn by the game's own core (fpga/sonicfx) */
#endif
static void pad_service(); /* REV R4D: the pad during a long picture (below) */
void scd_pm_clear(int index)
{
    pmDrew = true;
    pad_service(); /* REV R4D */
#if defined(SCD_SDFX)
    if (!floorHW && MNB->on)
        return; /* R14: (the menus' faces cover the screen) */
    if (!floorHW && !pmSkip)
        kp_unsafe();
#endif
    pm_clear(index);
}
#if defined(SCD_SDFX)
static bool menu_bg_sprite(int width, int height, int sprX, int sprY, int sheetID, int alpha) __attribute__((noinline));
static bool menu_bg_name(int sheetID, bool one) /* the sheet's file is MenuGfx1 / MenuGfx */
{
    const char *n = gfxSurface[sheetID].fileName;
    for (; *n; ++n)
        if (n[0] == 'M' && n[1] == 'e' && n[2] == 'n' && n[3] == 'u' && n[4] == 'G' && n[5] == 'f' && n[6] == 'x')
            return !one || n[7] == '1';
    return false;
}
static bool menu_bg_sprite(int width, int height, int sprX, int sprY, int sheetID, int alpha)
{
    MenuBg *m = MNB;
    if (m->foreign)
        return false;
    if (width == 320 && height == 224 && !sprX && !sprY && alpha == 128) { /* Sonic's picture: left out while on */
        if (m->sheetA != sheetID) {
            if (!menu_bg_name(sheetID, true)) {
                m->foreign = 1;
                return false;
            }
            m->sheetA = (unsigned char)sheetID;
        }
        m->seen++;
        return m->on;
    }
    if (sheetID != m->sheetA && sheetID != m->sheetB) {
        if (menu_bg_name(sheetID, false))
            m->sheetB = (unsigned char)sheetID;
        else
            m->foreign = 1;
    }
    return false;
}
static int sd_cmd_long(unsigned short cmd) SCD_HOT_NOINLINE;
static unsigned int pm_pool_used();
struct KpCopy {
    const unsigned char *s;
    int rowBytes, w, h;
    unsigned int off;
};
struct KpShare {
    unsigned int on, act;       /* the second has a part out; the first is in it */
    int lo, hi;                 /* the rows left */
    unsigned int kind;          /* 2 a copy (cp), 3 the globe (c0 - c2, x0, x1), 6 a blended or flipped sprite (sp) */
    KpCopy cp;
    PmSpriteJob sp;
    unsigned int c0, c1, c2;
    int x0, x1;
    unsigned char want, have;   /* the file in the cart at 0x380000 the scene asks for / has (0xFF: it did not come):
                                   1 FLR/GLOBE.BIN, 2 FLR/HELP.BIN */
    unsigned char plain;        /* pictures without the menus' background */
};
#define KSH ((KpShare *)(void *)((unsigned char *)&sprites + sizeof(sprites) - sizeof(KpShare)))
#define KSU ((volatile KpShare *)((unsigned long)KSH | 0x20000000))
static void menu_bg_roll() __attribute__((noinline));
static void menu_bg_roll() /* a frame's end: the next one's way */
{
    MenuBg *m = MNB;
    if (!(scdDrawSkip & 1)) /* R17: pictures in a row without the menus' background: scd_pm_quick may take the sprites */
        KSH->plain = m->seen ? 0 : (unsigned char)(KSH->plain < 200 ? KSH->plain + 1 : 200);
    if (scdDrawSkip & 1) /* R16: a frame that was not drawn: its scripts' draws did not come here - nothing is known new */
        m->seen = m->on ? 2 : 0, m->foreign = 0;
    if (m->seen >= 2 && !m->foreign && !m->map && !m->tried) {
        m->tried = 1;
        comm_idle();
        SC_COMM2  = 11;
        SC_COMM12 = 0xFFFF;
        sd_cmd_long(80);
        mdgInCart = 0; /* (the acts' file's place in the cart) */
        if (SC_COMM12 == 1) {
            *(volatile unsigned char *)0xFFFFFE92 = 0x11; /* purge the cache: the cart's contents changed */
            const unsigned short *h = (const unsigned short *)0x02380000u;
            if (h[0] == 0x4D54 && h[1] == 0x3031 && h[2] <= 60 && h[3] == PM_STRIDE && h[4] == PM_LINES) {
                m->map   = (const unsigned char *)h;
                m->gen   = (unsigned short)(0x8000 | (VBLANK_COUNT & 0x7FFF));
                m->store = PM_FB_POOL + pm_pool_used() <= MB_AT;
                for (int k = 0; k < 8; ++k) m->qm[k] = 0;
                for (int k = 0; k < (int)h[2]; ++k) {
                    const unsigned int q = ((const unsigned char *)h)[16 + k * 4];
                    m->qm[q >> 5] |= (unsigned char)(1u << ((q >> 2) & 7));
                }
            }
        }
    }
    m->on      = m->map && m->seen >= 2 && !m->foreign;
    m->seen    = 0;
    m->foreign = 0;
    MBS->cur   = (unsigned char)(MARS_VDP_FBCTL & 1); /* (after the swap: the buffer the next frame is drawn into) */
    /* (the buffer the next frame is drawn into: its record of this scene, of a frame with as many faces) */
    m->fast = m->on && m->store && !m->cool && !m->unsafe && MB_HD[0] == m->gen && MB_HD[1] == m->faces;
    if (m->cool)
        m->cool--;
    m->faceN = m->callN = m->bad = m->unsafe = m->resolved = 0;
    if (m->store) {
        MB_TC[0] = 0;
        for (int k = 0; k < PM_LINES_N / 8; ++k) MBS->chg[k] = 0;
    }
}
/* the classes' colours: a pixel is  kw * wedge + K  (kw 1, 1/2, 1/4; K from the picture's two colours there - the
   engine's half-alpha blend, twice), then the frame's fade as every colour's */
static void menu_bg_colours(const unsigned short *pal, int a, int fr, int fg, int fb) __attribute__((noinline));
static void menu_bg_colours(const unsigned short *pal, int a, int fr, int fg, int fb)
{
    const MenuBg *m                = MNB;
    const unsigned char *t         = m->map + 16;
    const int n                    = ((const unsigned short *)m->map)[2], ia = 0xFF - a;
    volatile unsigned short *cram = SC_CRAM;
    for (int k = 0; k < n; ++k, t += 4) {
        int kq = 4, kr = 0, kg = 0, kb = 0; /* quarters */
        if (t[1]) {
            const unsigned int c = pal[t[1]];
            kq = 2, kr = (int)(c >> 11) * 2, kg = (int)((c >> 6) & 31) * 2, kb = (int)(c & 31) * 2;
        }
        if (t[2]) {
            const unsigned int c = pal[t[2]];
            kq >>= 1, kr = (kr >> 1) + (int)(c >> 11) * 2, kg = (kg >> 1) + (int)((c >> 6) & 31) * 2, kb = (kb >> 1) + (int)(c & 31) * 2;
        }
        for (int w = 0; w < m->nw; ++w) {
            const unsigned int wc = m->wcol[w];
            int r = (kq * (int)((wc >> 19) & 31) + kr) >> 2, g = (kq * (int)((wc >> 11) & 31) + kg) >> 2, b = (kq * (int)((wc >> 3) & 31) + kb) >> 2;
            if (a > 0) {
                r = (ia * r >> 8) + (a * fr >> 8);
                g = (ia * g >> 8) + (a * fg >> 8);
                b = (ia * b >> 8) + (a * fb >> 8);
            }
            const unsigned short v = (unsigned short)(0x8000 | b << 10 | g << 5 | r);
            cram[t[0] + w]         = v == 0x8000 ? 0x8400 : v;
        }
    }
}
/* a fast frame's face: its edges into SDRAM (pm_scan_edge's arithmetic; its arrays are in the frame buffer, read and
   written a line an edge), then its spans into the buffer's record, the ones before kept beside them */
static void mb_edge(const Vertex *a, const Vertex *b, short *ls, short *le)
{
    int bottom, top;
    if (a->y == b->y)
        return;
    if (a->y >= b->y)
        top = b->y, bottom = a->y + 1;
    else
        top = a->y, bottom = b->y + 1;
    if (top > PM_LINES - 1 || bottom < 0)
        return;
    if (bottom > PM_LINES)
        bottom = PM_LINES;
    int fullX       = a->x << 16;
    const int fullY = PM_DIV((b->x - a->x) << 16, b->y - a->y);
    if (top < 0) {
        fullX -= top * fullY;
        top = 0;
    }
    for (int i = top; i < bottom; ++i) {
        const int x = fullX >> 16;
        if (x < ls[i])
            ls[i] = (short)(x < -32000 ? -32000 : x);
        if (x > le[i])
            le[i] = (short)(x > 32000 ? 32000 : x);
        fullX += fullY;
    }
}
static bool pm_menu_face_fast(const Vertex *v, int vA, int vB, int vC, int vD, int top, int bottom, unsigned int rgb)
{
    MenuBg *m = MNB;
    if (!m->on || !m->store || !m->fast || m->faceN >= 8)
        return false;
    const int f = m->faceN++;
    if (MB_HD[4 + f] != (unsigned short)(0x100 | pm_menu_w(rgb)))
        m->bad = 1; /* (another wedge: the frame again, whole) */
    short *ls = MBS->ls, *le = MBS->le;
    for (int y = top; y <= bottom && y < PM_LINES; ++y) ls[y] = 32000, le[y] = -32000;
    mb_edge(&v[vA], &v[vB], ls, le);
    mb_edge(&v[vA], &v[vC], ls, le);
    mb_edge(&v[vA], &v[vD], ls, le);
    mb_edge(&v[vB], &v[vC], ls, le);
    mb_edge(&v[vC], &v[vD], ls, le);
    mb_edge(&v[vB], &v[vD], ls, le);
    unsigned short *hd = MB_HD;
    int y0 = top, y1 = bottom; /* (the lines its spans are, were, and were before that: no other is read or written) */
    if (hd[12 + f] < y0)
        y0 = hd[12 + f];
    if (hd[28 + f] < y0)
        y0 = hd[28 + f];
    if (hd[20 + f] > y1)
        y1 = hd[20 + f];
    if (hd[36 + f] > y1)
        y1 = hd[36 + f];
    if (y1 > PM_LINES)
        y1 = PM_LINES;
    hd[28 + f] = hd[12 + f], hd[36 + f] = hd[20 + f];
    hd[12 + f] = (unsigned short)top, hd[20 + f] = (unsigned short)bottom;
    volatile unsigned int *o = (volatile unsigned int *)(MB_SP + f * (PM_LINES * 4) + y0 * 4);
    for (int y = y0; y < y1; ++y, o += 2) {
        int a = 1, b = 0;
        if (y >= top && y < bottom) {
            a = ls[y], b = le[y];
            if (a >= PM_STRIDE || b <= 0)
                a = 1, b = 0;
            else {
                if (a < 0)
                    a = 0;
                if (b > PM_STRIDE - 1)
                    b = PM_STRIDE - 1;
            }
        }
        const unsigned int was = o[0], now = (unsigned int)(a << 16) | (unsigned int)(b & 0xFFFF);
        o[1] = was;
        if (was != now) {
            o[0] = now;
            MBS->chg[y >> 3] |= (unsigned char)(1 << (y & 7));
        }
    }
    return true;
}
static bool pm_menu_face(PmFaceJob *j, int top, int bottom) /* (pm_face, its edges scanned) true: not drawn */
{
    MenuBg *m = MNB;
    const int f = m->faceN++;
    if (!m->store || f >= 8)
        return false;
    volatile unsigned short *hd = MB_HD, *sp = MB_SP + f * (PM_LINES * 4);
    for (int y = 0; y < PM_LINES; ++y)
        if (y < top || y >= bottom)
            sp[y * 4] = 1, sp[y * 4 + 1] = 0;
    hd[4 + f] = (unsigned short)(0x100 | j->c);
    hd[12 + f] = (unsigned short)top, hd[20 + f] = (unsigned short)bottom, hd[28 + f] = 0, hd[36 + f] = PM_LINES; /* (before: not known) */
    j->sp     = sp;
    return false;
}
struct MbResolve {
    int nf;
    const unsigned char *qm;
};
/* A pixel's owner is the last face whose span holds it. It can have changed only where some face's span did: on those
   pixels (a face's span now, less its span before, and the other way round - two short runs at most) the owner is
   looked up and its wedge set, a run at a time. */
static void mb_resolve_part(const MbResolve *j, int part, int parts)
{
    volatile unsigned short *hd = MB_HD;
    const int nf = j->nf;
    unsigned char w[8];
    short lo[8], hi[8];
    for (int f = 0; f < nf; ++f) {
        w[f]  = (unsigned char)(hd[4 + f] & 3);
        lo[f] = (short)(hd[12 + f] < hd[28 + f] ? hd[12 + f] : hd[28 + f]);
        hi[f] = (short)(hd[20 + f] > hd[36 + f] ? hd[20 + f] : hd[36 + f]);
    }
    const unsigned char *chg = MBS->chg;
    for (int y = part; y < PM_LINES; y += parts) {
        if (!((chg[y >> 3] >> (y & 7)) & 1))
            continue; /* (no span moved on this line) */
        short s[8], e[8], so[8], eo[8];
        bool same = true;
        for (int f = 0; f < nf; ++f) {
            if (y < lo[f] || y >= hi[f]) { /* (none there, now or before) */
                s[f] = so[f] = 1, e[f] = eo[f] = 0;
                continue;
            }
            volatile unsigned int *o = (volatile unsigned int *)(MB_SP + f * (PM_LINES * 4) + y * 4);
            const unsigned int a = o[0], b = o[1];
            s[f] = (short)(a >> 16), e[f] = (short)a, so[f] = (short)(b >> 16), eo[f] = (short)b;
            if (a != b)
                same = false;
        }
        if (same)
            continue;
        const unsigned int row = (unsigned int)(PM_STRIDE * y);
        for (int g = 0; g < nf; ++g) {
            if (s[g] == so[g] && e[g] == eo[g])
                continue;
            short iv[8]; /* where face g's span changed: now less before, before less now */
            int n = 0;
            for (int t = 0; t < 2; ++t) {
                const int a0 = t ? so[g] : s[g], a1 = t ? eo[g] : e[g], b0 = t ? s[g] : so[g], b1 = t ? e[g] : eo[g];
                if (a0 > a1)
                    continue;
                if (b0 > b1 || b1 < a0 || b0 > a1) {
                    iv[n++] = (short)a0, iv[n++] = (short)a1;
                    continue;
                }
                if (a0 < b0)
                    iv[n++] = (short)a0, iv[n++] = (short)(b0 - 1);
                if (a1 > b1)
                    iv[n++] = (short)(b1 + 1), iv[n++] = (short)a1;
            }
            for (int k = 0; k < n; k += 2) {
                int x = iv[k];
                const int x1 = iv[k + 1];
                while (x <= x1) {
                    int own = -1, end = x1;
                    for (int f = nf - 1; f >= 0; --f)
                        if (s[f] <= x && x <= e[f]) {
                            own = f;
                            break;
                        }
                    if (own >= 0 && e[own] < end)
                        end = e[own];
                    for (int f = own + 1; f < nf; ++f) /* a later face begins inside the run */
                        if (s[f] > x && s[f] <= e[f] && s[f] - 1 < end)
                            end = s[f] - 1;
                    if (own >= 0)
                        pm_w_span(row + (unsigned int)x, end - x + 1, w[own], j->qm);
                    x = end + 1;
                }
            }
        }
    }
}
PM_SPLIT_FN(mb_resolve_part, MbResolve)
static void menu_bg_resolve() __attribute__((noinline));
static void menu_bg_resolve() /* (a fast frame, after its last face) */
{
    MenuBg *m = MNB;
    m->resolved = 1;
    MbResolve j;
    j.nf = m->faceN < 8 ? m->faceN : 8;
    j.qm = m->qm;
    PM_SPLIT(mb_resolve_part, &j);
}
static void menu_bg_restore(int x, int y, int w, int h) __attribute__((noinline));
static void menu_bg_restore(int x, int y, int w, int h) /* the picture again in that rectangle (the faces are drawn) */
{
    const MenuBg *m = MNB;
    int x1 = x + w - 1, y1 = y + h;
    if (x < 0)
        x = 0;
    if (y < 0)
        y = 0;
    if (x1 > SCREEN_XSIZE - 1)
        x1 = SCREEN_XSIZE - 1;
    if (y1 > PM_LINES)
        y1 = PM_LINES;
    const unsigned char *t         = m->map + 0x100;
    volatile unsigned short *hd = MB_HD;
    const int nf = m->faceN < 8 ? m->faceN : 8;
    unsigned char wf[8];
    for (int f = 0; f < nf; ++f) wf[f] = (unsigned char)(hd[4 + f] & 3);
    for (; y < y1; ++y) {
        int f = nf - 1;
        for (; f >= 0; --f) { /* (the last face over all of it: that one alone - a narrow place nearly always) */
            const unsigned int v = *(volatile unsigned int *)(MB_SP + f * (PM_LINES * 4) + y * 4);
            if ((short)(v >> 16) <= x && (short)v >= x1)
                break;
        }
        if (f >= 0) {
            const unsigned int off = (unsigned int)(PM_STRIDE * y + x);
            pm_t_span(off, x1 - x + 1, t + off, wf[f]);
            continue;
        }
        for (f = 0; f < nf; ++f) {
            const unsigned int v = *(volatile unsigned int *)(MB_SP + f * (PM_LINES * 4) + y * 4);
            int a = (short)(v >> 16), b = (short)v;
            if (a < x)
                a = x;
            if (b > x1)
                b = x1;
            if (a <= b) {
                const unsigned int off = (unsigned int)(PM_STRIDE * y + a);
                pm_t_span(off, b - a + 1, t + off, wf[f]);
            }
        }
    }
}
static void menu_bg_touch(int x, int y, int w, int h) /* a place of this frame where calls are drawn again */
{
    volatile unsigned short *t = MB_TC;
    const int n = t[0];
    if (n > MB_TMAX)
        return;
    for (int k = 0; k < n; ++k) { /* one that it meets grows to hold both (a call's old place and its new one) */
        const int tx = (short)t[1 + k * 4], ty = (short)t[2 + k * 4], tw = t[3 + k * 4], th = t[4 + k * 4];
        if (tx < x + w && x < tx + tw && ty < y + h && y < ty + th) {
            const int x0 = tx < x ? tx : x, y0 = ty < y ? ty : y;
            const int x1 = tx + tw > x + w ? tx + tw : x + w, y1 = ty + th > y + h ? ty + th : y + h;
            t[1 + k * 4] = (unsigned short)x0, t[2 + k * 4] = (unsigned short)y0, t[3 + k * 4] = (unsigned short)(x1 - x0), t[4 + k * 4] = (unsigned short)(y1 - y0);
            return;
        }
    }
    if (n >= MB_TMAX) {
        t[0] = MB_TMAX + 1;
        return;
    }
    t[1 + n * 4] = (unsigned short)x, t[2 + n * 4] = (unsigned short)y, t[3 + n * 4] = (unsigned short)w, t[4 + n * 4] = (unsigned short)h;
    t[0] = (unsigned short)(n + 1);
}
static void menu_bg_part(volatile unsigned short *e, int x0, int y0, int x1, int y1) /* a recorded call's part in a rectangle */
{
    const int x = (short)e[0], y = (short)e[1];
    if (x0 < x)
        x0 = x;
    if (y0 < y)
        y0 = y;
    if (x1 > x + (int)e[2])
        x1 = x + (int)e[2];
    if (y1 > y + (int)e[3])
        y1 = y + (int)e[3];
    if (x0 >= x1 || y0 >= y1)
        return;
    if (e[4] == 1)
        pm_rect(x0, y0, x1 - x0, y1 - y0, e[5], e[6], e[7], e[8]);
    else if ((e[7] & 0xFF) == FLIP_NONE)
        pm_sprite(x0, y0, x1 - x0, y1 - y0, (short)e[5] + (x0 - x), (short)e[6] + (y0 - y), FLIP_NONE, e[7] >> 8, e[8]);
    else
        MNB->bad = 1;
}
static void menu_bg_back(volatile unsigned short *o, int upto) /* an old place: the picture, then the calls drawn so far */
{
    const int x = (short)o[0], y = (short)o[1], w = o[2], h = o[3];
    menu_bg_restore(x, y, w, h);
    for (int k = 0; k < upto; ++k) menu_bg_part(MB_LS + k * MB_LW, x, y, x + w, y + h);
}
static int menu_bg_call(int kind, int x, int y, int w, int h, int p5, int p6, int p7, int p8) __attribute__((noinline));
static int menu_bg_call(int kind, int x, int y, int w, int h, int p5, int p6, int p7, int p8)
/* a sprite or a rectangle, before it is drawn. 1: it is in the buffer - not drawn; 2: only where it lies on a touched place */
{
    MenuBg *m = MNB;
    if (!m->on || !m->store || pmSkip)
        return 0;
    if (m->fast && !m->resolved)
        menu_bg_resolve();
    const int i = m->callN;
    if (i >= MB_CALLS) {
        m->unsafe = 1;
        return 0;
    }
    m->callN++;
    volatile unsigned short *e = MB_LS + i * MB_LW;
    if (m->fast) {
        if (i < (int)MB_HD[2]) {
            if (e[0] == (unsigned short)x && e[1] == (unsigned short)y && e[2] == (unsigned short)w && e[3] == (unsigned short)h
                && e[4] == (unsigned short)kind && e[5] == (unsigned short)p5 && e[6] == (unsigned short)p6 && e[7] == (unsigned short)p7
                && e[8] == (unsigned short)p8) {
                volatile unsigned short *t = MB_TC;
                const int n = t[0];
                if (n > MB_TMAX)
                    return 0;
                for (int k = 0; k < n; ++k) {
                    const int tx = (short)t[1 + k * 4], ty = (short)t[2 + k * 4];
                    if (tx < x + w && x < tx + (int)t[3 + k * 4] && ty < y + h && y < ty + (int)t[4 + k * 4])
                        return 2; /* on a changed place: that part again */
                }
                return 1;
            }
            /* a narrow sprite that only moved up or down (the menus' dividing line: two 8 x 240 sprites scrolling, a
               plain line but for one notch): the lines where what it shows did not change are left alone - only the
               rest is put back and drawn (2: on the touched places) */
            if (!kind && !e[4] && w <= 16 && e[0] == (unsigned short)x && e[2] == (unsigned short)w && e[3] == (unsigned short)h
                && e[5] == (unsigned short)p5 && e[6] == (unsigned short)p6 && e[7] == (unsigned short)p7 && e[8] == (unsigned short)p8
                && (p7 & 0xFF) == FLIP_NONE && x >= 0 && x + w <= SCREEN_XSIZE) {
                const int oy = (short)e[1];
                const GFXSurface *sf   = &gfxSurface[p7 >> 8];
                const unsigned char *g = &PM_GFX[p5 + sf->width * p6 + sf->dataPosition];
                int lo = oy < y ? oy : y, hi = (oy > y ? oy : y) + h, a0 = -1, last = -100;
                const bool mask = h <= 255;
                if (mask && (m->rowAt != g || m->rowH != h)) { /* (once a sprite: which rows differ from the one above) */
                    for (int k = 0; k < 32; ++k) m->rowChg[k] = 0;
                    for (int r = 1; r < h; ++r) {
                        const unsigned char *r0 = g + r * sf->width, *r1 = r0 - sf->width;
                        for (int k = 0; k < w; ++k)
                            if (r0[k] != r1[k]) {
                                m->rowChg[r >> 3] |= (unsigned char)(1 << (r & 7));
                                break;
                            }
                    }
                    m->rowAt = g, m->rowH = (unsigned char)h;
                }
                if (lo < 0)
                    lo = 0;
                if (hi > PM_LINES)
                    hi = PM_LINES;
                for (int yy = lo; yy <= hi; ++yy) {
                    bool need = false;
                    if (yy < hi) {
                        const bool inN = yy >= y && yy < y + h, inO = yy >= oy && yy < oy + h;
                        need = inN != inO;
                        if (inN && inO) {
                            if (mask) { /* the rows it shows there now and before: a differing row between them */
                                int ra = yy - y, rb = yy - oy;
                                if (ra > rb) {
                                    const int t = ra;
                                    ra = rb, rb = t;
                                }
                                for (int r = ra + 1; r <= rb && !need; ++r) need = (m->rowChg[r >> 3] >> (r & 7)) & 1;
                            }
                            else {
                                const unsigned char *r0 = g + (yy - y) * sf->width, *r1 = g + (yy - oy) * sf->width;
                                for (int k = 0; k < w && !need; ++k) need = r0[k] != r1[k];
                            }
                        }
                    }
                    if (need) {
                        if (a0 < 0)
                            a0 = yy;
                        last = yy;
                    }
                    if (a0 >= 0 && (yy == hi || yy - last > 12)) { /* a run of lines ends (gaps of 12 lines kept in it) */
                        const int hh = last + 1 - a0;
                        menu_bg_restore(x, a0, w, hh);
                        for (int k = 0; k < i; ++k) menu_bg_part(MB_LS + k * MB_LW, x, a0, x + w, a0 + hh);
                        menu_bg_touch(x, a0, w, hh);
                        a0 = -1;
                    }
                }
                e[1] = (unsigned short)y;
                return MB_TC[0] <= MB_TMAX ? 2 : 0;
            }
            menu_bg_back(e, i);
            menu_bg_touch((short)e[0], (short)e[1], e[2], e[3]);
        }
        menu_bg_touch(x, y, w, h);
    }
    e[0] = (unsigned short)x, e[1] = (unsigned short)y, e[2] = (unsigned short)w, e[3] = (unsigned short)h, e[4] = (unsigned short)kind;
    e[5] = (unsigned short)p5, e[6] = (unsigned short)p6, e[7] = (unsigned short)p7, e[8] = (unsigned short)p8;
    return 0;
}
static bool menu_bg_check() __attribute__((noinline));
static bool menu_bg_check() /* (pm_present, a drawn frame, before the swap) true: this picture is not to be shown */
{
    MenuBg *m = MNB;
    if (!m->store)
        return false;
    volatile unsigned short *hd = MB_HD;
    if (!m->on) {
        hd[0] = 0;
        return false;
    }
    if (m->fast && !m->resolved)
        menu_bg_resolve();
    if (m->fast) {
        for (int i = m->callN; i < (int)hd[2] && i < MB_CALLS && !m->bad; ++i) /* calls that are gone */
            menu_bg_back(MB_LS + i * MB_LW, m->callN);
        if (m->faceN != hd[1])
            m->bad = 1;
    }
    m->faces = m->faceN;
    if (m->bad || m->unsafe) {
        hd[0]   = 0;
        m->cool = 8;
        return m->bad != 0;
    }
    hd[0] = m->gen, hd[1] = m->faceN, hd[2] = m->callN;
    return false;
}
#endif
#if defined(SCD_SDFX)
/* ---------------------------------------------------------------- R16: kept pictures (above: KeepPic) */
static void kp_copy_part(const KpCopy *j, int part, int parts) /* solid pixels, 1:1 */
{
    const unsigned char *s0 = j->s + part * j->rowBytes;
    unsigned int off0       = j->off + (unsigned int)(part * PM_STRIDE);
    const int step = parts * j->rowBytes;
    for (int r = part; r < j->h; r += parts, s0 += step, off0 += (unsigned int)(parts * PM_STRIDE)) {
        const unsigned char *s = s0;
        unsigned int off       = off0;
        int n                  = j->w;
        if (off & 1) {
            PM_O8(off, *s);
            ++off, ++s, --n;
        }
        volatile unsigned short *d = &PM_FB16[off >> 1];
        if (!((unsigned long)s & 1)) {
            if (((unsigned long)s & 2) && n >= 2)
                *d++ = *(const unsigned short *)s, s += 2, n -= 2;
            if (!((unsigned long)d & 2))
                for (; n >= 4; n -= 4, s += 4, d += 2) *(volatile unsigned int *)d = *(const unsigned int *)s;
            else
                for (; n >= 4; n -= 4, s += 4, d += 2) {
                    const unsigned int v = *(const unsigned int *)s;
                    d[0] = (unsigned short)(v >> 16), d[1] = (unsigned short)v;
                }
            if (n >= 2)
                *d++ = *(const unsigned short *)s, s += 2, n -= 2;
        }
        else {
            unsigned int c = *s++;
            if (((unsigned long)s & 2) && n >= 2) {
                const unsigned int v = *(const unsigned short *)s;
                *d++ = (unsigned short)(c << 8 | v >> 8), c = v & 0xFF, s += 2, n -= 2;
            }
            if (!((unsigned long)d & 2))
                for (; n >= 4; n -= 4, s += 4, d += 2) {
                    const unsigned int v              = *(const unsigned int *)s;
                    *(volatile unsigned int *)d = c << 24 | v >> 8;
                    c                                 = v;
                }
            else
                for (; n >= 4; n -= 4, s += 4, d += 2) {
                    const unsigned int v = *(const unsigned int *)s;
                    d[0] = (unsigned short)(c << 8 | v >> 24), d[1] = (unsigned short)(v >> 8);
                    c = v;
                }
            c &= 0xFF;
            if (n >= 2) {
                const unsigned int v = *(const unsigned short *)s;
                *d++ = (unsigned short)(c << 8 | v >> 8), c = v & 0xFF, s += 2, n -= 2;
            }
            --s;
        }
        if (n)
            PM_O8((unsigned int)((unsigned long)d - (unsigned long)PM_FB16), *s);
    }
}
static inline unsigned int kp_row(unsigned int off, const unsigned char *s, int n) /* 0: nothing in it. pm_sprite_row, left to right, four pixels at a time */
{
    unsigned int any = 0;
    if (off & 1) {
        if (*s)
            PM_O8(off, *s), any = 1;
        ++s, ++off, --n;
    }
    volatile unsigned short *d = &PM_OV16[off >> 1];
    if (!((unsigned long)s & 1)) {
        if (((unsigned long)s & 2) && n >= 2) {
            const unsigned int w = *(const unsigned short *)s;
            if (w)
                *d = (unsigned short)w, any = 1;
            ++d, s += 2, n -= 2;
        }
        for (; n >= 4; n -= 4, s += 4, d += 2) {
            const unsigned int v = *(const unsigned int *)s;
            if (v)
                any = 1, d[0] = (unsigned short)(v >> 16), d[1] = (unsigned short)v;
        }
    }
    else if (n >= 8) {
        unsigned int c = *s++;
        if ((unsigned long)s & 2) {
            const unsigned int w = *(const unsigned short *)s;
            const unsigned int o = c << 8 | w >> 8;
            any |= o;
            *d++ = (unsigned short)o, c = w & 0xFF, s += 2, n -= 2;
        }
        for (; n >= 4; n -= 4, s += 4, d += 2) {
            const unsigned int v = *(const unsigned int *)s, o = c << 24 | v >> 8;
            c                    = v;
            if (o)
                any = 1, d[0] = (unsigned short)(o >> 16), d[1] = (unsigned short)o;
        }
        --s;
    }
    for (; n >= 2; n -= 2, s += 2) {
        const unsigned int o = (unsigned int)(s[0] << 8 | s[1]);
        any |= o;
        *d++ = (unsigned short)o;
    }
    if (n && *s)
        PM_O8((unsigned int)((unsigned long)d - (unsigned long)PM_OV16), *s), any = 1;
    return any;
}
static int kp_sheet_rows(int sheetID) /* the sheet's first rows that have no see-through pixel */
{
    KeepPic *k = KPS;
    if (k->opqSheet != sheetID) {
        const GFXSurface *sf   = &gfxSurface[sheetID];
        const unsigned int *p = (const unsigned int *)(const void *)&PM_GFX[sf->dataPosition];
        int y                  = 0;
        if (!((unsigned long)p & 3) && !(sf->width & 3))
            for (; y < sf->height; ++y) {
                int x = sf->width >> 2;
                for (; x; --x) {
                    const unsigned int v = *p++;
                    if ((v - 0x01010101u) & ~v & 0x80808080u)
                        break;
                }
                if (x)
                    break;
            }
        k->opqSheet = (short)sheetID, k->opqRows = (short)y;
    }
    return k->opqRows;
}
static bool kp_solid(int sheetID, int sx, int sy, int w, int h) /* a sprite with no see-through pixel (kept: KP_OPQ) */
{
    KeepPic *k            = KPS;
    if ((unsigned int)sx > 0x7FF || (unsigned int)sy > 0x7FF || (unsigned int)w > 0x3FF || (unsigned int)h > 0x1FF || sheetID > 62)
        return false;
    const unsigned int k0 = (unsigned int)sx << 21 | (unsigned int)sy << 10 | (unsigned int)w;
    const unsigned int k1 = (unsigned int)h << 7 | (unsigned int)(sheetID + 1) << 1;
    const GFXSurface *sf = &gfxSurface[sheetID];
    bool ok              = sx >= 0 && sy >= 0 && sx + w <= sf->width && sy + h <= sf->height;
    if (ok && k->opqSheet == sheetID && sy + h <= k->opqRows)
        return true;
    for (int i = 0; i < KP_OPQ; ++i)
        if (k->opqA[i] == k0 && (k->opqB[i] & 0xFFFE) == k1)
            return k->opqB[i] & 1;
    for (int y = 0; y < h && ok; ++y) {
        const unsigned char *p = &PM_GFX[sx + sf->width * (sy + y) + sf->dataPosition];
        int x                  = w;
        for (; x && ((unsigned long)p & 3) && *p; --x) ++p;
        if (!((unsigned long)p & 3))
            for (; x >= 4; x -= 4, p += 4) {
                const unsigned int v = *(const unsigned int *)(const void *)p;
                if ((v - 0x01010101u) & ~v & 0x80808080u)
                    break;
            }
        for (; x && *p; --x) ++p;
        ok = !x;
    }
    const int i   = k->opqNext;
    k->opqNext    = (unsigned char)(i + 1 < KP_OPQ ? i + 1 : 0);
    k->opqA[i] = k0, k->opqB[i] = (unsigned short)(k1 | (ok ? 1u : 0u));
    return ok;
}
/* a recorded call, the part of it in x0, y0 - x1, y1 */
/* R17: A BIG PART DRAWN BY BOTH: the second SH2 takes its rows from the top, the first - whenever it has nothing else to
   do (kp_help) - from the bottom, until they meet. A row both took is drawn twice, the same. The state is read and written
   past the cache. (The owner, 29 Dec, R16 on the console: Time Attack at 20 pictures a second, not the emulator's 30: the
   second SH2 alone was too slow, the first stood waiting for it.) */
#define PIC_FILE ((const unsigned char *)0x02380000u)
/* ---- the D.A. Garden's planet, turned and scaled (tools/sdfx_globe.py: blocks of 4 x 4 pixels, three sizes). A texel's
   place in its planet: u's bits 0-1 at 0-1, v's 0-1 at 2-3, then the rest of u, the rest of v. U and V keep their bits in
   those places, 16 bits of fraction under them and the other's places empty; a step has ones there, and the carry runs
   through (add, and). */
struct GlSet {
    const unsigned char *tex;
    unsigned int mu, mv, du, dv;
    int cx, cy, sn, cs, fx, fy, ro, ri, lv, b;
};
static unsigned int gl_u(const GlSet *g, int f)
{
    const unsigned int i = (unsigned int)f >> 16;
    return ((i & 3) << 16 | (i >> 2 & 63) << 20 | ((unsigned int)f & 0xFFFF)) & g->mu;
}
static unsigned int gl_v(const GlSet *g, int f)
{
    const unsigned int i = (unsigned int)f >> 16;
    return ((i & 3) << 18 | (i >> 2 & 63) << (20 + g->b) | ((unsigned int)f & 0xFFFF)) & g->mv;
}
static int gl_root(int v) /* the whole square root */
{
    unsigned int x = (unsigned int)v, q = 0, b = 1u << 22;
    if (v <= 0)
        return 0;
    while (b > x) b >>= 2;
    for (; b; b >>= 2) {
        if (x >= q + b)
            x -= q + b, q = (q >> 1) + b;
        else
            q >>= 1;
    }
    return (int)q;
}
static void gl_setup(GlSet *g, unsigned int c0, unsigned int c1, unsigned int c2)
{
    const unsigned short *h = (const unsigned short *)PIC_FILE;
    const int scale = (int)(c2 & 0xFFFF), an = (int)(0x200 - (c2 >> 16 & 0x1FF)) & 0x1FF, r = (int)(c1 >> 17);
    const int ts = 0x40000 / scale; /* (pm_sprite_rotozoom's steps) */
    g->sn = ts * sin512LookupTable[an] >> 9;
    g->cs = ts * cos512LookupTable[an] >> 9;
    g->cx = (short)(c0 >> 16) + r, g->cy = (short)c0 + r;
    g->fx = 126 << 9;
    g->fy = (126 << 9) + (g->cs < 0 || g->sn < 0 ? g->sn + g->cs : 0);
    g->ro = (h[2] * scale >> 11) + 1;
    g->ri = (h[3] * scale >> 11) - 2;
    g->lv = ts <= 700 ? 0 : ts <= 1400 ? 1 : 2;
    g->b  = 6 - g->lv;
    const unsigned int m = 63u >> g->lv;
    g->mu  = (3u | m << 4) << 16 | 0xFFFF;
    g->mv  = (12u | m << (4 + g->b)) << 16 | 0xFFFF;
    g->tex = PIC_FILE + ((const unsigned int *)(const void *)PIC_FILE)[2 + g->lv] + (c2 >> 28) * (0x10000u >> 2 * g->lv);
    g->du  = gl_u(g, g->cs << 7 >> g->lv) | ~g->mu;
    g->dv  = gl_v(g, g->sn << 7 >> g->lv) | ~g->mv;
}
#define GL_TEX() (t = (U | V) >> 16, U = (U + du) & mu, V = (V + dv) & mv, tex[t])
static void gl_rows(const GlSet *g, int y0, int y1, int cx0, int cx1)
{
    const unsigned int mu = g->mu, mv = g->mv, du = g->du, dv = g->dv;
    const unsigned char *tex = g->tex;
    for (int y = y0; y < y1; ++y) {
        const int dy = y - g->cy, d2 = dy * dy;
        if (d2 > g->ro * g->ro)
            continue;
        const int ho = gl_root(g->ro * g->ro - d2);
        int xa = g->cx - ho, xb = g->cx + ho + 1;
        if (xa < cx0)
            xa = cx0;
        if (xb > cx1)
            xb = cx1;
        if (xa >= xb)
            continue;
        int sa = xb, sb = xb; /* the solid middle, on words */
        if (g->ri > 0 && d2 < g->ri * g->ri) {
            const int hi = gl_root(g->ri * g->ri - d2) - 1;
            sa = (g->cx - hi + 1) & ~1, sb = (g->cx + hi) & ~1;
            if (sa < xa)
                sa = (xa + 1) & ~1;
            if (sb > xb)
                sb = xb & ~1;
            if (sa >= sb)
                sa = sb = xb;
        }
        const int px = xa - g->cx;
        unsigned int U = gl_u(g, (g->fx + g->cs * px - g->sn * dy) << 7 >> g->lv), V = gl_v(g, (g->fy + g->cs * dy + g->sn * px) << 7 >> g->lv), t;
        unsigned int off = (unsigned int)(y * PM_STRIDE + xa);
        for (int part = 0; part < 2; ++part) { /* the edge: see-through pixels in it */
            int n = part ? xb - sb : sa - xa;
            if (n > 0 && (off & 1)) {
                const unsigned int a = GL_TEX();
                if (a)
                    PM_O8(off, a);
                ++off, --n;
            }
            volatile unsigned short *d = &PM_OV16[off >> 1];
            off += (unsigned int)(n > 0 ? n : 0);
            for (; n >= 2; n -= 2) {
                unsigned int a = GL_TEX();
                a              = a << 8 | GL_TEX();
                if (a)
                    *d = (unsigned short)a;
                ++d;
            }
            if (n > 0) {
                const unsigned int a = GL_TEX();
                if (a)
                    *d = (unsigned short)(a << 8);
            }
            if (part || sa >= sb)
                break;
            volatile unsigned short *w = &PM_FB16[sa >> 1];
            w += (unsigned int)(y * PM_STRIDE) >> 1;
            for (int k = (sb - sa) >> 1; k; --k) {
                unsigned int a = GL_TEX();
                a              = a << 8 | GL_TEX();
                *w++           = (unsigned short)a;
            }
            off = (unsigned int)(y * PM_STRIDE + sb);
        }
    }
}
/* ---- the Help's text (tools/sdfx_help.py: the font made small on the PC, with grey edges): a line of it, a call */
static void hf_line(int x, int y, unsigned int c2, int x0, int y0, int x1, int y1)
{
    const TextMenu *m = &gameMenu[c2 >> 6 & 1];
    const int row = (int)(c2 & 63), big = (int)(c2 >> 7 & 1), n = m->entrySize[row];
    const unsigned int count = ((const unsigned short *)PIC_FILE)[2];
    const unsigned char *tab = PIC_FILE + 16 + (big ? count * 12 : 0);
    int X = 0;
    for (int i = 0; i < n; ++i) {
        const unsigned int c = m->textData[m->entryStart[row] + i];
        if (c >= count)
            continue;
        const unsigned char *e = tab + c * 12, *g = PIC_FILE + *(const unsigned int *)(const void *)e;
        const int gx = x + (X >> 9) + (signed char)e[4], gy = y + (signed char)e[5], w = e[6], h = e[7];
        X += *(const unsigned short *)(const void *)(e + 8);
        if (gx >= x1 || gx + w <= x0)
            continue;
        for (int r = 0; r < h; ++r)
            if (gy + r >= y0 && gy + r < y1) {
                const unsigned char *q = g + r * w;
                unsigned int off       = (unsigned int)((gy + r) * PM_STRIDE + gx);
                for (int k = 0; k < w; ++k, ++off)
                    if (q[k] && gx + k >= x0 && gx + k < x1)
                        PM_O8(off, q[k]);
            }
    }
}
/* ---- a small sprite turned and scaled (the Garden's plane, birds, stars): the list's call says where, and which place of
   the list it is (c2: a sum of all it is << 16 | that place); the next place holds the rest - itself far off the screen, no
   look at places meets it: y the pivot + 128 (x, y), height the scale, c2 the sheet's place, the turn, flipped or not,
   c3 the sheet, the size */
static void rz_draw(unsigned int c0, unsigned int c1, unsigned int c2, int x0, int y0, int x1, int y1) __attribute__((noinline));
static void rz_draw(unsigned int c0, unsigned int c1, unsigned int c2, int x0, int y0, int x1, int y1)
{
    const volatile unsigned int *q = KP_LIST(KPS->list) + ((c2 & 0xFFFF) + 1) * 4;
    const unsigned int a = q[0], f = q[2], t = q[3];
    const int r = (int)(c1 >> 17), cx = (short)(c0 >> 16) + r, cy = (short)c0 + r, scale = (int)(q[1] & 0xFFFF);
    const int an = (int)(0x200 - (f >> 1 & 0x1FF)) & 0x1FF, ts = 0x40000 / scale, flip = (int)(f & 1);
    const int w = (int)(t >> 16 & 0xFF) << 9, h = (int)(t & 0xFF) << 9, pivotX = (int)(a >> 8 & 0xFF) - 128, pivotY = (int)(a & 0xFF) - 128;
    const int sn = ts * sin512LookupTable[an] >> 9, cs = ts * cos512LookupTable[an] >> 9;
    const GFXSurface *sf     = &gfxSurface[t >> 24];
    const int rowBytes       = sf->width;
    const unsigned char *gfx = &PM_GFX[(f >> 21) + (unsigned int)rowBytes * (f >> 10 & 0x7FF) + sf->dataPosition];
    int fy = (pivotY << 9) + cs * (y0 - cy) + sn * (x0 - cx) + (cs < 0 || sn < 0 ? sn + cs : 0), fx, dx, rx;
    if (flip)
        fx = (pivotX << 9) - (cs * (x0 - cx) - sn * (y0 - cy)) - (ts >> 1), dx = -cs, rx = sn;
    else
        fx = (pivotX << 9) + cs * (x0 - cx) - sn * (y0 - cy), dx = cs, rx = -sn;
    for (int y = y0; y < y1; ++y, fx += rx, fy += cs) {
        int u = fx, v = fy;
        unsigned int off = (unsigned int)(y * PM_STRIDE + x0);
        for (int n = x1 - x0; n; --n, u += dx, v += sn, ++off)
            if ((unsigned int)u < (unsigned int)w && (unsigned int)v < (unsigned int)h) {
                const unsigned int c = gfx[(u >> 9) + (v >> 9) * rowBytes];
                if (c)
                    PM_O8(off, c);
            }
    }
}
static void ks_rows(const KpShare *j, const GlSet *g, int y0, int y1)
{
    if (j->kind == 3)
        gl_rows(g, y0, y1, j->x0, j->x1);
    else if (j->kind == 6) {
        PmSpriteJob c = j->sp;
        c.g += y0 * c.rowStep, c.off += (unsigned int)(y0 * PM_STRIDE), c.y += y0, c.height = y1 - y0;
        pm_sprite_part(&c, 0, 1);
    }
    else {
        KpCopy c = j->cp;
        c.s += y0 * c.rowBytes, c.off += (unsigned int)(y0 * PM_STRIDE), c.h = y1 - y0;
        kp_copy_part(&c, 0, 1);
    }
}
#define KS_ROWS 6
static void ks_run(KpShare *j, int y0, int y1) __attribute__((noinline)); /* the second SH2's: rows y0 - y1 of j */
static void ks_run(KpShare *j, int y0, int y1)
{
    volatile KpShare *u = KSU;
    GlSet g;
    if (j->kind == 3)
        gl_setup(&g, j->c0, j->c1, j->c2);
    u->kind = j->kind, u->x0 = j->x0, u->x1 = j->x1, u->c0 = j->c0, u->c1 = j->c1, u->c2 = j->c2;
    if (j->kind == 6)
        *(PmSpriteJob *)((unsigned long)&KSH->sp | 0x20000000) = j->sp;
    else if (j->kind != 3)
        u->cp.s = j->cp.s, u->cp.rowBytes = j->cp.rowBytes, u->cp.w = j->cp.w, u->cp.h = j->cp.h, u->cp.off = j->cp.off;
    u->lo = y0, u->hi = y1;
    u->on = 1;
    for (int y = y0;;) {
        const int e = u->hi;
        if (y >= e)
            break;
        const int n = y + KS_ROWS < e ? y + KS_ROWS : e;
        u->lo       = n;
        ks_rows(j, &g, y, n);
        y = n;
    }
    u->on = 0;
    while (u->act) {
    }
}
static bool kp_help() __attribute__((noinline));
static bool kp_help() /* the first SH2, idle: a few rows of what the second is drawing, from the bottom */
{
    volatile KpShare *u = KSU;
    if (!u->on) {
        unsigned int k = 32;
        __asm__ __volatile__("0:\n\tdt %0\n\tbf 0b" : "+r"(k) : : "t");
        return false;
    }
    u->act = 1; /* (then on again: the second takes it away before it looks at act) */
    if (u->on) {
        KpShare j;
        GlSet g;
        j.kind = u->kind, j.x0 = u->x0, j.x1 = u->x1, j.c0 = u->c0, j.c1 = u->c1, j.c2 = u->c2;
        j.cp.s = u->cp.s, j.cp.rowBytes = u->cp.rowBytes, j.cp.w = u->cp.w, j.cp.h = u->cp.h, j.cp.off = u->cp.off;
        j.sp = *(const PmSpriteJob *)((unsigned long)&KSH->sp | 0x20000000);
        if (j.kind == 3)
            gl_setup(&g, j.c0, j.c1, j.c2);
        const unsigned int v0 = VBLANK_COUNT;
        for (;;) {
            const int e = u->hi, n = e - KS_ROWS;
            if (n < u->lo + KS_ROWS)
                break; /* (what is left: the second's) */
            u->hi = n;
            ks_rows(&j, &g, n, e);
            if (VBLANK_COUNT != v0)
                break; /* (the caller waits for a vertical blank) */
        }
    }
    u->act = 0;
    return true;
}
static void kp_part(unsigned int c0, unsigned int c1, unsigned int c2, unsigned int c3, int x0, int y0, int x1, int y1)
{
    const int x = (short)(c0 >> 16), y = (short)c0, w = (short)(c1 >> 16), h = (short)c1;
    if (x0 < 0)
        x0 = 0;
    if (y0 < 0)
        y0 = 0;
    if (x1 > PM_STRIDE)
        x1 = PM_STRIDE;
    if (y1 > PM_LINES)
        y1 = PM_LINES;
    if (x0 < x)
        x0 = x;
    if (y0 < y)
        y0 = y;
    if (x1 > x + w)
        x1 = x + w;
    if (y1 > y + h)
        y1 = y + h;
    if (x0 >= x1 || y0 >= y1)
        return;
    const int kind = (int)(c3 >> 12) & 7, sheet = (int)(c3 >> 24), alpha = (int)(c3 & 0xFF);
    /* (the second SH2's: nothing here may read what the first changes from frame to frame - pmSkip, pmPend, the palette) */
    const int w1 = x1 - x0, h1 = y1 - y0, a16 = pm_alpha16(alpha);
    unsigned int off = (unsigned int)(PM_STRIDE * y0 + x0);
    if (kind == 1) {
        for (int r = 0; r < h1; ++r, off += PM_STRIDE)
            if (alpha == 0xFF)
                pm_fill_span(off, w1, (unsigned char)c2);
            else
                pm_dither_span(off, x0, y0 + r, w1, (unsigned char)c2, a16);
        return;
    }
    if (kind == 4) {
        hf_line(x + 2, y + 2, c2, x0, y0, x1, y1);
        return;
    }
    if (kind == 5) {
        rz_draw(c0, c1, c2, x0, y0, x1, y1);
        return;
    }
    const bool share = KPS->busy && w1 * h1 >= 1500;
    if (kind == 3) {
        KpShare j;
        j.kind = 3, j.c0 = c0, j.c1 = c1, j.c2 = c2, j.x0 = x0, j.x1 = x1;
        if (share)
            ks_run(&j, y0, y1);
        else {
            GlSet g;
            gl_setup(&g, c0, c1, c2);
            gl_rows(&g, y0, y1, x0, x1);
        }
        return;
    }
    int sx = (short)(c2 >> 16), sy = (short)c2;
    const int dir = (int)(c3 >> 16) & 3;
    sx += dir & 1 ? x + w - x1 : x0 - x;
    sy += dir & 2 ? y + h - y1 : y0 - y;
    const int rowBytes = gfxSurface[sheet].width;
    const unsigned char *g = &PM_GFX[sx + rowBytes * sy + gfxSurface[sheet].dataPosition];
    if (kind == 2 || ((c3 & 0x8000) && !dir)) { /* (no see-through pixel: no test) */
        KpShare j;
        j.cp.rowBytes = rowBytes, j.cp.s = g, j.cp.w = w1, j.cp.h = h1, j.cp.off = off;
        if (share) {
            j.kind = 2, j.x0 = j.x1 = 0, j.c0 = j.c1 = j.c2 = 0;
            ks_run(&j, 0, h1);
        }
        else
            kp_copy_part(&j.cp, 0, 1);
        return;
    }
    if (alpha == 0xFF && !(dir & 1)) {
        const int step = dir ? -rowBytes : rowBytes;
        if (dir)
            g += rowBytes * (h1 - 1);
        KeepPic *k            = KPS;
        const unsigned int ka = (unsigned int)(unsigned long)g, kb = (unsigned int)w1 << 16 | (unsigned int)h1 << 2 | (unsigned int)dir;
        for (int i = 0; i < 4; ++i)
            if (k->ek[i][0] == ka && k->ek[i][1] == kb)
                return;
        unsigned int any = 0;
        for (int r = 0; r < h1; ++r, off += PM_STRIDE, g += step) any |= kp_row(off, g, w1);
        if (!any && w1 * h1 >= 256)
            k->ek[k->en & 3][0] = ka, k->ek[k->en & 3][1] = kb, k->en++;
        return;
    }
    if (!a16)
        return;
    KpShare js;
    PmSpriteJob &j = js.sp;
    j.g       = g + (dir & 1 ? w1 - 1 : 0) + (dir & 2 ? rowBytes * (h1 - 1) : 0);
    j.rowStep = dir & 2 ? -rowBytes : rowBytes;
    j.dx      = dir & 1 ? -1 : 1;
    j.off     = off;
    j.width = w1, j.height = h1, j.x = x0, j.y = y0;
    j.a16     = alpha >= 0xFF ? -1 : a16;
    if (share && !(dir & 2)) {
        js.kind = 6, js.x0 = js.x1 = 0, js.c0 = js.c1 = js.c2 = 0;
        ks_run(&js, 0, h1);
        return;
    }
    pm_sprite_part(&j, 0, 1);
}
static void kp_touch(int x0, int y0, int x1, int y1)
{
    KeepPic *k = KPS;
    if (x0 < 0)
        x0 = 0;
    if (y0 < 0)
        y0 = 0;
    if (x0 >= x1 || y0 >= y1 || x0 >= PM_STRIDE || y0 >= PM_LINES)
        return;
    for (int i = 0; i < k->tn; ++i) /* (inside one that is there) */
        if (k->t[i][0] <= x0 && k->t[i][1] <= y0 && k->t[i][2] >= x1 && k->t[i][3] >= y1)
            return;
    if (k->tn >= KP_TMAX) {
        k->all = 1; /* too many: every later call whole */
        return;
    }
    short *t = k->t[k->tn++];
    t[0] = (short)x0, t[1] = (short)y0, t[2] = (short)x1, t[3] = (short)y1;
}
/* k->f: n places; what of them no solid call of the old list from number i on lies over (nor the rectangle c0, c1): how many */
static int kp_seen(int n, int i, unsigned int c0, unsigned int c1) __attribute__((noinline));
static int kp_seen(int n, int i, unsigned int c0, unsigned int c1)
{
    KeepPic *k                      = KPS;
    short(*f)[4]                    = k->f;
    const volatile unsigned int *ol = KP_LIST(k->list ^ 1 ^ k->own);
    unsigned int a = c0, b = c1; /* (first the rectangle, if there is one: b not 0) */
    for (--i; i < k->oldn && n;) {
        if (b) {
            const int ax = (short)(a >> 16), ay = (short)a, bx = ax + (short)(b >> 16), by = ay + (short)b;
            for (int m = 0; m < n; ++m) {
                const int x0 = f[m][0], y0 = f[m][1], x1 = f[m][2], y1 = f[m][3];
                if (ax >= x1 || bx <= x0 || ay >= y1 || by <= y0)
                    continue;
                if (n + 3 > KP_TMAX)
                    return n;
                f[m][0] = f[n - 1][0], f[m][1] = f[n - 1][1], f[m][2] = f[n - 1][2], f[m][3] = f[n - 1][3];
                --n, --m;
#define KP_F(A, B, C, D) (f[n][0] = (short)(A), f[n][1] = (short)(B), f[n][2] = (short)(C), f[n][3] = (short)(D), ++n)
                const int my = ay > y0 ? ay : y0, me = by < y1 ? by : y1;
                /* (the new pieces are behind m: clear of this one, looked at again to no effect) */
                if (ay > y0)
                    KP_F(x0, y0, x1, ay);
                if (by < y1)
                    KP_F(x0, by, x1, y1);
                if (ax > x0)
                    KP_F(x0, my, ax, me);
                if (bx < x1)
                    KP_F(bx, my, x1, me);
#undef KP_F
            }
        }
        b = 0;
        for (++i; i < k->oldn; ++i) { /* the next solid call */
            const unsigned int bits = k->sol[i >> 5] << (i & 31);
            if (!bits)
                i |= 31;
            else if ((int)bits < 0) {
                a = ol[i * 4], b = ol[i * 4 + 1];
                break;
            }
        }
    }
    return n;
}
static int kp_first(unsigned int c0, unsigned int c1) /* a call's rectangle, on the screen, into k->f */
{
    short *f    = KPS->f[0];
    const int x = (short)(c0 >> 16), y = (short)c0, xe = x + (short)(c1 >> 16), ye = y + (short)c1;
    f[0] = (short)(x < 0 ? 0 : x), f[1] = (short)(y < 0 ? 0 : y), f[2] = (short)(xe > PM_STRIDE ? PM_STRIDE : xe),
    f[3] = (short)(ye > PM_LINES ? PM_LINES : ye);
    return f[0] < f[2] && f[1] < f[3];
}
static void kp_under(int upto, int x0, int y0, int x1, int y1) /* the frame's first calls again, in that place */
{
    const volatile unsigned int *q = KP_LIST(KPS->list);
    for (int l = 0; l < upto; ++l, q += 4) {
        const unsigned int a = q[0];
        if ((short)(a >> 16) >= x1 || (short)a >= y1)
            continue;
        const unsigned int b = q[1];
        if ((short)(a >> 16) + (short)(b >> 16) <= x0 || (short)a + (short)b <= y0)
            continue;
        kp_part(a, b, q[2], q[3], x0, y0, x1, y1);
    }
}
/* the old list's call i is gone, a solid call at c0, c1 comes for it (c1 0: none): the frame's calls so far again where it
   was seen - where a solid call lay over it nothing is changed by its going (if that one goes too, its turn comes) */
static void kp_back(int i, int upto, unsigned int c0, unsigned int c1)
{
    KeepPic *k                      = KPS;
    const volatile unsigned int *ol = KP_LIST(k->list ^ 1) + i * 4;
    const int n                     = kp_seen(kp_first(ol[0], ol[1]), i + 1, c0, c1);
    int area                        = 0;
    for (int m = 0; m < n; ++m) {
        const int x0 = k->f[m][0], y0 = k->f[m][1], x1 = k->f[m][2], y1 = k->f[m][3];
        kp_under(upto, x0, y0, x1, y1);
        kp_touch(x0, y0, x1, y1);
        area += (x1 - x0) * (y1 - y0);
    }
    if (area >= 1000) /* (small things that move, the Garden's birds: no reason for the whole picture) */
        k->back++;
}
/* R17: the planet turned: from its old picture to its new one, call idx of the frame (the old list's call i was its last).
   Under it only what it uncovers is put back: in bands of 8 lines, from the outside of both discs to the new one's
   solid middle. k->f: the places it is drawn in; how many (0: it is hidden), -1: too many */
static int kp_globe(int idx, int i, unsigned int c0, unsigned int c1, unsigned int c2) __attribute__((noinline));
static int kp_globe(int idx, int i, unsigned int c0, unsigned int c1, unsigned int c2)
{
    KeepPic *k                      = KPS;
    const volatile unsigned int *ol = KP_LIST(k->list ^ 1) + i * 4;
    GlSet a, b;
    gl_setup(&a, ol[0], ol[1], ol[2]);
    gl_setup(&b, c0, c1, c2);
    int x0 = (a.cx - a.ro < b.cx - b.ro ? a.cx - a.ro : b.cx - b.ro) - 1, y0 = (a.cy - a.ro < b.cy - b.ro ? a.cy - a.ro : b.cy - b.ro) - 1;
    int x1 = (a.cx + a.ro > b.cx + b.ro ? a.cx + a.ro : b.cx + b.ro) + 2, y1 = (a.cy + a.ro > b.cy + b.ro ? a.cy + a.ro : b.cy + b.ro) + 2;
    if (x0 < -2000 || y0 < -2000 || x1 > 2000 || y1 > 2000)
        return -1;
    if (!kp_first((unsigned int)x0 << 16 | (unsigned short)y0, (unsigned int)(x1 - x0) << 16 | (unsigned short)(y1 - y0)))
        return 0;
    const int n = kp_seen(1, i + 1, 0, 0);
    if (n > 4)
        return -1;
    short p[4][4];
    for (int m = 0; m < n; ++m)
        for (int l = 0; l < 4; ++l) p[m][l] = k->f[m][l];
    for (int m = 0; m < n; ++m)
        for (int y = p[m][1]; y < p[m][3]; y += 8) {
            const int e = y + 8 < p[m][3] ? y + 8 : p[m][3];
            int l0 = 10000, l1 = -10000;
            for (int q = 0; q < 2; ++q) { /* the widest of the band, either disc */
                const GlSet *g = q ? &b : &a;
                const int d    = g->cy < y ? y - g->cy : g->cy >= e ? g->cy - e + 1 : 0;
                if (d <= g->ro) {
                    const int w = gl_root(g->ro * g->ro - d * d) + 1;
                    if (g->cx - w < l0)
                        l0 = g->cx - w;
                    if (g->cx + w + 1 > l1)
                        l1 = g->cx + w + 1;
                }
            }
            if (l0 >= l1)
                continue;
            if (l0 < p[m][0])
                l0 = p[m][0];
            if (l1 > p[m][2])
                l1 = p[m][2];
            int s0 = l1, s1 = l1; /* the new one's middle, at its narrowest */
            const int da = y - b.cy < 0 ? b.cy - y : y - b.cy, db = e - 1 - b.cy < 0 ? b.cy - e + 1 : e - 1 - b.cy, d = da > db ? da : db;
            if (d < b.ri) {
                const int w = gl_root(b.ri * b.ri - d * d) - 3;
                if (w > 0)
                    s0 = b.cx - w, s1 = b.cx + w;
            }
            if (s0 > l1)
                s0 = l1;
            if (s1 < l0)
                s1 = l0;
            if (s0 >= s1)
                s0 = s1 = l1;
            if (l0 < s0)
                kp_under(idx, l0, y, s0, e);
            if (s1 < l1)
                kp_under(idx, s1, y, l1, e);
        }
    for (int m = 0; m < n; ++m) {
        for (int l = 0; l < 4; ++l) k->f[m][l] = p[m][l];
        kp_touch(p[m][0], p[m][1], p[m][2], p[m][3]);
    }
    return n;
}
/* the frame's call idx. -1: draw it whole; else the number of its parts in f to draw (0: it is there) */
static int kp_call(int idx, unsigned int c0, unsigned int c1, unsigned int c2, unsigned int c3) __attribute__((noinline));
static int kp_call(int idx, unsigned int c0, unsigned int c1, unsigned int c2, unsigned int c3)
{
    KeepPic *k = KPS;
    if (!k->fast)
        return -1;
    const volatile unsigned int *ol = KP_LIST(k->list ^ 1);
    const int x = (short)(c0 >> 16), y = (short)c0, xe = x + (short)(c1 >> 16), ye = y + (short)c1;
    int j = k->j, d;
#define KP_EQ(i) (ol[(i) * 4] == c0 && ol[(i) * 4 + 2] == c2 && ol[(i) * 4 + 1] == c1 && ol[(i) * 4 + 3] == c3)
    bool same = false;
    for (d = 0; d <= 8 && j + d < k->oldn; ++d)
        if (KP_EQ(j + d)) {
            same = true;
            break;
        }
    if (same) {
        for (int i = 0; i < d; ++i) kp_back(j + i, idx, 0, 0); /* calls that are gone */
        k->j   = (unsigned short)(j + d + 1);
        k->ins = 0;
    }
    else
        for (d = 1; d <= k->ins && d <= j; ++d)
            if (KP_EQ(j - d)) { /* calls came in before it: it was taken for the first of them (its place is touched) */
                same   = true;
                k->j   = (unsigned short)(j - d + 1);
                k->ins = (unsigned char)(d - 1);
                break;
            }
#undef KP_EQ
    k->fn = 0;
    if (same) {
        if (k->all)
            return -1;
        for (int i = 0; i < k->tn; ++i) {
            const short *t = k->t[i];
            if (t[0] < xe && x < t[2] && t[1] < ye && y < t[3]) {
                short *f = k->f[k->fn++];
                f[0] = t[0], f[1] = t[1], f[2] = t[2], f[3] = t[3];
            }
        }
        return k->fn;
    }
    if ((c3 >> 12 & 7) == 3 && j < k->oldn && (ol[j * 4 + 3] >> 12 & 7) == 3) { /* R17 */
        const int n = kp_globe(idx, j, c0, c1, c2);
        if (n >= 0) {
            k->j = (unsigned short)(j + 1), k->ins = 0;
            return n;
        }
    }
    if (j < k->oldn) {
        const volatile unsigned int *e = ol + j * 4;
        k->j                           = (unsigned short)(j + 1);
        if (k->ins < 8)
            k->ins++;
        if (!((c3 & 0x8000) && e[0] == c0 && e[1] == c1))
            kp_back(j, idx, c0, c3 & 0x8000 ? c1 : 0);
    }
    /* what of it no solid call after it (in the old list) will lie over */
    short(*f)[4] = k->f;
    const int n  = kp_seen(kp_first(c0, c1), k->j, 0, 0);
    k->fn = (unsigned char)n;
    for (int i = 0; i < n; ++i) kp_touch(f[i][0], f[i][1], f[i][2], f[i][3]);
    return n;
}
static void kp_one(int idx)
{
    KeepPic *k                     = KPS;
    const volatile unsigned int *q = KP_LIST(k->list) + idx * 4;
    const unsigned int c0 = q[0], c1 = q[1], c2 = q[2], c3 = q[3];
    const int n = kp_call(idx, c0, c1, c2, c3);
    if (n < 0) {
        const int x = (short)(c0 >> 16), y = (short)c0;
        kp_part(c0, c1, c2, c3, x, y, x + (short)(c1 >> 16), y + (short)c1);
        return;
    }
    for (int i = 0; i < n; ++i) kp_part(c0, c1, c2, c3, k->f[i][0], k->f[i][1], k->f[i][2], k->f[i][3]);
}
static void kp_gone(int n) /* the frame's calls are through: the old ones left over */
{
    KeepPic *k = KPS;
    if (k->fast) {
        for (int i = k->j; i < k->oldn; ++i) kp_back(i, n, 0, 0);
    }
}
/* the second SH2: the whole picture (a buffer without a list, or one where nearly everything moved: a menu slides in) -
   once the list is complete, each call only where no solid one after it covers it */
static void kp_whole() __attribute__((noinline));
static void kp_whole()
{
    KeepPic *k = KPS;
    while (!KPU->closed) {
        unsigned int d = 24;
        __asm__ __volatile__("0:\n\tdt %0\n\tbf 0b" : "+r"(d) : : "t");
    }
    k->oldn = KPU->n;
    for (int i = 0; i < 4; ++i) k->sol[i] = KPU->solN[i];
    k->own                         = 1;
    const volatile unsigned int *q = KP_LIST(k->list);
    for (int i = 0; i < k->oldn; ++i, q += 4) {
        const unsigned int c0 = q[0], c1 = q[1], c2 = q[2], c3 = q[3];
        const int n = kp_seen(kp_first(c0, c1), i + 1, 0, 0);
        for (int m = 0; m < n; ++m) kp_part(c0, c1, c2, c3, k->f[m][0], k->f[m][1], k->f[m][2], k->f[m][3]);
    }
}
static void kp_slave(unsigned int) /* the second SH2: the frame's calls, as they come */
{
    int i = 0;
    if (!KPS->fast) {
        kp_whole();
        return;
    }
    for (;;) {
        const bool last = KPU->closed != 0; /* (before n) */
        const int n     = KPU->n;
        if (i < n) {
            kp_one(i++);
            if (KPS->back > 8) {
                kp_whole();
                return;
            }
            continue;
        }
        if (last)
            break;
        unsigned int d = 24;
        __asm__ __volatile__("0:\n\tdt %0\n\tbf 0b" : "+r"(d) : : "t"); /* (the bus stays free) */
    }
    kp_gone(i);
}
static bool kp_join(unsigned int vbls) /* the second SH2 through with the picture; false: it is not (vbls 0: a look) */
{
    KeepPic *k = KPS;
    if (!k->busy)
        return true;
    k->closed = 1;
    if (vbls ? !slave_wait(vbls) : SLAVE_BOX[4] != slaveSeq) {
        if (!vbls)
            return false;
        slaveState = -1; /* (it is gone: the picture again, whole, here) */
        k->bad     = 1;
    }
    k->busy = 0;
    return true;
}
static bool kp_draw(unsigned int c0, unsigned int c1, unsigned int c2, unsigned int c3) /* true: done, or on its way */
{
    KeepPic *k = KPS;
    if (!k->use)
        return false;
    if (pmPend || k->n >= KP_MAX) {
        kp_unsafe();
        return false;
    }
    volatile unsigned int *q = KP_LIST(k->list) + k->n * 4;
    q[0] = c0, q[1] = c1, q[2] = c2, q[3] = c3;
    if (c3 & 0x8000) /* (KP_HD 4-11: this list's solid calls) */
        k->solN[k->n >> 5] |= 0x80000000u >> (k->n & 31);
    if (!k->n && slave_ready()) {
        k->n = 1;
        k->busy = 1;
        slave_post(kp_slave, 0);
        return true;
    }
    k->n++;
    if (!k->busy)
        kp_one(k->n - 1);
    return true;
}
/* a sprite of a scene the 32X draws: true - nothing more to do */
static bool kp_sprite(int x, int y, int w, int h, int sx, int sy, int dir, int sheet, int alpha) __attribute__((noinline));
static bool kp_sprite(int x, int y, int w, int h, int sx, int sy, int dir, int sheet, int alpha)
{
    if (MNB->map)
        return false;
    if (pmSkip || y >= PM_LINES || x >= PM_STRIDE || x + w <= 0 || y + h <= 0) {
        PM_FLUSH(); /* (as pm_sprite) */
        return true;
    }
    if (!KPS->use)
        return false;
    if (alpha > 0xFF)
        alpha = 0xFF;
    if (alpha <= 0)
        return true;
    if (sheet > 255 || dir > 3) {
        kp_unsafe();
        return false;
    }
    unsigned int c3 = (unsigned int)sheet << 24 | (unsigned int)dir << 16 | (unsigned int)alpha;
    if (alpha == 0xFF && w * h >= 512 && w < 1024 && kp_solid(sheet, sx, sy, w, h))
        c3 |= 0x8000;
    return kp_draw((unsigned int)x << 16 | (unsigned short)y, (unsigned int)w << 16 | (unsigned short)h, (unsigned int)sx << 16 | (unsigned short)sy, c3);
}
static int kp_colour(int R, int G, int B) /* pm_nearest, kept from picture to picture */
{
    KeepPic *k = KPS;
    if (!k->pchk) {
        const unsigned int *pal = (const unsigned int *)(const void *)activePalette;
        unsigned int sum        = 1;
        for (int i = 0; i < 128; ++i) sum = (sum << 1 | sum >> 31) + pal[i];
        k->pchk = 1;
        if (sum != k->pal) {
            k->pal = sum;
            for (int i = 0; i < 8; ++i) k->rk[i] = 0;
        }
    }
    const unsigned int key = (unsigned int)(R & 0xFF) << 24 | (unsigned int)(G & 0xFF) << 16 | (unsigned int)(B & 0xFF) << 8;
    for (int i = 0; i < 8; ++i)
        if ((k->rk[i] & 0xFFFFFF00u) == key && (k->rk[i] & 0xFF))
            return (int)(k->rk[i] & 0xFF);
    const int c        = pm_nearest(R, G, B);
    k->rk[k->rn++ & 7] = key | (unsigned int)c;
    return c;
}
/* R17: a script's plain sprite (Script.cpp SCD_DS), the short way: on the EverDrive's cart a call through DrawSprite,
   scd_pm_sprite, the menus' looks and kp_sprite is 2,000 cycles, most of them its code read again, and the Time Attack
   menu makes 170 of them a picture */
bool scd_pm_quick(int x, int y, int w, int h, int sx, int sy, int sheet) __attribute__((noinline, used)); /* (called from the scenes' files only) */
bool scd_pm_quick(int x, int y, int w, int h, int sx, int sy, int sheet)
{
    KeepPic *k  = KPS;
    const int n = k->n;
    if (!k->use || !k->busy || pmPend || n >= KP_MAX || KSH->plain < 4 || w >= 320 || (y == 220 && h == 8) || sheet > 62)
        return false;
    if (y >= PM_LINES || x >= PM_STRIDE || x + w <= 0 || y + h <= 0)
        return true;
    if (!(n & 15))
        pad_service();
    unsigned int c3 = (unsigned int)sheet << 24 | 0xFF;
    if (w * h >= 512 && kp_solid(sheet, sx, sy, w, h)) {
        c3 |= 0x8000;
        k->solN[n >> 5] |= 0x80000000u >> (n & 31);
    }
    volatile unsigned int *q = KP_LIST(k->list) + n * 4;
    q[0] = (unsigned int)x << 16 | (unsigned short)y, q[1] = (unsigned int)w << 16 | (unsigned short)h, q[2] = (unsigned int)sx << 16 | (unsigned short)sy;
    q[3] = c3;
    k->n = (unsigned short)(n + 1);
    return true;
}
static bool kp_rect(int x, int y, int w, int h, int R, int G, int B, int A) __attribute__((noinline));
static bool kp_rect(int x, int y, int w, int h, int R, int G, int B, int A)
{
    if (MNB->map || pmSkip || !KPS->use)
        return false;
    if (A > 0xFF)
        A = 0xFF;
    if (A <= 0 || w <= 0 || h <= 0 || (A < 0xFF && x <= 0 && y <= 0 && x + w >= SCREEN_XSIZE && y + h >= PM_LINES)) /* (a fade) */
        return false;
    if (y >= PM_LINES || x >= PM_STRIDE || x + w <= 0 || y + h <= 0)
        return false;
    return kp_draw((unsigned int)x << 16 | (unsigned short)y, (unsigned int)w << 16 | (unsigned short)h,
                   (unsigned int)kp_colour(R, G, B),
                   0x1000u | (A == 0xFF ? 0x8000u : 0u) | (unsigned int)A);
}
static bool kp_texface(const Vertex *v, int sheetID) /* (pm_tex_face, a drawn frame) an upright 1:1 rectangle of solid texels */
{
    if (floorHW || MNB->map)
        return false;
    const int x = v[0].x, y = v[0].y, w = v[1].x - x + 1, h = v[2].y - y, u = v[0].u, t = v[0].v;
    if (w < 8 || h < 2 || v[1].y != y || v[2].x != x || v[3].x != v[1].x || v[3].y != v[2].y || v[1].u != u + w - 1 || v[1].v != t || v[2].u != u
        || v[2].v != t + h || v[3].u != v[1].u || v[3].v != v[2].v || u < 0 || t < 0 || sheetID > 255 || u + w > gfxSurface[sheetID].width
        || t + h > kp_sheet_rows(sheetID)) {
        kp_unsafe();
        return false;
    }
    const unsigned int c0 = (unsigned int)x << 16 | (unsigned short)y, c1 = (unsigned int)w << 16 | (unsigned short)h,
                       c2 = (unsigned int)u << 16 | (unsigned short)t, c3 = (unsigned int)sheetID << 24 | 0x2000u | 0x8000u | 0xFF;
    if (!kp_draw(c0, c1, c2, c3))
        kp_part(c0, c1, c2, c3, x, y, x + w, y + h);
    return true;
}
static int kp_check() __attribute__((noinline));
static int kp_check() /* (pm_present, a drawn frame, before the swap) 0: shown now, 1: not at all, 2: when the second SH2 is through */
{
    KeepPic *k = KPS;
    if (!k->store || MNB->map)
        return 0;
    volatile unsigned short *hd = KP_HD;
    if (!k->use) {
        hd[0] = 0;
        if (k->unsafe && !k->cool)
            k->cool = 20;
        return k->bad;
    }
    hd[1] = k->n, hd[2] = k->list;
    for (int i = 0; i < 4; ++i) hd[4 + 2 * i] = (unsigned short)(k->solN[i] >> 16), hd[5 + 2 * i] = (unsigned short)k->solN[i];
    hd[0] = k->gen;
    if (!k->busy)
        kp_gone(k->n);
    else if (!kp_join(0)) {
        k->held = 1;
        return 2;
    }
    return 0;
}
static bool kp_held() __attribute__((noinline));
static bool kp_held() /* (pm_present) the picture that waits: to be shown now */
{
    KeepPic *k = KPS;
    if (!kp_join(0)) {
        if ((int)(VBLANK_COUNT - (pmVbl0 + pmLogic)) >= 0)
            return false;
        const unsigned int v0 = VBLANK_COUNT;
        while (!kp_join(0) && VBLANK_COUNT - v0 < 30) kp_help(); /* (the game is on time: nothing else to do) */
        kp_join(1);
    }
    k->held = 0;
    if (k->bad) {
        KP_HD[0] = 0;
        return false;
    }
    return true;
}
static void pic_file_roll() __attribute__((noinline));
static void pic_file_roll() /* a frame's end: the file the scene asked for (KpShare: want) */
{
    KpShare *h = KSH;
    if (!h->want || h->have || KPS->held || MNB->map)
        return;
    kp_join(30);
    comm_idle();
    SC_COMM2  = (unsigned short)(11 | h->want << 8);
    SC_COMM12 = 0xFFFF;
    sd_cmd_long(80);
    mdgInCart = 0; /* (the acts' file's place in the cart) */
    *(volatile unsigned char *)0xFFFFFE92 = 0x11; /* purge the cache: the cart's contents changed */
    h->have = SC_COMM12 == 1 && *(const unsigned int *)(const void *)PIC_FILE == (h->want == 1 ? 0x474C3031u : 0x48463031u) ? h->want : 0xFF;
    KPS->cool = 0;
}
static bool gl_call(int x, int y, int pivotX, int pivotY, int sprX, int sprY, int width, int height, int rotation, int scale, int sheet)
    __attribute__((noinline));
static bool gl_call(int x, int y, int pivotX, int pivotY, int sprX, int sprY, int width, int height, int rotation, int scale, int sheet)
{
    if (width != 252 || height != 252 || pivotX != 126 || pivotY != 126 || MNB->map || gfxSurface[sheet].width != 512 || gfxSurface[sheet].height != 512 ||
        (sprX | sprY) & 0xFF || scale < 8 || scale > 0x3000 || KSH->have == 0xFF)
        return false;
    if (KSH->have != 1) {
        KSH->want = 1;
        return false;
    }
    const int r = (((const unsigned short *)PIC_FILE)[2] * scale >> 11) + 2;
    if (x + r <= 0 || y + r <= 0 || x - r >= PM_STRIDE || y - r >= PM_LINES)
        return true;
    const unsigned int c0 = (unsigned int)(x - r) << 16 | (unsigned short)(y - r), c1 = (unsigned int)(2 * r) << 16 | (unsigned int)(2 * r),
                       c2 = (unsigned int)(sprX >> 8 | sprY >> 7) << 28 | (unsigned int)(rotation & 0x1FF) << 16 | (unsigned int)scale,
                       c3 = 0x3000u | 0xFF;
    if (!kp_draw(c0, c1, c2, c3)) {
        PM_FLUSH();
        kp_part(c0, c1, c2, c3, 0, 0, PM_STRIDE, PM_LINES);
    }
    return true;
}
static bool rz_call(int flip, int x, int y, int pivotX, int pivotY, int sprX, int sprY, int width, int height, int rotation, int scale, int sheet)
    __attribute__((noinline));
static bool rz_call(int flip, int x, int y, int pivotX, int pivotY, int sprX, int sprY, int width, int height, int rotation, int scale, int sheet)
{
    KeepPic *k = KPS;
    if (!k->use || pmPend || k->n + 2 > KP_MAX || MNB->map || scale < 16 || scale > 0x1000 || width > 255 || height > 255 || width < 1 || height < 1 ||
        pivotX < -128 || pivotX > 127 || pivotY < -128 || pivotY > 127 || (unsigned int)sprX > 0x7FF || (unsigned int)sprY > 0x7FF || sheet > 62)
        return false;
    const int ex = pivotX > width - pivotX ? pivotX : width - pivotX, ey = pivotY > height - pivotY ? pivotY : height - pivotY;
    const int r = (gl_root(ex * ex + ey * ey) + 1) * scale / 512 + 3;
    if (r > 160)
        return false;
    if (x + r <= 0 || y + r <= 0 || x - r >= PM_STRIDE || y - r >= PM_LINES)
        return true;
    const unsigned int a = 0xC0000000u | (unsigned int)(pivotX + 128) << 8 | (unsigned int)(pivotY + 128), b = (unsigned int)scale,
                       c = (unsigned int)sprX << 21 | (unsigned int)sprY << 10 | (unsigned int)(rotation & 0x1FF) << 1 | (unsigned int)flip,
                       d = (unsigned int)sheet << 24 | (unsigned int)width << 16 | (unsigned int)height;
    unsigned int sum = a + (b << 7) + c + (d << 3) + (c >> 13);
    volatile unsigned int *q = KP_LIST(k->list) + (k->n + 1) * 4;
    q[0] = a, q[1] = b, q[2] = c, q[3] = d; /* (there before the call that reads it) */
    if (!kp_draw((unsigned int)(x - r) << 16 | (unsigned short)(y - r), (unsigned int)(2 * r) << 16 | (unsigned int)(2 * r),
                 ((sum ^ sum >> 16) & 0xFFFF) << 16 | k->n, 0x5000u | 0xFF))
        return false;
    return kp_draw(a, b, c, d) || true;
}
bool scd_pm_text(int menu, int XPos, int YPos, int scale, int spacing, int rowStart, int rowCount) /* DrawBitmapText: true - done */
{
    if (floorHW || (scale != 114 && scale != 192) || KSH->have == 0xFF || MNB->map)
        return false;
    pmDrew = true;
    pad_service();
    if (pmSkip) {
        pmPend = false;
        return true;
    }
    if (KSH->have != 2) {
        KSH->want = 2;
        return false;
    }
    const TextMenu *m = &gameMenu[menu];
    int Y             = YPos << 9;
    const unsigned int count = ((const unsigned short *)PIC_FILE)[2];
    const unsigned char *tab = PIC_FILE + 16 + (scale == 192 ? count * 12 : 0);
    for (; rowCount > 0; --rowCount, ++rowStart, Y += spacing * scale) {
        const int n = m->entrySize[rowStart], y = Y >> 9;
        if (!n || y >= PM_LINES + 8 || y < -30 || rowStart > 63)
            continue;
        unsigned int w = 0, sum = (unsigned int)n;
        for (int i = 0; i < n; ++i) {
            const unsigned int c = m->textData[m->entryStart[rowStart] + i];
            sum                  = (sum << 5 | sum >> 27) + c;
            if (c < count)
                w += *(const unsigned short *)(const void *)(tab + c * 12 + 8);
        }
        const unsigned int c0 = (unsigned int)(XPos - 2) << 16 | (unsigned short)(y - 2), c1 = ((w >> 9) + 8) << 16 | (scale == 192 ? 26u : 17u),
                           c2 = ((sum ^ sum >> 16) & 0xFFFF) << 16 | (unsigned int)rowStart | (unsigned int)menu << 6 | (scale == 192 ? 0x80u : 0u),
                           c3 = 0x4000u | 0xFF;
        if (!kp_draw(c0, c1, c2, c3)) {
            PM_FLUSH();
            kp_part(c0, c1, c2, c3, 0, 0, PM_STRIDE, PM_LINES);
        }
    }
    return true;
}
static void kp_roll() __attribute__((noinline));
static void kp_roll() /* a frame's end: the next one's way */
{
    KeepPic *k = KPS;
    k->use     = 0;
    if (MNB->map || pmSkip)
        return;
    k->unsafe = k->bad = 0;
    if (!k->gen) {
        k->gen      = (unsigned short)(0x8000 | (VBLANK_COUNT & 0x7FFF));
        k->store    = PM_FB_POOL + pm_pool_used() <= KP_AT;
        k->opqSheet = -1;
    }
    if (!k->store)
        return;
    if (k->cool) {
        k->cool--;
        return;
    }
    volatile unsigned short *hd = KP_HD;
    k->use    = 1;
    k->fast   = hd[0] == k->gen && hd[1] <= KP_MAX;
    k->oldn   = hd[1];
    k->list   = (unsigned char)((k->fast ? hd[2] ^ 1 : 0) & 1);
    for (int i = 0; i < 4; ++i) k->sol[i] = (unsigned int)hd[4 + 2 * i] << 16 | hd[5 + 2 * i], k->solN[i] = 0;
    k->n = k->j = 0;
    k->pchk = 0;
    k->own = k->back = 0;
    k->closed = k->held = k->ins = k->all = k->tn = k->fn = 0;
}
#endif
void scd_pm_sprite(int XPos, int YPos, int width, int height, int sprX, int sprY, int direction, int sheetID, int alpha)
{
    pmDrew = true;
    pad_service(); /* REV R4D */
#if defined(SCD_SDFX)
    if (!floorHW) {
        if (YPos == 220 && height == 8 && KSH->have == 1)
            YPos = 211; /* R17: the Garden's track name, in the black bar: below the 224th line half of it was cut off */
        if (menu_bg_sprite(width, height, sprX, sprY, sheetID, alpha))
            return;
        if (kp_sprite(XPos, YPos, width, height, sprX, sprY, direction, sheetID, alpha)) /* R16 */
            return;
        const int mc = menu_bg_call(0, XPos, YPos, width, height, sprX, sprY, sheetID << 8 | direction, alpha);
        if (mc == 1)
            return;
        if (mc == 2 && direction == FLIP_NONE) { /* its parts on this frame's touched places */
            volatile unsigned short *t = MB_TC;
            const int n = t[0];
            for (int k = 0; k < n; ++k) {
                int x0 = (short)t[1 + k * 4], y0 = (short)t[2 + k * 4], x1 = x0 + (int)t[3 + k * 4], y1 = y0 + (int)t[4 + k * 4];
                if (x0 < XPos)
                    x0 = XPos;
                if (y0 < YPos)
                    y0 = YPos;
                if (x1 > XPos + width)
                    x1 = XPos + width;
                if (y1 > YPos + height)
                    y1 = YPos + height;
                if (x0 < x1 && y0 < y1)
                    pm_sprite(x0, y0, x1 - x0, y1 - y0, sprX + (x0 - XPos), sprY + (y0 - YPos), FLIP_NONE, sheetID, alpha);
            }
            return;
        }
        if (mc == 2)
            menu_bg_touch(XPos, YPos, width, height); /* (flipped: all of it - what lies on it again too) */
    }
#endif
    if (floorHW && flrTitle) { /* REV R5F: the title's planet (its sprites), mountains and water (plane B) - the Genesis's */
        if (sprX == 257 && sprY == 146 && width == 120 && height == 104) {
            ttlPY = (short)YPos;
            return;
        }
        if ((sprX == 256 && sprY == 4 && width == 176 && height == 68) || (sprX == 256 && sprY == 77 && width == 124 && height == 68))
            return;
        if (sprX == 0 && sprY >= 447 && sprY < 511 && width == 512 && height == 4) { /* a water strip at x, x - 512 */
            int k = (YPos - 168) >> 2;
            if (k >= 0 && k < 14 && YPos == 168 + 4 * k)
                ttlStrip[k] = (short)(XPos & 511);
            return;
        }
#if defined(SCD_SDFX)
        if (TTG->file && !pmSkip) { /* R12 */
            TtlGen *t = TTG;
            const bool on = t->show == ttl_steps();
            if (sprX == 381 && sprY == 73 && width == 130 && height == 152 && YPos == 40 && (XPos == 30 || XPos == 160)) {
                t->seen |= XPos == 30 ? 1 : 2;
                if (on)
                    return;
            }
            else if (sprX == 1 && sprY == 1 && width == 104 && height == 120 && XPos == 113 && YPos == 24) {
                t->seen |= 4;
                if (on)
                    return;
            }
            else if (sprX == 1 && sprY == 122 && width == 220 && height == 80 && XPos == 50 && YPos == 135) {
                if (on && pmDirtyOn) {
                    if (t->ban < 2) { /* into this buffer, to stay: not listed for clearing */
                        t->ban++;
                        pmDirtyOn = 0;
                        pm_sprite(XPos, YPos, width, height, sprX, sprY, direction, sheetID, alpha);
                        pmDirtyOn = 1;
                    }
                    return;
                }
                t->ban = 0;
            }
            else if (on && XPos < 270 && XPos + width > 50 && YPos < 215 && YPos + height > 135 &&
                     !(sprX == 106 && sprY == 103)) /* something else over the banner: its clearing takes banner with it */
                t->ban = 0;
        }
#endif
    }
    pm_sprite(XPos, YPos, width, height, sprX, sprY, direction, sheetID, alpha);
}
void scd_pm_sprite_scaled(int direction, int XPos, int YPos, int pivotX, int pivotY, int scaleX, int scaleY, int width, int height, int sprX,
                          int sprY, int sheetID)
{
    pmDrew = true;
    pad_service(); /* REV R4D */
#if defined(SCD_SDFX)
    if (!floorHW) {
        MNB->unsafe = 1; /* R14: (the menus' picture: a whole frame) */
        if (!pmSkip)
            kp_unsafe();
    }
#endif
    pm_sprite_scaled(direction, XPos, YPos, pivotX, pivotY, scaleX, scaleY, width, height, sprX, sprY, sheetID);
}
void scd_pm_sprite_rotozoom(int direction, int XPos, int YPos, int pivotX, int pivotY, int sprX, int sprY, int width, int height, int rotation,
                            int scale, bool zoom, int sheetID)
{
    pmDrew = true;
    pad_service(); /* REV R4D */
#if defined(SCD_SDFX)
    if (!floorHW) {
        MNB->unsafe = 1; /* R14: (the menus' picture: a whole frame) */
        if (!pmSkip) {
            if (zoom && direction == FLIP_NONE && gl_call(XPos, YPos, pivotX, pivotY, sprX, sprY, width, height, rotation, scale, sheetID))
                return; /* R17: Little Planet */
            if (zoom && direction <= FLIP_X && rz_call(direction, XPos, YPos, pivotX, pivotY, sprX, sprY, width, height, rotation, scale, sheetID))
                return; /* R17: its visitors */
            kp_unsafe();
        }
    }
#endif
    pm_sprite_rotozoom(direction, XPos, YPos, pivotX, pivotY, sprX, sprY, width, height, rotation, scale, zoom, sheetID);
}
void scd_pm_rect(int XPos, int YPos, int width, int height, int R, int G, int B, int A)
{
    pmDrew = true;
    pad_service(); /* REV R4D */
    if (floorHW && flrTitle && XPos <= 0 && YPos <= 0 && XPos + width >= SCREEN_XSIZE && YPos + height == 100 && A >= 0xFF) {
        /* REV R5E: the title's sky - the Genesis backdrop shows it (behind the chip's clouds and the planet); the 32X
           picture colour 0 (see-through) where the rectangle was, and down to the clouds' last line (112: the engine's
           clouds covered lines 100-111 below the clouds object's rectangle, 320 x 100) */
        ttlSky = (unsigned int)(R & 0xFF) << 16 | (unsigned int)(G & 0xFF) << 8 | (unsigned int)(B & 0xFF);
        /* (REV R5F: the picture was cleared when it began - pm_present, fb_picture_clear; the engine's full-screen
           rectangles of the same colour, its fades, are drawn as they are) */
        return;
    }
#if defined(SCD_SDFX)
    if (!floorHW) {
        if (kp_rect(XPos, YPos, width, height, R, G, B, A)) /* R16 */
            return;
        const int mc = menu_bg_call(1, XPos, YPos, width, height, R, G, B, A);
        if (mc == 1)
            return;
        if (mc == 2) { /* its parts on this frame's touched places */
            volatile unsigned short *t = MB_TC;
            const int n = t[0];
            for (int k = 0; k < n; ++k) {
                int x0 = (short)t[1 + k * 4], y0 = (short)t[2 + k * 4], x1 = x0 + (int)t[3 + k * 4], y1 = y0 + (int)t[4 + k * 4];
                if (x0 < XPos)
                    x0 = XPos;
                if (y0 < YPos)
                    y0 = YPos;
                if (x1 > XPos + width)
                    x1 = XPos + width;
                if (y1 > YPos + height)
                    y1 = YPos + height;
                if (x0 < x1 && y0 < y1)
                    pm_rect(x0, y0, x1 - x0, y1 - y0, R, G, B, A);
            }
            return;
        }
    }
#endif
    pm_rect(XPos, YPos, width, height, R, G, B, A);
}
void scd_pm_face(void *v, unsigned int colour)
{
    pmDrew = true;
    pad_service(); /* REV R4D */
    pm_face(v, colour);
}
void scd_pm_tex_face(void *v, int sheetID)
{
    pmDrew = true;
    pad_service(); /* REV R4D */
#if defined(SCD_SDFX)
    if (!floorHW)
        MNB->unsafe = 1; /* R14: (the menus' picture: a whole frame) */
#endif
    pm_tex_face(v, sheetID);
}
void scd_pm_draw3dscene(int sheetID)
{
    pmDrew = true;
    pad_service(); /* REV R4D */
#if defined(SCD_SDFX)
    if (ssxTitle) { /* SDFX: the title's clouds - the core's (over the sky's rectangle, which is in the picture now) */
        PM_FLUSH();
        if (pmSkip)
            return;
        if (ttl_clouds((unsigned int)(-matWorld.values[3][2])))
            return;
    }
#endif
#if !defined(SCD_SDFX) /* (R11, SDFX: no chip - without the core's clouds the SH2 draws them, below) */
    if (floorHW && flrTitle) { /* REV R5E: the title's clouds - the chip's (matFinal as the engine leaves it) */
        for (int y = 0; y < 4; ++y)
            for (int x = 0; x < 4; ++x) matFinal.values[y][x] = matWorld.values[y][x];
        MatrixMultiply(&matFinal, &matView);
        ttlV32 = (-matWorld.values[3][2]) & 2047; /* (REV R5F: sent with the picture - pm_present, title_hw_frame) */
        return;
    }
#endif
    if (floorHW && skyStage == 1) { /* REV R5G: special stage 1's swirl - plane B, sheared a line at a time (its quads' left
                                       edges: vertex 0 at line 0, vertex 2 at line 128), its picture from the u, v */
        PM_FLUSH();
        if (pmSkip)
            return;
        const int x0 = vertexBuffer[0].x, x2 = vertexBuffer[2].x;
        int n = 0;
        for (int y = 0; y < 120; ++y) {
            const unsigned short v = (unsigned short)((x0 + (x2 - x0) * y / 128) & 0x3FF);
            if (n && SKY_RUNS_B[2 * n - 1] == v)
                SKY_RUNS_B[2 * n - 2]++;
            else
                SKY_RUNS_B[2 * n] = 1, SKY_RUNS_B[2 * n + 1] = v, ++n;
        }
        SKY_RUNS_B[2 * n] = (unsigned short)(SCREEN_YSIZE - 120), SKY_RUNS_B[2 * n + 1] = 0, ++n;
        skyRB = (short)n, skyVB = 0;
        { /* lines 120 to the floor's first row: the 32X draws them (its picture's row y: the texture's row v0 + y from x
             x_left(y) on, 128 wide, side by side) */
            const int rows = PM_HLINE_LINES, u0 = vertexBuffer[0].u, v0 = vertexBuffer[0].v;
            const unsigned char *sheet = &PM_GFX[gfxSurface[sheetID].dataPosition];
            const int rb = pm_opaque(1 << gfxSurface[sheetID].widthShifted);
            const int ye = rows < 128 ? rows : 128;
            if (!pmBehindOn)
                PM_DIRTY(0, SKY_ROW, PM_STRIDE, ye);
            for (int y = SKY_ROW; y < ye; ++y) {
                const int xl = x0 + (x2 - x0) * y / 128;
                const unsigned char *t = sheet + (v0 + y) * rb + u0;
                int c = (-xl) & 127, x = 0, zero = 0;
                if (pmBehindOn) /* REV R5H: behind colours (as the layers below line 120) - its colours added as met */
                    for (int i = 0; i < 128; ++i) {
                        const unsigned char p = t[i];
                        if (p >= 128 && PM_RM[p] == p)
                            pm_behind_add(p);
                    }
                while (x < SCREEN_XSIZE) {
                    int k = 128 - c;
                    if (k > SCREEN_XSIZE - x)
                        k = SCREEN_XSIZE - x;
                    if (pmBehindOn)
                        pm_remap_row((unsigned int)(PM_STRIDE * y + x), t + c, k, 1, PM_RM, &zero);
                    else
                        pm_sprite_row((unsigned int)(PM_STRIDE * y + x), t + c, k, 1);
                    x += k, c = 0;
                }
                if (pmBehindOn)
                    PM_LINE_DREW(y, !zero);
            }
        }
        comm_idle();
        SC_COMM2    = 8;
        SC_COMM8_32 = (unsigned int)(((vertexBuffer[0].u >> 7) & 3) | ((vertexBuffer[0].v >> 5) & 12));
#if SCD_FPGA
        if (ssxOn) {
            SC_COMM0 = 80; /* SONIC CD32X FPGA: not waited for (no answer; the next command waits, comm_idle) */
            return;
        }
#endif
        sd_cmd(80);
        return;
    }
    pm_draw3dscene(sheetID);
}
/* REV R5: THE SPECIAL STAGES' FLOOR ON THE SEGA CD'S GRAPHICS CHIP - as the 1993 game: the Sub-CPU's command 80
   (cd32x/sub_main.c) draws the floor with the stamp / rotation chip (FLOOR<n>.BIN, tools/build_floor.py) and the
   68000 shows it on the Genesis window plane (lines 120-223). The SH2 sends the floor layer's position and angle for
   each picture it draws, clears the floor's rows of its own picture to colour 0 (the 32X's colour 0 is see-through
   then: the Genesis shows), and sends the floor's 15 colours (the floor file's palette indices, with the fade) when
   they change. No floor file, or no answer: the SH2 draws the floor itself, as before. */
static int sd_cmd(unsigned short cmd) SCD_HOT_NOINLINE;
static int sd_cmd_long(unsigned short cmd) SCD_HOT_NOINLINE;
static int flrYSent; /* REV R5B: the height the Sub-CPU has */
static bool name_is(const char *a, const char *b); /* (below) */
static unsigned int pm_pool_used(); /* (below) */
static void floor_hw_begin() /* (pm_begin) a special stage: the chip's floor */
{
    floorHW  = false;
    flrTitle = false;
    int stage = 0;
    if (activeStageList == STAGELIST_SPECIAL && stageListPosition >= 0 && stageListPosition < stageListCount[STAGELIST_SPECIAL]) {
        const char *f = stageList[STAGELIST_SPECIAL][stageListPosition].folder; /* "SS1" - "SS8" */
        if ((f[0] == 'S' || f[0] == 's') && (f[1] == 'S' || f[1] == 's') && f[2] >= '1' && f[2] <= '8' && !f[3])
            stage = f[2] - '0';
    }
    else if (activeStageList == STAGELIST_PRESENTATION && stageListPosition == 0 && stageListCount[STAGELIST_PRESENTATION] > 0 &&
             name_is(stageList[STAGELIST_PRESENTATION][0].folder, "Title"))
        stage = 9; /* REV R5E: the title - its clouds */
    if (!stage)
        return;
#if defined(SCD_SDFX)
    /* SDFX: no Sega CD graphics chip - the title's clouds are the SH2's; a special stage's sky goes to the Genesis
       planes only with the core's floor under it (without the core the SH2 draws the whole stage) */
    if (stage == 9) {
        ttl_begin(); /* (the title's clouds: the core's floor engine draws them - scd_sfl.h) */
        if (!ssxTitle)
            return;
        /* R11 (the owner, 28 Dec: "the title screen animation still needs work" - 10 pictures a second): with the
           core's clouds the title's sky is the Genesis's backdrop and its mountains and water are plane B (FLR/SKY9.BIN,
           the water's 14 strips by the plane's line scroll) - REV R5F's way on the Sega CD, without its chip: the sky's
           rectangle, 36 water strips and the two mountains are 88,000 of a picture's 214,000 pixels */
    }
    else {
        ssx_begin();
        if (!ssxOn)
            return;
    }
    mdgInCart = 0; /* (the sky's file takes the acts' files' place in the cart) */
#elif SCD_FPGA
    if (stage != 9)
        ssx_begin(); /* SONIC CD32X FPGA: the cart's FPGA, when it answers, draws the floor (scd_ssx.h) */
#endif
    if (stage != 9 && pm_pool_used() > SKY_POOL_MAX)
        return; /* REV R5G: (not the case for any of the 8: the sky's runs would not fit) the SH2 draws it all */
    comm_idle();
    SC_COMM4 = 0; /* REV R5F: the records (R5G: the special stages' too) - COMM4 may still hold the start-up check's
                     0x1234: the 68000 would take it for a record's id the moment the Sub-CPU turns records on (R1S) */
    SC_COMM2  = (unsigned short)(stage << 8 | 0);
    SC_COMM12 = 0xFFFF;
    sd_cmd_long(80);
    if (SC_COMM12 != 1)
        return;
    for (int k = 0; k < 64; ++k) {
        flrIdx[k] = 0;
        if ((k & 15) && (stage != 9 || k < 48)) { /* (R5G: COMM2 high byte = the CRAM slot) */
            SC_COMM2  = (unsigned short)(k << 8 | 6);
            flrIdx[k] = sd_cmd(80) < 0 ? 0 : (unsigned short)(SC_COMM8_32 & 0xFF);
        }
        flrGen[k]  = 0;
        flrSent[k] = 0xFFFF;
    }
#if defined(SCD_SDFX)
    if (stage == 9) { /* R12: the file's own table, if it has one */
        TtlGen *t = TTG;
        t->file = 0, t->seen = t->show = t->ban = t->pre = 0, t->last = t->preScroll = 0;
        *(volatile unsigned char *)0xFFFFFE92 = 0x11; /* purge the cache: the cart's contents changed */
        if (*(const unsigned short *)(TTL_FILE + 0xB0) == 0x5433) {
            t->file = TTL_FILE;
            const unsigned char *pi = TTL_FILE + ttl_t3()[10];
            for (int k = 0; k < 64; ++k) flrIdx[k] = pi[k] == 0xFF ? 0 : pi[k];
        }
    }
#endif
    flrTitle = stage == 9;
    flrYSent = (int)0x80000000; /* (none sent yet) */
    skyStage = (short)stage, skyRA = skyRB = 0, skyVA = skyVB = 0;
#if defined(SCD_SDFX)
    TTG->ban = 0; /* R13: (a special stage: the sky's records so far - sky_gen) */
#endif
    if (flrTitle) {             /* REV R5F: the water at rest, the planet at its start; the 68000 gets them first time */
        for (int k = 0; k < 14; ++k) ttlStrip[k] = 0;
        ttlPY = -16, ttlPYSent = 0x7FFF, ttlV32 = 0;
    }
    floorHW    = true;
    genesisOff = false; /* (the Sub-CPU switched the Genesis display on) */
    /* REV R5H: each buffer cleared whole at its first picture, then where its pictures drew (PM_DIRTY_AT) */
    pmDirtyOn    = (unsigned char)(PM_FB_POOL + pm_pool_used() <= PM_DIRTY_AT);
    pmFullClears = 1; /* (the other buffer: after the first picture, pm_present) */
    pmFresh      = 0;
    fb_picture_clear(); /* (this one now, as R5G) */
    if (pmDirtyOn)
        pm_dirty_reset();
    pmBehindOn   = 0;
    if (!flrTitle) {
        pm_behind_init(); /* (the layers' rows; stage 1: their behind colours, the floor's see-through) */
        pmBehindOn = (unsigned char)(stage == 1); /* REV R5H: stages 2-8 - layer 1 below line 120 is plane B's */
    }
#if SCD_FPGA
#if defined(SCD_SDFX)
    if (flrTitle) { /* R11: the Genesis display on (op 9, as a special stage's) */
        comm_idle();
        SC_COMM2  = 9;
        SC_COMM12 = 0xFFFF;
        sd_cmd(80);
    }
#endif
    if (ssxOn && !flrTitle) { /* SONIC CD32X FPGA: op 9 - the floor without the graphics chip (the Genesis display on,
                                 the swirl's pictures on their own): the launcher's Sub-CPU program (SCD_MODE1 +
                                 SCD_FPGA) answers 9; one without op 9 keeps the chip's floor */
        comm_idle();
        SC_COMM2  = 9;
        SC_COMM12 = 0xFFFF;
        sd_cmd(80);
        if (SC_COMM12 != 9) {
            ssx_end();
            STATE(0x5CF3);
        }
    }
#endif
}
static void floor_hw_end() /* (pm_end) */
{
#if SCD_FPGA
    if (ssxKeyed)
        ssx_end(); /* SONIC CD32X FPGA: OFF - the cart is krikzz's SSF mapper again (before the next scene's loads) */
#endif
    if (!floorHW)
        return;
    comm_idle();
    SC_COMM4 = 0; /* REV R5F: the records' last id - the Sub-CPU would take it for a start-up fault and print it */
    SC_COMM2 = 7;
    sd_cmd_long(80);
    floorHW    = false;
    flrTitle   = false;
    genesisOff = true; /* (REV R5F: the Sub-CPU leaves the Genesis display off - its text layer stays dark) */
    pmDirtyOn = pmFresh = pmBehindOn = 0; /* REV R5H */
}
static void flr_post_xz(const TileLayer *layer) /* REV R5H: op 1, not waited for */
{
    comm_idle();
    int fx = layer->XPos >> 13, fz = layer->ZPos >> 13;
    fx = fx < -32768 ? -32768 : fx > 32767 ? 32767 : fx;
    fz = fz < -32768 ? -32768 : fz > 32767 ? 32767 : fz;
    SC_COMM2    = 1;
    SC_COMM8_32 = (unsigned int)(fx << 16) | ((unsigned int)fz & 0xFFFF);
    SC_COMM0    = 80;
    flrPost |= 1;
}
static void flr_answer() /* REV R5H: (COMM0 free) op 4's answer - 0: the floor was ended on the Sub-CPU's side (another
                            command): from the next picture on the SH2 draws it (R5B) */
{
    flrPost &= (unsigned char)~2;
    if (floorHW && SC_COMM12 == 0) {
        floorHW    = false;
        genesisOff = true;
        SC_COMM4   = 0; /* REV R5F: (the records' last id: the Sub-CPU would print a start-up fault) */
        pmDirtyOn = pmFresh = pmBehindOn = 0;
    }
}
static bool floor_hw_frame(int layerID) /* instead of pm_sky: the floor's values to the Sub-CPU, its rows see-through;
                                           false (R5B): the Sub-CPU ended the floor - pm_sky draws it */
{
    PM_FLUSH();
    if (pmSkip)
        return true;
    TileLayer *layer = &stageLayouts[activeTileLayers[layerID]];
    if (!layer->xsize || !layer->ysize)
        return true;
#if SCD_FPGA
    if (ssxOn) { /* SONIC CD32X FPGA: the cart's FPGA draws the floor (scd_ssx.h) - op 9 (the Sub-CPU: is the sky still
                    on?), not waited for: its answer as op 4's (flr_answer) */
        ssx_frame_post(layer);
        comm_idle();
        SC_COMM2  = 9;
        SC_COMM12 = 0xFFFF;
        SC_COMM0  = 80;
        flrPost |= 2;
        pm_sky_rows(layerID, PM_LINES); /* (the FPGA's rows: PM_SKY_HOOK; no picture - the SH2's own) */
        return true;
    }
#endif
    if (!(flrPost & 1))
        flr_post_xz(layer); /* REV R5B: X and Z in one command (13.3 each: the chip's own precision) */
    comm_idle();            /* (REV R5G: the colours go in the picture's record - sky_hw_record; R5H: op 1 done) */
    if (layer->YPos != flrYSent) { /* (the height only when it changed) */
        SC_COMM2    = 3;
        SC_COMM8_32 = (unsigned int)layer->YPos;
        if (sd_cmd(80) == 0)
            flrYSent = layer->YPos;
    }
    SC_COMM2    = 4;
    SC_COMM8_32 = (unsigned int)(sinMLookupTable[layer->angle & 0x1FF] << 16) | (cosMLookupTable[layer->angle & 0x1FF] & 0xFFFF);
    SC_COMM12   = 0xFFFF;
    SC_COMM0    = 80; /* REV R5H: not waited for - the answer read later (flr_answer) */
    flrPost |= 2;
    /* the whole picture colour 0 in the SH2's buffer (the frame buffer itself: the overwrite image skips 0) - REV R5G:
       the sky is the Genesis's planes now, the floor its window; the SH2 draws what is in front */
    /* REV R5H: the SH2 draws only the rows the chip cannot (flr_chip_row) - before, every row reaching past the map's
       edge (flr_first_row): there the layers showed through, drawn by the 32X in front of the Genesis */
    const int k = flr_chip_row(layer);
    if (k > 0)
        pm_sky_rows(layerID, (PM_LINES / 2) + 12 + k);
    return true;
}
/* REV R5E: THE TITLE'S CLOUDS ON THE CHIP - each picture the scroll (the clouds object's Draw3DScene: its world
   translation's z is -scroll), then the chip draws. REV R5F: the rest of the title's picture is the Genesis's too (the
   mountains and the water on plane B, the planet as 8 sprites: FLOOR9.BIN); each picture a record to the 68000 (the
   acts' planes' way: md/sgb.h, rec_handover) with plane B's h-scroll (the water's 14 strips), the planet's height (its
   sprites' y, when it moved) and the colours that changed (CRAM 0-47). The record goes where the buffer's line table
   is (the 68000 reads it at the frame buffer's start); the line table is written again after. false: the Sub-CPU
   ended the floor, or the 68000 did not take the record - the SH2 draws it all itself */
#if defined(SCD_SDFX)
/* R12: the title's Genesis colours for this vertical blank's record - the frame's palette with its fade, as pm_colours
   makes the 32X's a moment later. (R11 gave them unfaded and let the 68000 fade them: a blank late - at the flash the
   mountains stood in full colour on white for a frame. In the record they are a blank early at most, under the 32X's
   own white.) Colour 0, the backdrop, stays black: the border. */
static void ttl_gen() __attribute__((noinline));
static void ttl_gen()
{
    const unsigned short *pal = fullPalette[gfxLineBuffer[0]];
    const int a = pmFadeA > 0xFF ? 0xFF : pmFadeA, ia = 0xFF - a;
    const int fr = (pmFadeR & 0xFF) >> 3, fg = (pmFadeG & 0xFF) >> 3, fb = (pmFadeB & 0xFF) >> 3;
    const int n  = TTG->file ? 64 : 48;
    for (int k = 1; k < n; ++k) {
        if (!(k & 15))
            continue;
        const unsigned int c = pal[flrIdx[k]];
        int r = (int)(c >> 11), g = (int)((c >> 6) & 31), b = (int)(c & 31);
        if (a > 0) {
            r = (ia * r >> 8) + (a * fr >> 8);
            g = (ia * g >> 8) + (a * fg >> 8);
            b = (ia * b >> 8) + (a * fb >> 8);
        }
        flrGen[k] = (unsigned short)((b >> 2) << 9 | (g >> 2) << 5 | (r >> 2) << 1);
    }
}
#endif
static bool title_hw_frame(int v32)
{
#if defined(SCD_SDFX) /* (R11: no chip to ask - the record alone) */
    const bool only = (v32 & 0x10000) != 0; /* a frame of logic alone: the colours and the water, nothing of the picture's */
    ttl_gen();
    volatile unsigned short *w = SC_FB;
    int n = 2, g = 0;
    bool more = false;
    for (int k = 1; k < 64; ++k) /* R12: the colours, all 63 in a row when one changed: the record's first group
                                    (hw_md.s sgb_vblank: an odd address is CRAM's) */
        if (flrGen[k] != flrSent[k]) {
            w[n++] = 2 * 1 + 1;
            w[n++] = 63;
            for (int j = 1; j < 64; ++j) w[n++] = flrGen[j];
            g++;
            break;
        }
    if (ttlPY != ttlPYSent)
#else
    comm_idle();
    SC_COMM2    = 1;
    SC_COMM8_32 = (unsigned int)v32;
    sd_cmd(80);
    SC_COMM2    = 4;
    SC_COMM8_32 = 0;
    SC_COMM12   = 0xFFFF;
    if (sd_cmd(80) == 0 && SC_COMM12 == 0) {
        floorHW    = false;
        flrTitle   = false;
        genesisOff = true;
        SC_COMM4   = 0; /* REV R5F */
        pmDirtyOn = pmFresh = pmBehindOn = 0; /* REV R5H */
        return false;
    }
    volatile unsigned short *w = SC_FB;
    int n = 2, g = 0;
    if (ttlPY != ttlPYSent)
#endif
        for (int i = 0; i < 8; ++i) { /* the sprites' y (cd32x/sub_main.c floor_begin: rows 0-3, 4-7, 8-11, 12) */
            w[n++] = (unsigned short)(0xF800 + 8 * i);
            w[n++] = 1;
            w[n++] = (unsigned short)(128 + ttlPY + 32 * (i & 3));
            g++;
        }
#if defined(SCD_SDFX)
    if (TTG->file && !only) { /* R12: the emblem's names and the body's sprites, a step a picture (the record: under 256 words) */
        TtlGen *t                 = TTG;
        const unsigned short *T3  = ttl_t3();
        const int cols = T3[2], rows = T3[3], steps = ttl_steps();
        const bool all = (t->seen & 7) == 7;
        t->seen        = 0;
        int step = -1;
        bool put = all;
        if (all && t->show < steps) {
            /* under the flash's white every step goes at once, a blank each: nobody sees them, and the pictures that
               come out of the white are the fast ones (a step a picture: eight slow pictures there). They go after the
               32X's own picture has turned white (pm_present, v32 bit 17): before it the emblem stood white on the
               last picture for a frame. */
            const bool white = pmFadeA >= 0xF0;
            if (white && !(v32 & 0x20000))
                more = true;
            else {
                step = t->show++;
                more = white && t->show < steps;
            }
        }
        else if (!all && t->show > 0)
            step = --t->show, t->ban = 0;
        if (step >= 0 && step < steps - 1) {
            const unsigned short *nm = (const unsigned short *)(t->file + T3[1]);
            for (int r = 3 * step; r < rows && r < 3 * step + 3; ++r) {
                w[n++] = (unsigned short)(0xC000 + (T3[5] + r) * 128 + T3[4] * 2);
                w[n++] = (unsigned short)cols;
                for (int c = 0; c < cols; ++c) w[n++] = put ? nm[r * cols + c] : 0;
                g++;
            }
        }
        else if (step == steps - 1) {
            const unsigned short *ys = (const unsigned short *)(t->file + T3[8]);
            for (int j = 0; j < T3[7]; ++j) {
                w[n++] = (unsigned short)(0xF800 + 8 * (T3[6] + j));
                w[n++] = 1;
                w[n++] = put ? ys[j] : 0;
                g++;
            }
        }
    }
#endif
    w[1]   = (unsigned short)g;
    w[n++] = 0; /* v-scroll A, B */
    w[n++] = 0;
    w[n++] = 1; /* h-scroll A: 224 lines 0 */
    w[n++] = 224;
    w[n++] = 0;
    w[n++] = 15; /* h-scroll B: lines 0-167 0, then the strips */
    w[n++] = 168;
    w[n++] = 0;
    for (int k = 0; k < 14; ++k) {
        w[n++] = 4;
        w[n++] = (unsigned short)ttlStrip[k];
    }
    int at = n++, c = 0;
#if defined(SCD_SDFX) /* (R12: the colours went as the record's first group) */
    for (int k = 0; k < 0; ++k)
#else
    for (int k = 0; k < 48; ++k)
#endif
        if (flrGen[k] != flrSent[k]) {
            w[n++] = (unsigned short)k;
            w[n++] = flrGen[k];
            c++;
        }
    w[at] = (unsigned short)c;
    w[0]  = (unsigned short)(n - 1);
    recId = (unsigned short)(recId + 1);
    if (!recId)
        recId = 1;
    sgb_give_fb();
    SC_COMM4       = recId;
    unsigned int t = 0;
    for (; t < 400000u; ++t) { /* the same answer twice: a read during the 68000's write is undefined */
        if (SC_COMM6 == recId && SC_COMM6 == recId)
            break;
        sgb_pause();
    }
    sgb_take_fb();
    for (int y = 0; y < n; ++y) w[y] = (unsigned short)(PM_FB_PIXELS / 2 + y * (PM_STRIDE / 2)); /* (the line table) */
    if (t >= 400000u) {
        floor_hw_end();
        return false;
    }
    for (int k = 0; k < 64; ++k) flrSent[k] = flrGen[k];
    ttlPYSent = ttlPY;
#if defined(SCD_SDFX)
    if (more)
        TTG->seen = 0x80;
#endif
    return true;
}
/* REV R5G: the special stage's picture's record to the 68000 (as the title's, title_hw_frame): planes A and B's v-scroll
   and h-scroll (the runs the sky layers left - pm_layer_end; the swirl's - scd_pm_draw3dscene), the colours that
   changed (CRAM 0-63: the sky's lines 0-2, the floor's line 3). The words it covers at the frame buffer's start are kept
   (SKY_SAVE) and written back after. The 68000 does not take it: the SH2 draws it all again */
static void fb_picture_clear() /* REV R5F / R5G: the SH2's buffer all colour 0 (the title, a special stage: the 32X draws
                                  only what is in front of the Genesis's picture) */
{
    volatile unsigned int *p = (volatile unsigned int *)(0x24000000u + PM_FB_PIXELS);
    for (unsigned int i = 0; i < (unsigned int)(PM_STRIDE * PM_LINES) / 4; i += 4) p[i] = p[i + 1] = p[i + 2] = p[i + 3] = 0;
}
/* REV R5H: the record (PM_DIRTY_AT) */
static void pm_dirty(int x0, int y0, int x1, int y1)
{
    if (x0 < 0)
        x0 = 0;
    if (x1 > PM_STRIDE)
        x1 = PM_STRIDE;
    if (y0 < 0)
        y0 = 0;
    if (y1 > PM_LINES)
        y1 = PM_LINES;
    if (x0 >= x1 || y0 >= y1)
        return;
    const unsigned int a = (unsigned int)x0 >> 2, b = ((unsigned int)x1 + 3) >> 2;
    volatile unsigned short *t = PM_DB;
    for (unsigned int k = (unsigned int)y0 >> 2, e = (unsigned int)(y1 - 1) >> 2; k <= e; ++k) {
        const unsigned int v = t[k], lo = v >> 8, hi = v & 0xFF;
        if (a < lo || b > hi)
            t[k] = (unsigned short)((a < lo ? a : lo) << 8 | (b > hi ? b : hi));
    }
}
static void pm_dirty_reset()
{
    volatile unsigned short *t = PM_DB;
    for (int k = 0; k < PM_BANDS; ++k) t[k] = PM_DB_NONE;
    for (int y = 0; y < PM_LINES; ++y) t[PM_BANDS + y] = 0;
}
static void pm_fresh_clear() /* (PM_FRESH: the picture's first draw) */
{
    if (pmSkip)
        return; /* (nothing is drawn: the picture is not shown - the same buffer next time) */
    pmFresh = 0;
    const int row0             = floorHW && !flrTitle ? pm_hline_lines() : SKY_ROW; /* (lines a layer covers: to row0) */
    volatile unsigned short *t = PM_DB;
    volatile unsigned int *px  = (volatile unsigned int *)(0x24000000u + PM_FB_PIXELS);
    for (int k = 0; k < PM_BANDS; ++k) {
        const unsigned int v = t[k], lo = v >> 8, hi = v & 0xFF;
        if (v != PM_DB_NONE)
            t[k] = PM_DB_NONE;
        for (int y = 4 * k; y < 4 * k + 4; ++y) {
            const unsigned int f = t[PM_BANDS + y];
            const bool pred      = y >= SKY_ROW && y < row0 && (f & 1); /* (the layer writes those pixels again) */
            volatile unsigned int *q = px + (PM_STRIDE / 4) * y;
            if (!pred && (f & 4))
                for (unsigned int i = 0; i < PM_STRIDE / 4; ++i) q[i] = 0; /* (a layer's pixels: the whole line) */
            else if (hi > lo)
                for (unsigned int i = lo; i < hi; ++i) q[i] = 0; /* (the rectangles drawn) */
            const unsigned int nf = pred ? 2 : 0;
            if (f != nf)
                t[PM_BANDS + y] = (unsigned short)nf;
        }
    }
}
static void pm_dirty_check() /* (pm_present: the picture's end) a line left uncleared that no layer covered: in the record */
{
    if (!pmDirtyOn || pmFresh)
        return;
    volatile unsigned short *t = PM_DB;
    for (int y = SKY_ROW; y < PM_LINES; ++y)
        if ((t[PM_BANDS + y] & 3) == 2)
            t[PM_BANDS + y] = 4; /* (left to the layer, which did not cover it: the whole line next time) */
}
/* REV R5H: THE BEHIND COLOURS - a 32X colour without its through bit shows only where the Genesis shows its backdrop
   (ares m32x/vdp.cpp plot: PRI 0, the 32X pixel shown if its through bit is set or the Genesis pixel is the backdrop). The
   special stages' layers below line 120 (where the floor is see-through - past the map's edge - they show) are drawn by
   the 32X in such colours: the chip's floor (the Genesis window) in front of them, the sprites (through bit) in front of
   both. Each colour the layers use gets a CRAM slot no special stage sprite uses (63-95, 100-127: no picture of
   Sprites/Special, Global or Players has those - tools scan), its colour without the bit (pm_colours). The table is
   sgbA's memory: the Genesis planes' (acts only) - md_plane_reset sets it up again for an act */
static inline unsigned char pm_behind_slot(int n) { return (unsigned char)(n < 33 ? 63 + n : 100 + (n - 33)); }
static void pm_behind_add(unsigned char c) /* (c >= 128, not yet in the table) */
{
    if (pmBehindN >= PM_RM_SLOTS)
        return;
    const unsigned char k = pm_behind_slot(pmBehindN);
    PM_RM[c]               = k;
    PM_RMSRC[pmBehindN++]  = c;
}
static void pm_behind_init() /* (floor_hw_begin) the colours of the stage's line-scroll layers' tiles */
{
    static_assert(sizeof(sgbA) >= 256 + PM_RM_SLOTS, "REV R5H: the behind table in sgbA");
    for (int i = 0; i < 256; ++i) PM_RM[i] = (unsigned char)i;
    pmBehindN = 0;
    for (int s = 0; s < 4; ++s) {
        pmRowLo[s] = 0, pmRowHi[s] = 255; /* (unknown: every row) */
        const int L = activeTileLayers[s];
        if (L <= 0 || L >= LAYER_COUNT || stageLayouts[L].type != LAYER_HSCROLL)
            continue;
        const TileLayer *layer = &stageLayouts[L];
        int lo = 255, hi = -1;
        for (int cy = 0; cy < layer->ysize; ++cy)
            for (int cx = 0; cx < layer->xsize; ++cx) {
                const int chunk = layer->tiles[cx + (cy << 8)];
                for (int t = 0; t < 64; ++t) {
                    const int entry       = (chunk << 6) + t;
                    const unsigned int *w = (const unsigned int *)(PM_TILES + ((unsigned int)pmTileMap[PM_CHUNK_TILE(entry) & (TILE_COUNT - 1)] << 8));
                    unsigned int any      = 0;
                    for (int i = 0; i < 64; ++i) {
                        unsigned int v = w[i];
                        any |= v;
                        for (; v; v <<= 8) {
                            const unsigned char c = (unsigned char)(v >> 24);
                            if (c >= 128 && PM_RM[c] == c)
                                pm_behind_add(c);
                        }
                    }
                    if (any) { /* (the tile row of 16 lines: cy * 8 + t / 8) */
                        const int r = cy * 8 + (t >> 3);
                        if (r < lo)
                            lo = r;
                        if (r > hi)
                            hi = r;
                    }
                }
            }
        if (hi < 0)
            pmRowLo[s] = 1, pmRowHi[s] = 0; /* (nothing) */
        else if (hi < 255)
            pmRowLo[s] = (unsigned char)lo, pmRowHi[s] = (unsigned char)hi;
    }
    /* the floor (layer 0's layout, as pm_sky_fill): any see-through pixel in the tiles its chunks use? (special stage 6:
       three quarters of it - the layers show through there, so they are drawn under all of it) */
    pmFloorOpaque = 1;
    {
        unsigned int seen[TILE_COUNT / 32];
        for (unsigned int i = 0; i < TILE_COUNT / 32; ++i) seen[i] = 0;
        const TileLayer *f = &stageLayouts[0];
        for (int cy = 0; cy < f->ysize && pmFloorOpaque; ++cy)
            for (int cx = 0; cx < f->xsize && pmFloorOpaque; ++cx) {
                const int chunk = f->tiles[cx + (cy << 8)];
                for (int t = 0; t < 64; ++t) {
                    const unsigned int tile = (unsigned int)PM_CHUNK_TILE((chunk << 6) + t) & (TILE_COUNT - 1);
                    if (seen[tile >> 5] & (1u << (tile & 31)))
                        continue;
                    seen[tile >> 5] |= 1u << (tile & 31);
                    const unsigned int *w = (const unsigned int *)(PM_TILES + ((unsigned int)pmTileMap[tile] << 8));
                    for (int i = 0; i < 64; ++i) {
                        const unsigned int v = w[i];
                        if ((v - 0x01010101u) & ~v & 0x80808080u) { /* (a 0 byte) */
                            pmFloorOpaque = 0;
                            break;
                        }
                    }
                    if (!pmFloorOpaque)
                        break;
                }
            }
    }
}
#if defined(SCD_SDFX)
/* R13: the special stage's Genesis colours for this picture's record, from this frame's palette (as ttl_gen for the
   title). pm_colours made them after the record was sent: a record carried the colours of the picture before - where
   the game changes the swirl's picture and the palette in one frame, the new picture stood in the old colours. */
static void sky_gen() __attribute__((noinline));
static void sky_gen()
{
    const unsigned short *pal  = fullPalette[gfxLineBuffer[0]];
    const unsigned short *fpal = fullPalette[gfxLineBuffer[(SCREEN_YSIZE / 2) + 12]];
    const int a = pmFadeA > 0xFF ? 0xFF : pmFadeA, ia = 0xFF - a;
    const int fr = (pmFadeR & 0xFF) >> 3, fg = (pmFadeG & 0xFF) >> 3, fb = (pmFadeB & 0xFF) >> 3;
    if (TTG->ban < 2) { /* the stage's first two pictures: black - the game's fade from black starts a frame in, and
                           the sky stood at full brightness for six frames while the 32X's part was still dark */
        ++TTG->ban;
        for (int k = 1; k < 64; ++k) flrGen[k] = 0;
        return;
    }
    for (int k = 1; k < 64; ++k) {
        if (!(k & 15))
            continue;
        const unsigned int c = (k >= 48 ? fpal : pal)[flrIdx[k]];
        int r = (int)(c >> 11), g = (int)((c >> 6) & 31), b = (int)(c & 31);
        if (a > 0) {
            r = (ia * r >> 8) + (a * fr >> 8);
            g = (ia * g >> 8) + (a * fg >> 8);
            b = (ia * b >> 8) + (a * fb >> 8);
        }
        flrGen[k] = (unsigned short)((b >> 2) << 9 | (g >> 2) << 5 | (r >> 2) << 1);
    }
}
#endif
static void sky_hw_record()
{
#if defined(SCD_SDFX)
    sky_gen();
#endif
    volatile unsigned short *w = SC_FB;
    const int ra = skyRA > 0 ? skyRA : 1, rb = skyRB > 0 ? skyRB : 1;
    const int len = 6 + 2 * ra + 2 * rb + 1 + 2 * 64; /* (at most) */
    for (int i = 0; i < len; ++i) SKY_SAVE[i] = w[i];
    int n = 1;
    w[n++] = 0; /* no name-table groups */
    w[n++] = (unsigned short)skyVA;
    w[n++] = (unsigned short)skyVB;
    w[n++] = (unsigned short)ra;
    if (skyRA > 0)
        for (int i = 0; i < 2 * skyRA; ++i) w[n++] = SKY_RUNS_A[i];
    else
        w[n++] = SCREEN_YSIZE, w[n++] = 0;
    w[n++] = (unsigned short)rb;
    if (skyRB > 0)
        for (int i = 0; i < 2 * skyRB; ++i) w[n++] = SKY_RUNS_B[i];
    else
        w[n++] = SCREEN_YSIZE, w[n++] = 0;
    int at = n++, c = 0;
    for (int k = 0; k < 64; ++k)
        if (flrGen[k] != flrSent[k]) {
#if defined(SCD_SDFX) /* R13: special stage 1's swirl - its colours go with its picture (sonic_sd.c sd_step) */
            w[n++] = (unsigned short)(skyStage == 1 && k < 48 ? 0x40 | k : k);
#else
            w[n++] = (unsigned short)k;
#endif
            w[n++] = flrGen[k];
            c++;
        }
    w[at] = (unsigned short)c;
    w[0]  = (unsigned short)(n - 1);
    recId = (unsigned short)(recId + 1);
    if (!recId)
        recId = 1;
    sgb_give_fb();
    SC_COMM4       = recId;
    unsigned int t = 0;
    for (; t < 400000u; ++t) { /* the same answer twice: a read during the 68000's write is undefined */
        if (SC_COMM6 == recId && SC_COMM6 == recId)
            break;
        sgb_pause();
    }
    sgb_take_fb();
    for (int i = 0; i < len; ++i) w[i] = SKY_SAVE[i];
    if (t >= 400000u) {
        floor_hw_end();
        return;
    }
    for (int k = 0; k < 64; ++k) flrSent[k] = flrGen[k];
}
void scd_pm_sky(int layerID)
{
    pmDrew = true;
    pad_service(); /* REV R4D */
    if (floorHW && floor_hw_frame(layerID))
        return;
    pm_sky(layerID);
}
void scd_pm_copy_tile(int dest, int src)
{
    if (aniTiles) { /* REV R4C: a planes act - on the map only if the picture has name words (md_tile_copy) */
        if (md_tile_copy(pmTileMap, (uint8_t *)aniDirty, aniTiles, dest, src))
            aniDirtyAny = true;
        return;
    }
    pm_copy_tile(dest, src);
#if SCD_FPGA
    ssx_copy_tile(dest); /* SONIC CD32X FPGA: REMAP */
#endif
}
void scd_pm_stage_new()
{
    pm_tiles_reset();
    aniTiles    = 0; /* REV R4C: (planes_load: the act file's) */
    aniDirtyAny = false;
}
static void pm_layer_end(int slot) __attribute__((noinline)); /* cart code (plat_layer_end) */
/* REV R5H: a special stage's layer, lines y0 - y1, only where its rows have pixels (pm_behind_init: in tile rows of 16) */
static void pm_layer_range(int slot, int y0, int y1, const unsigned char *rm)
{
    const TileLayer *layer = &stageLayouts[activeTileLayers[slot]];
    const int fullH = layer->ysize << 7, ty = pmTileY[slot];
    if (pmRowLo[slot] > pmRowHi[slot])
        return; /* (no pixel at all) */
    if (fullH > 0 && ty >= 0 && ty + y1 <= fullH) { /* (no wrap on the screen: line y = layer row ty + y) */
        const int lo = 16 * pmRowLo[slot] - ty, hi = 16 * (pmRowHi[slot] + 1) - ty;
        if (y0 < lo)
            y0 = lo;
        if (y1 > hi)
            y1 = hi;
        if (y0 >= y1)
            return;
    }
    pm_hline_lines(); /* (pm_floor_scan: the skip table for this frame) */
    /* (behind colours: the floor's in-map pixels left out only if it has no see-through pixel; in front - stages 2-8's
       layer 2, lines 120-127 - always: the floor in front of it in the engine) */
    const bool skip = y1 > (PM_LINES / 2) + 12 && (rm ? pmFloorOpaque : true);
    pm_hline_range(slot, ty, pmLines, y0, y1, rm, skip ? PM_SKIP : 0, (PM_LINES / 2) + 12);
}
/* REV R5G: a run list ({lines, value} pairs) of the h-scroll the Genesis needs to show a layer with these x per line */
static int sky_runs(volatile unsigned short *r, const int *lines)
{
    int n = 0;
    for (int y = 0; y < SCREEN_YSIZE;) {
        const unsigned short v = (unsigned short)(-lines[y] & 0x3FF);
        int k = y + 1;
        while (k < SCREEN_YSIZE && (unsigned short)(-lines[k] & 0x3FF) == v) ++k;
        r[2 * n] = (unsigned short)(k - y), r[2 * n + 1] = v, ++n;
        y = k;
    }
    return n;
}
static void pm_layer_end(int slot)
{
    if (slot >= 0 && slot < 4) {
        pmDrew = true;
        pad_service(); /* REV R4D */
        if (pmSkip)
            return; /* REV R5H: (nothing is drawn - no lines either, plat_layer_lines) */
#if SCD_FPGA
        ssx_post_floor(); /* SONIC CD32X FPGA: FRAME at the picture's first draw */
#endif
        if (floorHW && !flrTitle && !pmSkip) { /* REV R5G: the special stage's sky layers are the Genesis's planes */
            const int L = activeTileLayers[slot];
            /* (lines 120 to the floor's first row: the 32X's, as before - the window's rows start at 120, the floor at
               124 or below: there the layers show, which plane A cannot under the window) */
            /* (REV R5H: in behind colours - the chip's floor in front of them, also past the map's edge) */
            const unsigned char *rm = pmBehindOn ? PM_RM : 0;
            if (L == 2) { /* layer 2: plane A (under the window, lines 120 on: the 32X's - REV R5H: special stages 2-8 in
                             front, plane B shows layer 1 there; its pixels the floor covers left out) */
                skyRA = (short)sky_runs(SKY_RUNS_A, pmLines);
                skyVA = (short)pmTileY[slot];
                pm_layer_range(slot, SKY_ROW, PM_LINES, rm);
                return;
            }
            if (L == 1) { /* layer 1: plane B (special stage 1: the swirl covers it - its own runs). REV R5H: all of it -
                             plane B's rows 15-27 too (tools/build_floor.py): nothing for the 32X */
                if (skyStage != 1) {
                    skyRB = (short)sky_runs(SKY_RUNS_B, pmLines);
                    skyVB = (short)pmTileY[slot];
                }
                return;
            }
            /* REV R5H: another layer (special stage 1's layer 3, the water below the swirl): above line 120 as it is,
               below in behind colours */
            pm_layer_range(slot, 0, SKY_ROW, 0);
            pm_layer_range(slot, SKY_ROW, PM_LINES, rm);
            return;
        }
    {
#if defined(SCD_SDFX)
        if (!floorHW && !pmSkip)
            kp_unsafe(); /* R16 */
#endif
        pm_hline(slot, pmTileY[slot], pmLines);
    }
    }
}
static int pm_darkest() /* the palette index nearest black: the picture's colour where nothing is drawn (the engine's 0) */
{
    const unsigned short *pal = fullPalette[gfxLineBuffer[0]];
    int best = 0, bestV = 0x7FFFFFFF;
    for (int i = 0; i < 256; ++i) {
        unsigned short c = pal[i];
        int v            = (c >> 11) * 3 + ((c >> 5) & 63) * 2 + (c & 31);
        if (v < bestV)
            bestV = v, best = i;
    }
    return best;
}
static void pm_buffer_setup(int k) /* the SH2's frame buffer: the line table, the picture all colour k */
{
    volatile unsigned short *fb = SC_FB;
    for (int y = 0; y < 256; ++y) fb[y] = (unsigned short)(PM_FB_PIXELS / 2 + (y < 224 ? y : 223) * (PM_STRIDE / 2));
    unsigned short w = (unsigned short)(k << 8 | k);
    for (int i = 0; i < PM_STRIDE * PM_LINES / 2; ++i) PM_FB16[i] = w;
}
static unsigned int pm_pool_used() /* the layout pool's bytes in use (each layer: its rows' entries, then their scroll) */
{
    unsigned int used = 0, base = 0x24000000u + PM_FB_POOL;
    for (int i = 0; i < LAYER_COUNT; ++i) {
        unsigned int t = (unsigned int)(unsigned long)stageLayouts[i].lineScroll;
        if (stageLayouts[i].rowsCap > 0 && t >= base && t < base + PM_POOL_BYTES) {
            unsigned int end = t + (unsigned int)stageLayouts[i].rowsCap * CHUNK_SIZE - base;
            if (end > used)
                used = end;
        }
    }
    return (used + 3u) & ~3u;
}
static void pm_mirror(unsigned int at, unsigned int bytes) __attribute__((noinline));
static void pm_mirror(unsigned int at, unsigned int bytes) /* frame buffer bytes at..: the SH2's buffer into the other, 2 KB
                                                              at a time through the stack - two swaps each */
{
    unsigned short buf[1024];
    for (unsigned int done = 0; done < bytes; done += sizeof(buf)) {
        unsigned int n             = bytes - done < sizeof(buf) ? bytes - done : (unsigned int)sizeof(buf);
        volatile unsigned short *p = (volatile unsigned short *)(0x24000000u + at + done);
        for (unsigned int i = 0; i < n / 2; ++i) buf[i] = p[i];
        flip_wait();
        for (unsigned int i = 0; i < n / 2; ++i) p[i] = buf[i];
        flip_wait();
    }
}
static void pm_begin() __attribute__((noinline));
static void pm_begin() /* plat_stage_loaded: the scene is loaded - both frame buffers set up, the display off until it draws */
{
#if defined(SCD_SDFX)
    scdDrawSkip = 0;
    { /* R14: the menus' picture's state */
        MenuBg *m = MNB;
        m->map = 0, m->on = m->seen = m->tried = m->nw = m->foreign = m->next = 0, m->sheetA = m->sheetB = 0xFF;
        m->gen = 0, m->store = m->fast = m->bad = m->cool = m->faceN = m->callN = m->unsafe = m->faces = m->resolved = 0;
        m->rowH = 0, m->rowAt = 0;
        static_assert(1024 + sizeof(MbStore) <= sizeof(sprites), "R14: the menus' records in the sprite list's memory");
        for (unsigned int k = 0; k < sizeof(MbStore); ++k) ((unsigned char *)MBS)[k] = 0;
        static_assert(256 + sizeof(KeepPic) <= 1024 && sizeof(MenuBg) <= 160, "R16: the kept picture's state between R14's two");
        for (unsigned int k = 0; k < sizeof(KeepPic); ++k) ((unsigned char *)KPS)[k] = 0;
        for (unsigned int k = 0; k < sizeof(KpShare); ++k) ((unsigned char *)KSH)[k] = 0; /* R17 */
    }
#endif
    STATE(0x5C90);
    splash_part(20, 32); /* the loading bar full (the scene has no act file) */
    splash_chunk(1, 1);
    if (!genesisOff) {
        sub_cmd(52, 0); /* the Genesis display off: the 32X picture is the whole screen */
        genesisOff = true;
    }
    MARS_VDP_DISPMODE = (unsigned short)(MARS_VDP_DISPMODE & 0x8000); /* blank while the buffers are set up */
    splashUp    = false;
    skyPicture  = false; /* (both buffers are the picture's now) */
    statusReady = false;
    int k       = pm_darkest();
    pm_buffer_setup(k);
    pm_mirror(PM_FB_POOL, pm_pool_used()); /* the layouts into the other buffer */
    flip_wait();
    pm_buffer_setup(k); /* the other buffer: the first frame is drawn into it */
    pmReady     = true;
    pmShown     = false;
    pmDrew      = false;
    pmSkip      = false;
    pmSkipRun   = 0;
    pmLogic     = 0;
    pmVbl0      = VBLANK_COUNT;
    layoutQn    = 0;
    layoutQLost = false;
    pmPalGen++;
    floor_hw_begin(); /* REV R5: a special stage - its floor on the Sega CD's graphics chip */
    STATE(0x5C91);
}
static void pm_end(bool picture) /* the scene ends (another loads: the loading picture; the dev menu: blank) */
{
    floor_hw_end(); /* REV R5 */
    if (!scdPicture && !pmReady)
        return;
    bool shown = pmShown;
    scdPicture = false;
#if defined(SCD_SDFX)
    scdDrawSkip = 0; /* R16: an act draws every sprite */
    kp_join(30);
#endif
    pmReady    = false;
    pmShown    = false;
    if (shown && picture) {
        big_home_w1(); /* REV R4J: window 1 to page 1 first - the loading picture is in the data pack there; the menu
                          (pages 6 and 7) leaves window 1 on page 7, and the picture then did not come (the save
                          screen stayed, faded, through the whole preload) */
        splash_show(); /* (into the buffer shown last: the SH2 keeps its own) */
    }
    else
        MARS_VDP_DISPMODE = (unsigned short)(MARS_VDP_DISPMODE & 0x8000);
    statusReady = false;
    skyPicture  = false;
}
static void pm_colours() /* the frame's palette with its fade (the engine's arithmetic: DrawRectangle) into the 32X colours */
{
    const unsigned short *pal = fullPalette[gfxLineBuffer[0]];
    int a                     = pmFadeA > 0xFF ? 0xFF : pmFadeA, ia = 0xFF - a;
    unsigned int clr = (unsigned int)((((pmFadeB & 0xFF) >> 3) | (((pmFadeG & 0xFF) >> 2) << 5) | (((pmFadeR & 0xFF) >> 3) << 11)));
    int fr = (int)(clr >> 11), fg = (int)((clr & 0x7E0) >> 6), fb = (int)(clr & 0x1F);
    volatile unsigned short *cram = SC_CRAM;
#if defined(SCD_SDFX)
    const bool mnOn = !floorHW && MNB->on;
    if (mnOn) /* R14: the menus' picture's classes, first: they are the most of the screen */
        menu_bg_colours(pal, a, fr, fg, fb);
#endif
    for (int i = 0; i < 256; ++i) {
#if defined(SCD_SDFX)
        if (mnOn && ((MNB->qm[i >> 5] >> ((i >> 2) & 7)) & 1)) {
            i |= 3; /* (a class's four: never the plain palette's, not for a moment - late in the blank the top lines
                       showed it: a green band for a frame) */
            continue;
        }
#endif
        unsigned int c = pal[i];
        int r = (int)(c >> 11), g = (int)((c >> 6) & 31), b = (int)(c & 31);
        if (a > 0) {
            r = (ia * r >> 8) + (a * fr >> 8);
            g = (ia * (int)((c & 0x7E0) >> 6) >> 8) + (a * fg >> 8);
            b = (ia * b >> 8) + (a * fb >> 8);
        }
        unsigned short w = (unsigned short)(0x8000 | b << 10 | g << 5 | r); /* bit 15: in front of the Genesis */
#if defined(SCD_SDFX)
        if (floorHW && flrTitle && TTG->file) { /* R12: the core's clouds (TTLC.BIN: colour | 0x40) behind the Genesis */
            if (i == 136 || i == 139 || i == 140 || i == 151) /* (the colour itself stays in front: the flash's white
                                                                  rectangle is colour 151) */
                cram[i | 0x40] = (unsigned short)(w & 0x7FFF);
            if (i == 200 || i == 203 || i == 204 || i == 215)
                continue;
        }
        else if (ssxTitle) { /* (without the table: the core's clouds in front, as R11) */
            if (i == 136 || i == 139 || i == 140 || i == 151)
                cram[i | 0x40] = w;
            if (i == 200 || i == 203 || i == 204 || i == 215)
                continue;
        }
#endif
        if (i || !floorHW) /* (REV R5F: colour 0 below, once - a passing wrong value showed on the top lines) */
            cram[i] = w == 0x8000 ? 0x8400 : w; /* (as the loading picture: never 0x8000) */
        if (pmBehindOn && PM_RM[i] != i) /* REV R5H: its behind colour (the slot is lower: written already) */
            cram[PM_RM[i]] = (unsigned short)(w & 0x7FFF);
    }
    if (floorHW) { /* REV R5: colour 0 see-through (the Genesis floor shows); the floor's colours for the Genesis */
        if (!flrTitle)
            cram[0] = 0x0000;
        /* REV R5D: the floor's lines' palette (the title: line 0's) */
        const unsigned short *fpal = flrTitle ? pal : fullPalette[gfxLineBuffer[(SCREEN_YSIZE / 2) + 12]];
#if defined(SCD_SDFX)
        const int n = flrTitle && !TTG->file ? 48 : 64; /* (R12: the table's lines 0 and 3 too) */
#else
        const int n = flrTitle ? 48 : 64; /* (REV R5G: CRAM 0-63 - the sky's lines 0-2 from line 0's palette, the floor's
                                             line 3 from its own lines') */
#endif
        for (int k = 0; k < n; ++k) {
            unsigned int c;
            if (!(k & 15)) { /* (the title: CRAM 0 the sky - its rectangle's colour; 16, 32 unused) */
                if (!flrTitle || k) {
                    flrGen[k] = 0;
                    continue;
                }
                c = ((ttlSky >> 19) & 31) << 11 | ((ttlSky >> 10) & 63) << 5 | ((ttlSky >> 3) & 31);
            }
            else
                c = (flrTitle || k >= 48 ? fpal : pal)[flrIdx[k]];
            int r = (int)(c >> 11), g = (int)((c >> 6) & 31), b = (int)(c & 31);
            if (a > 0) {
                r = (ia * r >> 8) + (a * fr >> 8);
                g = (ia * (int)((c & 0x7E0) >> 6) >> 8) + (a * fg >> 8);
                b = (ia * b >> 8) + (a * fb >> 8);
            }
            if (k == 0) /* REV R5E: the title's sky - the 32X's colour 0 itself (no through bit): the 32X shows its colour 0
                           wherever the Genesis shows its backdrop (the clouds' gaps), the Genesis where it has a pixel */
                cram[0] = (unsigned short)(b << 10 | g << 5 | r);
#if defined(SCD_SDFX)
            if (flrTitle)
                break; /* (R12: the title's Genesis colours are made for its record - ttl_gen; its backdrop stays black) */
#endif
            flrGen[k] = (unsigned short)((b >> 2) << 9 | (g >> 2) << 5 | (r >> 2) << 1);
        }
    }
}
static void pm_present() __attribute__((noinline)); /* cart code: plat_present (SDRAM) calls it */
static void pm_present()
{
    pmRow0 = -1; /* REV R5H: (the next frame's floor: its own first row) */
    if (flrPost & 2)
        comm_idle(); /* (op 4's answer) */
    flrPost = 0;
#if SCD_FPGA
    ssxPosted = false; /* SONIC CD32X FPGA: the next picture's FRAME */
#endif
    pm_frame_end();
    pmLogic++;
    bool flip = !pmSkip && (pmShown || pmDrew); /* nothing drawn yet: the display waits, the same buffer again */
#if defined(SCD_SDFX)
    if (!floorHW && KPS->held)
        flip = kp_held(); /* R16: an earlier frame's picture, drawn by the second SH2 meanwhile */
    else if (flip && !floorHW && pmDrew && (menu_bg_check() || kp_check()))
        flip = false; /* R14: (a picture spoilt by a sprite's old place: drawn again, whole); R16: or not through yet */
#endif
    if (flip) {
        /* the scripts' layout changes (plat_layout_set): their values from this buffer, into the other after the swap */
        unsigned short val[LAYOUT_QUEUE];
        for (int i = 0; i < layoutQn; ++i) {
            const TileLayer *L = &stageLayouts[layoutQ[i][0] < LAYER_COUNT ? layoutQ[i][0] : 0];
            val[i]             = layoutQ[i][2] < L->rowsCap ? L->tiles[layoutQ[i][1] + (layoutQ[i][2] << 8)] : 0;
        }
        if (layoutQLost) /* more changes in one frame than the queue holds: all the layouts into the other buffer -
                            from this one (the newest), so before the swap (the review: after it, the old ones won) */
            pm_mirror(PM_FB_POOL, pm_pool_used());
        if (floorHW)
            pm_dirty_check(); /* REV R5H */
        if (floorHW && flrTitle)
            title_hw_frame(ttlV32); /* REV R5F: the Genesis's part of the title's picture, for this vertical blank */
        else if (floorHW)
            sky_hw_record(); /* REV R5G: the special stage's sky's scroll and the colours, for this vertical blank */
        flip_wait(); /* the frame is shown from this vertical blank */
        pm_colours();
#if defined(SCD_SDFX)
        if (floorHW && flrTitle && TTG->file)
            while (TTG->seen & 0x80) { /* R12: the emblem and Sonic's body to the Genesis, under the white */
                TTG->seen = 7;
                if (!title_hw_frame(ttlV32 | 0x20000))
                    break;
            }
#endif
        if (floorHW) { /* REV R5H: the next picture cleared at its first draw, where this buffer's last one drew */
            if (pmFullClears || !pmDirtyOn) { /* (the first picture of this buffer, or no record: all of it now, as R5G) */
                if (pmFullClears)
                    --pmFullClears;
                fb_picture_clear();
                if (pmDirtyOn)
                    pm_dirty_reset();
            }
            else
                pmFresh = 1;
        }
        if (!pmShown) {
            MARS_VDP_DISPMODE = (unsigned short)((MARS_VDP_DISPMODE & 0x8000) | MARS_VDP_MODE_256);
            pmShown           = true;
        }
        if (!layoutQLost)
            for (int i = 0; i < layoutQn; ++i) {
                const TileLayer *L = &stageLayouts[layoutQ[i][0] < LAYER_COUNT ? layoutQ[i][0] : 0];
                if (layoutQ[i][2] < L->rowsCap)
                    L->tiles[layoutQ[i][1] + (layoutQ[i][2] << 8)] = val[i];
            }
        layoutQn    = 0;
        layoutQLost = false;
        pmDrew      = false;
    }
    else {
        unsigned int target = pmVbl0 + pmLogic; /* logic only: on time, not ahead of it */
        if ((int)(VBLANK_COUNT - target) < 0) {
#if defined(SCD_SDFX)
            if (pmShown && floorHW && flrTitle) { /* R12: the Genesis's colours and the water's scroll go on with it -
                                                     its record a blank ahead, as a picture's */
                while ((int)(VBLANK_COUNT - (target - 1)) < 0) {
                }
                title_hw_frame(0x10000);
            }
#endif
            while ((int)(VBLANK_COUNT - target) < 0) {
#if defined(SCD_SDFX)
                if (!floorHW && KPS->held)
                    kp_help(); /* R17 */
#endif
            }
            if (pmShown)
                pm_colours(); /* (a vertical blank began just now: the fade goes on between the pictures) */
        }
    }
    pmPalGen++;
    int late = (int)(VBLANK_COUNT - (pmVbl0 + pmLogic));
    if (late > 90) { /* far behind (the game itself is slower than 60 frames a second here): from now on */
        pmVbl0 = VBLANK_COUNT - pmLogic;
        late   = 0;
    }
#if defined(SCD_SDFX)
    if (!floorHW && KPS->held)
        pmSkip = true; /* R16: the buffer is the second SH2's: logic only */
    else
#endif
    if (late > 0 && pmShown && pmSkipRun < PM_SKIP_MAX) {
        pmSkip = true;
        pmSkipRun++;
    }
    else {
        pmSkip    = false;
        pmSkipRun = 0;
    }
#if defined(SCD_SDFX)
    if (!floorHW) {
        menu_bg_roll(); /* R14 */
        pic_file_roll(); /* R17 */
        kp_roll();      /* R16 */
    }
    scdDrawSkip = (unsigned char)(floorHW ? 0 : pmSkip ? 1 : 2);
#endif
}
#else
void plat_menu_clear() {}
void plat_menu_text(const unsigned short *, int, int, int, int) {}
void plat_layout_set(int, int, int) {} /* REV R4B: no planes - the engine draws its layers itself */
void scd_text_on() {}
bool scdPicture = false; /* REV R4C: the picture mode is the planes build's */
void scd_pm_clear(int) {}
bool scd_pm_quick(int, int, int, int, int, int, int) { return false; }
void scd_pm_sprite(int, int, int, int, int, int, int, int, int) {}
void scd_pm_sprite_scaled(int, int, int, int, int, int, int, int, int, int, int, int) {}
void scd_pm_sprite_rotozoom(int, int, int, int, int, int, int, int, int, int, int, bool, int) {}
void scd_pm_rect(int, int, int, int, int, int, int, int) {}
void scd_pm_face(void *, unsigned int) {}
void scd_pm_tex_face(void *, int) {}
void scd_pm_draw3dscene(int) {}
void scd_pm_sky(int) {}
void scd_pm_copy_tile(int, int) {}
void scd_pm_stage_new() {}
#endif
bool plat_boot_menu() /* REV R4 */
{
#if SCD_PLANES
#if defined(SCD32X_START_LIST) && SCD32X_START_LIST == 0 && SCD32X_START_STAGE == 0
    return false; /* REV R4C: a disc that starts with the title screen starts the game itself (A + B + C + START: the
                     Options Menu) */
#else
    return SCD_DEVMENU != 0;
#endif
#else
    return false;
#endif
}
#if SCD32X_DRAWCART
static void draw_show(); // S7e (below)
#endif
void plat_present(const unsigned short *, int, int, int) SCD_HOT; /* R1V: SDRAM */
void plat_present(const unsigned short *, int, int, int)
{
#if SCD_PLANES
    if (scdPicture && pmReady) { /* REV R4C: the 32X picture mode */
        pm_present();
        presented++;
        return;
    }
#endif
#if SCD32X_DRAWCART
    draw_show(); /* S7e: the game's own picture; flip_wait paces at the vertical blank */
#if SCD_DRAW_DIAG
    { /* S7e7: one reading per second on line 10, in turn: Fnnn frames shown so far, Ennn not drawn / 64,
         D/C + line size (frames can take longer than a second: then one reading per frame) */
        static unsigned int secStart = 0, second = 0;
        if (!secStart)
            secStart = VBLANK_COUNT;
        if (VBLANK_COUNT - secStart >= 60) {
            unsigned int k = second++ % 3;
            if (k == 0)
                STATE(0xF000 | ((presented + 1) & 0xFFF));
            else if (k == 1)
                STATE(0xE000 | ((diagUntouched >> 6) > 0xFFF ? 0xFFF : (diagUntouched >> 6)));
            else
                STATE(((Engine.frameBuffer == plat_frame_target()) ? 0xD000 : 0xC000) | (GFX_LINESIZE & 0xFFF));
            secStart = VBLANK_COUNT;
        }
    }
#endif
#else
#if SCD_PLANES
    if (menuDrawn)
        menu_frame(); /* REV R4: the dev menu drew its text this frame (cart code: the menu needs no speed) */
    else if (planesOn)
        planes_frame(); /* REV R1 */
#endif
    unsigned int f = VBLANK_COUNT;
    while (VBLANK_COUNT == f) {
    } /* pace: at most one engine frame per vertical blank */
#if SCD_PLANES
    if (planesOn && !menuDrawn)
        sky_vblank(); /* REV R4B: the 32X sky's colours for the frame the 68000 shows from this vertical blank */
#endif
#endif
    presented++;
    /* S7d: no 4B10 - Kobo's Sub-CPU stops reprinting line 10 after it, and line 10 has to keep
       showing the scene changes (STATE:5Lnn, plat_stage_loaded) */
}
// S7e: the engine's renderer draws into the 32X frame buffer (the back buffer, always seen at
// 0x24000000): line table at 0, pixels from byte 0x200 in the engine's 328-pixel lines, 198 rows;
// then a black line (0x0400) for the rows above and below the picture
#define DRAW_ROWS 198
#define DRAW_TOP 13 /* (224 - 198) / 2 */
#define DRAW_PIXELS 0x100 /* words */
#define DRAW_BLACK (DRAW_PIXELS + 328 * DRAW_ROWS)
unsigned short *plat_frame_target() { return (unsigned short *)(SC_FB + DRAW_PIXELS); }
#if SCD32X_DRAWCART
#define DRAW_MARKER 0x0841 /* S7e4: written before each engine frame; still there = the engine did not draw it */
static void draw_show() /* convert to the 32X's 15-bit colours, line table, show (Kobo's splash format) */
{
    static int shown = 0;
    volatile unsigned short *fb = SC_FB;
    const int stride            = GFX_LINESIZE;
#if SCD_DRAW_DIAG
    {
        unsigned int n = 0; /* pixels the engine did not write since the marker fill */
        for (int y = 0; y < DRAW_ROWS; ++y) {
            volatile unsigned short *p = fb + DRAW_PIXELS + y * stride;
            for (int x = 0; x < 320; ++x) n += p[x] == DRAW_MARKER;
        }
        diagUntouched = n;
    }
#endif
    for (int y = 0; y < DRAW_ROWS; ++y) {
        volatile unsigned short *p = fb + DRAW_PIXELS + y * stride;
        for (int x = 0; x < 320; ++x) {
            unsigned short c = p[x];
            unsigned short o = (unsigned short)(((c & 0x1F) << 10) | ((c >> 1) & 0x3E0) | (c >> 11));
            p[x]             = o ? o : 0x0400; /* 0x0000 is see-through on the 32X (Kobo) */
        }
    }
    for (int i = 0; i < 320; ++i) fb[DRAW_BLACK + i] = 0x0400;
    for (int y = 0; y < 224; ++y) {
        int src = y - DRAW_TOP;
        fb[y]   = (unsigned short)((src >= 0 && src < DRAW_ROWS) ? DRAW_PIXELS + src * stride : DRAW_BLACK);
    }
    if (!shown) {
        shown = 1;
#if !SCD_DRAW_DIAG
        /* S7e3 (OpenJazz addendum, frame buffer rule 5; Kobo / OpenJazz at the splash): the Genesis
           display OFF when the game's picture appears - with it on behind the 32X, real hardware washes
           the picture out. CMD 52, COMM2 = 0; the diagnostics stay visible up to this moment. */
        *(volatile unsigned short *)0x20004022 = 0;  /* COMM2 */
        *(volatile unsigned short *)0x20004020 = 52; /* COMM0: the command */
        for (unsigned int n = 0; n < 800000u && *(volatile unsigned short *)0x20004020 != 0; ++n) {
            for (volatile int k = 0; k < 64; ++k) {
            } /* HW6: pause between COMM reads */
        }
#endif
        MARS_VDP_DISPMODE = (MARS_VDP_DISPMODE & 0x8000) | MARS_VDP_MODE_32K; /* Kobo's splash mode */
    }
    flip_wait();
#if SCD_DRAW_DIAG
    for (int y = 0; y < DRAW_ROWS; ++y) { /* the marker into the new back buffer, before the engine draws */
        volatile unsigned short *p = fb + DRAW_PIXELS + y * stride;
        for (int x = 0; x < 320; ++x) p[x] = DRAW_MARKER;
    }
#endif
}
#endif
// REV R4: the controller (pad 1). The 68000's vertical-blank handler reads both pads into its comm words (hw_md.s);
// the Sub-CPU answers SH2 command 48 with pad 1 in COMM8's high word (SEGA_CTRL_* bits, sub_main.c's fast path) -
// Kobo's pad path, unchanged. One request a frame, answered while the engine runs: each frame takes the answer to
// the previous frame's request (a frame late, as most Genesis games read their pads). COMM0 is one register: every
// other command waits for that answer first (comm_idle).
static bool padPending     = false;
static unsigned int padNow = 0;
static unsigned int padRaw = 0xF000; /* REV R4: the answer as it came (SEGA_CTRL_* bits; 0xF000 none) - the credits read X, Z */
static void pad_take() /* the answer: SEGA_CTRL_* -> the engine's PAD_* (a six-button pad's X, Y, Z as A, B, C) */
{
    unsigned int s = SC_COMM8_32 >> 16, p;
    padPending     = false;
    padRaw         = s;
    if ((s & 0xF000) == 0xF000) { /* SEGA_CTRL_NONE: no pad in port 1 */
        padNow = 0;
        return;
    }
    p = s & 0x0F; /* up, down, left, right */
    if (s & 0x0440)
        p |= PAD_A; /* A, X */
    if (s & 0x0210)
        p |= PAD_B; /* B, Y */
    if (s & 0x0120)
        p |= PAD_C; /* C, Z */
    if (s & 0x0080)
        p |= PAD_START;
    padNow = p;
}
static bool comm0_free() { return SC_COMM0 == 0 && SC_COMM0 == 0; } /* twice: a read during the 68000's write is undefined */
static bool musicInFlight = false; /* REV R4: a music command (45 / 54) sent, not waited for */
static void comm_idle()                                             /* COMM0 free for another command */
{
    for (unsigned int n = 0; n < 2000000u && !comm0_free(); ++n) sgb_pause();
    if (flrPost & 2)
        flr_answer(); /* REV R5H */
    if (padPending)
        pad_take();
    musicInFlight = false;
}
// ---------------------------------------------------------------- REV R4: music and sound effects
// Music: the game's tracks are CD audio tracks on the disc (tools/build_audio.py: the JP soundtrack and the past
// tracks, from the game's own files; engine/CDTracks.inc maps each file name - US names to the same tracks - to its
// track number and length). The Sub-CPU plays a track over and over (command 45) and stops (54); a track the game does
// not loop (the act's end, game over) is stopped after its length. The commands go out in the pad request's place,
// not waited for: no frame waits for the CD drive.
// Sound effects: the Sega CD's PCM chip, from the Sub-CPU (Kobo's path: KOBOSFX.BIN loaded once by command 53; an effect
// number in the upper byte of the pad request plays it). engine/SFXBank.inc maps the game's effect file names to the
// bank's numbers; each effect's PCM step comes from its sample rate and the chip's own clock (32,552 Hz at step 0x800),
// so it plays at the game's pitch. One effect a frame; up to 4 wait.
#if __has_include("../../engine/CDTracks.inc")
struct ScdTrack {
    const char *name;
    unsigned char track;
    unsigned short seconds;
};
#include "../../engine/CDTracks.inc" /* scdTracks[], scdTrackCount (tools/build_audio.py; game data - not published) */
#define SCD_HAVE_TRACKS 1
#else
#define SCD_HAVE_TRACKS 0
#endif
#if __has_include("../../engine/SFXBank.inc")
struct ScdSfx {
    const char *name;
    unsigned char id;
};
#include "../../engine/SFXBank.inc" /* scdSfxBank[], scdSfxBankCount */
#define SCD_HAVE_SFX 1
#else
#define SCD_HAVE_SFX 0
#endif
#if defined(CART_ED)
/* EDCD (OpenLara EDSAVE-4, console 26 Oct 2026): on the Mega EverDrive PRO an SH2's cart access while the 68000 holds
   RV = 1 is answered at once with garbage - a code fetch then kills the SH2.  For a command whose 68000 side holds
   RV = 1 the master waits here: SDRAM code (.sdtext), interrupts masked, no calls, no cart data - as OpenLara's
   cdCmdSafe / csSpin.  (The slave idles in the boot loader's SDRAM loop; both SH2s' interrupt handlers are the
   loader's, in SDRAM.)  Command 59: the save into the EverDrive's bank 31 (cd32x/sub_main.c, SCD_MODE1). */
static void ed_cmd_safe(unsigned short cmd) SCD_HOT_NOINLINE;
static void ed_cmd_safe(unsigned short cmd)
{
    unsigned int sr, masked;
    __asm__ __volatile__("stc sr,%0" : "=r"(sr));
    masked = sr | 0xF0u;
    __asm__ __volatile__("ldc %0,sr" : : "r"(masked));
    SC_COMM0 = cmd;
    for (unsigned int n = 0; n < 4000000u; ++n) {
        if (SC_COMM0 == 0 && SC_COMM0 == 0) /* twice: a read during the 68000's write is undefined */
            break;
        for (volatile int k = 0; k < 64; ++k) {
        } /* Kobo HW6: never hammer a COMM register */
    }
    __asm__ __volatile__("ldc %0,sr" : : "r"(sr));
}
#endif
#if defined(SCD_SDFX)
static void sdfx_music(unsigned short arg); /* (below: the sound core) */
static void sdfx_music_off();
#endif
static void sub_cmd(unsigned short cmd, unsigned short arg) /* a Sub-CPU command, waited for (45 play, 54 stop, 53 ...) */
{
#if defined(SCD_SDFX)
    if (cmd == 45) { /* SDFX: the track is a stream of the sound core's */
        sdfx_music(arg);
        return;
    }
    if (cmd == 54) {
        sdfx_music_off();
        return;
    }
#endif
#if defined(CART_ED)
    if (cmd == 59) { /* EDCD: the save goes into bank 31 with RV = 1 - the master waits in SDRAM (above) */
        comm_idle();
        SC_COMM2 = arg;
        ed_cmd_safe(cmd);
        return;
    }
#endif
    comm_idle();
    SC_COMM2 = arg;
    SC_COMM0 = cmd;
    for (unsigned int n = 0; n < 4000000u && !comm0_free(); ++n) sgb_pause();
}
static bool creditsMusic = false;                 /* a track the credits screen started may still play */
static unsigned short musicCmd = 0, musicArg = 0; /* the music command to send (0 none) */
static unsigned char musicTrack = 0;              /* the track playing (0 none) */
static unsigned int musicStopAt = 0;              /* the vertical blank a track the game does not loop ends at (0: loops) */
static unsigned char sfxMap[0x100];               /* the engine's effect number -> the bank's (0: none) */
static unsigned char sfxQueue[4], sfxQueued = 0;
static bool sfxBankLoaded = false;
#ifdef SCD_SFX_BANKS
/* REV R4D: the scenes' own banks (the Options Menu's STAGE SFX switch, scdSfxSwitch): the engine's effect number -> its
   name in scdSfxNames (0xFF: none); the bank's own number is looked up when it plays (scdSfxBankMap: KOBOSFX.BIN is bank
   0 - the switch off plays exactly R4C's numbers) */
static unsigned char sfxName[0x100];            /* (the name's index + 1; 0: none) */
static unsigned char sfxBank = 0;                 /* the bank in the PCM chip (0 KOBOSFX.BIN, n SFX<n>.BIN) */
#endif
#if defined(SCD_SDFX)
// ---------------------------------------------------------------- SDFX: the sound core
// The Mega EverDrive PRO's FPGA sound core (SDCard-DeepStorage: fpga/doomsfx kit 7 - the mega-pro.rbf beside the
// .32x - or the game's own core, which keeps its interface).  The SH2s cannot write the cart, so a command byte b is a
// READ of cart 0x3FFC00 + 2b, past the cache; the core's status words are at 0x3FFE00 ('SF', the kit, what plays).
//   Music: a track is MUS/MUSnn.BIN on the SD card (tools/sdfx_audio.py: stereo, 44,100 Hz), STREAMED - the 68000
//   has the cart's MCU copy it piece by piece into the cart's SRAM chip, a ring (commands 45 and 47, sdfx/md/
//   sonic_sd.c), and the core plays it from there.  sdfx_feed asks for the next pieces while the ring has room.
//   Effects: SFXBANK.BIN (every effect of the game, 22,050 Hz) in the cart's second memory chip (command 53, once);
//   an effect plays on one of the core's six voices at once - no queue, no frame's wait.
// No core (the .rbf is not beside the .32x): no sound, the game plays.
#ifndef SCD_SFX_BANKS
#error "SDFX: engine/SFXBank.inc with the effects' names (tools/build_audio.py) is needed"
#endif
#define FX_CART(o) (*(volatile unsigned short *)(0x22000000u + (o)))
#define FX_MUSIC_VOL 76  /* 0-127: the core's mix clamps - six voices and a track at full scale would crackle */
#define FX_SFX_VOL 44    /* a voice, 0-127 */
#define FX_SFX_PITCH 2048 /* the bank is at 22,050 Hz (1024 = 11,025 Hz) */
static inline void fx_b(int b) { (void)FX_CART(0x3FFC00 + 2 * b); }
static bool fx_there() { return FX_CART(0x3FFE00) == 0x5346 && FX_CART(0x3FFE02) >= 7 && FX_CART(0x3FFE02) < 64; }
static bool sdfxCore = false, sdfxAsked = false; /* the core is there (asked once) */
static bool sdfxStrm = false;                    /* a track streams */
static unsigned short sdfxArg = 0, sdfxRp = 0;   /* its command 45 argument; the core's place in the ring when last read */
static unsigned int sdfxFed = 0, sdfxUsed = 0;   /* bytes put into the ring, bytes the core took */
static unsigned int sdfxLoadVbl = 0;             /* the vertical blank the last scene load ended at */
static unsigned char sdfxVoice[6], sdfxNext = 0; /* the effect on each voice; the voice taken when all six play */
static bool sdfx_core()
{
    if (!sdfxAsked) {
        sdfxAsked = true;
        sdfxCore  = fx_there();
        if (sdfxCore)
            fx_b(0xC0), fx_b(0xE0); /* every voice and the music off (a reset: the core may still play) */
    }
    return sdfxCore;
}
static void sdfx_music_off()
{
    if (sdfx_core())
        fx_b(0xE0);
    sdfxStrm = false;
}
#define TTL_HOLD 47 /* vertical blanks from the ring filled to the track's start (the title's: plat_music_play) - R19: 17, the
                       2011 recording's, and half a second: the owner, on the console, 29 Dec: "it still feels early" */
#define HOLD_AT(n) ((unsigned char)(0x80u | ((VBLANK_COUNT + (n)) & 0x7Fu))) /* a time to wait for, never 0 */
static unsigned char musicHold = 0; /* 0, or the vertical blank (HOLD_AT) the track in the ring starts at */
static void sdfx_go() /* the core starts the track that is in the ring */
{
    fx_b(0xD0), fx_b(FX_MUSIC_VOL), fx_b((sdfxArg & 0x8000) ? 4 : 5); /* MUSIC: volume; flags - the stream, + loop */
    sdfxStrm = true;
}
static bool sdfx_start(unsigned short arg, bool now) /* arg: the track, bit 15 = it plays once */
{
    comm_idle();
    SC_COMM2    = (unsigned short)((arg & 0xBFFF) | (now ? 0x4000 : 0));
    SC_COMM12   = 0xFFFF;
    SC_COMM8_32 = 0;
    if (sd_cmd(45) < 0 || SC_COMM12 != 0)
        return false; /* not on the card */
    sdfxFed  = SC_COMM8_32;
    sdfxUsed = 0, sdfxRp = 0, sdfxArg = arg;
    if (musicHold) /* (held: the ring is filled now, sdfx_feed starts the track) */
        musicHold = HOLD_AT(TTL_HOLD);
    else
        sdfx_go();
    return true;
}
static void sdfx_music(unsigned short arg)
{
    if (!sdfx_core())
        return;
    sdfx_music_off();
    /* a track that starts with its scene (within half a second of the load): 128 KB into the ring first - the scene's
       first frames are long; one that starts in play: 32 KB (a few frames' time), the rest a piece at a time */
    sdfx_start(arg, VBLANK_COUNT - sdfxLoadVbl < 30u); /* (a track started with its scene: more loads may follow) */
}
static void sdfx_feed(int most) __attribute__((noinline));
static void sdfx_feed(int most) /* (COMM0 free, no pad request waiting) the stream's next pieces - 8 KB each */
{
    if (musicHold && ((VBLANK_COUNT - musicHold) & 0x7Fu) < 0x40u) {
        musicHold = 0;
        sdfx_go();
    }
    if (!sdfxStrm)
        return;
    if (!(FX_CART(0x3FFE04) & 0x100)) { /* the track ended */
        sdfxStrm = false;
        return;
    }
    const unsigned short rp = FX_CART(0x3FFE10); /* the ring's word the core fetches next, / 4 */
    sdfxUsed += (unsigned int)(unsigned short)(rp - sdfxRp) << 3;
    sdfxRp    = rp;
    int ahead = (int)(sdfxFed - sdfxUsed);
    if (ahead < -0x400) { /* the core is past what the ring holds (the game stood still for longer than that lasts;
                             its queue alone is up to 512 bytes ahead): the track from its start */
        const unsigned short arg = sdfxArg;
        sdfx_music_off();
        sdfx_start(arg, false);
        return;
    }
    int n = ahead < 0x10000 ? 4 : ahead < 0x40000 ? 2 : 1;
    if (n > most)
        n = most;
    for (int k = 0; k < n; ++k) {
        if (ahead > 0x80000 - 0x8000)
            return;
        SC_COMM8_32 = 0;
        if (sd_cmd(47) < 0)
            return;
        const unsigned int v = SC_COMM8_32 & 0xFFFF;
        if (!v)
            return; /* the file's end (a track that plays once), or the card failed */
        sdfxFed += v;
        ahead += (int)v;
    }
}
static void sdfx_sfx(int id) /* effect id (the bank's entry, 1-126) on a voice now */
{
    const unsigned short act = FX_CART(0x3FFE04); /* bits 0-5: the voices that play */
    int v = -1;
    for (int i = 0; i < 6; ++i)
        if (sdfxVoice[i] == id && (act >> i & 1)) { /* the same effect again: its voice starts again */
            v = i;
            break;
        }
    for (int i = 0; v < 0 && i < 6; ++i)
        if (!(act >> i & 1))
            v = i;
    if (v < 0) {
        v = sdfxNext;
        if (++sdfxNext >= 6)
            sdfxNext = 0;
    }
    sdfxVoice[v] = (unsigned char)id;
    fx_b(0x80 | v), fx_b(id), fx_b(FX_SFX_VOL), fx_b(FX_SFX_VOL); /* PLAY: the sound, left, right, */
    fx_b(FX_SFX_PITCH >> 7), fx_b(FX_SFX_PITCH & 127), fx_b(0), fx_b(0); /* pitch, no muffle, no reverb */
}
#endif
static bool name_is(const char *a, const char *b) /* the same name, any case */
{
    for (;; ++a, ++b) {
        char x = *a, y = *b;
        if (x >= 'a' && x <= 'z')
            x = (char)(x - 32);
        if (y >= 'a' && y <= 'z')
            y = (char)(y - 32);
        if (x == '\\')
            x = '/';
        if (y == '\\')
            y = '/';
        if (x != y)
            return false;
        if (!x)
            return true;
    }
}
static void music_send(unsigned short cmd, unsigned short arg) /* the latest wins (a stop after a play: nothing plays) */
{
    musicCmd = cmd;
    musicArg = arg;
#if defined(SCD_SDFX)
    musicHold = 0; /* (a command held back is replaced by this one) */
#endif
}
void plat_music_play(const char *name, int loop, unsigned int)
{
#if SCD_HAVE_TRACKS
    for (int i = 0; i < scdTrackCount; ++i)
        if (name_is(name, scdTracks[i].name)) {
#if defined(SCD_SDFX)
            /* (bit 15: it plays once; bit 13: the US soundtrack's file - Data/Music/US/..., the card's MUSU/) */
            music_send(45, (unsigned short)(scdTracks[i].track | (loop ? 0 : 0x8000) |
                                            (name[11] == 'U' && name[12] == 'S' && name[13] == '/' ? 0x2000 : 0)));
            /* The title. On the owner's recording of the 2011 game Sonic's turn begins 16 frames before the white
               flash and the music is heard 7 frames into it (9 before the flash). The script asks for the track
               while the picture still stands, before the turn: the track is opened and its ring filled then (the
               68000 stops both SH2s for that: no stall in the turn), and the core starts it TTL_HOLD vertical
               blanks later (sdfx_feed). */
            if (activeStageList == STAGELIST_PRESENTATION && stageListPosition == 0)
                musicHold = HOLD_AT(60);
#else
            music_send(45, scdTracks[i].track);
#endif
            musicTrack  = scdTracks[i].track;
            musicStopAt = loop ? 0 : (VBLANK_COUNT + 60u * scdTracks[i].seconds + 30u) | 1u;
            return;
        }
#endif
    plat_music_stop(); /* a track the disc does not have: silence */
}
void plat_music_stop()
{
    if (musicTrack || musicCmd == 45) {
        music_send(54, 0);
        musicTrack  = 0;
        musicStopAt = 0;
    }
}
void plat_sfx_loaded(int sfx, const char *name, int, int, int, int) /* the engine loaded effect number sfx (its file name) */
{
    if (sfx < 0 || sfx >= 0x100)
        return;
    sfxMap[sfx] = 0;
#ifdef SCD_SFX_BANKS
    sfxName[sfx] = 0;
    for (int i = 0; i < SCD_SFX_NAMES; ++i)
        if (name_is(name, scdSfxNames[i])) {
            sfxName[sfx] = (unsigned char)(i + 1);
            break;
        }
#endif
#if SCD_HAVE_SFX
    for (int i = 0; i < scdSfxBankCount; ++i)
        if (name_is(name, scdSfxBank[i].name)) {
            sfxMap[sfx] = scdSfxBank[i].id;
            break;
        }
#endif
}
static void audio_before_load() /* REV R4: a scene load reads the CD - the drive stops playing; the effects' bank, once */
{
    musicCmd = 0;
    if (musicTrack || musicInFlight || creditsMusic) {
        sub_cmd(54, 0);
        musicTrack = 0, musicStopAt = 0, creditsMusic = false;
    }
#if defined(SCD_SDFX)
    if (!sfxBankLoaded && sdfx_core()) { /* SDFX: SFXBANK.BIN -> the sound core's memory, once; COMM12 = 1 there */
        SC_COMM12 = 0;
        sub_cmd(53, 0);
        sfxBankLoaded = SC_COMM12 == 1;
        STATE(sfxBankLoaded ? 0x5C18 : 0x5C19);
    }
    if (sdfxCore)
        fx_b(0xC0); /* every voice off: a new scene */
    sfxQueued = 0;
    return;
#endif
    if (!sfxBankLoaded) {
        SC_COMM12 = 0;
        sub_cmd(53, 0); /* KOBOSFX.BIN -> the PCM chip; COMM12 = the number of effects */
        sfxBankLoaded = SC_COMM12 > 0 && SC_COMM12 < 32;
        STATE(sfxBankLoaded ? 0x5C18 : 0x5C19); /* line 10: the effects are in (5C18) / not on the disc (5C19) */
    }
#ifdef SCD_SFX_BANKS
    /* REV R4D: the STAGE SFX switch on - the scene's own bank (SFX<n>.BIN); off, or the scene has none: KOBOSFX.BIN. A
       bank that does not load leaves the chip as it was (sub_main.c pcm_load): the bank before it plays on */
    int want = 0;
    if (scdSfxSwitch && activeStageList >= 0 && activeStageList < 4 && stageListPosition >= 0 && stageListPosition < 0x80)
        want = scdSfxScene[activeStageList][stageListPosition];
    if (want >= SCD_SFX_BANKS)
        want = 0;
    if (sfxBankLoaded && want != sfxBank) {
        SC_COMM12 = 0;
        sub_cmd(53, (unsigned short)want); /* the bank -> the PCM chip; COMM12 = its number of effects (0: not loaded) */
        if (SC_COMM12 > 0 && SC_COMM12 < 64)
            sfxBank = (unsigned char)want;
        else
            STATE(0x5C1A); /* line 10: the bank did not load */
    }
#endif
    sfxQueued = 0;
}
#if defined(SCD_SDFX)
/* The Options Menu's cursor moved: the game's MenuButton effect from the sound core (the bank's entry 22) in the same
   frame as the row lights up. With DEBUG MODE on, the 32X's own sound too - a short burst on its PWM, which goes
   through none of the cart: on a recording the row's change, the 32X's click and the cart's click show where a delay
   is (the owner, 27 Dec 2026: "the sound effects are a few seconds late" - not so in the emulator). */
void plat_menu_tick()
{
    if (sfxBankLoaded)
        sdfx_sfx(22);
}
#else
void plat_menu_tick() {}
#endif
void plat_sfx_play(int sfx, int)
{
    if (sfx < 0 || sfx >= 0x100 || !sfxBankLoaded)
        return;
#if defined(SCD_SDFX)
    if (sfxName[sfx] && sfxName[sfx] < 127) /* SDFX: the bank's entry is the name's number - on a voice at once */
        sdfx_sfx(sfxName[sfx]);
    return;
#endif
#ifdef SCD_SFX_BANKS
    const int n            = sfxName[sfx]; /* REV R4D */
    const unsigned char id = n && n <= SCD_SFX_NAMES ? scdSfxBankMap[sfxBank][n - 1] : 0;
#else
    const unsigned char id = sfxMap[sfx];
#endif
    if (!id)
        return;
    for (int i = 0; i < sfxQueued; ++i)
        if (sfxQueue[i] == id)
            return; /* already waiting */
    if (sfxQueued < 4)
        sfxQueue[sfxQueued++] = id;
}
// ---------------------------------------------------------------- REV R4C: the game's saves in the backup RAM
// MicroNut99's option 2: the Sub-CPU keeps the file SONICCD32X_ (512 bytes) - command 56 reads it into its buffer, 57
// gives one word of the buffer (COMM2 = index, the answer in COMM8), 58 puts one (COMM8 = the value), 59 writes the
// buffer back as the file (cd32x/sub_main.c, Kobo's K36 commands; no new command). The words: cd32x/engine/scd_save.h.
// A save the same as the last one written is not written again (the scripts save at every act's end).
#include "scd_save.h"
#if SCD_SAVE_FILES == 2
/* SONIC REV R6: the two files (engine/scd_save.h, cd32x/sub_main.c).  File 0 is the progress and is written whenever
   it changes; file 1 is the time attack table and is written only when the records change, so a backup RAM that
   cannot take the records still keeps the progress.  A version-1 file (one 8-block file, every slot) is read once and
   written back as the two - nobody loses a save to the new layout. */
static unsigned int saveLastSum[SCD_SAVE_FILES] = {0, 0}; /* FNV-1a of each file's words as last read or written */
static unsigned int save_fnv_n(const uint16_t *w, int n)
{
    unsigned int h = 0x811C9DC5u;
    for (int i = 0; i < n; ++i) h = (h ^ w[i]) * 0x01000193u;
    return h | 1u;
}
static unsigned int save_settle() /* COMM0 free and the pad's answer taken: COMM8 carries the save's words now */
{
    /* REV R4C: the loader's sampler off while the words go through COMM8 / COMM12 - the scenes' start-up scripts read
       the save during the stage load (the menu's: ProcessStartupObjects), while it samples (plat_stage_loading turns it
       on): a sample between the Sub-CPU's answer and its reading here garbled a word or COMM12 (the review). Two
       vertical blanks: a sample posted just now is written before the first command. The caller turns it back on. */
    unsigned int was = scd_sampling_now();
    if (was) {
        scd_sampling(0);
        for (int k = 0; k < 2; ++k) {
            unsigned int f = VBLANK_COUNT;
            while (VBLANK_COUNT == f) {
            }
        }
    }
    comm_idle();
    if (padPending)
        pad_take();
    musicInFlight = false;
    return was;
}
static int save_read_f(int file, uint16_t *w, int first, int last) /* words first..last-1 of file `file` */
{
    if (first == 0) {
        SC_COMM12 = 0;
        sub_cmd(56, (unsigned short)file); /* the file into the Sub-CPU's buffer: COMM12 1 = there */
        if (SC_COMM12 != 1)
            return 0;
    }
    for (int i = first; i < last; ++i) {
        sub_cmd(57, (unsigned short)i);
        w[i] = (uint16_t)(SC_COMM8_32 >> 16);
    }
    return 1;
}
static int save_write_f(int file, const uint16_t *w, int n)
{
    for (int i = 0; i < n; ++i) {
        SC_COMM8_32 = (unsigned int)w[i] << 16;
        sub_cmd(58, (unsigned short)i);
    }
    SC_COMM12 = 0;
    sub_cmd(59, (unsigned short)file); /* the buffer -> the file: COMM12 1 = written */
    return SC_COMM12 == 1;
}
int plat_save_read()
{
    uint16_t w[SCD_SAVE_V1_WORDS];                       /* big enough for a version-1 file too */
    unsigned int sampling = save_settle();
    int got = 0, migrate = 0;
    if (save_read_f(0, w, 0, SCD_SAVE_WORDS)) {
        if (w[0] == SCD_SAVE_MAGIC && w[1] == 1) {       /* a version-1 file: the rest of it, then every slot */
            if (save_read_f(0, w, SCD_SAVE_WORDS, SCD_SAVE_V1_WORDS) && scd_save_unpack_v1(w, saveRAM))
                got = migrate = 1;
        } else if (scd_save_unpack_f(0, w, saveRAM)) {
            got                = 1;
            saveLastSum[0]     = save_fnv_n(w, SCD_SAVE_WORDS);
            uint16_t t[SCD_SAVE_WORDS_T];
            if (save_read_f(1, t, 0, SCD_SAVE_WORDS_T) && scd_save_unpack_f(1, t, saveRAM))
                saveLastSum[1] = save_fnv_n(t, SCD_SAVE_WORDS_T); /* no records yet: the slots keep their defaults */
        }
    }
    if (sampling)
        scd_sampling(1);
    if (migrate) {
        STATE(0x5C56);                                   /* a version-1 save carried over to the two files */
        plat_save_write();                               /* both files, from the slots just read */
    }
    return got;
}
int plat_save_write()
{
    uint16_t w[SCD_SAVE_WORDS_T];
    int ok = 1;
    unsigned int sampling = 0;
    for (int file = 0; file < SCD_SAVE_FILES; ++file) {
        const int n = scd_save_words_of(file);
        scd_save_pack_f(file, saveRAM, w);
        const unsigned int h = save_fnv_n(w, n);
        if (h == saveLastSum[file])
            continue;                                    /* the same as the file: nothing to write */
        if (!sampling)
            sampling = save_settle() ? 2 : 1;
        if (save_write_f(file, w, n)) {
            saveLastSum[file] = h;
        } else {
            STATE((unsigned short)(0x5C50 + file));      /* 5C50 the progress, 5C51 the records: NOT written */
            if (file == 0)
                ok = 0;                                  /* the records failing leaves the progress as it was */
        }
    }
    if (sampling == 2)
        scd_sampling(1);
    return ok;
}
#else
static unsigned int saveLastSum = 0; /* FNV-1a of the words last read or written (0: none yet) */
static unsigned int save_fnv(const uint16_t *w)
{
    unsigned int h = 0x811C9DC5u;
    for (int i = 0; i < SCD_SAVE_WORDS; ++i) h = (h ^ w[i]) * 0x01000193u;
    return h | 1u;
}
static unsigned int save_settle() /* COMM0 free and the pad's answer taken: COMM8 carries the save's words now */
{
    /* REV R4C: the loader's sampler off while the words go through COMM8 / COMM12 - the scenes' start-up scripts read
       the save during the stage load (the menu's: ProcessStartupObjects), while it samples (plat_stage_loading turns it
       on): a sample between the Sub-CPU's answer and its reading here garbled a word or COMM12 (the review). Two
       vertical blanks: a sample posted just now is written before the first command. The caller turns it back on. */
    unsigned int was = scd_sampling_now();
    if (was) {
        scd_sampling(0);
        for (int k = 0; k < 2; ++k) {
            unsigned int f = VBLANK_COUNT;
            while (VBLANK_COUNT == f) {
            }
        }
    }
    comm_idle();
    if (padPending)
        pad_take();
    musicInFlight = false;
    return was;
}
static int save_read(uint16_t *w)
{
    SC_COMM12 = 0;
    sub_cmd(56, 0); /* the file into the Sub-CPU's buffer: COMM12 1 = there */
    if (SC_COMM12 != 1)
        return 0;
    for (int i = 0; i < SCD_SAVE_WORDS; ++i) {
        sub_cmd(57, (unsigned short)i);
        w[i] = (uint16_t)(SC_COMM8_32 >> 16);
    }
    return 1;
}
int plat_save_read()
{
    uint16_t w[SCD_SAVE_WORDS];
    unsigned int sampling = save_settle();
    int ok                = save_read(w);
    if (sampling)
        scd_sampling(1);
    if (!ok || !scd_save_unpack(w, saveRAM))
        return 0; /* no file, or not a save of this version: the game starts a new one */
    saveLastSum = save_fnv(w);
    return 1;
}
int plat_save_write()
{
    uint16_t w[SCD_SAVE_WORDS];
    scd_save_pack(saveRAM, w);
    unsigned int h = save_fnv(w);
    if (h == saveLastSum)
        return 1; /* the same as the file: nothing to write */
    unsigned int sampling = save_settle();
    for (int i = 0; i < SCD_SAVE_WORDS; ++i) {
        SC_COMM8_32 = (unsigned int)w[i] << 16;
        sub_cmd(58, (unsigned short)i);
    }
    SC_COMM12 = 0;
    sub_cmd(59, 0); /* the buffer -> the file: COMM12 1 = written */
    int ok = SC_COMM12 == 1;
    if (sampling)
        scd_sampling(1);
    if (!ok)
        return 0;
    saveLastSum = h;
    return 1;
}
#endif
#if SCD_DEMO_PAD
// REV R1 test disc: the PC check's pad (tools/run_md_check.sh) - after 4 s, every 4 s: spin dash
// (hold down, press C, release), run right 3 s with one jump - so Sonic moves and the camera scrolls.
// REV R4: it plays only while the dev menu's DEMO PAD switch is on (scdDemoPad), from the stage's start, until a
// button is pressed on the controller.
static unsigned int demo_pad()
{
    unsigned int ms = (presented - scdDemoFrom) * 1000 / 60;
    if (ms < 4000)
        return 0;
    unsigned int t = (ms - 4000) % 4000;
    if (t < 150) return PAD_DOWN;
    if (t < 300) return PAD_DOWN | PAD_C;
    if (t < 900) return PAD_DOWN;
    if (t < 2400) return PAD_RIGHT;
    if (t < 2700) return PAD_RIGHT | PAD_C;
    if (t < 3900) return PAD_RIGHT;
    return 0;
}
#endif
unsigned int plat_pad() SCD_HOT; /* R1W: SDRAM */
/* REV R4D: a picture of the 32X picture mode can take 10 vertical blanks or more (the menus: 3-4 pictures a second), and
   the engine asks for the pad once a frame - a short press between two frames was lost (the menus seemed not to react).
   While the picture mode draws, each draw call asks for the pad again once a vertical blank (command 48 alone: no sound,
   no music command - those wait for plat_pad); what was down goes to the next frame's pad too */
static unsigned int padLatch = 0, padPollVbl = 0;
static void pad_service()
{
#if SCD_FPGA
    ssx_post_floor(); /* SONIC CD32X FPGA: FRAME at the picture's first draw (every draw call comes through here) */
#endif
    if (VBLANK_COUNT == padPollVbl)
        return;
    padPollVbl = VBLANK_COUNT;
    if (padPending && comm0_free()) {
        pad_take();
        padLatch |= padNow;
    }
    if (!padPending && !musicInFlight && !musicCmd && comm0_free()) {
#if defined(SCD_SDFX)
        sdfx_feed(1); /* SDFX: the music's next piece (a picture can take many vertical blanks) */
#endif
        SC_COMM0   = 48;
        padPending = true;
    }
}
unsigned int plat_pad()
{
    if (padPending && comm0_free())
        pad_take();
    const unsigned int latched = padLatch; /* REV R4D */
    padLatch                   = 0;
    if (musicInFlight && comm0_free())
        musicInFlight = false;
    if (musicStopAt && (int)(VBLANK_COUNT - musicStopAt) >= 0) /* REV R4: a track the game does not loop has ended */
        plat_music_stop();
    if (!padPending && !musicInFlight && comm0_free()) {
#if defined(SCD_SDFX)
        if (musicCmd) { /* SDFX: the music's command to the sound core, now (sub_cmd: 45 and 54 are the core's) */
            const unsigned short c = musicCmd, a = musicArg;
            musicCmd = 0;
            sub_cmd(c, a);
        }
        sdfx_feed(4); /* the stream's next pieces (and a held track's command set: sent next frame, above) */
        if (0) {
#else
        if (musicCmd) { /* REV R4: a music command in the request's place this frame */
#endif
            SC_COMM2      = musicArg;
            SC_COMM0      = musicCmd;
            musicCmd      = 0;
            musicInFlight = true;
        }
        else {
            unsigned int fx = 0;
            if (sfxQueued) { /* REV R4: the next sound effect in the request's upper byte */
                fx = sfxQueue[0];
                for (int i = 1; i < sfxQueued; ++i) sfxQueue[i - 1] = sfxQueue[i];
                sfxQueued--;
            }
            SC_COMM0   = (unsigned short)(48 | fx << 8);
            padPending = true;
        }
    }
#if SCD_PLANES && SCD_DEVMENU
    if ((padNow & (PAD_A | PAD_B | PAD_C | PAD_START)) == (PAD_A | PAD_B | PAD_C | PAD_START) && Engine.gameMode == ENGINE_MAINGAME)
        Engine.gameMode = ENGINE_INITDEVMENU; /* REV R4: A + B + C + START - back to the dev menu */
#endif
#if SCD_DEMO_PAD
    static unsigned int padHeld = 0; /* the buttons held last frame */
    unsigned int pressed        = padNow & ~padHeld;
    padHeld                     = padNow;
    if (scdDemoPad && Engine.gameMode == ENGINE_MAINGAME) {
        if (!pressed)
            return demo_pad();
        scdDemoPad = 0; /* a button pressed in a stage: the controller from now on (the menu's own presses do not count) */
    }
#endif
    return padNow | latched;
}
#if SCD_PLANES
// REV R1: each drawn layer slot's scroll (DrawHLineScrollLayer) - layer 0 (the foreground) for
// plane A, the first other layer for plane B (two background layers at once: no record)
unsigned short *plat_layer_begin(int slot, int layer, int tileYPos, unsigned short *frame) SCD_HOT; /* R1W: SDRAM */
unsigned short *plat_layer_begin(int slot, int layer, int tileYPos, unsigned short *frame)
{
    if (scdPicture) { /* REV R4C: the 32X picture mode draws the layer (plat_layer_end) */
        if (slot >= 0 && slot < 4)
            pmTileY[slot] = tileYPos;
        return frame;
    }
    if (slot >= 0 && slot < 4) {
        slotUsed[slot]  = true;
        slotLayer[slot] = (unsigned char)layer;
        if (layer == 0)
            tileYA = tileYPos;
        else if (frameBg < 0) {
            frameBg = layer;
            tileYB  = tileYPos;
        }
    }
    return frame;
}
void plat_layer_line(int slot, int line, int x)
{
    if (slot < 0 || slot >= 4 || line < 0 || line >= SCREEN_YSIZE)
        return;
    if (slotLayer[slot] == 0)
        xA[line] = x;
    else if (slotLayer[slot] == frameBg)
        xB[line] = x;
}
void plat_layer_end(int slot)
{
    if (scdPicture)
        pm_layer_end(slot); /* REV R4C */
}
int *plat_layer_lines(int slot) SCD_HOT; /* R1W: SDRAM */
int *plat_layer_lines(int slot) /* R1T: as plat_layer_line - layer 0 into xA, the frame's background layer into xB */
{
    if (scdPicture)
        return pmSkip ? 0 : pmLines; /* REV R4C: the 32X picture mode's (plat_layer_end); R5H: none in a frame not drawn
                                        (the engine then skips the lines' arithmetic) */
    if (slot < 0 || slot >= 4)
        return 0;
    if (slotLayer[slot] == 0)
        return xA;
    if (slotLayer[slot] == frameBg)
        return xB;
    return 0; /* a second background layer: no record this frame (planes_frame) - its lines are not used */
}
// REV R3: an engine sprite draw call -> the act's sprite list (md/md_sprites.c). The draw lists after the stage's
// last front tile layer are in front of it (priority bit); the others behind, as DrawStageGFX draws them.
void plat_sprite(int kind, int sheet, int sx, int sy, int w, int h, int x, int y, int dir, int rot, int px, int py) SCD_HOT;
void plat_sprite(int kind, int sheet, int sx, int sy, int w, int h, int x, int y, int dir, int rot, int px, int py)
{
    if (!planesOn || !sprites.pack)
        return;
    int last = -1;
    for (int t = 3; t >= 0 && t >= tLayerMidPoint; --t)
        if (activeTileLayers[t] < LAYER_COUNT) {
            last = t;
            break;
        }
    static const int after[4] = { 1, 2, 3, 5 }; /* the first draw list after tile slot 0, 1, 2, 3 */
    mds_sprite(&sprites, kind, sheet, sx, sy, w, h, x, y, dir, rot, px, py, last < 0 || scdDrawLayer >= after[last]);
}
#else
void plat_sprite(int, int, int, int, int, int, int, int, int, int, int, int) {}
unsigned short *plat_layer_begin(int, int, int, unsigned short *frame) { return frame; }
void plat_layer_line(int, int, int) {}
void plat_layer_end(int) {}
int *plat_layer_lines(int) { return 0; }
#endif
void plat_log(const char *) {} // S7c: the 32X layer stays blank during normal running (OpenLara); errors only
void plat_fatal(const char *text)
{
    char t[16];
    int i = 0;
    for (; i < 13 && text[i]; ++i) t[i] = text[i];
    t[i] = 0;
    STATE(0x5CE5);
#if SCD_PLANES
    splash_fail(); /* REV R4B: the Genesis text on (line 10) */
    if (planesOn) { /* REV R1: the record area held the planes' records - the box from scratch */
        planesOn    = false;
        statusReady = false;
    }
#endif
    scd_status(1, t, PX_RED);
    for (;;) {
    }
}
bool plat_running() { return true; }

// the stage's console cart image ("SCCB" v2): part k at its header offset
void *plat_cart_data(int kind)
{
    const unsigned char *img = CART_STAGE;
    const unsigned int *h    = (const unsigned int *)img;
    if (h[0] != 0x53434342u || h[1] != 2 || kind < 0 || (unsigned)kind >= h[2])
        plat_fatal("CART IMG BAD");
    return (void *)(img + h[3 + 5 * kind]);
}
// REV R4: the scene's own scripts as native code: the image's part 18, when it has one (engine/Script.cpp binds it if
// it was linked against this engine and made from this bytecode)
const void *plat_native_blob()
{
    const unsigned int *h = (const unsigned int *)CART_STAGE;
    if (h[0] != 0x53434342u || h[1] != 2 || h[2] <= SCD_CART_NATIVE || h[3 + 5 * SCD_CART_NATIVE + 1] == 0)
        return (const void *)0;
    return CART_STAGE + h[3 + 5 * SCD_CART_NATIVE];
}
unsigned int plat_engine_sum() /* FNV-1a over the engine image's 32-bit words (its length: the boot record), once */
{
    static unsigned int sum = 0;
    static bool done        = false;
    if (!done) {
#if defined(SCD_SDFX)
        const unsigned int *p = (const unsigned int *)scd_image_start;
#else
        const unsigned int *p = (const unsigned int *)0x02000000;
#endif
        unsigned int n = SCD_BOOT_RECORD[1] / 4, h = 0x811C9DC5u;
        for (unsigned int i = 0; i < n; ++i) h = (h ^ p[i]) * 0x01000193u;
        sum  = h;
        done = true;
    }
    return sum;
}
// S7d: the scene's cart image. Every scene image has the same part offsets (tools/build_game_data.py)
// - the engine bound them at start-up - so a scene change only replaces the contents at 0x080000.
// The load itself runs in the boot loader's resident routine in SDRAM (Kobo's CMD 46 copies with RV
// set: the SH2 cannot read the cart - where this code runs - meanwhile).
typedef int (*ScdLoadFile)(unsigned short number, unsigned int *bytes);
static unsigned int firstOffsets[32];
static bool haveOffsets = false;
static void scene_stop(unsigned short code, const char *what, unsigned int file)
{
    char t[16], *p = t;
#if SCD_PLANES
    splash_fail(); /* REV R4B: the Genesis text on (line 10) */
#endif
    STATE(code);
    while (*what) *p++ = *what++;
    hex(p, file, 3);
    scd_status(1, t, PX_RED);
    for (;;) {
    }
}
#if SCD_SCENE_CHECK
static uint16_t cart_scene16(uint32_t off) /* S7d2: CartRead16's own types (uint32_t = unsigned long on the SH2) */
{
    if ((off & 0xFFFF) == 0)
        STATE(0x5800 | (off >> 16)); /* R1D: line 10 58nn = the image check is reading at 0x080000 + nn * 64 KB */
    return *(volatile uint16_t *)(0x22080000 + off);
}
#endif
static unsigned int scene_file() /* the disc file of the scene the engine is about to load */
{
    unsigned int file = 0x100 + ((unsigned int)activeStageList << 8) + (unsigned int)stageListPosition + player_files();
#if defined(SCD32X_START_LIST)
    /* R1Q: no double load. The boot stack loads disc file 0x100 ("L0S000.IMG") as the first scene image. On a
       disc that starts in another scene, that file holds the START scene's image instead (game data, see
       docs/R1_NOTES.md), so the start scene IS file 0x100 and the engine finds it already in the cart; the
       title, if it is ever asked for, takes the start scene's number. Boot stack unchanged. */
    {
        unsigned int startFile = 0x100 + ((unsigned int)SCD32X_START_LIST << 8) + (unsigned int)SCD32X_START_STAGE;
        if (file == startFile)
            file = 0x100;
        else if (file == 0x100)
            file = startFile;
    }
#endif
    return file;
}
/* REV R4: a scene change loads only the chunks of the new image that differ from the image in the cart. Every image's
   header has two CRCs for each of its 32 KB chunks ("SCHK" after the part table, tools/build_game_data.py): the SH2
   keeps the cart image's list, loads the new image's chunk 0 (its header), compares, and loads only the chunks whose
   CRCs differ - Sonic's and Tails's Palmtree Panic 1 differ in 7 of 34 besides the header (R4A's images; another zone:
   about 24). The loads run in SDRAM (SCD_HOT): while the
   Sub-CPU's command 46 writes the cart through the 68000, which holds the cart meanwhile, the SH2 must not read the
   cart - neither code nor data - so the chunk list is in SDRAM too. The same commands as the boot loader's resident
   routine (sh2_engboot.c scd_load_file), which loads whole files (the act files still go through it). */
#define SCD_CHUNKS_MAX 96
#define SCHK_MAGIC 0x5343484Bu /* "SCHK" */
/* the cart image's CRCs, kept while chunk 0 is replaced: in the frame buffer's record area (no plane records while a
   scene loads; after the dev menu's two text copies) - 768 bytes of SDRAM spared */
#define oldHash ((volatile unsigned int *)0x24002C00)
static unsigned short loadList[SCD_CHUNKS_MAX];
static int loadCount;
static unsigned int loadLen;
static int sd_cmd(unsigned short cmd) SCD_HOT_NOINLINE; /* COMM0 = cmd, until the Sub-CPU is done; -1: no answer */
static int sd_cmd(unsigned short cmd)
{
    SC_COMM0 = cmd;
    for (unsigned int n = 0; n < 800000u; ++n) {
        if (SC_COMM0 == 0 && SC_COMM0 == 0) /* twice: a read during the 68000's write is undefined */
            return 0;
        for (volatile int k = 0; k < 64; ++k) {
        } /* Kobo HW6: never hammer a COMM register */
    }
    return -1;
}
static int sd_cmd_long(unsigned short cmd) SCD_HOT_NOINLINE; /* REV R4C: a run of chunks - waited for until done (no
                                                                limit: another command while the Sub-CPU works would
                                                                garble both); 0 */
static int sd_cmd_long(unsigned short cmd)
{
    SC_COMM0 = cmd;
    while (SC_COMM0 != 0 || SC_COMM0 != 0) { /* twice: a read during the 68000's write is undefined */
        for (volatile int k = 0; k < 64; ++k) {
        } /* Kobo HW6: never hammer a COMM register */
    }
    return 0;
}
static int sd_open_first(unsigned short number) SCD_HOT_NOINLINE; /* open the file, its chunk 0 into the cart */
static int sd_open_first(unsigned short number)
{
    SC_COMM2 = number;
    if (sd_cmd(38) < 0)
        return -2;
    unsigned int len = SC_COMM8_32;
    if ((int)len <= 0)
        return -1; /* not on the disc: nothing copied */
    loadLen     = len;
    SC_COMM8_32 = len;
    SC_COMM2    = 0;
    SC_COMM12   = 0; /* the Sub-CPU replies 0 = chunk verified */
    if (sd_cmd(46) < 0)
        return -2;
    return SC_COMM12 != 0;
}
/* REV R4C - FAST LOAD (as the boot loader's scd_load_file, cd32x/sh2_engboot.c): the listed chunks go in runs - up to
   SCD_CHUNK_RUN consecutive chunks (a chunk of the old image between two listed ones is taken along: reading 32 KB
   again costs less than another seek) in one Sub-CPU command 46 with COMM2 = first | (more) << 8: one CD read, no
   read-back; its answer, a checksum of what it read (COMM8), is compared with the cart here (the loader's
   scd_cart_sum, SDRAM: boot record [8]). A mismatch: the run again chunk by chunk, the old verified way. Cart code from
   here (REV R4C, not SDRAM): the SH2 must not touch the cart only WHILE a command 46 runs - sd_cmd (SDRAM) waits for it
   to finish, and its caller runs on after that. */
#if defined(SCD_SDFX)
#define SCD_CHUNK_RUN 16 /* SDFX: one copy by the cart's MCU - 512 KB, a tenth of a second */
#else
#define SCD_CHUNK_RUN 4 /* the Sub-CPU's CHUNK_RUN_MAX (its 128 KB Word RAM bank) */
#endif
typedef unsigned int (*ScdCartSum)(unsigned int at, unsigned int bytes);
static int sd_load_one(unsigned int c) /* the old way: one chunk, verified by the Sub-CPU; -2 no answer, 1 bad */
{
    SC_COMM8_32 = loadLen;
    SC_COMM2    = (unsigned short)c;
    SC_COMM12   = 0;
    if (sd_cmd(46) < 0)
        return -2;
    return SC_COMM12 != 0;
}
static int sd_load_list(unsigned int cartAt) /* the listed chunks of the file at cartAt; the number not verified, -2: no
                                                answer */
{
    int bad                = 0;
    unsigned int sumBase   = SCD_BOOT_RECORD[8]; /* the loader's scd_cart_sum, [9] 'SUM1' (an R4B loader: neither - the
                                                    old way only) */
    ScdCartSum cartSum = (SCD_BOOT_RECORD[9] == 0x53554D31u && sumBase >= 0x06000000u && sumBase < 0x06002000u) ? (ScdCartSum)sumBase
                                                                                                             : (ScdCartSum)0;
    for (int i = 0; i < loadCount;) {
        unsigned int first = loadList[i], last = first;
        int j = i + 1;
        while (j < loadCount && loadList[j] <= last + 2u && loadList[j] < first + SCD_CHUNK_RUN) last = loadList[j++];
        bool ok = false;
#if defined(SCD_SDFX)
        { /* SDFX: the run in one command - the MCU copies from the card into the cart, the 68000 answers 0 = done */
            (void)cartSum;
            SC_COMM8_32 = loadLen;
            SC_COMM2    = (unsigned short)(first | (last - first) << 8);
            SC_COMM12   = 0xFFFF;
            if (sd_cmd_long(46) < 0)
                return -2;
            if (SC_COMM12 != 0)
                bad++;
            ok = true;
        }
#endif
        if (!ok && last > first && cartSum) {
            unsigned int from = first << 15, to = (last + 1) << 15;
            if (to > loadLen)
                to = loadLen;
            SC_COMM8_32 = loadLen;
            SC_COMM2    = (unsigned short)(first | (last - first) << 8);
            SC_COMM12   = 0xFFFF;
            if (sd_cmd_long(46) < 0)
                return -2;
            ok = SC_COMM12 == 0 && SC_COMM8_32 == cartSum(cartAt + from, (to - from + 2047u) & ~2047u);
        }
        for (unsigned int c = first; !ok && c <= last; ++c) {
            int r = sd_load_one(c);
            if (r < 0)
                return -2;
            bad += r;
        }
        i = j;
        STATE(0x5D00 | (last & 0xFF)); /* as the boot loader: 5Dnn = chunk nn */
#if SCD_PLANES
        splash_chunk((unsigned int)i, (unsigned int)loadCount); /* REV R4B: the loading bar (cart code: the cart is free) */
#endif
    }
    return bad;
}
static int big_file(unsigned short number, unsigned int at); /* REV R4G (THE PRELOAD, below) */
static int sd_load_whole(unsigned short number, unsigned int *bytes, unsigned int at) /* REV R4B: a whole file into its cart
                                                                                         place, as the boot loader's routine
                                                                                         (scd_load_file) - with the bar */
{
    if (at != 0x380000u) { /* REV R4G: an act file into a slot of the 16 MB cart's page 7 */
        const int r = big_file(number, at);
        *bytes      = loadLen;
        return r;
    }
    int r = sd_open_first(number);
    if (r == -1)
        return -1; /* not on the disc */
    if (r < 0)
        return 1; /* no answer */
    unsigned int total = (loadLen + 32767u) >> 15;
    loadCount          = 0;
    for (unsigned int c = 1; c < total && c < SCD_CHUNKS_MAX; ++c) loadList[loadCount++] = (unsigned short)c;
    int bad = sd_load_list(0x380000u); /* (act files only: SGB_CART_OFFSET) */
    *bytes  = loadLen;
    return r + (bad < 0 ? 1 : bad);
}
/* REV R4E/R4F: MicroNut99's 8 / 16 MB cart - two 2 MB windows (window 0 = cart 0x000000-0x1FFFFF, window 1 =
   0x200000-0x3FFFFF), each showing one of 8 pages of 2 MB (an 8 MB cart: pages 4-7 are 0-3 again). The Sub-CPU switches
   a window with command 46, COMM2 = 0xF800 | window << 8 | page (the 68000 writes the page register with RV = 1 and
   interrupts off); this SH2 purges its cache after each switch (the second SH2 purges before each job). Command 46
   with COMM2 = 0xF000 | slot puts the file command 38 opened into that 128 KB slot instead of its own. */
#define CART_W1 0x200000u
#define CART_PROBE 0x10000u      /* the engine's code: page 0 at this place is not a run of equal words */
#define CART_PROBE_IMG 0x080000u /* REV R4G: the scene image's header - the act pages hold copies of the engine, so a
                                    page shows page 0 (an alias) only if both places are page 0's */
static int sd_page(int window, int page)
{
    SC_COMM2  = (unsigned short)(0xF800u | (unsigned)window << 8 | ((unsigned)page & 7u));
    SC_COMM12 = 0xFFFF;
    const int r = sd_cmd(46);
    *(volatile unsigned char *)0xFFFFFE92 = 0x11; /* purge the cache: a window shows other RAM */
    return r;
}
static bool cart_same(unsigned int a, unsigned int b, unsigned int bytes) /* two cart places, uncached */
{
    const volatile unsigned int *p = (const volatile unsigned int *)(0x22000000u + a);
    const volatile unsigned int *q = (const volatile unsigned int *)(0x22000000u + b);
    for (unsigned int i = 0; i < bytes / 4; ++i)
        if (p[i] != q[i])
            return false;
    return true;
}
static bool w1_is_page0() /* window 1 shows what window 0 shows (page 0): the same engine and the same scene image */
{
    return cart_same(CART_PROBE, CART_W1 + CART_PROBE, 0x1000) && cart_same(CART_PROBE_IMG, CART_W1 + CART_PROBE_IMG, 0x1000);
}
static int sd_slot(unsigned int slot) /* the opened file's cart slot (128 KB each): the Sub-CPU's command 46 0xF0nn */
{
    SC_COMM2  = (unsigned short)(0xF000u | (slot & 0x1Fu));
    SC_COMM12 = 0xFFFF;
    return sd_cmd(46);
}
#if SCD_PLANES
/* REV R4G: THE PRELOAD - MicroNut99's 16 MB cart is battery-backed: what its pages hold stays through power-off. The
   game keeps the act being played in it, every time period, and the next act's start:
   - pages 0 and 1: the cart at power-on, as the 4 MB game uses it - the engine, the boot loader's title, the menus,
     the special stages, the title's demos (the scene image at 0x080000 and up into page 1), the data pack with the
     loading picture (0x300000) and an act file slot (0x380000);
   - pages 2-6: the ACT PAGES - each the engine (its own copy, the same as the running one byte for byte, so window 0
     can show it under the running code) and an act's scene image at 0x080000, used where it lies;
   - page 7: the act files of act pages 2-5, a 512 KB slot each (cart 0x200000, 0x280000, 0x300000, 0x380000 in window
     1); page 6's goes into page 1's slot (0x380000, shared with the menus' and the credits' files).
   A scene in an act page: window 0 to that page, window 1 to its act file's page - two page switches, no disc. At an
   act's start (its first scene, not a title demo), the act's other periods and the next act's start (after act 1 act
   2's present, after act 2 act 3's bad future, after act 3 the next zone's act 1) are loaded into the other act
   pages, the music off (a CD data read stops it), the loading picture and its bar up. After a power-on nothing in
   SDRAM says what the pages hold: the first act scene looks each page and slot up in the preload table
   (tools/build_preload.py: in SCDDATA.PAK, which the boot loader brings in at every power-on) by its header's
   fingerprint, then checks it whole with the loader's checksum over its length - a page half loaded when the power
   went off does not match and is loaded again. The 8 MB cart: one act page (2), its act file in page 3. The 4 MB cart,
   or BIG CART off: none of this (bigN 0). Line 10: 5CB1 the pages looked up, 5CB2 an engine copy loaded, 5CB3 a page
   could not be made ready (the scene in page 0, as the 4 MB game), 5CB4 a preload. */
/* REV R4I: the menu keeps its own pages, and four act pages remain:
   - pages 2-5: the act pages (the act's present, past, the next act's start, the bad future - the good future, the
     rarest, from the disc when warped to);
   - page 6: the menu (L0S001, the save screen - 2.2 MB, more than a page) seen in window 0 with its own copy of the
     engine, page 7 in window 1 its last 0x98000 bytes (cart 0x200000-0x297FFF);
   - the act file slots: 1 and 2 in page 7 (cart 0x300000, 0x380000 - below the menu's tail), 3 in page 1 at
     0x260000 (after the title's image; a bigger scene shown from page 0 - a special stage, the help, the secrets - runs
     over it: its act file is then loaded again), 0 in page 1 at 0x380000 (shared with the Options Menu's font, the
     credits' and the demos' act files).
   After a power-on the menu's pages are looked up as the act pages are (its header, then the checksum over both). */
/* SONIC EDCD (26 Oct 2026): CART_ED builds the game for the Mega EverDrive PRO as the RAM cart.  Its 32 banks of
   512 KB are not all the game's: banks 28-30 hold the EverDrive's own software (its menu's space, its data buffer)
   and bank 31 IS the battery-backed memory the saves live in (MegaEverDrivePro_16MB_RAM/docs/01, /docs/04).  Page p
   of this cart = banks 4p..4p+3, so **page 7 is out**: the act file slots 1 and 2 move from page 7 to page 6 (cart
   0x300000, 0x380000 = banks 26, 27), the cart test stops at page 6, and the menu's own pages (REV R4I: its 2.2 MB
   image in page 6 with its tail in page 7) are off - the save screen loads in page 0 as it does on the 4 MB cart.
   Pages 0-6 = 14 MB: the four act pages and all four slots are unchanged. */
#if defined(CART_ED) || defined(SCD_SDFX) /* (SDFX: the EverDrive too - a scene comes from the card in a second) */
#define BIG_ED 1
#else
#define BIG_ED 0
#endif
#define BIG_MAX 4
#define BIG_MENU BIG_MAX /* (the menu's index in bigEng / bigScene: page 6) */
#define BIG_MENU_FILE 0x101u /* (L0S001.IMG; not the Options Menu's MENU_FILE above) */
static unsigned char bigN    = 0;     /* act pages: 4 (16 MB), 1 (8 MB), 0 (none) */
static signed char bigNow    = -1;    /* the act page window 0 shows (-1: page 0) */
static unsigned char bigW1   = 1;     /* the page window 1 shows */
static unsigned char bigSlot = 0;     /* the act file slot window 1 is set for (sgbOff, mdgInCart) */
static bool bigKnown         = false; /* the act pages and slots looked up (after a power-on: not yet) */
static unsigned char bigEng[BIG_MAX + 1];    /* the act page's engine copy checked this session (+ the menu's page) */
static unsigned short bigScene[BIG_MAX + 1]; /* the scene image in each act page (0: none, or not whole) (+ the menu) */
static unsigned short bigTodo[BIG_MAX];  /* the scene to preload into it */
static unsigned short slotMdg[BIG_MAX];  /* the act file in each slot (the slot window 1 is set for: mdgInCart) */
static unsigned int bigHome  = 0;        /* page 0's scene while an act page is shown */
static unsigned int bigGroup = 0;        /* the act preloaded last (scene_group) */
static int big_page(int i) { return 2 + i; }
static int big_slot_of(int i) { return bigN == 1 ? 1 : i < 3 ? i + 1 : 0; }
#if BIG_ED /* EDCD: page 6, not page 7 (the EverDrive's banks 28-31) */
static int big_slot_page(int s) { return s == 0 || s == 3 ? 1 : bigN == 1 ? 3 : 6; }
#else
static int big_slot_page(int s) { return s == 0 || s == 3 ? 1 : bigN == 1 ? 3 : 7; }
#endif
static unsigned int big_slot_off(int s)
{
    return s == 0 ? 0x380000u : bigN == 1 ? CART_W1 : s == 1 ? 0x300000u : s == 2 ? 0x380000u : 0x260000u;
}
static unsigned int big_scene_of(int i) { return i == bigNow ? SCD_BOOT_RECORD[5] : bigScene[i]; }
static unsigned int big_slot_mdg(int s) { return s == bigSlot ? mdgInCart : slotMdg[s]; }
static void big_w1(int page)
{
    if (page != bigW1) {
        sd_page(1, page);
        bigW1 = (unsigned char)page;
    }
}
static void big_use_slot(int s) /* window 1 to slot s's page; sgbOff and mdgInCart for that slot */
{
    big_w1(big_slot_page(s));
    if (s != bigSlot) {
        slotMdg[bigSlot] = (unsigned short)mdgInCart;
        mdgInCart        = slotMdg[s];
        bigSlot          = (unsigned char)s;
    }
    sgbOff = big_slot_off(s);
}
static void big_home_w1() /* (planes_off) window 1 to page 1: the loading picture, the menus' act file slot */
{
    if (bigN) {
        comm_idle();
        big_use_slot(0);
    }
}
static void big_show(int i) /* window 0 to act page i (-1: page 0; BIG_MENU: the menu's), window 1 to its act file's page
                               (the menu: page 7, its image's tail) */
{
    comm_idle();
#if BIG_ED
    if (i == BIG_MENU)
        return; /* EDCD: there are no menu pages, so nothing calls this with BIG_MENU - and page 7, which window 1
                   would have shown here, is the EverDrive's (banks 28-30 its software, 31 the battery) */
#else
    if (i == BIG_MENU)
        big_w1(7); /* (the act file slots' bookkeeping unchanged: the menu has no act file) */
#endif
    else
        big_use_slot(i < 0 ? 0 : big_slot_of(i));
    if (i != bigNow) {
        if (bigNow < 0)
            bigHome = SCD_BOOT_RECORD[5];
        else
            bigScene[bigNow] = (unsigned short)SCD_BOOT_RECORD[5];
        sd_page(0, i < 0 ? 0 : big_page(i)); /* the same engine in both pages (big_engine): the code runs on */
        SCD_BOOT_RECORD[5] = i < 0 ? bigHome : bigScene[i];
        bigNow             = (signed char)i;
    }
}
static int big_file(unsigned short number, unsigned int at) /* a whole file to cart `at` (a slot's start, window 1): 0 =
                                                               in, -1 = not on the disc, else the chunks not verified */
{
    SC_COMM2 = number;
    if (sd_cmd(38) < 0)
        return 1;
    const unsigned int len = SC_COMM8_32;
    if ((int)len <= 0)
        return -1;
    if (len > 0x80000u)
        return 1; /* more than its 512 KB slot: not loaded */
    if (sd_slot(at >> 17) < 0)
        return 1;
    loadLen            = len;
    unsigned int total = (len + 32767u) >> 15;
    loadCount          = 0;
    for (unsigned int c = 0; c < total && c < SCD_CHUNKS_MAX; ++c) loadList[loadCount++] = (unsigned short)c;
    const int bad = sd_load_list(at);
    *(volatile unsigned char *)0xFFFFFE92 = 0x11; /* purge the cache: the cart's contents changed */
    return bad < 0 ? 1 : bad;
}
static bool big_engine(int i) /* act page i's copy of the engine: the running one's, byte for byte (loaded if not) */
{
    if (bigEng[i])
        return true;
    const unsigned int len = (SCD_BOOT_RECORD[1] + 3u) & ~3u; /* the engine's length (the boot loader's record) */
    if (len == 0 || len > 0x80000u)
        return false;
    comm_idle();
    big_w1(big_page(i));
    bool ok = cart_same(0, CART_W1, len);
    if (!ok) {
        STATE(0x5CB2);
        ok = big_file(21, CART_W1) == 0 && cart_same(0, CART_W1, len); /* SONICCD.PAK */
    }
    bigEng[i] = ok ? 1 : 0;
    return ok;
}
struct BigEntry { /* tools/build_preload.py: the preload table in SCDDATA.PAK (16 bytes, big-endian) */
    unsigned short file, kind;
    unsigned int len, sum, fp;
};
static const BigEntry *big_table(unsigned int *n) /* (window 1: page 1) */
{
    const unsigned int sz = SCD_BOOT_RECORD[2]; /* SCDDATA.PAK's length */
    if (sz < 48 || sz > 0x80000u)
        return 0;
    const unsigned char *t = CART_PACK + sz - 32;
    const unsigned int off = be32(t + 4), cnt = be32(t + 8);
    if (be32(t) != 0x50524531u || (off & 3) || cnt > 1024 || off + cnt * 16u > sz - 32) /* 'PRE1' */
        return 0;
    *n = cnt;
    return (const BigEntry *)(CART_PACK + off);
}
static unsigned int big_head_fp(unsigned int at, int kind) /* the fingerprint of the head of what is at cart `at`: an
                                                              image's header to the end of its chunk list, an act file's
                                                              first 4 KB - FNV-1a over 32-bit words (0: not one) */
{
    const unsigned int *h = (const unsigned int *)(0x02000000u + at);
    unsigned int words    = 1024;
    if (kind == 1) {
        const unsigned int np = h[2];
        if (h[0] != 0x53434342u || h[1] != 2 || np == 0 || np >= 64 || h[3 + 5 * np] != SCHK_MAGIC || h[4 + 5 * np] > SCD_CHUNKS_MAX)
            return 0;
        words = 3 + 5 * np + 2 + 2 * h[4 + 5 * np];
    }
    else if (h[0] != SGB_MAGIC)
        return 0;
    unsigned int f = 0x811C9DC5u;
    for (unsigned int k = 0; k < words; ++k) f = (f ^ h[k]) * 0x01000193u;
    return f;
}
static void sum_part(unsigned int at, unsigned int bytes, unsigned int *a, unsigned int *b) /* REV R4I: the loader's
                                                                                        checksum (scd_cart_sum) in
                                                                                        parts: its running sums go on */
{
    const unsigned int *p = (const unsigned int *)(0x02000000u + at); /* cached: the cache purged by the page switch */
    unsigned int x = *a, y = *b;
    for (unsigned int n = bytes >> 2; n--;) {
        x += *p++;
        y += x;
    }
    *a = x, *b = y;
}
static void big_identify() /* what each act page and slot holds, whole - after a power-on (or the cart test) */
{
    STATE(0x5CB1);
    comm_idle();
    const int slots = bigN == 1 ? 2 : BIG_MAX;
    unsigned int fp[2 * BIG_MAX], len[2 * BIG_MAX], sum[2 * BIG_MAX];
    unsigned short file[2 * BIG_MAX];
    for (int k = 0; k < 2 * BIG_MAX; ++k) fp[k] = 0, file[k] = 0;
    for (int i = 0; i < bigN; ++i) { /* 1. the heads */
        big_w1(big_page(i));
        fp[i] = big_head_fp(CART_W1 + 0x080000u, 1);
    }
    for (int s = 0; s < slots; ++s) {
        big_w1(big_slot_page(s));
        fp[BIG_MAX + s] = big_head_fp(big_slot_off(s), 2);
    }
    big_w1(1); /* 2. looked up in the table */
    unsigned int n = 0;
    const BigEntry *t = big_table(&n);
    for (int k = 0; t && k < 2 * BIG_MAX; ++k)
        for (unsigned int j = 0; fp[k] && j < n; ++j)
            if (t[j].fp == fp[k] && t[j].kind == (k < BIG_MAX ? 1 : 2)) {
                file[k] = t[j].file, len[k] = t[j].len, sum[k] = t[j].sum;
                break;
            }
    unsigned int sumBase = SCD_BOOT_RECORD[8]; /* 3. whole: the loader's checksum over the length */
    ScdCartSum cartSum   = (SCD_BOOT_RECORD[9] == 0x53554D31u && sumBase >= 0x06000000u && sumBase < 0x06002000u) ? (ScdCartSum)sumBase : (ScdCartSum)0;
    for (int i = 0; i < bigN; ++i) {
        bigScene[i] = 0;
        if (file[i] && cartSum) {
            big_w1(big_page(i));
            if (cartSum(CART_W1 + 0x080000u, (len[i] + 2047u) & ~2047u) == sum[i])
                bigScene[i] = file[i];
        }
    }
    for (int s = 0; s < slots; ++s) {
        unsigned short got = 0;
        if (file[BIG_MAX + s] && cartSum) {
            big_w1(big_slot_page(s));
            if (cartSum(big_slot_off(s), (len[BIG_MAX + s] + 2047u) & ~2047u) == sum[BIG_MAX + s])
                got = file[BIG_MAX + s];
        }
        if (s == bigSlot)
            mdgInCart = got;
        else
            slotMdg[s] = got;
    }
    bigScene[BIG_MENU] = 0; /* REV R4I: the menu - its header in page 6, its checksum over pages 6 and 7 */
#if !BIG_ED /* EDCD: no menu pages (page 6 is the slots', page 7 the EverDrive's) - bigScene[BIG_MENU] stays 0 */
    if (bigN == BIG_MAX && cartSum) {
        big_w1(6);
        const unsigned int f6 = big_head_fp(CART_W1 + 0x080000u, 1);
        unsigned int mlen = 0, msum = 0;
        big_w1(1); /* (the table is in page 1) */
        for (unsigned int j = 0; f6 && t && j < n; ++j)
            if (t[j].fp == f6 && t[j].kind == 1 && t[j].file == BIG_MENU_FILE) {
                mlen = t[j].len, msum = t[j].sum;
                break;
            }
        const unsigned int bytes = (mlen + 2047u) & ~2047u, head = 0x200000u - 0x080000u;
        if (mlen > head && bytes - head <= 0x0F0000u) {
            unsigned int a = 0, b = 0;
            big_w1(6);
            sum_part(CART_W1 + 0x080000u, head, &a, &b); /* page 6: 0x080000-0x1FFFFF */
            big_w1(7);
            sum_part(CART_W1, bytes - head, &a, &b); /* page 7: the rest */
            if ((a ^ (b << 13 | b >> 19)) == msum)
                bigScene[BIG_MENU] = (unsigned short)BIG_MENU_FILE;
        }
    }
#endif
    big_use_slot(bigSlot); /* window 1 as it was */
    bigKnown = true;
}
static int big_targets(unsigned int file, unsigned short *t) /* the act's scenes and the next act's start - `file` first,
                                                                 then the most needed: the present, the past, the next
                                                                 act's start, the bad future, the good future (the last
                                                                 one gets the act page whose act file shares page 1's slot
                                                                 with the menus and the title demos) */
{
    const unsigned int pl = file & 0x80u, pos = file & 0x7Fu, z = pos / 10u, a = pos % 10u, base = z * 10u + (a < 4 ? 0u : 4u);
    const unsigned int next = 0x200u | pl | (a < 4 ? base + 4u : a < 8 ? z * 10u + 9u : (z + 1u) * 10u); /* act 2's present,
                                                                                   act 3's bad future (the usual one), the
                                                                                   next zone's act 1 */
    unsigned int order[5];
    int m = 0;
    if (a < 8) {
        order[m++] = 0x200u | pl | base;        /* present */
        order[m++] = 0x200u | pl | (base + 1u); /* past */
        order[m++] = next;
        order[m++] = 0x200u | pl | (base + 3u); /* bad future */
        order[m++] = 0x200u | pl | (base + 2u); /* good future */
    }
    else {
        order[m++] = 0x200u | pl | (z * 10u + (a == 8 ? 9u : 8u)); /* act 3's other future */
        if (z < 6)
            order[m++] = next;
    }
    int n  = 0;
    t[n++] = (unsigned short)file;
    for (int k = 0; k < m; ++k)
        if (order[k] != file)
            t[n++] = (unsigned short)order[k];
    return n < bigN ? n : bigN;
}
static bool big_attract() { return GetGlobalVariableByName("Options.AttractMode") != 0; } /* a title demo plays */
static unsigned int scene_group(unsigned int file) /* an act's time periods share it (0: not an act scene) */
{
    if ((file & 0xF00u) != 0x200u)
        return 0;
    const unsigned int pos = file & 0x7Fu, a = pos % 10u; /* each zone: act 1 A-D, act 2 A-D, act 3 C-D */
    return 0x10000u | (file & 0x80u) | (pos / 10u) << 2 | (a < 4 ? 0u : a < 8 ? 1u : 2u);
}
static void big_prepare(unsigned int file) /* before a scene loads: window 0 to the act page it is in or goes to (the
                                              other scenes: page 0); an act's start plans its preload */
{
    if (!bigN)
        return;
    const unsigned int g = scene_group(file);
    barImgTo = barMdgFrom = 20;
    const bool attract = big_attract();
#if !BIG_ED /* EDCD: the save screen loads in page 0, as on the 4 MB cart */
    if (file == BIG_MENU_FILE && bigN == BIG_MAX && !attract) { /* REV R4I: the menu in its own pages (6 and 7) */
        if (!bigKnown)
            big_identify();
        splash_part(0, 0);
        if (big_engine(BIG_MENU)) {
            big_show(BIG_MENU);
            return;
        }
        STATE(0x5CB3);
    }
#endif
    if (g && attract && bigKnown) /* REV R4I: a title demo of a scene an act page holds: shown from there */
        for (int i = 0; i < bigN; ++i)
            if (big_scene_of(i) == file && bigEng[i]) {
                big_show(i);
                return;
            }
    if (!g || attract) {
        big_show(-1);
        return;
    }
    if (!bigKnown)
        big_identify();
    unsigned short t[BIG_MAX];
    const int n      = big_targets(file, t);
    const bool start = g != bigGroup;
    int at[BIG_MAX];
    unsigned int used = 0;
    for (int i = 0; i < bigN; ++i) bigTodo[i] = 0;
    for (int j = 0; j < n; ++j) {
        at[j] = -1;
        for (int i = 0; i < bigN && at[j] < 0; ++i)
            if (!(used >> i & 1) && big_scene_of(i) == t[j]) {
                at[j] = i;
                used |= 1u << i;
            }
    }
    int pending = 0;
    for (int j = 0; j < n; ++j)
        if (at[j] < 0 && (j == 0 || start)) { /* a page for it: one holding none of these (page 1's act file slot the last) */
            int i = 0;
            while (i < bigN && ((used >> i & 1) || big_slot_of(i) == 0)) ++i;
            if (i >= bigN)
                for (i = 0; i < bigN && (used >> i & 1); ++i) {
                }
            if (i >= bigN)
                break;
            if (!start && big_scene_of(i) && scene_group(big_scene_of(i)) == g)
                break; /* (8 MB: one act page) it holds this act's start: it stays, this period loads in page 0 as on the
                          4 MB cart */
            at[j] = i;
            used |= 1u << i;
            if (j) {
                bigTodo[i] = t[j];
                ++pending;
            }
        }
    bigGroup = g;
    if (pending)
        barImgTo = 4, barMdgFrom = 28; /* the bar: the scene 0-4, the preload 4-28, its act file 28-32 */
    splash_part(0, 0);                 /* (an engine copy loaded now: no share of the bar) */
    if (at[0] < 0 || !big_engine(at[0])) {
        if (at[0] >= 0)
            STATE(0x5CB3); /* the act page not usable: the scene in page 0, as the 4 MB game */
        for (int i = 0; i < bigN; ++i) bigTodo[i] = 0;
        barImgTo = barMdgFrom = 20;
        big_show(-1);
        return;
    }
    big_show(at[0]);
}
static int scene_load_at(unsigned int file, unsigned int base, int barFrom, int barTo, bool trust);
static void big_preload() /* (plat_stage_loading, the scene in) the act's other periods and the next act's start */
{
    if (!bigN || bigNow < 0)
        return;
    int pending = 0, k = 0;
    for (int i = 0; i < bigN; ++i)
        if (bigTodo[i])
            ++pending;
    if (!pending)
        return;
    big_w1(1); /* REV R5C: the loading picture (page 1) - up, if the scene itself needed no loading - and the notice */
    if (!splashUp)
        splash_show();
    splash_note("LOADING NEXT LEVEL INTO CART");
    const int cur = bigNow;
    for (int i = 0; i < bigN; ++i) {
        const unsigned int f = bigTodo[i];
        if (!f)
            continue;
        bigTodo[i]  = 0;
        const int a = barImgTo + (barMdgFrom - barImgTo) * k / pending, b = barImgTo + (barMdgFrom - barImgTo) * (k + 1) / pending;
        const int m = (a + b) / 2;
        ++k;
        STATE(0x5CB4);
        splash_part(a, a);
        if (!big_engine(i))
            continue;
        big_w1(big_page(i));
        const bool whole = bigScene[i] != 0; /* (what the page holds is whole: its header's chunk list tells the truth) */
        bigScene[i]      = 0;
        if (scene_load_at(f, CART_W1 + 0x080000u, a, m, whole) == 0)
            bigScene[i] = (unsigned short)f;
        const int s = big_slot_of(i);
        if (bigScene[i] && big_slot_mdg(s) != f + 0x1000u) { /* its act file */
            big_w1(big_slot_page(s));
            splash_part(m, b);
            const unsigned short got = big_file((unsigned short)(f + 0x1000u), big_slot_off(s)) == 0 ? (unsigned short)(f + 0x1000u) : 0;
            if (s == bigSlot)
                mdgInCart = got;
            else
                slotMdg[s] = got;
        }
    }
    big_use_slot(big_slot_of(cur)); /* window 1: the scene's own act file slot again */
}
/* REV R4L: THE BOOT PRELOAD - at power-on, before the title starts (the 16 MB cart): the pages are looked up, and what a
   new game needs and the cart does not hold whole is loaded now, under the loading picture:
   - the menu / save screen (pages 6 and 7, with its engine copy);
   - Palmtree Panic 1's act set (its present, past, act 2's start, its bad future, with their act files and engine
     copies) - only when no act page holds an act scene at all (the first power-on, a new build's first power-on, after
     the cart test). An act kept from the last time played stays: it is what the save goes on with.
   Then the title, the menu and a new game's first act are page switches. A save of another act loads its set at its
   start, as before. Line 10: 5CB5 the boot preload running. */
static void big_boot_preload()
{
    if (bigN != BIG_MAX || big_attract())
        return;
    if (!bigKnown)
        big_identify();
#if BIG_ED
    const bool menuIn = true; /* EDCD: no menu pages - nothing of the menu is in the cart to load or to check */
#else
    const bool menuIn = big_scene_of(BIG_MENU) == BIG_MENU_FILE;
#endif
    bool actIn        = false;
    for (int i = 0; i < bigN; ++i)
        if (scene_group(big_scene_of(i)))
            actIn = true;
    if (menuIn && actIn) { /* all in: only the engine copies checked (a page whose copy differs gets the engine now) */
#if !BIG_ED
        big_engine(BIG_MENU);
#endif
        for (int i = 0; i < bigN; ++i)
            if (big_scene_of(i))
                big_engine(i);
        big_home_w1();
        return;
    }
    STATE(0x5CB5);
    if (!splashUp)
        splash_show(); /* (window 1 on page 1: big_detect / big_identify leave it there) */
    splash_note("THIS TAKES A FEW MINUTES", "FIRST TIME  SETTING UP THE CART"); /* REV R5D (the owner's request) */
    const int menuTo = menuIn ? 0 : actIn ? 32 : 8; /* the bar: the menu 0 - 8, the act set 8 - 32 */
#if !BIG_ED
    if (!menuIn) {
        splash_part(0, 0);
        if (big_engine(BIG_MENU)) {
            big_show(BIG_MENU);
            if (scene_load_at(BIG_MENU_FILE, 0x080000u, 0, menuTo, false) != 0)
                SCD_BOOT_RECORD[5] = 0; /* (not whole: the menu loads again on its first trip) */
            big_show(-1); /* page 0 again: the title (bigScene[BIG_MENU] = what was loaded) */
        }
    }
#endif
    if (!actIn) {
        unsigned short t[BIG_MAX];
        const int n = big_targets(0x200u, t); /* L1S000: Palmtree Panic 1, the present (Sonic's files) */
        unsigned int used = 0;
        for (int j = 0; j < n; ++j) {
            int i = 0; /* a page as big_prepare picks it: page 1's act file slot the last */
            while (i < bigN && ((used >> i & 1) || big_slot_of(i) == 0)) ++i;
            if (i >= bigN)
                for (i = 0; i < bigN && (used >> i & 1); ++i) {
                }
            if (i >= bigN)
                break;
            used |= 1u << i;
            const unsigned int f = t[j];
            const int a = menuTo + (32 - menuTo) * j / n, b = menuTo + (32 - menuTo) * (j + 1) / n, m = (a + b) / 2;
            splash_part(a, a);
            if (!big_engine(i))
                continue;
            big_w1(big_page(i));
            bigScene[i] = 0;
            if (scene_load_at(f, CART_W1 + 0x080000u, a, m, false) == 0)
                bigScene[i] = (unsigned short)f;
            const int s = big_slot_of(i);
            if (bigScene[i] && big_slot_mdg(s) != f + 0x1000u) { /* its act file */
                big_w1(big_slot_page(s));
                splash_part(m, b);
                const unsigned short got = big_file((unsigned short)(f + 0x1000u), big_slot_off(s)) == 0 ? (unsigned short)(f + 0x1000u) : 0;
                if (s == bigSlot)
                    mdgInCart = got;
                else
                    slotMdg[s] = got;
            }
        }
        bigGroup = scene_group(0x200u);
    }
    big_home_w1(); /* window 1: page 1, the title's act file slot */
}
static void big_detect() /* (the first scene load after power-on) MicroNut99's page mapper, 16 or 8 MB - read only */
{
#if BIG_ED
    bigN = 0; /* EDCD: no pages and no preloads (they are the 16 MB cart's) - every scene loads from the CD into page 0,
                 as on the 4 MB cart. The EverDrive wipes its RAM whenever its menu runs: nothing kept there would
                 be seen again. */
    return;
#endif
    comm_idle();
    if (sd_page(1, 0) < 0)
        return;
    int mb = 0;
    if (w1_is_page0()) { /* window 1 shows page 0: a mapper */
        sd_page(1, 4);
        mb = w1_is_page0() ? 8 : 16; /* page 4 is page 0 again: 8 MB */
    }
    sd_page(1, 1);
    bigW1 = 1;
    bigN  = mb == 16 ? BIG_MAX : mb == 8 ? 1 : 0;
}
static void big_forget() /* (the cart test wrote into pages 2-7) look the pages up again */
{
    for (int i = 0; i < BIG_MAX; ++i) bigEng[i] = 0, bigTodo[i] = 0;
    bigEng[BIG_MENU] = 0;
    bigKnown = false;
    bigGroup = 0;
}
static bool scene_resident(unsigned int file, unsigned int mdg) /* the scene and its act file in the cart already */
{
    if (file == SCD_BOOT_RECORD[5] && (mdg == mdgInCart || (bigN && !scene_group(file))))
        return true; /* (REV R4I: a scene without an act file - the title, the menus - needs only its image) */
    if (file == BIG_MENU_FILE && bigN == BIG_MAX && bigKnown && !big_attract())
        return big_scene_of(BIG_MENU) == file && bigEng[BIG_MENU]; /* REV R4I: the menu in its pages */
    if (!bigN || !bigKnown || scene_group(file) != bigGroup || !bigGroup || big_attract())
        return false; /* (an act's start: the loading picture - a preload may follow) */
    for (int i = 0; i < bigN; ++i)
        if (big_scene_of(i) == file)
            return big_slot_mdg(big_slot_of(i)) == mdg;
    return false;
}
static void big_home_spill(unsigned int len) /* REV R4I: a scene of `len` bytes loaded into page 0: one longer than the
                                                title runs over act file slot 3 (page 1, 0x260000) */
{
    if (bigN == BIG_MAX && bigNow < 0 && 0x080000u + len > 0x260000u) {
        if (bigSlot == 3)
            mdgInCart = 0;
        else
            slotMdg[3] = 0;
    }
}
int plat_big_cart(int set) /* the Options Menu's BIG CART: -1 asks; 0 off; 8 or 16 on (after the cart test) - 16, 8, 0 */
{
    if (set >= 0) {
        if (bigN)
            big_show(-1); /* page 0 and page 1 again */
#if BIG_ED
        set = 0; /* EDCD: no pages, no preloads */
#endif
        bigN     = set == 16 ? BIG_MAX : set == 8 ? 1 : 0;
        bigKnown = false;
        bigGroup = 0;
    }
    return bigN == BIG_MAX ? 16 : bigN == 1 ? 8 : 0;
}
#else
static void big_home_w1() {}
static void big_prepare(unsigned int) {}
static void big_preload() {}
static void big_detect() {}
static void big_boot_preload() {}
static bool scene_resident(unsigned int, unsigned int) { return false; }
static void big_home_spill(unsigned int) {}
int plat_big_cart(int) { return 0; }
#endif
static int scene_load_at(unsigned int file, unsigned int base, int barFrom, int barTo, bool trust) /* the scene's image into
                                                                                                      the cart at `base`
                                                                                                      (0x080000: window 0's
                                                                                                      page; REV R4G:
                                                                                                      0x280000, an act page
                                                                                                      through window 1): 0 =
                                                                                                      there, -1 = not on the
                                                                                                      disc */
{
    const bool here = base == 0x080000u;
    if (here && file == SCD_BOOT_RECORD[5])
        return 0; /* in the cart already */
    comm_idle(); /* REV R4: the pad request answered first */
    /* 1. the cart image's chunk CRCs, before chunk 0 is replaced (uncached: 0x22...) - REV R4G: only if the image there
       is whole (an act page loaded halfway when the power went off: its header says more than it holds) */
    const volatile unsigned int *h = (const volatile unsigned int *)(0x22000000u + base);
    unsigned int np = h[2], oldN = 0;
    if (trust && h[0] == 0x53434342u && h[1] == 2 && np > 0 && np < 64 && h[3 + 5 * np] == SCHK_MAGIC && h[4 + 5 * np] <= SCD_CHUNKS_MAX) {
        oldN = h[4 + 5 * np];
        for (unsigned int i = 0; i < 2 * oldN; ++i) oldHash[i] = h[5 + 5 * np + i];
    }
    /* 2. the new image's header */
    int r;
    if (here)
        r = sd_open_first((unsigned short)file);
    else { /* REV R4G: chunk 0 into the act page's place (the slot command after command 38) */
        SC_COMM2 = (unsigned short)file;
        r        = sd_cmd(38) < 0 ? -2 : (int)SC_COMM8_32 <= 0 ? -1 : 0;
        if (r == 0) {
            loadLen = SC_COMM8_32;
            if (loadLen > 0x180000u)
                return 1; /* more than an act page holds (0x080000-0x1FFFFF): not loaded */
            SC_COMM8_32 = loadLen;
            r           = sd_slot(base >> 17) < 0 ? -2 : 0;
            SC_COMM2    = 0;
            SC_COMM12   = 0;
            r           = r < 0 || sd_cmd(46) < 0 ? -2 : SC_COMM12 != 0;
        }
    }
    if (r == -1)
        return -1; /* the Sub-CPU found no such file: nothing was copied, the cart holds the last image */
    if (r != 0) {
        if (!here)
            return 1;
        scene_stop(0x5CE2, "BAD LOAD ", file);
    }
    *(volatile unsigned char *)0xFFFFFE92 = 0x11; /* purge the cache: the cart's contents changed */
    /* 3. the chunks whose CRCs differ (all of them if either header has no list) */
    unsigned int total = (loadLen + 32767u) >> 15, newN = 0;
    np = h[2];
    if (np > 0 && np < 64 && h[3 + 5 * np] == SCHK_MAGIC && h[4 + 5 * np] == total)
        newN = total;
    loadCount = 0;
    for (unsigned int c = 1; c < total && c < SCD_CHUNKS_MAX; ++c) {
        bool same = c < newN && c < oldN && h[5 + 5 * np + 2 * c] == oldHash[2 * c] && h[6 + 5 * np + 2 * c] == oldHash[2 * c + 1];
        if (!same)
            loadList[loadCount++] = (unsigned short)c;
    }
    STATE(0x5E00 | (loadCount & 0xFF)); /* REV R4: line 10 5Enn = nn chunks to load */
#if SCD_PLANES
    splash_part(barFrom, barTo); /* REV R4B: the loading bar's first part (the act file fills the rest) */
#else
    (void)barFrom, (void)barTo;
#endif
    int bad = sd_load_list(base); /* (the scene image's place: CART_STAGE, or an act page's) */
    *(volatile unsigned char *)0xFFFFFE92 = 0x11; /* purge the cache: the cart's contents changed */
    if (bad != 0) {
        if (!here)
            return 1;
        scene_stop(0x5CE2, "BAD LOAD ", file);
    }
    if (!here) { /* REV R4G: a preloaded act page - the fixed layout, or not usable */
        for (int k = 0; k < (int)h[2] && k < 32; ++k)
            if (h[3 + 5 * k] != firstOffsets[k])
                return 1;
        return 0;
    }
    SCD_BOOT_RECORD[5] = file;
    big_home_spill(loadLen); /* REV R4I */
    STATE(0x5C14); /* R1C: the scene is in the cart */
#if SCD_SCENE_CHECK
    CartCheck r;
    if (cart_verify(cart_scene16, &r) != 0)
        scene_stop(0x5CE3, "BAD IMAGE ", file);
#endif
    /* R1D: as OpenJazz REV's level packs (port/plat_mars.c plat_load_pack): no check of the image
       from the engine. The Sub-CPU has read every chunk back already ("CART I4 Cnn ... OK"); this
       whole-image check, never run from the cart before, is where R1C's SH2 died (5C14 -> 101).
       SCD_SCENE_CHECK=1 puts it back (line 10 58nn while it reads). */
    STATE(0x5C15); /* R1C: its image checked (R1D: not checked) */
    for (int k = 0; k < (int)h[2] && k < 32; ++k)
        if (h[3 + 5 * k] != firstOffsets[k])
            scene_stop(0x5CE9, "LAYOUT ", file); /* not the fixed layout */
    return 0;
}
static int scene_load(unsigned int file) /* the scene's image into the cart: 0 = there, -1 = not on the disc */
{
#if SCD_PLANES
    return scene_load_at(file, 0x080000u, 0, barImgTo, SCD_BOOT_RECORD[5] != 0); /* (an act page not whole: 0) */
#else
    return scene_load_at(file, 0x080000u, 0, 20, true);
#endif
}
#if SCD_PLANES
#include "scd_plasma.h"    /* REV R4: OpenJazz's plasma (GPL-2.0), for the credits */
#include "scd_credits.inc" /* REV R4: the credits screen (plat_credits) */
#else
void plat_credits() {}
#endif
#if SCD_PLANES && SCD_DEVMENU
static char *note_put(char *d, const char *t, char *end)
{
    while (*t && d < end) *d++ = *t++;
    return d;
}
static void menu_note_missing(unsigned int file) /* REV R4: the dev menu's two lines - the file, the stage's name */
{
    char *d = scdMenuNote[0], *end = scdMenuNote[0] + SCD_MENU_NOTE - 1;
    if (activeStageList == 0 && stageListPosition == 0) { /* REV R4B: the title screen - the pause menu's EXIT, a game over:
                                                             the Options Menu is this port's title screen */
        scdMenuNote[0][0] = scdMenuNote[1][0] = 0;
        return;
    }
    char nm[12] = { 'L', (char)('0' + (((file >> 8) - 1) & 7)), 'S', (char)('0' + (file & 0xFF) / 100),
                    (char)('0' + (file & 0xFF) / 10 % 10), (char)('0' + (file & 0xFF) % 10), '.', 'I', 'M', 'G', 0 };
    d  = note_put(d, "NOT ON THE DISC: ", end);
    d  = note_put(d, nm, end);
    *d = 0;
    d  = scdMenuNote[1], end = scdMenuNote[1] + SCD_MENU_NOTE - 1;
    if (activeStageList >= 0 && activeStageList < STAGELIST_MAX && stageListPosition >= 0 && stageListPosition < 0x100)
        d = note_put(d, stageList[activeStageList][stageListPosition].name, end);
    *d = 0;
}
/* REV R4E: CART TEST (the Options Menu) - MicroNut99's 8 / 16 MB cart: two 2 MB windows (window 0 = cart 0x000000-
   0x1FFFFF, the engine's code: never switched; window 1 = 0x200000-0x3FFFFF), each showing one of 8 pages of 2 MB (an
   8 MB cart: pages 4-7 are 0-3 again). The Sub-CPU switches a window with command 46, COMM2 = 0xF800 | window << 8 |
   page (the 68000 writes the page register with RV = 1 and interrupts off); this SH2 purges its cache after each switch.
   Pages 0 and 1 (the 4 MB game's) are only read: page 0 shown in window 1 must be window 0 (the switch works), page 4
   the same as page 0 = an 8 MB cart, a page that shows page 0 is not written (it would be the engine's code). Pages 2-7
   (2-3) each get chunk p of the test file KOBOGFX.BIN (Kobo's file 16: cart 0x200000, window 1) at window 1 + p * 32 KB
   - the Sub-CPU reads each back through the 68000 - then this SH2 reads every page back through its cache and checks
   that no page shows another page's chunk (nor page 1). Window 1 goes back to page 1. The result: the note rows.
   REV R4G: on a 4 MB cart (no mapper) the test tries the Sub-CPU's slot command instead (slot_test). */
#define CART_TEST_FILE 16
#define CART_TEST_CHUNK 0x8000u
static unsigned int cart_pattern(unsigned int c, unsigned int i) /* tools/make_cart_test.py: word i of chunk c */
{
    return (i * 0x9E3779B1u) ^ (0x43540000u | c << 8 | c);
}
static bool cart_chunk_is(unsigned int at, unsigned int c, unsigned int words) /* the test chunk c there (cached reads) */
{
    const unsigned int *p = (const unsigned int *)(0x02000000u + at);
    for (unsigned int i = 0; i < words; ++i)
        if (p[i] != cart_pattern(c, i))
            return false;
    return true;
}
static char *note_pages(char *d, unsigned int mask, char *end) /* " 2 3 5" */
{
    for (int p = 0; p < 8; ++p)
        if (mask >> p & 1) {
            char t[3] = { ' ', (char)('0' + p), 0 };
            d = note_put(d, t, end);
        }
    return d;
}
static char *slot_test(char *d, char *e) /* REV R4G - THE SLOT TEST (a 4 MB cart: no page to switch). The Sub-CPU's
                                            other new case, command 46 COMM2 0xF000 | slot, tried on the cart there is:
                                            the test file (command 38 puts it in slot 16, cart 0x200000) goes to the
                                            first free 128 KB slot after page 0's scene image instead - below the data
                                            pack (0x300000), room the game keeps nothing in - chunk by chunk, each read
                                            back by the Sub-CPU; then this SH2 reads them through its cache, and slot 16
                                            must not show them (the case ignored). Page 0's scene is loaded whole at the
                                            next scene load (were the case ignored, the chunks would be in its image). */
{
    const volatile unsigned int *h = (const volatile unsigned int *)(0x22000000u + 0x080000u); /* the scene's header */
    const unsigned int np          = h[2];
    if (h[0] != 0x53434342u || np == 0 || np >= 64 || h[3 + 5 * np] != SCHK_MAGIC || h[4 + 5 * np] > SCD_CHUNKS_MAX)
        return note_put(d, "SLOT TEST NOT RUN: NO SCENE", e);
    const unsigned int end = 0x080000u + h[4 + 5 * np] * CART_TEST_CHUNK, slot = (end + 0x1FFFFu) >> 17;
    unsigned int n         = slot < 24u ? (24u - slot) * (0x20000u / CART_TEST_CHUNK) : 0u;
    if (n > 8)
        n = 8;
    if (n < 2)
        return note_put(d, "SLOT TEST NOT RUN: NO ROOM", e);
    SC_COMM2 = CART_TEST_FILE;
    if (sd_cmd(38) < 0)
        return note_put(d, "SLOT TEST: NO ANSWER (SUB-CPU)", e);
    if (SC_COMM8_32 < n * CART_TEST_CHUNK)
        return note_put(d, "SLOT TEST NOT RUN: NO KOBOGFX.BIN", e);
    loadLen            = SC_COMM8_32;
    SCD_BOOT_RECORD[5] = 0; /* (page 0's scene: not trusted any more) */
    if (sd_slot(slot) < 0)
        return note_put(d, "SLOT TEST: NO ANSWER (SUB-CPU)", e);
    unsigned int bad68 = 0, badSh2 = 0;
    for (unsigned int c = 0; c < n; ++c)
        if (sd_load_one(c) != 0) /* chunk c at slot * 128 KB + c * 32 KB, read back by the Sub-CPU */
            bad68 |= 1u << c;
    *(volatile unsigned char *)0xFFFFFE92 = 0x11; /* purge the cache: the cart's contents changed */
    for (unsigned int c = 0; c < n; ++c)
        if (!cart_chunk_is(slot * 0x20000u + c * CART_TEST_CHUNK, c, CART_TEST_CHUNK / 4))
            badSh2 |= 1u << c;
    const bool ignored = slot != CART_TEST_FILE && cart_chunk_is(CART_TEST_FILE * 0x20000u, 0, 64);
    const char num[3]  = { (char)('0' + slot / 10), (char)('0' + slot % 10), 0 };
    if (ignored)
        return note_put(d, "SLOT CMD IGNORED: DATA IN SLOT 16", e);
    d = note_put(d, "SLOT ", e);
    d = note_put(d, num, e);
    if (!(bad68 | badSh2))
        return note_put(d, " LOAD OK (SUB-CPU AND SH2)", e);
    d = note_put(d, " BAD:", e);
    d = note_pages(d, bad68 | badSh2, e);
    return note_put(d, bad68 ? " (SUB-CPU)" : " (SH2)", e);
}
static int cart_test(); /* REV R4G: plat_cart_test's body */
int plat_cart_test() /* the cart's size if its pages work (16, 8 MB), else 0 - REV R4G: the act pages looked up again */
{
    comm_idle(); /* the pad request (command 48, not waited for) done first: a command written while it runs is lost
                    (sh2emu: the first page switch never reached the Sub-CPU) */
    if (bigN)
        big_show(-1); /* REV R4G: pages 0 and 1 (the menu's text is in the VDP already) */
    if (scene_group(SCD_BOOT_RECORD[5])) { /* REV R4G: page 0 holds an act scene (BIG CART was off, or a title demo
                                              plays): an act page holding the same scene would look like page 0 itself
                                              (the same engine, the same image) - the test from the title, nothing done */
        char *d0 = scdMenuNote[0], *e0 = scdMenuNote[0] + SCD_MENU_NOTE - 1;
        char *d1 = scdMenuNote[1], *e1 = scdMenuNote[1] + SCD_MENU_NOTE - 1;
        d0  = note_put(d0, "CART TEST: AN ACT IS IN PAGE 0", e0);
        d1  = note_put(d1, "RUN IT FROM THE TITLE - NOTHING DONE", e1);
        *d0 = 0, *d1 = 0;
        return 0;
    }
    const int mb = cart_test();
    bigW1        = 1; /* (the test leaves window 1 on page 1) */
    big_forget();     /* it wrote into pages 2-7: what the act pages hold is looked up again */
    return mb;
}
static int cart_test()
{
    char *d0 = scdMenuNote[0], *e0 = scdMenuNote[0] + SCD_MENU_NOTE - 1;
    char *d1 = scdMenuNote[1], *e1 = scdMenuNote[1] + SCD_MENU_NOTE - 1;
    if (sd_page(1, 0) < 0) {
        d0  = note_put(d0, "CART TEST: NO ANSWER (SUB-CPU)", e0);
        *d0 = 0, *d1 = 0;
        return 0;
    }
    if (!cart_same(CART_PROBE, CART_W1 + CART_PROBE, 0x1000)) { /* window 1 did not show page 0 */
        sd_page(1, 1);
        d0  = note_put(d0, "CART TEST: NO PAGE MAPPER (4 MB)", e0);
        d1  = slot_test(d1, e1); /* REV R4G: the slot command instead (R4E/R4F: "NOTHING WRITTEN") */
        *d0 = 0, *d1 = 0;
        return 0;
    }
    sd_page(1, 4);
#if BIG_ED
    const int last = w1_is_page0() ? 3 : 6; /* EDCD: page 7 is the EverDrive's - never written (page 4 = page 0: 8 MB) */
#else
    const int last = w1_is_page0() ? 3 : 7; /* page 4 = page 0: 8 MB (REV R4G: the engine and the scene image both) */
#endif
    unsigned int pages = 0, skip = 0, bad68 = 0, badSh2 = 0, alias = 0;
    for (int p = 2; p <= last; ++p) {
        sd_page(1, p);
        if (w1_is_page0()) /* REV R4G: (an act page holds a copy of the engine: the scene image's header tells them apart) */
            skip |= 1u << p; /* it shows page 0: not written */
        else
            pages |= 1u << p;
    }
    SC_COMM2 = CART_TEST_FILE;
    if (sd_cmd(38) < 0 || SC_COMM8_32 < (unsigned int)(last + 1) * CART_TEST_CHUNK) {
        sd_page(1, 1);
        d0  = note_put(d0, "CART TEST: KOBOGFX.BIN NOT ON THE DISC", e0);
        *d0 = 0, *d1 = 0;
        return 0;
    }
    loadLen = SC_COMM8_32;
    for (int p = 2; p <= last; ++p)
        if (pages >> p & 1) {
            sd_page(1, p);
            if (sd_load_one((unsigned int)p) != 0) /* chunk p at window 1 + p * 32 KB, read back by the Sub-CPU */
                bad68 |= 1u << p;
        }
    for (int p = 2; p <= last; ++p)
        if (pages >> p & 1) {
            sd_page(1, p);
            if (!cart_chunk_is(CART_W1 + p * CART_TEST_CHUNK, (unsigned int)p, CART_TEST_CHUNK / 4))
                badSh2 |= 1u << p;
            for (int q = 2; q <= last; ++q)
                if (q != p && (pages >> q & 1) && cart_chunk_is(CART_W1 + q * CART_TEST_CHUNK, (unsigned int)q, 64))
                    alias |= 1u << p; /* page p shows page q's chunk: the same RAM */
        }
    sd_page(1, 1);
    for (int q = 2; q <= last; ++q)
        if ((pages >> q & 1) && cart_chunk_is(CART_W1 + q * CART_TEST_CHUNK, (unsigned int)q, 64))
            alias |= 1u << 1; /* page 1 shows a test chunk: written through another page's number */
    const unsigned int ok = pages & ~(bad68 | badSh2 | alias);
    d0 = note_put(d0, last == 7 ? "CART 16 MB: " : "CART 8 MB: ", e0);
    const bool allOk = ok == pages && !skip && !(alias & 2);
    if (allOk) {
        d0 = note_put(d0, last == 7 ? "PAGES 2-7 OK" : "PAGES 2-3 OK", e0);
        d1 = note_put(d1, "PAGE SWITCH OK, GAME PAGES UNTOUCHED", e1);
    }
    else {
        d0 = note_put(d0, "OK", e0);
        d0 = ok ? note_pages(d0, ok, e0) : note_put(d0, " NONE", e0);
        if (bad68 | badSh2) {
            d1 = note_put(d1, "BAD", e1);
            d1 = note_pages(d1, bad68 | badSh2, e1);
            d1 = note_put(d1, " ", e1);
        }
        if (alias) {
            d1 = note_put(d1, "SAME RAM", e1);
            d1 = note_pages(d1, alias, e1);
            d1 = note_put(d1, " ", e1);
        }
        if (skip) {
            d1 = note_put(d1, "AS PAGE 0:", e1);
            d1 = note_pages(d1, skip, e1);
        }
    }
    *d0 = 0, *d1 = 0;
    return allOk ? (last == 7 ? 16 : 8) : 0;
}
#else
int plat_cart_test() { return 0; }
#endif
bool plat_stage_loading()
{
#if SCD_PLANES
    pm_end(true); /* REV R4C: a scene in the 32X picture mode ends: the loading picture */
    pmScene = false;
    if (activeStageList == STAGELIST_PRESENTATION && stageListPosition >= 0 && stageListPosition < stageListCount[STAGELIST_PRESENTATION] &&
        name_is(stageList[STAGELIST_PRESENTATION][stageListPosition].folder, "Credits")) {
        /* REV R4C: the game's own credits (after the ending, or from its menu): this port's credits screen, then the
           title screen */
        plat_credits();
        activeStageList   = STAGELIST_PRESENTATION;
        stageListPosition = 0;
        ResetCurrentStageFolder();
    }
    /* REV R1: the planes off (the Sub-CPU's loading lines) - REV R4B: the loading picture in front, the Genesis display
       off; the scene and its act file in the cart already (a restart): black, nothing to wait for */
    planes_off(scene_resident(scene_file(), mdg_file()) ? PLANES_OFF_BLACK : PLANES_OFF_PICTURE); /* REV R4G: or in an act
                                                                                                     page */
    menuDrawn = false;
#endif
    audio_before_load(); /* REV R4 */
    const unsigned int *h = (const unsigned int *)CART_STAGE;
    if (!haveOffsets) { /* the layout the engine bound at start-up (the first scene, loaded by the loader) */
        for (int k = 0; k < (int)h[2] && k < 32; ++k) firstOffsets[k] = h[3 + 5 * k];
        haveOffsets = true;
        big_detect(); /* REV R4G: the 16 MB cart? (after power-on: page 0 holds the boot loader's title) */
        big_boot_preload(); /* REV R4L: the menu and a new game's first act set, before the title starts */
    }
    STATE(0x5C13);
    unsigned int file = scene_file();
#if SCD_PLANES && SCD_DEVMENU
    /* REV R4H: the pause menu's EXIT (and a game over) go to the title: there the Options Menu instead - the title is
       loaded into page 0 first (so the cart test finds the title there, not an act), then the menu */
    static bool fromAct  = false;
    const bool toOptions = fromAct && activeStageList == 0 && stageListPosition == 0;
    fromAct              = (scene_group(file) != 0 || (file & 0xF00u) == 0x400u) && /* REV R5C: a special stage's EXIT too */
              GetGlobalVariableByName("Options.AttractMode") == 0;
#endif
    big_prepare(file); /* REV R4G: the act page the scene is in or goes to; an act's start: its preload planned */
    int bad = scene_load(file);
#if SCD_PLANES
    if (bad == 0) { /* REV R4B: the scene is in the cart (loaded now, or there already): the bar's first part full */
        splash_part(0, barImgTo);
        splash_chunk(1, 1);
        big_preload(); /* REV R4G: the act's other periods and the next act's start, into the other act pages */
    }
#endif
#if SCD_PLANES && SCD_DEVMENU
    if (bad < 0) {
        /* REV R4: the scene is not on the disc (the title screen, a special stage, a scene not built): the dev menu, with
           the file and the stage's name - the engine loads nothing (Scene.cpp LoadStageFiles) */
        menu_note_missing(file);
        STATE(0x5C17);
        Engine.gameMode = ENGINE_INITDEVMENU;
        return false;
    }
    scdMenuNote[0][0] = scdMenuNote[1][0] = 0;
#elif defined(SCD32X_START_LIST)
    if (bad < 0) {
        /* REV R3: the scene is not on the disc - the act's end (R1X stopped here: NO SCENE 204), a time warp or a
           special stage. The start scene again, with the other character: Sonic, then Tails, then Sonic... The
           whole stage loads again (its folder is the one already loaded, so the engine would only reload the
           act): the other character's scripts load the other animation files, from the other image. */
        activeStageList   = SCD32X_START_LIST;
        stageListPosition = SCD32X_START_STAGE;
        playerListPos     = playerListPos == 1 ? 0 : 1;
        ResetCurrentStageFolder();
        file = scene_file();
        bad  = scene_load(file);
        if (bad < 0 && playerListPos == 1) { /* no Tails files on this disc: Sonic again */
            playerListPos = 0;
            file          = scene_file();
            bad           = scene_load(file);
        }
    }
#endif
    if (bad < 0)
        scene_stop(0x5CE8, "NO SCENE ", file); /* the scene's .IMG is not on the disc */
#if SCD_PLANES && SCD_DEVMENU
    if (toOptions) { /* REV R4H: (above) the title in the cart, the engine loads nothing: the Options Menu - REV R4M: at
                        STAGE SELECT (the owner: Pause > EXIT is the level select; B there: the Options Menu) */
        STATE(0x5C19);
        scdMenuStages = 1;
        scdMenuNote[0][0] = scdMenuNote[1][0] = 0;
        Engine.gameMode   = ENGINE_INITDEVMENU;
        return false;
    }
#endif
#if SCD_PLANES
    { /* REV R4C: an image with the sheets' and the tiles' pixels is a scene of the 32X picture mode - from its load on
         (the layout pool, the tiles its scripts copy) */
        const unsigned int *ih = (const unsigned int *)CART_STAGE;
        pmScene = ih[2] > SCD_CART_TILEGFX && ih[3 + 5 * SCD_CART_GFXDATA + 1] > 0 && ih[3 + 5 * SCD_CART_TILEGFX + 1] > 0;
        if (pmScene) {
            pmGfx   = (const unsigned char *)plat_cart_data(SCD_CART_GFXDATA);
            pmTiles = (const unsigned char *)plat_cart_data(SCD_CART_TILEGFX);
        }
        scdPicture = pmScene;
    }
#endif
    STATE(0x5C16); /* R1C: the engine's own stage load runs from here (until 5Lnn) */
    comm_idle();   /* REV R4: the pad answer taken now - the sampler writes COMM8 (CKPT) from here on */
    scd_sampling(1);
    return true;
}
void plat_stage_loaded() /* line 10: STATE:5Lnn = list L, scene nn (5000 = the title) */
{
    scd_sampling(0); /* R1C: COMM12 is a reply register again (MDG load, command 68) */
    for (int k = 0; k < 4; ++k) {
        unsigned int f = VBLANK_COUNT;
        while (VBLANK_COUNT == f) {
        }
    } /* a sample posted just now must not overwrite the code below */
    STATE(0x5000 | ((unsigned int)activeStageList << 8) | ((unsigned int)stageListPosition & 0xFF));
    scdDemoFrom = presented; /* REV R4: the scripted pad from the stage's start */
#if defined(SCD_SDFX)
    sdfxLoadVbl = VBLANK_COUNT; /* (the scene's music starts now: its first pieces at once - sdfx_music) */
#endif
#if SCD_PLANES
    if (pmScene)
        pm_begin(); /* REV R4C: the 32X picture mode (no act file) */
    else
        planes_load(); /* REV R1: the scene's Genesis planes (a failure leaves its 5C6x code on line 10) */
#endif
}
void plat_file_read(const char *, int) {} // PC builds only
void plat_draw_log(const char *, int, int) {} // S7e: PC builds only
void plat_chunk_arrays(const unsigned short **tileIndex, const unsigned char **direction, const unsigned char **visualPlane,
                       const unsigned char **solidity, int *n)
{
    const unsigned char *p = (const unsigned char *)plat_cart_data(SCD_CART_CHUNKS);
    int c                  = (int)*(const unsigned int *)p;
    *tileIndex             = (const unsigned short *)(p + 4);
    *direction             = p + 4 + 2 * c;
    *visualPlane           = p + 4 + 3 * c;
    solidity[0]            = p + 4 + 4 * c;
    solidity[1]            = p + 4 + 5 * c;
    *n                     = c;
}

// the frame buffer: record 12 KB | menus 34 KB | layout pool 82 KB (cleared once: it is not zeroed
// at power-on)
#define SCD_FB_RECORD_BYTES (12 * 1024)
#define SCD_FB_MENUS_AT 0x24003000
#define SCD_FB_MENUS_BYTES (34 * 1024)
#define SCD_FB_POOL_AT (SCD_FB_MENUS_AT + SCD_FB_MENUS_BYTES)
#define SCD_FB_POOL_BYTES (0x20000 - SCD_FB_RECORD_BYTES - SCD_FB_MENUS_BYTES)
static void fb_clear(unsigned int at, int bytes)
{
    volatile unsigned short *p = (volatile unsigned short *)at;
    for (int i = 0; i < bytes / 2; ++i) p[i] = 0;
}
#if SCD32X_DRAWCART
// S7e: the drawing build - the frame buffer holds the game's picture; menus and the layout pool in SDRAM
static unsigned char sdramMenus[2 * sizeof(TextMenu)] __attribute__((aligned(4)));
static unsigned char sdramPool[6 * 1024] __attribute__((aligned(4))); /* the title needs 5 KB */
unsigned char *plat_fb_data(int kind, int size) { return (kind == SCD_FB_MENUS && size <= (int)sizeof(sdramMenus)) ? sdramMenus : (unsigned char *)0; }
unsigned char *plat_layout_pool(int *size)
{
    *size = (int)sizeof(sdramPool);
    return sdramPool;
}
#define SCD_FB_ELSEWHERE 1
#endif
#ifndef SCD_FB_ELSEWHERE
#define SCD_FB_LINE_BYTES 1024 /* REV R4: the no-draw build's one-line buffer at the pool's end (the pool: 81 KB) */
unsigned char *plat_fb_data(int kind, int size)
{
    static bool cleared = false;
    if (kind == SCD_FB_LINE)
        return size <= SCD_FB_LINE_BYTES ? (unsigned char *)(SCD_FB_POOL_AT + SCD_FB_POOL_BYTES - SCD_FB_LINE_BYTES) : (unsigned char *)0;
    if (kind != SCD_FB_MENUS || size > SCD_FB_MENUS_BYTES)
        return (unsigned char *)0;
    if (!cleared) {
        cleared = true;
        fb_clear(SCD_FB_MENUS_AT, SCD_FB_MENUS_BYTES);
    }
    return (unsigned char *)SCD_FB_MENUS_AT;
}
unsigned char *plat_layout_pool(int *size)
{
#if SCD_PLANES
    if (pmScene) { /* REV R4C: the 32X picture mode's pool, after its picture (cd32x/engine/scd_pm.h) */
        *size = PM_POOL_BYTES;
        return (unsigned char *)(0x24000000u + PM_FB_POOL);
    }
#endif
    *size = SCD_FB_POOL_BYTES - SCD_FB_LINE_BYTES; /* stages_report.md: regular and special stages use 24 KB at most */
    return (unsigned char *)SCD_FB_POOL_AT;
}
#endif

// ---------------------------------------------------------------- the data pack: the stage's mini-pack
static ScdMemFile memFiles[4];
static bool memUsed[4];
ScdMemFile *scd_fopen(const char *path, const char *mode)
{
    int n = (int)strlen(path);
    if (mode[0] != 'r' || n < 5)
        return NULL;
    for (int i = 0; i < 5; ++i) { /* ends in ".rsdk", any case (S7b3: no strcasecmp - <strings.h> on the SH2) */
        char c = path[n - 5 + i];
        if (c >= 'A' && c <= 'Z')
            c = (char)(c + 32);
        if (c != ".rsdk"[i])
            return NULL; /* only the data pack exists; settings / saves fall back to defaults */
    }
    /* REV R4: the scene image's own pack (part 17): every scene carries the files the SH2 reads in it - one shared pack
       (SCDDATA.PAK, 512 KB at cart 0x300000) cannot hold every stage's. The engine opens the pack for every file it
       loads, so after a scene change it reads the new scene's. */
    const unsigned int *h = (const unsigned int *)CART_STAGE;
    const unsigned char *pack = CART_PACK;
    long packSize             = (long)SCD_BOOT_RECORD[2]; /* S7d: SCDDATA.PAK's length (an image without part 17) */
    if (h[2] > SCD_CART_DATAPACK && h[3 + 5 * SCD_CART_DATAPACK + 1] > 0) {
        pack     = CART_STAGE + h[3 + 5 * SCD_CART_DATAPACK];
        packSize = (long)h[3 + 5 * SCD_CART_DATAPACK + 1];
    }
    for (int i = 0; i < 4; ++i)
        if (!memUsed[i]) {
            memUsed[i]       = true;
            memFiles[i].data = pack;
            memFiles[i].size = packSize;
            memFiles[i].pos  = 0;
            return &memFiles[i];
        }
    return NULL;
}
size_t scd_fread(void *buffer, size_t elementSize, size_t elementCount, ScdMemFile *f)
{
    if (!f || !elementSize)
        return 0;
    long want = (long)(elementSize * elementCount), left = f->size - f->pos;
    if (want > left)
        want = left < 0 ? 0 : left;
    want -= want % (long)elementSize;
    memcpy(buffer, f->data + f->pos, (size_t)want);
    f->pos += want;
    return (size_t)want / elementSize;
}
int scd_fseek(ScdMemFile *f, long offset, int whence)
{
    long p = whence == SEEK_SET ? offset : whence == SEEK_CUR ? f->pos + offset : f->size + offset;
    if (p < 0 || p > f->size)
        return -1;
    f->pos = p;
    return 0;
}
long scd_ftell(ScdMemFile *f) { return f ? f->pos : -1; }
int scd_fclose(ScdMemFile *f)
{
    for (int i = 0; i < 4; ++i)
        if (f == &memFiles[i])
            memUsed[i] = false;
    return 0;
}

// C++ runtime pieces the engine needs, without exceptions (S5b): libstdc++'s operator new can throw
// std::bad_alloc, which pulls in the exception unwinder (unwind-dw2, ~15 KB), and its default
// terminate handler demangles names to print them (cp-demangle, ~29 KB). Plain versions here.
#include <new>
#include <stdlib.h>
// operator new / delete: at the end of this file (S7b7 - they stop with their caller)
extern "C" void __cxa_pure_virtual()
{
    for (;;) {
    }
}
namespace __gnu_cxx {
void __verbose_terminate_handler()
{
    for (;;) {
    }
}
} // namespace __gnu_cxx

// C++ start-up symbols without a hosted runtime (the program will be started by Kobo's crt0.s)
extern "C" {
void *__dso_handle = 0;
void _init(void) {}
void _fini(void) {}

// System calls. The SH C library brings its own (lib_a-syscalls.o: simulator traps), which also
// defines errno a second time - the S5a link failed on that. Defining them here keeps that
// object out; on the console there is nothing to trap into anyway. (S5a fix)
#include <sys/stat.h>
#include <sys/types.h>
extern char end[];                              /* end of the program's data (linker) */
/* S7b7: NO heap on the SH2 (Kobo rule 8). Our own allocation entry points replace the library's
   (this object is linked first; --allow-multiple-definition). Each one stops with the size asked and
   its EXACT caller - __builtin_return_address(0), the SH2's PR at entry: for operator new that is
   the engine function, for malloc / _malloc_r it may be a library function (then that one's name
   tells what it was doing). S7b6's stack search found a stale address - replaced. */
static void no_heap(unsigned int size, void *caller)
{
    char t[16], *p = t;
    scd_text_on(); /* REV R4B: the Genesis text on (line 10) */
    STATE(0x5CE4);
    for (const char *a = "NO HEAP A"; *a;) *p++ = *a++;
    hex(p, size, 4);
    scd_status(0, t, PX_RED);
    p = t;
    for (const char *a = "AT "; *a;) *p++ = *a++;
    hex(p, (unsigned int)(unsigned long)caller, 8);
    scd_status(1, t, PX_RED);
    for (;;) {
    }
}
void *malloc(size_t n) { no_heap((unsigned int)n, __builtin_return_address(0)); return 0; }
void *calloc(size_t a, size_t b) { no_heap((unsigned int)(a * b), __builtin_return_address(0)); return 0; }
void *realloc(void *, size_t n) { no_heap((unsigned int)n, __builtin_return_address(0)); return 0; }
void free(void *) {}
void *_malloc_r(struct _reent *, size_t n) { no_heap((unsigned int)n, __builtin_return_address(0)); return 0; }
void *_calloc_r(struct _reent *, size_t a, size_t b) { no_heap((unsigned int)(a * b), __builtin_return_address(0)); return 0; }
void *_realloc_r(struct _reent *, void *, size_t n) { no_heap((unsigned int)n, __builtin_return_address(0)); return 0; }
void _free_r(struct _reent *, void *) {}
void *_sbrk(ptrdiff_t n) /* only if something reached the library's allocator anyway */
{
    no_heap((unsigned int)n, __builtin_return_address(0));
    return (void *)-1;
}
int _write(int, const void *, size_t n) { return (int)n; }
int _read(int, void *, size_t) { return 0; }
int _open(const char *, int, ...) { return -1; }  /* no file system: the data comes from the cart (S5c) */
int _close(int) { return -1; }
off_t _lseek(int, off_t, int) { return 0; }
int _fstat(int, struct stat *st)
{
    st->st_mode = S_IFCHR;
    return 0;
}
int _isatty(int) { return 1; }
int _kill(int, int) { return -1; }
int _getpid(void) { return 1; }
/* the rest of newlib's SH syscalls.c, so that file has nothing left to offer and stays out */
#include <sys/time.h>
#include <sys/times.h>
int _creat(const char *, int) { return -1; }
int _stat(const char *, struct stat *st)
{
    st->st_mode = S_IFCHR;
    return -1;
}
clock_t _times(struct tms *) { return (clock_t)-1; }
int _gettimeofday(struct timeval *tv, void *)
{
    tv->tv_sec  = 0;
    tv->tv_usec = 0;
    return 0;
}
int _unlink(const char *) { return -1; }
int _link(const char *, const char *) { return -1; }
int _chmod(const char *, short) { return -1; }
int _chown(const char *, short, short) { return -1; }
int _utime(const char *, void *) { return -1; }
int _fork(void) { return -1; }
int _wait(int *) { return -1; }
int _execve(const char *, char *const *, char *const *) { return -1; }
int _pipe(int *) { return -1; }
int _raise(int) { return -1; }
void _exit(int)
{
    for (;;) {
    }
}
}

// S7b7: C++ allocation - the caller is the engine function itself
void *operator new(size_t n) { no_heap((unsigned int)n, __builtin_return_address(0)); return 0; }
void *operator new[](size_t n) { no_heap((unsigned int)n, __builtin_return_address(0)); return 0; }
void operator delete(void *) noexcept {}
void operator delete[](void *) noexcept {}
void operator delete(void *, size_t) noexcept {}
void operator delete[](void *, size_t) noexcept {}
