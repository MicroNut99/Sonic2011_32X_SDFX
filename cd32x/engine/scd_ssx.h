/* scd_ssx.h - SONIC CD32X FPGA (SCD_FPGA=1): THE SPECIAL STAGES' FLOOR DRAWN BY THE MEGA EVERDRIVE PRO'S FPGA
 *
 * The 'scdss' core (fpga/scdss; mega-pro.rbf beside the launcher on the EverDrive's SD card) draws the engine's
 * Draw3DSkyLayer - all 100 rows of the floor, every pixel the last non-zero one of its four samples, as the engine -
 * into its own SRAM; the SH2 copies the picture into its frame buffer through the overwrite image (0 bytes not
 * written: the layers drawn before it show through the floor's see-through pixels). fpga/scdss/ssx.h is the engine's
 * definition to the bit; this file is the game's side of it. plat_mars.cpp includes it in its floor section.
 *
 *  - At a special stage's start (floor_hw_begin): the key, two PINGs (no answer: no core - the floor as before), then
 *    the stage's tiles (TILE: the engine reads them from the scene image in the cart itself), the tile map (IDENT,
 *    REMAP), the layer's size and its 256 x 256 map (the engine's Init3DFloorBuffer(0), as pm_sky_fill reads it).
 *  - Each picture: FRAME (the floor layer's X, Z, height and angle) at the picture's first draw - the logic is done -
 *    and at the floor's own place in the drawing order the picture, once the engine has it, into the frame buffer.
 *  - Copy16x16Tile (scd_pm_copy_tile): REMAP. The stage's end (pm_end): OFF - the cart is krikzz's SSF mapper again.
 *  - With the Genesis sky (floorHW, R5G / R5H) the Sega CD's graphics chip no longer draws the floor: command 80's op 9
 *    (the launcher's Sub-CPU program, SCD_MODE1 + SCD_FPGA) turns the Genesis display on and moves the swirl's
 *    pictures (special stage 1) on its own; a Sub-CPU program without op 9 keeps the chip's floor (the core is turned
 *    off again). Without the Genesis sky the SH2 draws the layers as before and the engine the floor.
 *  - The core stops answering (its status is not 0xC5nn, or no picture within 4 vertical blanks): the SH2 draws the
 *    floor itself from then on (pm_sky_rows), as before.
 * Line 10 (STATE): 5CF0 no core, 5CF1 the engine has the stage, 5CF2 it stopped answering, 5CF3 the Sub-CPU has no
 * op 9 (the chip's floor), 5CF4 the floor's lines use another palette than line 0 (seen once a stage), 5CF5 the floor
 * layer moved between FRAME and the floor's draw (FRAME sent again). */
#include "../../fpga/scdss/ssx.h"

/* the command port: a 16-bit cache-through read of cart 0x3F0000 + 2 w sends the 15-bit word w and returns the
   status (w = 0: the status only); the pictures, cache-through (the engine writes them) */
#define SSX_PORT(w) (*(volatile unsigned short *)(0x22000000u + SSX_CMD + 2u * (unsigned int)(w)))
#define SSX_PICTURE(b) ((const volatile unsigned int *)(0x22000000u + SSX_PIC(b)))
#define SSX_IS(st) (((st) >> 8) == SSX_ID)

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
static void ssx_end();
static void ssx_state(unsigned short code) /* line 10 - not while op 4's / op 9's answer waits in COMM12 */
{
    if (!(flrPost & 2))
        STATE(code);
}

