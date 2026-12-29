/* scd_sfl.h - Sonic2011_32X_SDFX: THE SPECIAL STAGES' FLOOR DRAWN BY THE MEGA EVERDRIVE PRO'S FPGA
 *
 * The game's own core (fpga/sonicfx; its mega-pro.rbf beside the .32x) draws the engine's Draw3DSkyLayer - all 100 rows
 * of the floor, every pixel the last non-zero one of its four samples, as the engine - into a picture in the FPGA; the
 * SH2 copies it into its frame buffer.  fpga/sonicfx/model/sfloor.h is the engine's definition to the bit; this file
 * is the game's side of it (Sonic CD 2011 CD32X's scd_ssx.h, R7FP, for the new engine).  plat_mars.cpp includes it in
 * its floor section.
 *
 *  - At a special stage's start (floor_hw_begin): the status and two PINGs (no answer: no core - the SH2 draws the
 *    stage itself, as without it), then the stage's tiles (the 68000's commands 38 + 82: the cart's MCU copies them
 *    from the scene image's file on the SD card into the engine's memory; TMASK), the tile map (IDENT, REMAP), the
 *    layer's size and its 256 x 256 map (the engine's Init3DFloorBuffer(0), as pm_sky_fill reads it).
 *  - Then the sky on the Genesis planes (the 68000's command 80, op 0: FLR/SKYn.BIN) - the disc game's R5G / R5H
 *    arrangement without the Sega CD's graphics chip; op 9 once a picture.  No sky file: the SH2 draws the layers and
 *    the engine the floor.
 *  - Each picture: FRAME (the floor layer's X, Z, height and angle) at the picture's first draw - the logic is done -
 *    and at the floor's own place in the drawing order the picture, once the engine has it, into the frame buffer.
 *  - Copy16x16Tile (scd_pm_copy_tile): REMAP.
 *  - The core stops answering (its status is not 0xC6nn, or no picture within 4 vertical blanks): the SH2 draws the
 *    floor itself from then on (pm_sky_rows), as before.
 * Line 10 (STATE): 5CF0 no core, 5CF1 the engine has the stage, 5CF2 it stopped answering, 5CF3 the 68000 has no
 * op 9, 5CF4 the floor's lines use another palette than line 0 (seen once a stage), 5CF5 the floor layer moved between
 * FRAME and the floor's draw (FRAME sent again), 5CF6 the tiles did not come from the card. */
#include "../../fpga/sonicfx/model/sfloor.h"
#define SSX_ROWS SFL_ROWS
#define SSX_COLS SFL_COLS


/* the command port: a 16-bit cache-through read of cart 0x3F8000 + 2 w sends the 13-bit word w and returns the
   status; the status alone; the picture, cache-through (the engine writes it) */
#define SSX_PORT(w) (*(volatile unsigned short *)(0x22000000u + SFL_CMD + 2u * (unsigned int)(w)))
#define SSX_STATUS() (*(volatile unsigned short *)(0x22000000u + SFL_STAT))
#define SSX_PICTURE() ((const volatile unsigned int *)(0x22000000u + SFL_PIC))
#define SSX_IS(st) (((st) >> 8) == SFL_ID)

static bool ssxKeyed  = false; /* the core answered its key: it is on (OFF at the stage's end) */
static bool ssxOn     = false; /* the engine draws this special stage's floor */
static bool ssxPosted = false; /* FRAME sent for this picture (pm_present: the next one) */
static unsigned char ssxToggle; /* the status's frame toggle before that FRAME */
static unsigned char ssxXs, ssxYs; /* the size the engine has */
static unsigned int ssxSum;        /* the layer's values FRAME sent (XPos, ZPos, YPos, angle), summed (SDRAM is full) */
static inline unsigned int ssx_sum(const TileLayer *l)
{
    return (unsigned int)l->XPos + 31u * (unsigned int)l->ZPos + 961u * (unsigned int)l->YPos + 29791u * (unsigned int)l->angle;
}
static bool ssxPalNoted = false;
static bool ssxTitle = false;   /* the engine has the title's clouds (ttl_begin) */
static void ssx_end();
static void ssx_state(unsigned short code) /* line 10 - not while op 4's / op 9's answer waits in COMM12 */
{
    if (!(flrPost & 2))
        STATE(code);
}

