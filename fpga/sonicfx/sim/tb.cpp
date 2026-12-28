// tb.cpp - the Verilator check of Sonic2011_32X_SDFX's core through the console's pins: map_sonicfx.sv (krikzz's
// map_ssf, the sound core, the floor engine) against the two models (model/sfloor.c, model/doomsfx.c).
//
//   make && ./obj_dir/Vtb_top <SFXBANK.BIN> <MUSnn.BIN> [frames] [traffic %] [seed] [mcu] [floor.sflf camera.txt]
//   exit 0 = no difference
//
// What runs at once, as in a special stage:
//  - the floor engine: its tiles in the second PSRAM (as the MCU's copy leaves them), TMASK, IDENT, REMAPs, SIZE, the
//    256 x 256 map by MAPR, then FRAMEs.  Every command word goes to the model too; every picture is read back
//    through the console's pins (the data taken 60 ns into the read) and compared with the model's, and at the end
//    the map the engine wrote into the PSRAM is compared with the model's.
//  - the sound core: the game's own bank (SFXBANK.BIN) in the same PSRAM, voices started 20 times a second, a track
//    (MUSnn.BIN) streamed through the SRAM ring with the MCU taking that chip for each piece.  Every sample of the
//    core's two outputs is compared with the sound model's.
//  - the console: reads of the game's cart (windows 0-6) between everything else (TRAFFIC % of the time): each must
//    reach the first PSRAM's pins with the right address, as on krikzz's core.
//  - "mcu": the MCU copies into the second PSRAM in the middle of pictures (no voices then: the chip gives the sound
//    core garbage meanwhile, which is the hardware's own behaviour) - the engine must wait and still be right.
// The memories answer garbage until an address and OE have been steady: the PSRAMs 4 clocks (70 ns parts), the SRAM 1.
// A PSRAM write is taken when WE falls: its address and data must not have moved while WE was up or at its fall, and
// WE must have been up 2 clocks.
// MIT licence; Sonic2011_32X_SDFX, 2026.
#include "Vtb_top.h"
#include "verilated.h"
#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <array>
#include <vector>
extern "C" {
#include "sfloor.h"
#include "doomsfx.h"
}

static Vtb_top *t;
static uint16_t psram0[1 << 22];          // the game's cart
static uint16_t psram1[1 << 22];          // the second PSRAM as the core's pins leave it
static uint16_t mchip[1 << 22];           // ... and as the floor model has it
static uint16_t ring[1 << 18];            // the SRAM chip
static uint64_t clocks;
static uint32_t rnd = 1;
static uint32_t r32() { rnd ^= rnd << 13; rnd ^= rnd >> 17; rnd ^= rnd << 5; return rnd; }
static int traffic = 30;
static Sfl fm;
static sfx_t sm;
static long bad = 0, wrBad = 0, sndBad = 0, sndTicks = 0, cartReads = 0, mcuCopies = 0, redoSeen = 0;
static bool mcuMode = false;

static int sinM(int a) { a &= 511; if (a == 0 || a == 256) return 0; if (a == 128) return 4096; if (a == 384) return -4096;
                         return (int)(sin(a / 256.0 * M_PI) * 4096.0); }
static int cosM(int a) { a &= 511; if (a == 128 || a == 384) return 0; if (a == 0) return 4096; if (a == 256) return -4096;
                         return (int)(cos(a / 256.0 * M_PI) * 4096.0); }

