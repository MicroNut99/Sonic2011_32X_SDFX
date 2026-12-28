/* sfloor.c - the reference model of the special stages' floor engine (sfloor.h is its definition).
 * Plain C (C99): the ares model, the Verilator check and the PC check build this same file.
 * MIT licence; Sonic2011_32X_SDFX, 2026. */
#include "sfloor.h"
#include <string.h>

#define CHIP_W(cart) (((cart) - 0x800000u) >> 1)

void sfl_reset(Sfl *s)
{
    /* (the picture and the PSRAM keep what they had; the remap table is the identity after a reset, as the RTL's
       block RAM is loaded with it) */
    for (int i = 0; i < 1024; ++i) s->remap[i] = (uint16_t)i, s->tmask[i] = s->rmask[i] = 0xFFFF;
    s->xsize = s->ysize = 1;
    s->ping = s->toggle = 0;
    s->op = s->arg = s->n = s->need = 0;
    s->maprow = 0;
}

uint16_t sfl_status(const Sfl *s) { return (uint16_t)(SFL_ID << 8 | (s->ping & 15) << 4 | (s->toggle & 1) << 3); }

int sfl_answers(uint32_t cart)
{
    cart &= 0x3FFFFF;
    return cart >= SFL_PIC && cart < SFL_END;
}

uint16_t sfl_read(const Sfl *s, uint32_t cart)
{
    cart &= 0x3FFFFE;
    if (cart >= SFL_CMD)
        return sfl_status(s);
    cart = (cart - SFL_PIC) >> 1;
    return cart < SFL_PIC_WORDS ? s->pic[cart] : 0;
}

/* the RTL's caches, for its time (s->clocks): a map entry and a tile word per sample row */
typedef struct { int ev[2], wv[2]; uint32_t et[2], wt[2]; } SflCache;

/* one sample of the engine's floor: X, Y with 12 bits of fraction a pixel of the layer (unsigned: a negative one is
   outside, as the engine's tileX > -1 test). The port's pm_sky_sample with PM_SKY_FLIPY 0xF0 */
static inline uint8_t sfl_sample(Sfl *s, uint32_t X, uint32_t Y, SflCache *c, int h)
{
    const uint32_t tx = X >> 12, ty = Y >> 12;
    s->clocks += 1;
    if (tx >= (uint32_t)s->xsize << 7 || ty >= (uint32_t)s->ysize << 7)
        return 0;
    const uint32_t cell = (ty >> 4) << 8 | (tx >> 4);
    const uint16_t e = s->chip[CHIP_W(SFL_MAP) + cell] & 0x0FFF;
    if (!c->ev[h] || c->et[h] != cell) { c->ev[h] = 1; c->et[h] = cell; s->clocks += SFL_CLK_RD; s->reads++; }
    s->clocks += 1;
    const uint32_t t = s->remap[e & 1023], d = e >> 10 & 3;
    const uint32_t px = (tx & 15) ^ ((d & 1) ? 15u : 0u), py = (ty & 15) ^ ((d & 2) ? 15u : 0u);
    if (!(s->rmask[e & 1023] >> ((py >> 2) * 4 + (px >> 2)) & 1))
        return 0; /* (its 4 x 4 block has no pixel: no read) */
    const uint32_t o = (t << 8) + (py << 4) + px;
    if (!c->wv[h] || c->wt[h] != (o >> 1)) { c->wv[h] = 1; c->wt[h] = o >> 1; s->clocks += SFL_CLK_RD; s->reads++; }
    const uint16_t w = s->chip[CHIP_W(SFL_TILES) + (o >> 1)];
    return (uint8_t)((o & 1) ? (w & 0xFF) : (w >> 8));
}

/* the floor's rows (Draw3DSkyLayer): output row k (screen line 124 + k) is drawn by the engine's sample rows
   i = 8 + 2k and i + 1. Each sample row: q = Y / (i << 8); the step dX = q * -cos >> 9, dY = sin * q >> 9; the
   row's first sample X0 = X + (3 sin q >> 2) - 320 dX, Y0 = Z + (3 cos q >> 2) - 320 dY; sample m at X0 + m dX,
   Y0 + m dY. Pixel p gets samples 2p, 2p + 1 of row i, then of row i + 1: the last non-zero one shows. The SH2's
   32-bit arithmetic (gcc for the SH2: products wrap, >> on a negative int is arithmetic) */
