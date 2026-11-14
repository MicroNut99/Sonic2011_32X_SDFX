// tb.cpp - the Verilator check of map_scdss.sv + ssx_core.sv against the model (ssx.c), through the console's pins.
//
// The console here is hard on the cart: it takes its data 60 ns (3 clocks) into a read of the engine's window (the
// console has been measured to take it that early: ares_android README-FPGA-FINDINGS.md section 1), its reads last
// 7-14 clocks with gaps of 2-5, and between the engine's work it reads the cart's other windows and the picture not
// being drawn (TRAFFIC % of the time). The memories answer garbage until an address and OE have been steady:
// PSRAM 4 clocks (70 ns parts), SRAM 1 clock. Every command word the console sends goes to the model too; every
// picture word the console reads back is compared with the model's.
//   make && ./obj_dir/Vtb_top [frames] [traffic %] [seed] [floor.ssxf camera.txt]      exit 0 = no difference
// With a floor file (test/ssx_floor.py: a special stage's own map and tiles, made from the owner's Data.rsdk) and a
// camera file (lines "angle XPos YPos ZPos", the 3D layer's values recorded in ares), the frames follow that path.
// MIT licence; Sonic CD 2011 CD32X, 2026.
#include "Vtb_top.h"
#include "verilated.h"
#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include "../ssx.h"
#include <algorithm>
#include <array>
#include <vector>

static Vtb_top *t;
static uint16_t psram[2][1 << 22];
static uint16_t sramm[1 << 18];
static uint64_t clocks;
static uint32_t rnd = 1;
static uint32_t r32() { rnd ^= rnd << 13; rnd ^= rnd >> 17; rnd ^= rnd << 5; return rnd; }
static int traffic = 30;
static int banks[8] = { 0, 1, 2, 3, 4, 5, 6, 7 };
static Ssx m;
static long bad = 0;
static std::vector<uint8_t> flr;                        // a real floor (ssx_floor.py), or none
static std::vector<std::array<int32_t, 4>> cam;         // its camera path
static int sinM(int a) { a &= 511; if (a == 0 || a == 256) return 0; if (a == 128) return 4096; if (a == 384) return -4096;
                         return (int)(sin(a / 256.0 * M_PI) * 4096.0); }
static int cosM(int a) { a &= 511; if (a == 128 || a == 384) return 0; if (a == 0) return 4096; if (a == 256) return -4096;
                         return (int)(cos(a / 256.0 * M_PI) * 4096.0); }