// ---- the memories
struct Track { uint32_t a = ~0u; bool oe = false; int steady = 0; };
static Track k0, k1, ks;
static int eff(const Track &k, uint32_t a, bool oe) { return (k.a == a && k.oe == oe) ? k.steady : 0; }
static int mcuRom1 = 0;                   // clocks the MCU still has the second PSRAM
static void settle()
{
    for (int i = 0; i < 4; ++i) {
        t->eval();
        uint32_t a0 = (t->rom0_addr >> 1) & 0x3FFFFF, a1 = (t->rom1_addr >> 1) & 0x3FFFFF, as = (t->sram_addr >> 1) & 0x3FFFF;
        t->rom0_do = (t->rom0_oe && eff(k0, a0, true) >= 4) ? psram0[a0] : (uint16_t)r32();
        t->rom1_do = (t->rom1_oe && !mcuRom1 && !t->mcu_rom1 && eff(k1, a1, true) >= 4) ? psram1[a1] : (uint16_t)r32();
        t->sram_do = (t->sram_oe && !t->mcu_sram && eff(ks, as, true) >= 1) ? ring[as] : (uint16_t)r32();
        t->bram_do = 0xFFFF;
    }
}
static void track(Track &k, uint32_t a, bool oe)
{
    if (k.a == a && k.oe == oe) k.steady++;
    else { k.a = a; k.oe = oe; k.steady = 1; }
}
static bool wUp = false;
static uint32_t wA; static uint16_t wD; static int wN;
static void rom1_write_watch()            // (the pins as they are this clock)
{
    const bool we = t->rom1_we_lo || t->rom1_we_hi;
    const uint32_t a = (t->rom1_addr >> 1) & 0x3FFFFF;
    const uint16_t d = t->rom1_dati;
    if (we && t->rom1_oe) { if (wrBad < 10) printf("clock %llu: the second PSRAM with OE and WE\n", (unsigned long long)clocks); wrBad++; }
    if (we && (mcuRom1 || t->mcu_rom1)) { wUp = false; return; }       // (the chip is the MCU's: this write does not count)
    if (we) {
        if (!wUp) { wUp = true; wA = a; wD = d; wN = 1; }
        else if (a != wA || d != wD) { if (wrBad < 10) printf("clock %llu: a write's address or data moved under WE (%06x -> %06x)\n", (unsigned long long)clocks, wA, a); wrBad++; wA = a; wD = d; wN = 1; }
        else wN++;
    } else if (wUp) {
        wUp = false;
        if (a != wA || d != wD) { if (wrBad < 10) printf("clock %llu: a write's address left with WE (%06x -> %06x)\n", (unsigned long long)clocks, wA, a); wrBad++; }
        else if (wN >= 2) psram1[wA] = wD;
        // (WE up one clock only: a write the sound core came into - not taken here, the engine does it again)
    }
}

// ---- the sound: the model a tick behind the core's tick, the samples compared at the next tick
static long sinceTick = 0;
static int16_t expL = 0, expR = 0;
static bool haveExp = false;
static std::vector<uint16_t> sfile;       // the track
static long fed = 0, fpos = 0, busyLeft = 0, feeds = 0, corew = 0;
static uint16_t lastrp = 0;
static uint32_t datw = 0;
static bool feeding = false;
static int sndWant = 0;                   // a sound event is due (the console sends it when it is free)
static uint32_t srng = 777;
static int srnd(int n) { srng = srng * 1103515245u + 12345u; return (int)((srng >> 16) % n); }