static unsigned short ssx_send(unsigned short w) /* one word (the queue nearly full: wait); the status */
{
    unsigned short st = SSX_PORT(w);
    for (unsigned int n = 0; (st & 2) && SSX_IS(st) && n < 4000000u; ++n) st = SSX_STATUS();
    return st;
}
static inline void ssx_pause() /* about 70 cycles in registers only: the bus stays free (the other SH2) between polls */
{
    unsigned int k = 16;
    __asm__ __volatile__("0:\n\tdt %0\n\tbf 0b" : "+r"(k) : : "t");
}
static unsigned short ssx_idle(unsigned int vbls) /* the queue empty and nothing running (or vbls vertical blanks) */
{
    const unsigned int v0 = VBLANK_COUNT;
    unsigned short st = SSX_STATUS();
    while (SSX_IS(st) && (st & 1) && VBLANK_COUNT - v0 <= vbls) {
        ssx_pause();
        st = SSX_STATUS();
    }
    return st;
}
static bool ssx_ping(unsigned int nibble)
{
    SSX_PORT(SFL_OP(SFL_PING, nibble));
    for (unsigned int t = 0; t < 4000u; ++t) {
        const unsigned short st = SSX_STATUS();
        if (SSX_IS(st) && !(st & 1) && ((st >> 4) & 15) == nibble)
            return true;
    }
    return false;
}
static bool ssx_probe() /* the status, then two PINGs: the core answers both (a fixed cart word cannot) */
{
    if (!SSX_IS(SSX_STATUS()))
        return false; /* (no word is sent to a cart that is not the core) */
    return ssx_ping(0xA) && ssx_ping(0x5);
}
static void ssx_size(const TileLayer *layer)
{
    ssxXs = layer->xsize, ssxYs = layer->ysize;
    ssx_send(SFL_OP(SFL_SIZE, ssxXs));
    ssx_send(SFL_DATA(ssxYs));
}
static void ssx_begin() /* (floor_hw_begin: special stages 1-8) the engine gets the stage's floor */
{
    ssxOn = ssxPosted = ssxPalNoted = ssxTitle = false;
    const TileLayer *floor = &stageLayouts[0];
    const unsigned int *ih = (const unsigned int *)CART_STAGE;
    if (!pmTiles || !floor->xsize || !floor->ysize || ih[2] <= SCD_CART_TILEGFX)
        return;
    if (!ssx_probe()) {
        ssx_state(0x5CF0);
        return;
    }
    ssxKeyed = true;
    /* the tiles: the scene image's, as many as it has - the cart's MCU copies them from the image's file on the SD
       card into the engine's memory (the 68000: 38 opens the file of the scene in the cart, 82 copies), then TMASK */
    unsigned int count = ih[3 + 5 * SCD_CART_TILEGFX + 1] >> 8;
    if (count > TILE_COUNT)
        count = TILE_COUNT;
    if (!count)
        return;
    comm_idle();
    SC_COMM2 = (unsigned short)SCD_BOOT_RECORD[5];
    if (sd_cmd(38) < 0 || (int)SC_COMM8_32 <= 0) {
        ssx_state(0x5CF6);
        return;
    }
    SC_COMM8_32 = (unsigned int)((const unsigned char *)pmTiles - CART_STAGE);
    SC_COMM2    = (unsigned short)count;
    SC_COMM12   = 0xFFFF;
    if (sd_cmd(82) < 0 || SC_COMM12 != 0) {
        ssx_state(0x5CF6);
        return;
    }
    ssx_send(SFL_OP(SFL_TMASK, 0));
    ssx_send(SFL_DATA(count - 1));
    ssx_idle(30); /* (about 25 ms for 1024 tiles) */
    ssx_send(SFL_OP(SFL_IDENT, 0));
    for (int t = 0; t < TILE_COUNT; ++t)
        if (pmTileMap[t] != t) {
            ssx_send(SFL_OP(SFL_REMAP, 0));
            ssx_send(SFL_DATA(t));
            ssx_send(SFL_DATA(pmTileMap[t]));
        }
    ssx_size(floor);
    /* the map: the engine's tile3DFloorBuffer (Init3DFloorBuffer(0): layer 0's chunks), entry (ey, ex) the tile and its
       direction - pm_sky_fill's arithmetic */
    for (int ey = 0; ey < 256; ++ey) {
        ssx_send(SFL_OP(SFL_MAPR, ey));
        const int row = ey >> 3;
        for (int ex = 0; ex < 256; ++ex) {
            const int c     = row < floor->ysize ? floor->tiles[(ex >> 3) + (row << 8)] : 0;
            const int entry = (c << 6) + (ex & 7) + ((ey & 7) << 3);
            ssx_send(SFL_DATA(SFL_ENTRY(PM_CHUNK_TILE(entry) & (TILE_COUNT - 1), PM_CHUNK_DIR(entry))));
        }
    }
    const unsigned short st = ssx_idle(30);
    if (!SSX_IS(st) || (st & 1)) {
        ssx_end();
        ssx_state(0x5CF2);
        return;
    }
    ssxToggle = (unsigned char)((st >> 3) & 1);
    ssxOn     = true;
    ssx_state(0x5CF1);
}
static void ssx_end() /* (floor_hw_end) the engine is left as it is: it answers only its own part of the cart */
{
    ssxKeyed = ssxOn = ssxPosted = ssxTitle = false;
}
static void ssx_lost() /* the core stopped answering: the SH2 draws the floor from now on (OFF still sent at the end) */
{
    ssxOn = ssxPosted = false;
    ssx_state(0x5CF2);
}
static void ssx_post(const TileLayer *layer) /* FRAME for this picture (its first draw: the logic is done) */
{
    if (!ssxOn || ssxPosted || pmSkip)
        return;
    unsigned short st = ssx_idle(4); /* (the last FRAME done - normally it is: its picture was waited for) */
    if (!SSX_IS(st) || (st & 1)) {
        ssx_lost();
        return;
    }
    if (layer->xsize != ssxXs || layer->ysize != ssxYs)
        ssx_size(layer);
    ssxToggle = (unsigned char)((st >> 3) & 1);
    ssxSum    = ssx_sum(layer);
    const unsigned int X = (unsigned int)(layer->XPos >> 4), Z = (unsigned int)(layer->ZPos >> 4);
    const unsigned int Y  = (unsigned int)layer->YPos;
    const unsigned int sn = (unsigned int)sinMLookupTable[layer->angle & 0x1FF];
    const unsigned int cs = (unsigned int)cosMLookupTable[layer->angle & 0x1FF];
    ssx_send(SFL_OP(SFL_FRAME, 0));
    ssx_send(SFL_DATA(X)), ssx_send(SFL_DATA(X >> 12)), ssx_send(SFL_DATA(X >> 24));
    ssx_send(SFL_DATA(Z)), ssx_send(SFL_DATA(Z >> 12)), ssx_send(SFL_DATA(Z >> 24));
    ssx_send(SFL_DATA(Y)), ssx_send(SFL_DATA(Y >> 12)), ssx_send(SFL_DATA(Y >> 24));
    ssx_send(SFL_DATA(sn)), ssx_send(SFL_DATA(sn >> 12));
    ssx_send(SFL_DATA(cs)), ssx_send(SFL_DATA(cs >> 12));
    ssxPosted = true;
}
/* the floor's rows 124 .. rowEnd - 1 from the engine's picture into the frame buffer; false: no picture (the SH2 draws
   the floor itself). The rows the layers drew behind go through the overwrite image (its 0 bytes not written: the
   layers show where the floor is see-through), and the picture's record clears them for the next picture. With the
   Genesis sky the layers stop at the floor's first row inside the map (pm_hline_lines): from there on nothing of the
   32X is behind the floor (see-through: colour 0, the Genesis shows - as the chip's floor showed it), so those rows
   are written whole, every byte, every picture - nothing to clear (R5H cleared them all: 4 ms a picture) */