struct Track { uint32_t a = ~0u; bool oe = false; int steady = 0; };
static Track k0, k1, ks;
static int eff(const Track &k, uint32_t a, bool oe) { return (k.a == a && k.oe == oe) ? k.steady : 0; }
static void settle()
{
    for (int i = 0; i < 4; ++i) {
        t->eval();
        uint32_t a0 = (t->rom0_addr >> 1) & 0x3FFFFF, a1 = (t->rom1_addr >> 1) & 0x3FFFFF, as = (t->sram_addr >> 1) & 0x3FFFF;
        t->rom0_do = (t->rom0_oe && eff(k0, a0, true) >= 4) ? psram[0][a0] : (uint16_t)r32();
        t->rom1_do = (t->rom1_oe && eff(k1, a1, true) >= 4) ? psram[1][a1] : (uint16_t)r32();
        t->sram_do = (t->sram_oe && eff(ks, as, true) >= 1) ? sramm[as] : (uint16_t)r32();
        t->bram_do = 0xFFFF;
    }
}
static void track(Track &k, uint32_t a, bool oe)
{
    if (k.a == a && k.oe == oe) k.steady++;
    else { k.a = a; k.oe = oe; k.steady = 1; }
}
static void tick()
{
    settle();
    // the edge: writes, then the memories' steadiness
    uint32_t as = (t->sram_addr >> 1) & 0x3FFFF;
    if (t->sram_we_hi) sramm[as] = (uint16_t)((sramm[as] & 0x00FF) | (t->sram_dati & 0xFF00));
    if (t->sram_we_lo) sramm[as] = (uint16_t)((sramm[as] & 0xFF00) | (t->sram_dati & 0x00FF));
    track(k0, (t->rom0_addr >> 1) & 0x3FFFFF, t->rom0_oe);
    track(k1, (t->rom1_addr >> 1) & 0x3FFFFF, t->rom1_oe);
    track(ks, as, t->sram_oe);
    t->clk = 1; t->eval();
    t->clk = 0; t->eval();
    clocks++;
}
static void idle(int n)
{
    t->cpu_ce_lo = 1; t->cpu_oe = 1; t->cpu_we_lo = 1; t->cpu_we_hi = 1; t->cpu_tim = 1;
    for (int i = 0; i < n; ++i) tick();
}
// one console read of cart `cart` (0-0x3FFFFF): the data taken `at` clocks in (-1: at the end)
static uint16_t raw_read(uint32_t cart, int at)
{
    int len = 7 + (int)(r32() % 8);
    if (at >= len) at = len - 1;
    if (at < 0) at = len - 1;
    t->cpu_addr = cart & 0x3FFFFE; t->cpu_tim = 1; t->cpu_we_lo = 1; t->cpu_we_hi = 1;
    t->cpu_ce_lo = 0; t->cpu_oe = 0;
    uint16_t got = 0;
    for (int c = 0; c < len; ++c) {
        if (c == at) { settle(); got = t->map_oe ? t->map_do : (uint16_t)0xDEAD; }
        tick();
    }
    idle(2 + (int)(r32() % 4));
    return got;
}
static uint16_t cart_word(uint32_t cart)               // what the cart holds there (the console's view, engine off)
{
    int b = banks[(cart >> 19) & 7];
    if (b == 31) return 0xFFFF;
    return psram[b >> 4][((uint32_t)(b & 15) << 18) | ((cart & 0x7FFFF) >> 1)];
}
static uint16_t model_cart(void *, uint32_t cart) { return cart_word(cart); }
static int picBusy = -1;                                 // the picture the engine may be drawing (not read as traffic)
static void some_traffic()
{
    while ((int)(r32() % 100) < traffic) {
        uint32_t w = r32() % 7;                          // windows 0-6: the PSRAM (data at the end of the read)
        if (r32() % 4 == 0 && m.on) {                    // or the picture not being drawn (60 ns)
            int b = picBusy >= 0 ? picBusy ^ 1 : (int)(r32() & 1);
            uint32_t a = SSX_PIC(b) + 2 * (r32() % 16000);
            uint16_t g = raw_read(a, 3), e = ssx_read(&m, a);
            if (g != e) { if (bad < 20) printf("traffic: picture %06x read %04x, model %04x\n", a, g, e); bad++; }
        } else {
            uint32_t a = w << 19 | (r32() & 0x7FFFE);
            uint16_t g = raw_read(a, -1), e = cart_word(a);
            if (g != e) { if (bad < 20) printf("traffic: cart %06x read %04x, the cart holds %04x\n", a, g, e); bad++; }
        }
    }
}
static uint16_t status()
{
    some_traffic();
    return raw_read(SSX_CMD, 3);
}
static void word(uint16_t w)                             // a command port word: the engine's and the model's
{
    some_traffic();
    raw_read(SSX_CMD + 2u * w, 3);
    ssx_port(&m, w, model_cart, nullptr);
}
static void wait_room()
{
    for (int n = 0; n < 200000; ++n)
        if (!(status() & 2)) return;
    printf("FULL never cleared\n"); bad++;
}
static void reg_write(int n, int v)                      // the SSF bank register of window n (a 68000 word write)
{
    t->cpu_addr = 0xA130F0 + 2 * n; t->cpu_data = (uint16_t)v;
    t->cpu_ce_lo = 1; t->cpu_oe = 1; t->cpu_tim = 0; t->cpu_we_lo = 0; t->cpu_we_hi = 0;
    for (int i = 0; i < 6; ++i) tick();
    idle(4);
    banks[n] = v & 31;
}