static void tick()
{
    settle();
    rom1_write_watch();
    track(k0, (t->rom0_addr >> 1) & 0x3FFFFF, t->rom0_oe);
    track(k1, (t->rom1_addr >> 1) & 0x3FFFFF, t->rom1_oe);
    track(ks, (t->sram_addr >> 1) & 0x3FFFF, t->sram_oe);
    const bool nextSample = t->dac_next;
    t->clk = 1; t->eval();
    t->clk = 0; t->eval();
    clocks++;
    sinceTick++;
    if (mcuRom1 > 0 && --mcuRom1 == 0) t->mcu_rom1 = 0;
    if (nextSample) {                     // the core took a tick at this edge
        if (haveExp && ((int16_t)t->snd_l != expL || (int16_t)t->snd_r != expR)) {
            if (sndBad < 10) printf("sample %ld: core %d %d, model %d %d\n", sndTicks, (int16_t)t->snd_l, (int16_t)t->snd_r, expL, expR);
            sndBad++;
        }
        sfx_tick(&sm, psram1, 1u << 22, &expL, &expR);
        haveExp = true;
        sndTicks++;
        sinceTick = 0;
        if (sndTicks % 300 == 150) sndWant = 1;   // (147 times a second: far more than a game)
    }
    if (sinceTick == 1000) {              // well after this sample's work, well before the next tick: the MCU's turn
        if (busyLeft > 0) busyLeft--;
        if (feeding && busyLeft == 0) {
            uint16_t r = sfx_status(&sm, SFXS_RING);
            corew += (uint16_t)(r - lastrp) * 4L; lastrp = r;
            if (fed - corew < 0x40000 - 0x2000 - 0x1000) {
                for (int i = 0; i < 0x1000; i++) {
                    uint16_t w = fpos < 4 ? sfile[fpos] : sfile[4 + ((fpos - 4) % datw)];
                    ring[(fed + i) & 0x3FFFF] = w; fpos++;
                }
                fed += 0x1000; busyLeft = 80; feeds++;
            }
        }
        t->mcu_sram = busyLeft > 0; sm.ring_busy = busyLeft > 0;
    }
}
static void idle(int n)
{
    t->cpu_ce_lo = 1; t->cpu_oe = 1; t->cpu_we_lo = 1; t->cpu_we_hi = 1; t->cpu_tim = 1;
    for (int i = 0; i < n; ++i) tick();
}
// one console read of cart `cart` (0-0x3FFFFF): the data taken `at` clocks in (-1: at the end)
static uint16_t raw_read(uint32_t cart, int at, int len = 0)
{
    if (!len) len = 7 + (int)(r32() % 8);
    if (at >= len) at = len - 1;
    if (at < 0) at = len - 1;
    t->cpu_addr = cart & 0x3FFFFE; t->cpu_tim = 1; t->cpu_we_lo = 1; t->cpu_we_hi = 1;
    t->cpu_ce_lo = 0; t->cpu_oe = 0;
    uint16_t got = 0;
    for (int c = 0; c < len; ++c) {
        if (c == at) {
            settle();
            if (t->map_oe) got = t->map_do;
            else {                        // the game's cart: the first PSRAM's pins must carry this read
                const uint32_t a0 = (t->rom0_addr >> 1) & 0x3FFFFF;
                got = (t->rom0_oe && a0 == ((cart & 0x3FFFFE) >> 1)) ? psram0[a0] : (uint16_t)0xDEAD;
            }
        }
        tick();
    }
    idle(2 + (int)(r32() % 4));
    return got;
}
static void snd_bytes(const uint8_t *seq, int n)
{
    for (int i = 0; i < n; i++) { raw_read(0x3FFC00 + 2 * seq[i], -1, 7); sfx_byte(&sm, seq[i]); }
}
static long played = 0, musics = 0;
static void snd_event()                   // (tb_doomsfx.cpp's events, without its ROOM: this core has no reverb)
{
    sndWant = 0;
    const int count = psram1[1];
    uint8_t seq[16]; int n = 0;
    int what = srnd(10), v = srnd(6);
    if (mcuMode) what = 8;                // (no voices while the MCU copies into their chip)
    if (what < 5) {
        seq[n++] = 0x80 | v; seq[n++] = 1 + srnd(count - 1); seq[n++] = srnd(128); seq[n++] = srnd(128);
        int p = 1800 + srnd(600); seq[n++] = p >> 7; seq[n++] = p & 127; seq[n++] = srnd(3) ? 0 : srnd(100);
        seq[n++] = srnd(128); played++;
    } else if (what < 7) {
        seq[n++] = 0x90 | v; seq[n++] = srnd(128); seq[n++] = srnd(128); int p = 1400 + srnd(1400);
        seq[n++] = p >> 7; seq[n++] = p & 127; seq[n++] = srnd(128); seq[n++] = srnd(128);
    } else if (what == 7) seq[n++] = 0xA0 | v;
    else if (what == 8) {
        int k = srnd(8);
        if (k == 0 || musics == 0) { musics++; seq[n++] = 0xD0; seq[n++] = 40 + srnd(60); seq[n++] = 4 | srnd(2);
                                     fed = 0; fpos = 0; feeding = true; corew = 0; lastrp = 0; }
        else if (k == 1) { seq[n++] = 0xF0; seq[n++] = srnd(128); }
        else if (k == 2) { seq[n++] = 0xB0; seq[n++] = srnd(128); seq[n++] = srnd(128); }   // ROOM: taken, nothing heard
    }
    else { seq[n++] = srnd(2) ? 0xC0 : 0x86; seq[n++] = 0x05; }
    snd_bytes(seq, n);
}
static void maybe_sound()                 // (before each of the console's own reads)
{
    if (sndWant && sinceTick >= 700 && sinceTick <= 800) snd_event();
}
static void some_traffic()
{
    while ((int)(r32() % 100) < traffic) {
        maybe_sound();
        uint32_t a = (r32() % 7) << 19 | (r32() & 0x7FFFE);          // windows 0-6
        uint16_t g = raw_read(a, -1), e = psram0[a >> 1];
        cartReads++;
        if (g != e) { if (bad < 20) printf("traffic: cart %06x read %04x, the cart holds %04x\n", a, g, e); bad++; }
    }
}
static uint16_t fl_status()
{
    maybe_sound();
    uint16_t g = raw_read(SFL_STAT + 2 * (r32() & 0x1FF), 3);
    if ((g >> 8) != SFL_ID) { if (bad < 20) printf("status %04x\n", g); bad++; }
    return g;
}
static uint16_t fl_send(uint16_t w)       // a command word (to the model too): wait while FULL
{
    some_traffic();
    maybe_sound();
    sfl_port(&fm, w);
    uint16_t st = raw_read(SFL_CMD + 2u * w, 3);
    for (int n = 0; (st & 2) && n < 100000; ++n) st = fl_status();
    return st;
}
static uint16_t fl_idle(long limit)
{
    uint16_t st = fl_status();
    long n = 0;
    while ((st & 1) && n++ < limit) {
        some_traffic();
        if (mcuMode && r32() % 400 == 0 && !mcuRom1) { mcuRom1 = 200 + (int)(r32() % 3000); t->mcu_rom1 = 1; mcuCopies++; }
        st = fl_status();
    }
    if (st & 1) { printf("the engine stayed busy (status %04x, clock %llu)\n", st, (unsigned long long)clocks); bad++; }
    return st;
}
static void check_picture(int f, int words)   // the whole picture, or `words` of it at random
{
    for (int i = 0; i < (words ? words : SFL_PIC_WORDS); ++i) {
        maybe_sound();
        uint32_t w = words ? r32() % (SFL_PIC_WORDS + 64) : (uint32_t)i;
        uint32_t a = SFL_PIC + 2 * w;
        uint16_t g = raw_read(a, 3), e = sfl_read(&fm, a);
        if (g != e) { if (bad < 20) printf("frame %d: picture word %u read %04x, model %04x\n", f, w, g, e); bad++; }
    }
}