static bool ssx_copy(const TileLayer *layer, int rowEnd)
{
    if (ssxPosted && ssx_sum(layer) != ssxSum) {
        /* (the layer moved after FRAME - a draw before the floor's: that picture is not this one; again) */
        ssx_state(0x5CF5);
        if (ssxOn) {
            const unsigned short st = ssx_idle(4);
            if (SSX_IS(st) && !(st & 1)) {
                ssxPosted = false;
                ssx_post(layer);
            }
        }
    }
    if (!ssxPosted)
        ssx_post(layer); /* (no draw before the floor this picture) */
    if (!ssxOn || !ssxPosted)
        return false;
    if (!ssxPalNoted) { /* (the 32X has one palette: the floor's lines with another one would show other colours) */
        for (int y = (SCREEN_YSIZE / 2) + 12; y < SCREEN_YSIZE; ++y)
            if (gfxLineBuffer[y] != gfxLineBuffer[0]) {
                ssx_state(0x5CF4);
                ssxPalNoted = true;
                break;
            }
    }
    const unsigned int v0 = VBLANK_COUNT;
    unsigned short st;
    for (;;) {
        st = SSX_STATUS();
        if (!SSX_IS(st)) {
            ssx_lost();
            return false;
        }
        if (!(st & 1) && ((st >> 3) & 1) != ssxToggle)
            break;
        if (VBLANK_COUNT - v0 > 4) {
            ssx_lost();
            return false;
        }
        ssx_pause();
    }
    const int top = (SCREEN_YSIZE / 2) + 12;
    if (rowEnd > top + SSX_ROWS)
        rowEnd = top + SSX_ROWS;
    int r0 = rowEnd; /* (rows top .. r0 - 1: through the overwrite image) */
    if (floorHW && !flrTitle) {
        r0 = pm_hline_lines();
        r0 = r0 < top ? top : r0 > rowEnd ? rowEnd : r0;
    }
    /* (the record: 16 rows more - this buffer's next picture is two pictures on, and its first row inside the map may
       have moved down by then: rows written whole now are behind the layers then, and must have been cleared) */
    PM_DIRTY(0, top, PM_STRIDE, r0 + 16 < rowEnd ? r0 + 16 : rowEnd);
    const volatile unsigned int *src = SSX_PICTURE();
    for (int y = top; y < rowEnd; ++y, src += SSX_COLS / 4) {
        volatile unsigned int *dst = (volatile unsigned int *)((y < r0 ? 0x24020000u : 0x24000000u) + PM_FB_PIXELS + PM_STRIDE * y);
        for (int i = 0; i < SSX_COLS / 4; i += 8) {
            dst[i] = src[i], dst[i + 1] = src[i + 1], dst[i + 2] = src[i + 2], dst[i + 3] = src[i + 3];
            dst[i + 4] = src[i + 4], dst[i + 5] = src[i + 5], dst[i + 6] = src[i + 6], dst[i + 7] = src[i + 7];
        }
    }
    return true;
}
/* THE TITLE'S CLOUDS (tools/sdfx_title.py has the why): the script's Draw3DScene is a flat ceiling of Title/Clouds.gif
   seen straight on - each screen line one straight run through the texture - which is what FRAME draws at angle 0.
   The texture is in the engine's map mirrored and stretched (480 x 336 map pixels a repeat: 30 x 21 tiles, FLR/TTLC.BIN,
   copied by the MCU - the 68000's command 82 with bit 15), the block repeated over the whole map.
   The numbers, from the scene's own (build_floor.py title_file: line sy's depth is 115342.4 / (127.748 - sy), its
   step a pixel depth / 2176 texels, its v (z + scroll) / 8):
     - FRAME's arg 49: output row k samples rows 57 + 2 k and 58 + 2 k = 2 (127.5 - sy), 2 (128 - sy) for sy = 99 - k
       (rows 0-99 are lines 99-0: a ceiling is a floor upside down);
     - Y x cos = 2 x 115342.4 x 1.875 / 2176 x 2^28 (a map pixel is 4096): cos 64, Y 833721733; sin 0;
     - X = the middle of the line: texel 544 -> map pixel 1920 - 1.875 x 544 = 900;
     - Z = 336 (a repeat: never below 0) - 1.3125 x 8.82 (the camera's 70 units) + 1.3125 x scroll / 8, in 1/4096.
   The picture goes over the sky's rectangle through the frame buffer's overwrite image: a cloud's pixel replaces the
   sky's, colour 0 leaves it.  Lines 100-111 (the engine's clouds went that far, behind the mountains) are not drawn. */