void sfl_frame(Sfl *s, int32_t X, int32_t Z, int32_t Y, int32_t sn, int32_t cs, int first)
{
    SflCache c0;
    memset(&c0, 0, sizeof(c0));
    for (int k = 0; k < SFL_ROWS; ++k) {
        s->clocks += SFL_CLK_ROW;
        uint32_t x0[2], y0[2], dx[2], dy[2];
        for (int h = 0; h < 2; ++h) {
            const int32_t ii = 8 + (first & 255) + 2 * k + h;
            const int32_t q  = Y / (ii << 8);
            const int32_t xb = (int32_t)((uint32_t)q * (uint32_t)(-cs)) >> 9;
            const int32_t yb = (int32_t)((uint32_t)sn * (uint32_t)q) >> 9;
            const int32_t a  = (int32_t)((uint32_t)(3 * sn) * (uint32_t)q) >> 2;
            const int32_t b  = (int32_t)((uint32_t)(3 * cs) * (uint32_t)q) >> 2;
            x0[h] = (uint32_t)X + (uint32_t)a - (uint32_t)xb * 320u;
            y0[h] = (uint32_t)Z + (uint32_t)b - (uint32_t)yb * 320u;
            dx[h] = (uint32_t)xb;
            dy[h] = (uint32_t)yb;
        }
        for (int p = 0; p < SFL_COLS; p += 2) {
            uint8_t c[2];
            for (int j = 0; j < 2; ++j) {
                const uint32_t m = 2u * (uint32_t)(p + j);
                uint8_t v = sfl_sample(s, x0[1] + (m + 1) * dx[1], y0[1] + (m + 1) * dy[1], &c0, 1);
                if (!v)
                    v = sfl_sample(s, x0[1] + m * dx[1], y0[1] + m * dy[1], &c0, 1);
                if (!v)
                    v = sfl_sample(s, x0[0] + (m + 1) * dx[0], y0[0] + (m + 1) * dy[0], &c0, 0);
                if (!v)
                    v = sfl_sample(s, x0[0] + m * dx[0], y0[0] + m * dy[0], &c0, 0);
                c[j] = v;
            }
            s->pic[(uint32_t)k * (SFL_COLS / 2) + (uint32_t)(p >> 1)] = (uint16_t)(c[0] << 8 | c[1]);
            s->clocks += SFL_CLK_PAIR;
        }
    }
}

static int sfl_need(int op)
{
    switch (op) {
    case SFL_SIZE: return 1;
    case SFL_MAPR: return 256;
    case SFL_TMASK: return 1;
    case SFL_REMAP: return 2;
    case SFL_FRAME: return 13;
    default: return 0;
    }
}

static int sfl_clampsize(uint32_t v)
{
    v &= 63;
    return v == 0 ? 1 : v > 32 ? 32 : (int)v;
}

static void sfl_exec(Sfl *s)
{
    switch (s->op) {
    case SFL_SIZE:
        s->xsize = sfl_clampsize((uint32_t)s->arg);
        s->ysize = sfl_clampsize(s->w[0]);
        break;
    case SFL_TMASK: {
        const uint32_t count = (s->w[0] & 1023) + 1;
        for (uint32_t t = 0; t < count; ++t) { /* word w of a tile: row w >> 3, pixels 2 (w & 7) and + 1 - block bit
                                                  (w >> 5) * 4 + ((w & 7) >> 1) */
            uint16_t m = 0;
            for (uint32_t w = 0; w < 128; ++w)
                if (s->chip[CHIP_W(SFL_TILES) + t * 128 + w])
                    m |= (uint16_t)(1u << ((w >> 5) * 4 + ((w & 7) >> 1)));
            s->tmask[t] = m;
        }
        s->reads += count * 128;
        s->clocks += (uint64_t)count * 128 * SFL_CLK_MASKW;
        break;
    }
    case SFL_REMAP:
        s->remap[s->w[0] & 1023] = (uint16_t)(s->w[1] & 1023);
        s->rmask[s->w[0] & 1023] = s->tmask[s->w[1] & 1023];
        break;
    case SFL_IDENT:
        for (int i = 0; i < 1024; ++i) s->remap[i] = (uint16_t)i, s->rmask[i] = s->tmask[i];
        s->clocks += 2048;
        break;
    case SFL_FRAME: {
        const int32_t X  = (int32_t)(s->w[0] | s->w[1] << 12 | s->w[2] << 24);
        const int32_t Z  = (int32_t)(s->w[3] | s->w[4] << 12 | s->w[5] << 24);
        const int32_t Y  = (int32_t)(s->w[6] | s->w[7] << 12 | s->w[8] << 24);
        const int32_t sn = (int16_t)(s->w[9] | (s->w[10] & 15) << 12);
        const int32_t cs = (int16_t)(s->w[11] | (s->w[12] & 15) << 12);
        sfl_frame(s, X, Z, Y, sn, cs, s->arg);
        s->toggle ^= 1;
        break;
    }
    case SFL_PING:
        s->ping = s->arg & 15;
        break;
    default:
        break;
    }
    s->op = 0;
}

void sfl_port(Sfl *s, uint16_t w)
{
    w &= 0x1FFF;
    if (w & 0x1000) { /* a command: (a command that was still waiting for words is dropped) */
        s->op   = w >> 8 & 15;
        s->arg  = w & 255;
        s->n    = 0;
        s->need = sfl_need(s->op);
        if (s->op == SFL_MAPR)
            s->maprow = s->arg & 255;
        if (!s->need)
            sfl_exec(s);
        return;
    }
    if (!s->op || s->n >= s->need)
        return; /* (a data word with no command: dropped) */
    if (s->op == SFL_MAPR) {
        s->chip[CHIP_W(SFL_MAP) + (uint32_t)s->maprow * 256 + (uint32_t)s->n] = (uint16_t)(w & 0x0FFF);
        s->writes++;
        if (++s->n == s->need)
            s->op = 0;
        return;
    }
    s->w[s->n++] = w & 0x0FFF;
    if (s->n == s->need)
        sfl_exec(s);
}