int main(int argc, char **argv)
{
    Verilated::commandArgs(argc, argv);
    int frames = argc > 1 ? atoi(argv[1]) : 12;
    traffic    = argc > 2 ? atoi(argv[2]) : 30;
    rnd        = argc > 3 ? (uint32_t)atoi(argv[3]) | 1 : 1;
    if (argc > 5) {
        FILE *fp = fopen(argv[4], "rb");
        if (!fp) { printf("no %s\n", argv[4]); return 2; }
        int ch; while ((ch = fgetc(fp)) != EOF) flr.push_back((uint8_t)ch);
        fclose(fp);
        fp = fopen(argv[5], "r");
        if (!fp) { printf("no %s\n", argv[5]); return 2; }
        std::array<int32_t, 4> c;
        while (fscanf(fp, "%d %d %d %d", &c[0], &c[1], &c[2], &c[3]) == 4) cam.push_back(c);
        fclose(fp);
    }
    t = new Vtb_top;
    for (int c = 0; c < 2; ++c) for (int i = 0; i < (1 << 22); ++i) psram[c][i] = (uint16_t)(i * 0x9E37 + c);
    for (int i = 0; i < (1 << 18); ++i) sramm[i] = (uint16_t)r32();
    memcpy(m.sram, sramm, sizeof(m.sram));               // (the same unknown power-on contents)
    ssx_reset(&m);
    t->clk = 0; t->rst = 1; idle(10); t->rst = 0; idle(1100);

    // off: window 7 is the cart's
    for (int i = 0; i < 8; ++i) {
        uint32_t a = SSX_WIN + 2 * (r32() % 0x40000);
        uint16_t g = raw_read(a, -1);
        if (g != cart_word(a)) { printf("off: %06x read %04x, the cart holds %04x\n", a, g, cart_word(a)); bad++; }
    }
    // the key, two pings (again after OFF, below: the core turned on a second time)
    auto key_on = [&]() {
        word(SSX_KEY0); word(SSX_KEY1); word(SSX_KEY2);
        for (int pg : { 0xA, 0x5 }) {
            word(SSX_OP(SSX_PING, pg));
            uint16_t s = 0;
            for (int n = 0; n < 1000 && (((s = status()) >> 4 & 15) != pg || (s & 1)); ++n) {}
            if ((s >> 8) != SSX_ID || (s >> 4 & 15) != pg) { printf("ping %x: status %04x\n", pg, s); bad++; }
        }
    };
    key_on();
    long frameClocks = 0, frameMax = 0;
    auto one_frame = [&](int f) {
        if (!flr.empty() && f == 0) { // the real floor: its tiles at cart 0x100000, its map, its size
            int xs = flr[4], ys = flr[5], ntiles = flr[6] << 8 | flr[7];
            const uint8_t *map = &flr[8], *pix = &flr[8 + 131072];
            uint32_t at = 0x100000;
            for (int i = 0; i < ntiles * 128; ++i) {
                uint32_t a = (at + 2 * i) & 0x3FFFFE;
                int b = banks[(a >> 19) & 7];
                psram[b >> 4][((uint32_t)(b & 15) << 18) | ((a & 0x7FFFF) >> 1)] = (uint16_t)(pix[2 * i] << 8 | pix[2 * i + 1]);
            }
            word(SSX_OP(SSX_TILE, ntiles - 1)); word(SSX_ARG(at >> 11 & 0x7FF)); word(SSX_ARG(at & 0x7FF));
            word(SSX_OP(SSX_IDENT, 0));
            word(SSX_OP(SSX_SIZE, xs)); word(SSX_ARG(ys));
            for (int my = 0; my < 256; ++my) {
                wait_room();
                word(SSX_OP(SSX_MAPR, my));
                for (int mx = 0; mx < 256; ++mx) {
                    if ((mx & 127) == 127) wait_room();
                    word(SSX_ARG(map[2 * (my * 256 + mx)] << 8 | map[2 * (my * 256 + mx) + 1]));
                }
            }
            printf("the real floor: %d x %d chunks, %d tiles, clock %llu\n", xs, ys, ntiles, (unsigned long long)clocks);
        }
        if (flr.empty() && f % 4 == 0) { // a new floor
            int xs = 1 + (int)(r32() % 32), ys = 1 + (int)(r32() % 32);
            if (f % 8 == 0) xs = ys = 32;
            int ntiles = 1 + (int)(r32() % 1024), zeros = (int)(r32() % 4);
            reg_write(2, (f / 4) & 1 ? 20 : 2);          // (the tiles from PSRAM chip 1 now and then: the banks' shadow)
            uint32_t at = 0x100000 + 2 * (r32() % 0x8000);
            for (int i = 0; i < ntiles * 128; ++i) {
                uint32_t a = (at + 2 * i) & 0x3FFFFE;
                int b = banks[(a >> 19) & 7];
                uint32_t v = r32(), hi = ((v >> 8) % 4 < (uint32_t)zeros) ? 0 : ((v & 0xFF) | 1);
                v = r32();
                uint32_t lo = ((v >> 8) % 4 < (uint32_t)zeros) ? 0 : ((v & 0xFF) | 1);
                if (b != 31) psram[b >> 4][((uint32_t)(b & 15) << 18) | ((a & 0x7FFFF) >> 1)] = (uint16_t)(hi << 8 | lo);
            }
            word(SSX_OP(SSX_TILE, ntiles - 1)); word(SSX_ARG(at >> 11 & 0x7FF)); word(SSX_ARG(at & 0x7FF));
            word(SSX_OP(SSX_IDENT, 0));
            if (f % 8 == 4)
                for (int n = 0; n < 30; ++n) { word(SSX_OP(SSX_REMAP, r32() % 1024)); word(SSX_ARG(r32() % ntiles)); }
            word(SSX_OP(SSX_SIZE, xs)); word(SSX_ARG(ys));
            for (int my = 0; my < 256; ++my) {
                wait_room();
                word(SSX_OP(SSX_MAPR, my));
                for (int mx = 0; mx < 256; ++mx) {
                    if ((mx & 127) == 127) wait_room();
                    word(SSX_ARG(SSX_ENTRY(r32() % ntiles, r32() % 4)));
                }
            }
            printf("floor %d: %d x %d chunks, %d tiles, tiles from bank %d, clock %llu\n", f / 4, xs, ys, ntiles, banks[2],
                   (unsigned long long)clocks);
        }
        int angle = (int)(r32() & 0x1FF);
        int32_t XPos, ZPos, YPos;
        if (!cam.empty()) {
            const auto &c = cam[std::min(cam.size() - 1, (size_t)f * cam.size() / (size_t)frames)];
            angle = c[0]; XPos = c[1]; YPos = c[2]; ZPos = c[3];
        }
        else if (f % 5 == 3) { XPos = (int32_t)r32(); ZPos = (int32_t)r32(); YPos = (int32_t)r32(); }
        else {
            XPos = (int32_t)(r32() % ((uint32_t)m.xsize << 23)) - (1 << 22);
            ZPos = (int32_t)(r32() % ((uint32_t)m.ysize << 23)) - (1 << 22);
            YPos = (int32_t)(0x80000 + r32() % 0x1000000);
        }
        int32_t sn = sinM(angle), cs = cosM(angle);
        if (cam.empty() && f % 5 == 4) { sn = (int16_t)r32(); cs = (int16_t)r32(); }
        uint32_t X = (uint32_t)(XPos >> 4), Z = (uint32_t)(ZPos >> 4), Y = (uint32_t)YPos;
        int tog = (int)(status() >> 3 & 1);
        picBusy = m.buf ^ 1;
        uint16_t args[13] = { (uint16_t)(X & 0x1FFF), (uint16_t)(X >> 13 & 0x1FFF), (uint16_t)(X >> 26),
                              (uint16_t)(Z & 0x1FFF), (uint16_t)(Z >> 13 & 0x1FFF), (uint16_t)(Z >> 26),
                              (uint16_t)(Y & 0x1FFF), (uint16_t)(Y >> 13 & 0x1FFF), (uint16_t)(Y >> 26),
                              (uint16_t)(sn & 0x1FFF), (uint16_t)((uint32_t)sn >> 13 & 7),
                              (uint16_t)(cs & 0x1FFF), (uint16_t)((uint32_t)cs >> 13 & 7) };
        uint64_t est0 = m.clocks;
        word(SSX_OP(SSX_FRAME, 0));
        for (int i = 0; i < 13; ++i) word(SSX_ARG(args[i]));
        uint64_t est = m.clocks - est0;
        uint64_t c0 = clocks;
        uint16_t s = 0;
        for (long n = 0; n < 2000000; ++n) { s = status(); if (((s >> 3 & 1) != tog) && !(s & 1)) break; }
        long took = (long)(clocks - c0);
        frameClocks += took; if (took > frameMax) frameMax = took;
        if ((s >> 3 & 1) == tog || (s >> 2 & 1) != m.buf) { printf("frame %d: status %04x (model buffer %d)\n", f, s, m.buf); bad++; }
        picBusy = -1;
        long diff = 0;
        for (int i = 0; i < 16000; ++i) {                // the picture as the console reads it
            uint32_t a = SSX_PIC(m.buf) + 2 * i;
            uint16_t g = raw_read(a, 3), e = ssx_read(&m, a);
            if (g != e) { if (diff < 5) printf("frame %d: picture word %d read %04x, model %04x\n", f, i, g, e); diff++; }
            if ((i & 63) == 63) some_traffic();
        }
        bad += diff;
        printf("frame %2d: X %08x Z %08x Y %08x sin %6d cos %6d: %6.2f ms (with the console on the cart %d%%; the model's "
               "estimate %.2f ms), %ld words differ\n", f, X, Z, Y, sn, cs, took / 50000.0, traffic, est / 50000.0, diff);
    };
    for (int f = 0; f < frames; ++f) one_frame(f);
    word(SSX_OP(SSX_OFF, 0));
    idle(20);
    for (int i = 0; i < 8; ++i) {
        uint32_t a = SSX_WIN + 2 * (r32() % 0x40000);
        uint16_t g = raw_read(a, -1);
        if (g != cart_word(a)) { printf("off again: %06x read %04x, the cart holds %04x\n", a, g, cart_word(a)); bad++; }
    }
    // on again (the next special stage): the engine keeps its tiles and map; two more pictures
    key_on();
    for (int f = frames; f < frames + 2; ++f) one_frame(f);
    word(SSX_OP(SSX_OFF, 0));
    idle(20);
    printf("%d frames, traffic %d%%: the longest %.2f ms, the mean %.2f ms; %llu clocks; %ld differences\n", frames, traffic,
           frameMax / 50000.0, frames ? frameClocks / 50000.0 / frames : 0.0, (unsigned long long)clocks, bad);
    delete t;
    return bad != 0;
}