#define TTL_TX 30
#define TTL_TY 21
static void ttl_begin() /* (floor_hw_begin: the title) */
{
    ssxOn = ssxPosted = ssxTitle = false;
    if (!ssx_probe())
        return;
    comm_idle();
    SC_COMM2    = 0x8000;
    SC_COMM8_32 = 0;
    SC_COMM12   = 0xFFFF;
    if (sd_cmd(82) < 0 || SC_COMM12 != 0 || SC_COMM8_32 < TTL_TX * TTL_TY * 256u)
        return; /* (no FLR/TTLC.BIN: the SH2 draws the clouds) */
    ssxKeyed = true;
    ssx_send(SFL_OP(SFL_TMASK, 0));
    ssx_send(SFL_DATA(TTL_TX * TTL_TY - 1));
    ssx_idle(30);
    ssx_send(SFL_OP(SFL_IDENT, 0));
    ssx_send(SFL_OP(SFL_SIZE, 32));
    ssx_send(SFL_DATA(32));
    ssxXs = ssxYs = 0; /* (not a stage's size) */
    for (int ey = 0, ty = 0; ey < 256; ++ey) {
        ssx_send(SFL_OP(SFL_MAPR, ey));
        for (int ex = 0, tx = 0; ex < 256; ++ex) {
            ssx_send(SFL_DATA(SFL_ENTRY(ty * TTL_TX + tx, 0)));
            if (++tx == TTL_TX)
                tx = 0;
        }
        if (++ty == TTL_TY)
            ty = 0;
    }
    const unsigned short st = ssx_idle(30);
    if (!SSX_IS(st) || (st & 1)) {
        ssx_end();
        return;
    }
    ssxTitle = true;
}
static void ttl_frame(unsigned int scroll) /* FRAME: the clouds' picture for this scroll */
{
    const unsigned int X = 900u << 12, Z = (336u << 12) - 47418u + (scroll & 2047u) * 672u, Y = 833721733u, cs = 64u;
    ssx_send(SFL_OP(SFL_FRAME, 49));
    ssx_send(SFL_DATA(X)), ssx_send(SFL_DATA(X >> 12)), ssx_send(SFL_DATA(X >> 24));
    ssx_send(SFL_DATA(Z)), ssx_send(SFL_DATA(Z >> 12)), ssx_send(SFL_DATA(Z >> 24));
    ssx_send(SFL_DATA(Y)), ssx_send(SFL_DATA(Y >> 12)), ssx_send(SFL_DATA(Y >> 24));
    ssx_send(SFL_DATA(0)), ssx_send(SFL_DATA(0));
    ssx_send(SFL_DATA(cs)), ssx_send(SFL_DATA(cs >> 12));
}
/* the core's rows m0 .. m1 - 1 (its row 0 is the screen's line 99) into the picture */
static void ttl_rows(unsigned int m0m1)
{
    const int m0 = (int)(m0m1 & 0xFF), m1 = (int)(m0m1 >> 8);
#if defined(SCD_SDFX)
    const unsigned char *xf = floorHW && TTG->file ? TTG->file + ttl_t3()[9] : 0;
#else
    const unsigned char *xf = 0;
#endif
    const volatile unsigned int *src = SSX_PICTURE() + m0 * (SSX_COLS / 4);
    for (int m = m0; m < m1; ++m, src += SSX_COLS / 4) {
        const int y = SSX_ROWS - 1 - m;
        /* R11: with the sky the Genesis's backdrop (floorHW) the rows are written whole, 0s too - the frame buffer
           itself, not its overwrite image: nothing is drawn under the clouds and nothing clears them first */
        volatile unsigned int *dst = (volatile unsigned int *)((floorHW ? 0x24000000u : 0x24020000u) + PM_FB_PIXELS + PM_STRIDE * y);
        for (int i = 0; i < SSX_COLS / 4; i += 8) {
            dst[i] = src[i], dst[i + 1] = src[i + 1], dst[i + 2] = src[i + 2], dst[i + 3] = src[i + 3];
            dst[i + 4] = src[i + 4], dst[i + 5] = src[i + 5], dst[i + 6] = src[i + 6], dst[i + 7] = src[i + 7];
        }
        if (xf) /* R12: right of the emblem the clouds are in front of the Genesis (its planet): the colour itself,
                   without the copy's 0x40 - every cloud colour has bit 7, 0 has not */
            for (int i = xf[y]; i < SSX_COLS / 4; ++i) {
                const unsigned int v = dst[i];
                dst[i]               = v ^ ((v >> 1) & 0x40404040u);
            }
    }
}
/* R12: THE CLOUDS WITHOUT THE WAIT. Half of the clouds' time was waiting for the core's picture (6.7 to 9 ms). Now the next picture is asked for while this one is being copied: the scroll moves
   by the same amount every picture, so the next one's is known (if it turns out otherwise - the pace changed - that
   picture is asked for again and waited for, as before). The core has one picture and draws its rows from 0 up, so the
   copy goes the same way and the next FRAME is sent when 80 of the 100 rows are over here: the core is behind the copy
   all the way. */
