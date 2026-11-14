/* ssx_test.c - the model (ssx.c) against the engine's own Draw3DSkyLayer (RSDKv3 Drawing.cpp, the software
 * renderer, drawStageGFXHQ off), copied below line for line with an identity palette (each pixel keeps its index):
 * random maps, tiles, remaps, positions and angles, every pixel of the 100 rows compared.
 *   cc -O2 -I.. ssx_test.c ../ssx.c -o ssx_test -lm && ./ssx_test [frames]
 * MIT licence; Sonic CD 2011 CD32X, 2026. */
#include "ssx.h"
#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#define SCREEN_XSIZE 320
#define SCREEN_YSIZE 224                 /* the port's (PM_LINES) */
#define TILE_SIZE 16
#define GFX_LINESIZE 328                 /* the port's PM_STRIDE */
#define GFX_LINESIZE_DOUBLE (GFX_LINESIZE * 2)
#define FLIPY_BASE 240                   /* the port's PM_SKY_FLIPY 0xF0 (the original's SCREEN_YSIZE) */
enum { FLIP_NONE, FLIP_X, FLIP_Y, FLIP_XY };

static int sinM[512], cosM[512];
static unsigned short floorBuf[0x10000];  /* tile3DFloorBuffer: here one chunk entry per 16 x 16 cell */
static int gfxDataPos[0x10000];
static unsigned char direction[0x10000];
static unsigned char gfx[1024 * 256];     /* tilesetGFXData */
static unsigned short frame[SCREEN_YSIZE * GFX_LINESIZE];

/* the engine's Draw3DSkyLayer, RENDER_SW, !drawStageGFXHQ - only the names of its tables changed */
static void ref_draw3dsky(int xsize, int ysize, int XPos, int ZPos, int YPos, int angle)
{
    int layerWidth         = xsize << 7;
    int layerHeight        = ysize << 7;
    int layerYPos          = YPos;
    int sinValue           = sinM[angle & 0x1FF];
    int cosValue           = cosM[angle & 0x1FF];
    unsigned short *bufferPtr = &frame[((SCREEN_YSIZE / 2) + 12) * GFX_LINESIZE];
    int layerXPos          = XPos >> 4;
    int layerZPos          = ZPos >> 4;
    for (int i = TILE_SIZE / 2; i < SCREEN_YSIZE - TILE_SIZE; ++i) {
        int xBuffer    = layerYPos / (i << 8) * -cosValue >> 9;
        int yBuffer    = sinValue * (layerYPos / (i << 8)) >> 9;
        int XPosL      = layerXPos + (3 * sinValue * (layerYPos / (i << 8)) >> 2) - xBuffer * SCREEN_XSIZE;
        int YPosL      = layerZPos + (3 * cosValue * (layerYPos / (i << 8)) >> 2) - yBuffer * SCREEN_XSIZE;
        int lineBuffer = 0;
        while (lineBuffer < GFX_LINESIZE_DOUBLE) {
            int tileX = XPosL >> 12;
            int tileY = YPosL >> 12;
            if (tileX > -1 && tileX < layerWidth && tileY > -1 && tileY < layerHeight) {
                int chunk                = floorBuf[(YPosL >> 16 << 8) + (XPosL >> 16)];
                const unsigned char *tilePixel = &gfx[gfxDataPos[chunk]];
                switch (direction[chunk]) {
                    case FLIP_NONE: tilePixel += TILE_SIZE * (tileY & 0xF) + (tileX & 0xF); break;
                    case FLIP_X: tilePixel += TILE_SIZE * (tileY & 0xF) + 0xF - (tileX & 0xF); break;
                    case FLIP_Y: tilePixel += (tileX & 0xF) + FLIPY_BASE - TILE_SIZE * (tileY & 0xF); break;
                    case FLIP_XY: tilePixel += 0xF - (tileX & 0xF) + FLIPY_BASE - TILE_SIZE * (tileY & 0xF); break;
                    default: break;
                }
                if (*tilePixel > 0)
                    *bufferPtr = *tilePixel; /* (activePalette[*tilePixel]: the identity here) */
            }
            if (lineBuffer & 1)
                ++bufferPtr;
            lineBuffer++;
            XPosL += xBuffer;
            YPosL += yBuffer;
        }
        if (!(i & 1))
            bufferPtr -= GFX_LINESIZE;
    }
}

static uint32_t rnd = 12345;
static uint32_t r32(void) { rnd ^= rnd << 13; rnd ^= rnd >> 17; rnd ^= rnd << 5; return rnd; }
static uint16_t cart_gfx(void *ctx, uint32_t a) /* the cart for TILE: the tiles' pixels at cart 0 */
{
    (void)ctx;
    return a + 1 < sizeof(gfx) ? (uint16_t)(gfx[a] << 8 | gfx[a + 1]) : 0;
}
static void cmd(Ssx *s, uint16_t w) { ssx_port(s, w, cart_gfx, 0); }