static unsigned short ssx_send(unsigned short w) /* one word (the queue nearly full: wait); the status */
{
    unsigned short st = SSX_PORT(w);
    for (unsigned int n = 0; (st & 2) && SSX_IS(st) && n < 4000000u; ++n) st = SSX_PORT(0);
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
    unsigned short st = SSX_PORT(0);
    while (SSX_IS(st) && (st & 1) && VBLANK_COUNT - v0 <= vbls) {
        ssx_pause();
        st = SSX_PORT(0);
    }
    return st;
}
static bool ssx_ping(unsigned int nibble)
{
    SSX_PORT(SSX_OP(SSX_PING, nibble));
    for (unsigned int t = 0; t < 4000u; ++t) {
        const unsigned short st = SSX_PORT(0);
        if (SSX_IS(st) && !(st & 1) && ((st >> 4) & 15) == nibble)
            return true;
    }
    return false;
}
static bool ssx_probe() /* the key, then two PINGs: the core answers both (a fixed cart word cannot) */
{
    SSX_PORT(SSX_KEY0);
    SSX_PORT(SSX_KEY1);
    SSX_PORT(SSX_KEY2);
    return ssx_ping(0xA) && ssx_ping(0x5);
}
static void ssx_size(const TileLayer *layer)
{
    ssxXs = layer->xsize, ssxYs = layer->ysize;
    ssx_send(SSX_OP(SSX_SIZE, ssxXs));
    ssx_send(SSX_ARG(ssxYs));
}
static void ssx_begin() /* (floor_hw_begin: special stages 1-8) the engine gets the stage's floor */
{
    ssxOn = ssxPosted = ssxPalNoted = false;
    const TileLayer *floor = &stageLayouts[0];
    const unsigned int *ih = (const unsigned int *)CART_STAGE;
    if (!pmTiles || !floor->xsize || !floor->ysize || ih[2] <= SCD_CART_TILEGFX)
        return;
    if (!ssx_probe()) {
        ssx_state(0x5CF0);
        return;
    }
    ssxKeyed = true;
    /* the tiles: the scene image's (pmTiles, in the cart), as many as it has (the engine reads them itself) */
    unsigned int count = ih[3 + 5 * SCD_CART_TILEGFX + 1] >> 8;
    if (count > TILE_COUNT)
        count = TILE_COUNT;
    const unsigned int at = (unsigned int)(unsigned long)pmTiles & 0x3FFFFEu;
    if (count) {
        ssx_send(SSX_OP(SSX_TILE, count - 1));
        ssx_send(SSX_ARG(at >> 11));
        ssx_send(SSX_ARG(at & 0x7FF));
    }
    ssx_idle(30); /* (about 30 ms for 1024 tiles) */
    ssx_send(SSX_OP(SSX_IDENT, 0));
    for (int t = 0; t < TILE_COUNT; ++t)
        if (pmTileMap[t] != t) {
            ssx_send(SSX_OP(SSX_REMAP, t));
            ssx_send(SSX_ARG(pmTileMap[t]));
        }
    ssx_size(floor);
    /* the map: the engine's tile3DFloorBuffer (Init3DFloorBuffer(0): layer 0's chunks), entry (ey, ex) the tile and its
       direction - pm_sky_fill's arithmetic */
    for (int ey = 0; ey < 256; ++ey) {
        ssx_send(SSX_OP(SSX_MAPR, ey));
        const int row = ey >> 3;
        for (int ex = 0; ex < 256; ++ex) {
            const int c     = row < floor->ysize ? floor->tiles[(ex >> 3) + (row << 8)] : 0;
            const int entry = (c << 6) + (ex & 7) + ((ey & 7) << 3);
            ssx_send(SSX_ARG(SSX_ENTRY(PM_CHUNK_TILE(entry) & (TILE_COUNT - 1), PM_CHUNK_DIR(entry))));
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
static void ssx_end() /* (floor_hw_end) OFF: the cart is krikzz's SSF mapper again */
{
    SSX_PORT(SSX_OP(SSX_OFF, 0));
    ssxKeyed = ssxOn = ssxPosted = false;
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
    ssx_send(SSX_OP(SSX_FRAME, 0));
    ssx_send(SSX_ARG(X)), ssx_send(SSX_ARG(X >> 13)), ssx_send(SSX_ARG(X >> 26));
    ssx_send(SSX_ARG(Z)), ssx_send(SSX_ARG(Z >> 13)), ssx_send(SSX_ARG(Z >> 26));
    ssx_send(SSX_ARG(Y)), ssx_send(SSX_ARG(Y >> 13)), ssx_send(SSX_ARG(Y >> 26));
    ssx_send(SSX_ARG(sn)), ssx_send(SSX_ARG(sn >> 13));
    ssx_send(SSX_ARG(cs)), ssx_send(SSX_ARG(cs >> 13));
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
        st = SSX_PORT(0);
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
    const volatile unsigned int *src = SSX_PICTURE((st >> 2) & 1);
    for (int y = top; y < rowEnd; ++y, src += SSX_COLS / 4) {
        volatile unsigned int *dst = (volatile unsigned int *)((y < r0 ? 0x24020000u : 0x24000000u) + PM_FB_PIXELS + PM_STRIDE * y);
        for (int i = 0; i < SSX_COLS / 4; i += 8) {
            dst[i] = src[i], dst[i + 1] = src[i + 1], dst[i + 2] = src[i + 2], dst[i + 3] = src[i + 3];
            dst[i + 4] = src[i + 4], dst[i + 5] = src[i + 5], dst[i + 6] = src[i + 6], dst[i + 7] = src[i + 7];
        }
    }
    return true;
}
static void ssx_copy_tile(int dest) /* (scd_pm_copy_tile) the tile's pixels now pmTileMap[dest]'s */
{
    if (!ssxOn || (unsigned)dest >= TILE_COUNT)
        return;
    ssx_send(SSX_OP(SSX_REMAP, dest));
    ssx_send(SSX_ARG(pmTileMap[dest]));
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