int main(int argc, char **argv)
{
    if (argc < 3) { fprintf(stderr, "usage: Vtb_top SFXBANK.BIN MUSnn.BIN [frames] [traffic %%] [seed] [mcu] [floor.sflf camera.txt]\n"); return 2; }
    int frames = argc > 3 ? atoi(argv[3]) : 6;
    traffic = argc > 4 ? atoi(argv[4]) : 30;
    rnd = argc > 5 ? (uint32_t)atoi(argv[5]) | 1 : 1;
    mcuMode = argc > 6 && argv[6][0] == 'm';
    std::vector<uint8_t> flr;
    std::vector<std::array<int32_t, 4>> cam;
    if (argc > 8) {
        FILE *f = fopen(argv[7], "rb");
        if (!f) { perror(argv[7]); return 2; }
        for (int c; (c = fgetc(f)) != EOF;) flr.push_back((uint8_t)c);
        fclose(f);
        f = fopen(argv[8], "r");
        if (!f) { perror(argv[8]); return 2; }
        std::array<int32_t, 4> c;
        while (fscanf(f, "%d %d %d %d", &c[0], &c[1], &c[2], &c[3]) == 4) cam.push_back(c);
        fclose(f);
        if (flr.size() < 8 + 131072 || memcmp(flr.data(), "SFLF", 4) || cam.empty()) { fprintf(stderr, "not a floor / no camera\n"); return 2; }
    }
    for (auto &w : psram0) w = (uint16_t)r32();
    for (auto &w : psram1) w = (uint16_t)r32();
    {   // the bank at the chip's start, the track
        FILE *f = fopen(argv[1], "rb");
        if (!f) { perror(argv[1]); return 2; }
        uint32_t n = 0;
        for (int c; (c = fgetc(f)) != EOF;) { int d = fgetc(f); psram1[n++] = (uint16_t)(c << 8 | d); }
        fclose(f);
        if (n * 2 > SFL_TILES - 0x800000) { fprintf(stderr, "the bank reaches the floor's tiles\n"); return 2; }
        f = fopen(argv[2], "rb");
        if (!f) { perror(argv[2]); return 2; }
        for (int c; (c = fgetc(f)) != EOF;) { int d = fgetc(f); sfile.push_back((uint16_t)(c << 8 | d)); }
        fclose(f);
        uint32_t len = (uint32_t)sfile[2] << 16 | sfile[3], per = (sfile[1] & 1) ? 2 : 4;
        if (sfile[1] & 4) per >>= 1;
        datw = (len + per - 1) / per;
    }
    // the tiles into the chip (the MCU's copy): the stage's own, or random ones with empty blocks
    const uint32_t tw = (SFL_TILES - 0x800000) >> 1, mw = (SFL_MAP - 0x800000) >> 1;
    int ntiles = 1024, xs = 32, ys = 32;
    if (!flr.empty()) {
        xs = flr[4]; ys = flr[5]; ntiles = flr[6] << 8 | flr[7];
        if (ntiles > 1024) ntiles = 1024;
        for (int i = 0; i < ntiles * 128; ++i) psram1[tw + i] = (uint16_t)(flr[8 + 131072 + 2 * i] << 8 | flr[8 + 131072 + 2 * i + 1]);
    } else
        for (int i = 0; i < 1024 * 128; ++i) {
            uint32_t v = r32();
            psram1[tw + i] = ((i >> 5) % 3 == 0) ? 0 : (uint16_t)(v | 0x0101);
            if ((i >> 9) % 5 == 0) psram1[tw + i] &= (v >> 16 & 1) ? 0xFF00 : 0x00FF;
        }
    memcpy(mchip, psram1, sizeof(mchip));

    t = new Vtb_top;
    fm.chip = mchip; sfl_reset(&fm);
    sm.ring = ring; sfx_reset(&sm);
    t->rst = 1; t->cpu_data = 0; t->mcu_sram = 0; t->mcu_rom1 = 0;
    idle(8);
    t->rst = 0;
    idle(1200);                           // (the engine's tables are set up)
    if ((fl_status() & 0xFF0F) != (SFL_ID << 8)) { printf("no engine\n"); return 1; }
    fl_send(SFL_OP(SFL_PING, 0xA));
    if (((fl_idle(1000) >> 4) & 15) != 0xA) { printf("PING not answered\n"); bad++; }

    fl_send(SFL_OP(SFL_TMASK, 0)); fl_send(SFL_DATA(ntiles - 1));
    fl_idle(400000);
    fl_send(SFL_OP(SFL_IDENT, 0));
    for (int n = 0; n < 24; ++n) {
        fl_send(SFL_OP(SFL_REMAP, 0)); fl_send(SFL_DATA(r32() % 1024)); fl_send(SFL_DATA(r32() % (uint32_t)ntiles));
    }
    fl_send(SFL_OP(SFL_SIZE, xs)); fl_send(SFL_DATA(ys));
    const int traffic0 = traffic;
    traffic = traffic0 / 6;               // (65,536 words: less of the console's own reads between them)
    for (int my = 0; my < 256; ++my) {
        fl_send(SFL_OP(SFL_MAPR, my));
        for (int mx = 0; mx < 256; ++mx) {
            uint16_t e = flr.empty() ? SFL_ENTRY(r32() % (uint32_t)ntiles, r32() % 4)
                                     : (uint16_t)(flr[8 + 2 * (my * 256 + mx)] << 8 | flr[8 + 2 * (my * 256 + mx) + 1]);
            fl_send(SFL_DATA(e));
        }
    }
    traffic = traffic0;
    fl_idle(100000);
    {
        long d = 0;
        for (uint32_t i = 0; i < 65536; ++i) d += psram1[mw + i] != mchip[mw + i];
        if (d) { printf("the map in the PSRAM: %ld of 65536 words differ from the model's\n", d); bad += d; }
    }

    uint64_t worst = 0, sum = 0;
    for (int f = 0; f < frames; ++f) {
        int32_t XPos, ZPos, YPos, angle;
        if (!cam.empty()) {
            const auto &c = cam[(size_t)f * cam.size() / (size_t)frames];
            angle = c[0]; XPos = c[1]; YPos = c[2]; ZPos = c[3];
        } else {
            angle = (int)(r32() & 0x1FF);
            XPos = (int)(r32() % ((uint32_t)xs << 23)) - (1 << 22); ZPos = (int)(r32() % ((uint32_t)ys << 23)) - (1 << 22);
            YPos = (int)(0x80000 + r32() % 0x1000000);
            if (f % 5 == 4) XPos = (int)r32(), ZPos = (int)r32(), YPos = (int)r32();
        }
        const uint32_t X = (uint32_t)(XPos >> 4), Z = (uint32_t)(ZPos >> 4), Y = (uint32_t)YPos;
        const uint32_t sn = (uint32_t)sinM(angle), cs = (uint32_t)cosM(angle);
        const uint16_t st0 = fl_idle(1000);
        fl_send(SFL_OP(SFL_FRAME, (f & 1) ? (int)(r32() & 255) : 0));   // (odd pictures: the title's way - a first row of their own)
        fl_send(SFL_DATA(X)); fl_send(SFL_DATA(X >> 12)); fl_send(SFL_DATA(X >> 24));
        fl_send(SFL_DATA(Z)); fl_send(SFL_DATA(Z >> 12)); fl_send(SFL_DATA(Z >> 24));
        fl_send(SFL_DATA(Y)); fl_send(SFL_DATA(Y >> 12)); fl_send(SFL_DATA(Y >> 24));
        fl_send(SFL_DATA(sn)); fl_send(SFL_DATA(sn >> 12));
        fl_send(SFL_DATA(cs)); fl_send(SFL_DATA(cs >> 12));
        const uint64_t c0 = clocks;
        const uint16_t st1 = fl_idle(400000);
        const uint64_t took = clocks - c0;
        if (took > worst) worst = took;
        sum += took;
        if (((st0 ^ st1) & 8) == 0) { printf("frame %d: the toggle did not flip (%04x -> %04x)\n", f, st0, st1); bad++; }
        check_picture(f, f < 2 || f == frames - 1 ? 0 : 1500);
    }
    for (int k = 0; k < SFXS_N; k++) {
        if (k == SFXS_TICKS) continue;
        // (between two ticks, with the last one's work done)
        while (sinceTick < 700 || sinceTick > 900) idle(1);
        uint16_t c = raw_read(0x3FFE00 + 2 * k, -1, 7), mm = sfx_status(&sm, k);
        if (c != mm) { printf("sound status %d: core %04x model %04x\n", k, c, mm); bad++; }
    }
    printf("%d pictures: %.2f ms each, the longest %.2f ms (50 MHz clocks, the console and the sound core at work)\n", frames,
           frames ? sum / (double)frames / 50000.0 : 0.0, worst / 50000.0);
    printf("sound: %ld samples, %ld voices started, %ld music starts, %ld pieces fed, %u samples held - %ld samples differ\n", sndTicks,
           played, musics, feeds, sfx_status(&sm, SFXS_HELD), sndBad);
    printf("console: %ld reads of the game's cart; MCU copies into the second PSRAM: %ld; PSRAM write faults: %ld\n", cartReads,
           mcuCopies, wrBad);
    printf("floor: %ld differences\n", bad);
    delete t;
    return (bad || sndBad || wrBad) ? 1 : 0;
}