int main(int argc, char **argv)
{
    int frames = argc > 1 ? atoi(argv[1]) : 400;
    for (int i = 0; i < 512; ++i) {
        sinM[i] = (int)(sin((i / 256.0) * M_PI) * 4096.0);
        cosM[i] = (int)(cos((i / 256.0) * M_PI) * 4096.0);
    }
    sinM[0x00] = 0; sinM[0x80] = 0x1000; sinM[0x100] = 0; sinM[0x180] = -0x1000; /* (as Math.cpp) */
    cosM[0x00] = 0x1000; cosM[0x80] = 0; cosM[0x100] = -0x1000; cosM[0x180] = 0;
    static Ssx s;
    ssx_reset(&s);
    cmd(&s, SSX_KEY0), cmd(&s, SSX_KEY1), cmd(&s, SSX_KEY2); /* (on: the tiles, the remap and the size by commands) */
    long bad = 0, pixels = 0, opaque = 0;
    for (int f = 0; f < frames; ++f) {
        /* a new floor every 25 frames: sizes, tiles (some pixels 0), map, remap */
        if (f % 25 == 0) {
            int xs = 1 + (int)(r32() % 32), ys = 1 + (int)(r32() % 32);
            if (f % 100 == 0) xs = ys = 32;
            int ntiles = 1 + (int)(r32() % 1024), zeros = (int)(r32() % 4); /* 0: none ... 3: most */
            for (int t = 0; t < ntiles * 256; ++t) {
                uint32_t v = r32();
                gfx[t] = (unsigned char)(((v >> 8) % 4 < (uint32_t)zeros) ? 0 : (v & 0xFF) | 1);
            }
            /* TILE (the pixels from the cart: the 4 x 4 blocks' masks with them), IDENT, then the remaps */
            cmd(&s, SSX_OP(SSX_TILE, 1023)), cmd(&s, SSX_ARG(0)), cmd(&s, SSX_ARG(0));
            cmd(&s, SSX_OP(SSX_IDENT, 0));
            if (f % 50 == 25) /* some tiles shown with another one's pixels (Copy16x16Tile) */
                for (int n = 0; n < 40; ++n) {
                    const uint32_t lt = r32() % 1024, pt = r32() % (uint32_t)ntiles;
                    cmd(&s, SSX_OP(SSX_REMAP, lt)), cmd(&s, SSX_ARG(pt));
                }
            for (int my = 0; my < 256; ++my)
                for (int mx = 0; mx < 256; ++mx) {
                    int tile = (int)(r32() % ntiles), dir = (int)(r32() % 4);
                    int idx = (my << 8) + mx;
                    floorBuf[idx]   = (unsigned short)idx;
                    gfxDataPos[idx] = s.remap[tile] << 8;
                    direction[idx]  = (unsigned char)dir;
                    s.sram[(SSX_MAP >> 1) + idx] = SSX_ENTRY(tile, dir);
                }
            cmd(&s, SSX_OP(SSX_SIZE, xs)), cmd(&s, SSX_ARG(ys));
        }
        /* a position: the special stages' range, and now and then anything */
        int XPos, ZPos, YPos, angle = (int)(r32() & 0x1FF);
        if (f % 7 == 3) {
            XPos = (int)r32(), ZPos = (int)r32(), YPos = (int)r32();
        } else {
            XPos = (int)(r32() % (s.xsize << 23)) - (1 << 22), ZPos = (int)(r32() % (s.ysize << 23)) - (1 << 22);
            YPos = (int)(0x80000 + r32() % 0x1000000);
        }
        for (int i = 0; i < SCREEN_YSIZE * GFX_LINESIZE; ++i) frame[i] = 0;
        ref_draw3dsky(s.xsize, s.ysize, XPos, ZPos, YPos, angle);
        const int b = f & 1;
        ssx_frame(&s, b, XPos >> 4, ZPos >> 4, YPos, sinM[angle], cosM[angle]);
        for (int k = 0; k < SSX_ROWS; ++k)
            for (int p = 0; p < SSX_COLS; ++p) {
                uint16_t w = s.sram[(SSX_PIC0 >> 1) + b * (0x8000 >> 1) + k * 160 + p / 2];
                int m = (p & 1) ? (w & 0xFF) : (w >> 8);
                int r = frame[(124 + k) * GFX_LINESIZE + p];
                pixels++;
                opaque += m != 0;
                if (m != r) {
                    if (bad < 10)
                        printf("frame %d row %d pixel %d: model %d engine %d (X %08x Z %08x Y %08x angle %d size %d x %d)\n", f, k, p,
                               m, r, XPos, ZPos, YPos, angle, s.xsize, s.ysize);
                    bad++;
                }
            }
    }
    printf("%d frames, %ld pixels (%ld not 0): %ld differ\n", frames, pixels, opaque, bad);
    return bad != 0;
}