static bool ttl_clouds(unsigned int scroll) /* (scd_pm_draw3dscene) lines 0-99; false: the SH2 draws its clouds */
{
    if (!ssxTitle)
        return false;
    scroll &= 2047u;
#if defined(SCD_SDFX)
    TtlGen *t = floorHW && TTG->file ? TTG : 0;
#else
    void *t = 0;
#endif
    unsigned short st;
    const unsigned int v0 = VBLANK_COUNT;
#if defined(SCD_SDFX)
    if (t && t->pre && t->preScroll == scroll) { /* asked for a picture ago: there by now, or nearly */
        for (;;) {
            st = SSX_STATUS();
            if (!SSX_IS(st) || VBLANK_COUNT - v0 > 4) {
                ssxTitle = false;
                return false;
            }
            if (!(st & 1))
                break;
            ssx_pause();
        }
    }
    else
#endif
    {
        st = ssx_idle(4);
        if (!SSX_IS(st) || (st & 1)) {
            ssxTitle = false;
            return false;
        }
        const unsigned char tog = (unsigned char)((st >> 3) & 1);
        ttl_frame(scroll);
        for (;;) {
            st = SSX_STATUS();
            if (!SSX_IS(st) || VBLANK_COUNT - v0 > 4) {
                ssxTitle = false;
                return false;
            }
            if (!(st & 1) && ((st >> 3) & 1) != tog)
                break;
            ssx_pause();
        }
    }
#if defined(SCD_SDFX)
    if (t) {
        const unsigned int next = (scroll + ((scroll - t->last) & 2047u)) & 2047u;
        t->last = (unsigned short)scroll;
        ttl_rows(0u | 80u << 8); /* (shared with the second SH2 it was no faster: 60 rows took this one longer than
                                    100 alone - the two wait for each other on the cart's bus) */
        ttl_frame(next);
        ttl_rows(80u | 100u << 8);
        t->pre = 1, t->preScroll = (unsigned short)next;
        return true;
    }
#endif
    ttl_rows(0u | (unsigned int)SSX_ROWS << 8);
    return true;
}
static void ssx_copy_tile(int dest) /* (scd_pm_copy_tile) the tile's pixels now pmTileMap[dest]'s */
{
    if (!ssxOn || (unsigned)dest >= TILE_COUNT)
        return;
    ssx_send(SFL_OP(SFL_REMAP, 0));
    ssx_send(SFL_DATA(dest));
    ssx_send(SFL_DATA(pmTileMap[dest]));
}
static bool ssx_active() { return ssxOn; }
static void ssx_frame_post(const TileLayer *layer) { ssx_post(layer); }
static void ssx_post_floor() /* (pm_layer_end: the picture's first layer) FRAME for the floor layer, if one is drawn */
{
    if (!ssxOn || ssxPosted || pmSkip)
        return;
    for (int s = 0; s < 4; ++s)
        if (activeTileLayers[s] < LAYER_COUNT && stageLayouts[activeTileLayers[s]].type == LAYER_3DSKY) {
            ssx_post(&stageLayouts[activeTileLayers[s]]);
            return;
        }
}
static bool ssx_sky(const TileLayer *layer, int rowEnd) { return ssxOn && ssx_copy(layer, rowEnd); } /* (PM_SKY_HOOK) */
