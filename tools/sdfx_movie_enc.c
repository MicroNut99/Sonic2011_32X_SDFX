/* sdfx_movie_enc.c - SDFX R18: pictures for the movie player (tools/sdfx_movie.py runs it).
 *   sdfx_movie_enc <first frame> < 320 x 184 RGB24 frames > 32 KB records
 * A record: 'MVF1', long the frame's number; at 0x100 the palette (256 CRAM words; 0 black, not used by the picture);
 * at 0x300 four codebooks of 256 words (two pixels side by side) - the picture's lines 0-45, 46-91, 92-137, 138-183;
 * at 0xB00 a codebook entry for each pair of pixels, 160 a line.
 * The palette is found from the frame before's (a still sky keeps its colours), new after a cut. */
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <stdint.h>
#include <math.h>
#define W 320
#define H 184
#define N (W * H)
#define K 255
static const float wt[3] = { 0.548f, 0.633f, 0.447f };     /* square roots of about .30 .40 .20: the eye's shares */
static uint8_t in[N * 3];
static float px[3][N];
static float pal[3][256], ppal[3][256];
static int have;
static uint32_t rs = 12345;
static uint32_t rnd(void) { rs ^= rs << 13; rs ^= rs >> 17; rs ^= rs << 5; return rs; }

static int near3(float r, float g, float b, float *d)
{
    float e[256]; float m = 1e30f; int k, a = 0;
    for (k = 0; k < K; k++) { float x = pal[0][k] - r, y = pal[1][k] - g, z = pal[2][k] - b; e[k] = x * x + y * y + z * z; }
    for (k = 0; k < K; k++) if (e[k] < m) m = e[k], a = k;
    if (d) *d = m;
    return a;
}
static void to5(int k)          /* a colour as the 32X has it (5 bits a part) */
{
    int c;
    for (c = 0; c < 3; c++) {
        float v = pal[c][k] / wt[c]; int q = (int)(v * 31 / 255 + .5f);
        q = q < 0 ? 0 : q > 31 ? 31 : q;
        pal[c][k] = q * 255.0f / 31 * wt[c];
    }
}
static double palette(int fresh, int rounds)
{
    static double s[3][256]; static int n[256];
    int i, k, r, c; double err = 0; int step = 3;
    if (fresh) for (k = 0; k < K; k++) { i = rnd() % N; for (c = 0; c < 3; c++) pal[c][k] = px[c][i]; }
    for (r = 0; r < rounds; r++) {
        float worst[16]; int wi[16], nw = 0;
        memset(s, 0, sizeof s); memset(n, 0, sizeof n); err = 0;
        for (i = r % step; i < N; i += step) {
            float d; k = near3(px[0][i], px[1][i], px[2][i], &d);
            for (c = 0; c < 3; c++) s[c][k] += px[c][i];
            n[k]++; err += d;
            if (nw < 16) worst[nw] = d, wi[nw++] = i;
            else { int m = 0, j; for (j = 1; j < 16; j++) if (worst[j] < worst[m]) m = j; if (d > worst[m] && (rnd() & 3) == 0) worst[m] = d, wi[m] = i; }
        }
        for (k = 0; k < K; k++) {
            if (n[k]) for (c = 0; c < 3; c++) pal[c][k] = (float)(s[c][k] / n[k]);
            else if (nw) { nw--; for (c = 0; c < 3; c++) pal[c][k] = px[c][wi[nw]]; }  /* unused: to a badly served pixel */
        }
    }
    return err / (N / step);
}
int main(int argc, char **argv)
{
    long f = argc > 1 ? atol(argv[1]) : 0;
    static uint8_t rec[32768];
    while (fread(in, 1, sizeof in, stdin) == sizeof in) {
        int i, k, c, s; double e;
        for (i = 0; i < N; i++) for (c = 0; c < 3; c++) px[c][i] = in[3 * i + c] * wt[c];
        if (!have) palette(1, 14);
        else {
            memcpy(ppal, pal, sizeof pal);
            e = palette(0, 4);
            if (e > 40) { palette(1, 14); }                /* a cut: from scratch */
        }
        have = 1;
        for (k = 0; k < K; k++) to5(k);
        memset(rec, 0, sizeof rec);
        memcpy(rec, "MVF1", 4);
        rec[4] = f >> 24, rec[5] = f >> 16, rec[6] = f >> 8, rec[7] = f;
        for (k = 0; k < K; k++) {
            int v = 0;
            for (c = 0; c < 3; c++) v |= (int)(pal[c][k] / wt[c] * 31 / 255 + .5f) << (5 * c);
            rec[0x100 + 2 * (k + 1)] = v >> 8; rec[0x101 + 2 * (k + 1)] = v;
        }
        for (s = 0; s < 4; s++) {
            enum { M = 46 * 160 };
            static float v[6][M], q[6][256]; static double sum[6][256]; static int cnt[256], ix[M]; static float dd[M];
            int r, j;
            for (i = 0; i < M; i++) { int p = (s * 46 + i / 160) * W + i % 160 * 2; for (c = 0; c < 3; c++) v[c][i] = px[c][p], v[3 + c][i] = px[c][p + 1]; }
            for (k = 0; k < 256; k++) { i = rnd() % M; for (c = 0; c < 6; c++) q[c][k] = v[c][i]; }
            for (r = 0; r <= 14; r++) {
                if (r == 14)                                /* the entries as they will be shown */
                    for (k = 0; k < 256; k++) {
                        int a = near3(q[0][k], q[1][k], q[2][k], 0), b = near3(q[3][k], q[4][k], q[5][k], 0);
                        rec[0x300 + s * 512 + 2 * k] = a + 1; rec[0x301 + s * 512 + 2 * k] = b + 1;
                        for (c = 0; c < 3; c++) q[c][k] = pal[c][a], q[3 + c][k] = pal[c][b];
                    }
                memset(sum, 0, sizeof sum); memset(cnt, 0, sizeof cnt);
                for (i = 0; i < M; i++) {
                    float t[256]; float m = 1e30f; int a = 0;
                    for (k = 0; k < 256; k++) {
                        float x = 0, y;
                        y = q[0][k] - v[0][i]; x += y * y; y = q[1][k] - v[1][i]; x += y * y; y = q[2][k] - v[2][i]; x += y * y;
                        y = q[3][k] - v[3][i]; x += y * y; y = q[4][k] - v[4][i]; x += y * y; y = q[5][k] - v[5][i]; x += y * y;
                        t[k] = x;
                    }
                    for (k = 0; k < 256; k++) if (t[k] < m) m = t[k], a = k;
                    ix[i] = a; dd[i] = m; cnt[a]++;
                    for (c = 0; c < 6; c++) sum[c][a] += v[c][i];
                }
                if (r < 14)
                    for (k = 0; k < 256; k++) {
                        if (cnt[k]) for (c = 0; c < 6; c++) q[c][k] = (float)(sum[c][k] / cnt[k]);
                        else {                              /* unused: the worst of a few pairs */
                            int b = rnd() % M;
                            for (j = 0; j < 24; j++) { i = rnd() % M; if (dd[i] > dd[b]) b = i; }
                            dd[b] = 0;
                            for (c = 0; c < 6; c++) q[c][k] = v[c][b];
                        }
                    }
            }
            for (i = 0; i < M; i++) rec[0xB00 + s * M + i] = ix[i];
        }
        fwrite(rec, 1, sizeof rec, stdout);
        f++;
    }
    return 0;
}
