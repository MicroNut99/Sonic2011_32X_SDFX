// SDFX R18 (the owner, 29 Dec: "Why doesnt the Sega Atrack video play?", "please convert the video"): the game's movies
// from the SD card.  MOV/MOVn.BIN (tools/sdfx_movie.py): 320 x 184, 30 pictures a second, stereo 44,100 Hz.  As the
// other movie players of this kind of port (sound the clock, both SH2s decode), at the card's speed, not a CD drive's:
//   - the 68000 has the cart's MCU copy a record at a time (command 62): the picture into one of 14 places of 32 KB at
//     cart 0x380000, the sound into the sound core's ring; 13 pictures ahead - a slow moment of the card is not seen;
//   - a picture is a palette (256 colours of its own), four codebooks of 256 pixel pairs (46 lines each) and a byte a
//     pair: the first SH2 takes the lines from the top, the second from the bottom, until they meet;
//   - shown at a vertical blank, its colours in the same one: every second blank, a blank more or less when the core's
//     place in the sound is more than half a blank off; pictures are left out if it is ever two behind.
// A, B, C or START ends it.
// A file of its own, behind the rest of the engine in the cart (engine_sdfx.ld .movie), and plat_mars.o as it was: the
// menus have no time to spare, and where their code is in the cart decides what the SH2's 4 KB of cache holds - with the
// player inside plat_mars.cpp the Time Attack menu's even 30 pictures a second went uneven. So the Makefile opens
// plat_mars.o's own names to this file (objcopy), and gives plat_stage_loading and PlayVideoFile other ones there.
#include "../../engine/RetroEngine.hpp"
#include "32x.h"
#define PM_STRIDE 328 /* (scd_pm.h: the 32X's picture of the menus) */
#define PM_FB_PIXELS 0x00200
#define SC_FB ((volatile unsigned short *)0x24000000)
#define SC_CRAM ((volatile unsigned short *)0x20004200)
#define VBLANK_COUNT (*(volatile unsigned int *)0x06001F10)
#define SC_COMM0 (*(volatile unsigned short *)0x20004020)
#define SC_COMM2 (*(volatile unsigned short *)0x20004022)
#define SC_COMM8_32 (*(volatile unsigned int *)0x20004028)
#define SC_COMM12 (*(volatile unsigned short *)0x2000402C)
#define SLAVE_BOX ((volatile unsigned int *)0x26001F40)
#define SLAVE_MAGIC 0x534C5631u
#define FX_CART(o) (*(volatile unsigned short *)(0x22000000u + (o)))
#define FX_MUSIC_VOL 76 /* (as plat_mars.cpp's) */
/* plat_mars.cpp's own (cd32x/Makefile MV_NAMES) */
#define PLM(type, name, args, sym) type name args __asm__(sym)
extern PLM(int, slaveState, , "__ZL10slaveState");
extern PLM(unsigned int, slaveSeq, , "__ZL8slaveSeq");
extern PLM(bool, padPending, , "__ZL10padPending");
extern PLM(unsigned int, padNow, , "__ZL6padNow");
extern PLM(bool, floorHW, , "__ZL7floorHW");
extern PLM(bool, flrTitle, , "__ZL8flrTitle");
extern PLM(bool, pmReady, , "__ZL7pmReady");
extern PLM(unsigned int, mdgInCart, , "__ZL9mdgInCart");
extern PLM(bool, splashUp, , "__ZL8splashUp");
extern PLM(bool, genesisOff, , "__ZL10genesisOff");
extern PLM(unsigned char, musicTrack, , "__ZL10musicTrack");
extern PLM(unsigned char, musicHold, , "__ZL9musicHold");
extern PLM(unsigned short, musicCmd, , "__ZL8musicCmd");
extern PLM(unsigned short, musicArg, , "__ZL8musicArg");
extern PLM(unsigned short, sdfxArg, , "__ZL7sdfxArg");
PLM(void, pm_buffer_setup, (int), "__ZL15pm_buffer_setupi");
PLM(void, pm_begin, (), "__ZL8pm_beginv");
PLM(void, pm_end, (bool), "__ZL6pm_endb");
PLM(void, sub_cmd, (unsigned short, unsigned short), "__ZL7sub_cmdtt");
PLM(void, comm_idle, (), "__ZL9comm_idlev");
PLM(void, pad_take, (), "__ZL8pad_takev");
PLM(int, sd_cmd, (unsigned short), "__ZL6sd_cmdt");
PLM(bool, slave_ready, (), "__ZL11slave_readyv");
PLM(bool, sdfx_core, (), "__ZL9sdfx_corev");
PLM(void, sdfx_music_off, (), "__ZL14sdfx_music_offv");
PLM(bool, name_is, (const char *, const char *), "__ZL7name_isPKcS0_");
extern bool scdPicture;
#define MV_IN static inline __attribute__((always_inline))
MV_IN void fx_b(int b) { (void)FX_CART(0x3FFC00 + 2 * b); }
MV_IN bool comm0_free() { return SC_COMM0 == 0 && SC_COMM0 == 0; } /* twice: a read during the 68000's write is undefined */
MV_IN void flip_wait()
{
    const unsigned short cur = MARS_VDP_FBCTL & 1;
    MARS_VDP_FBCTL           = cur ^ 1;
    while ((MARS_VDP_FBCTL & 1) == cur) {
    }
}
MV_IN void slave_post(void (*fn)(unsigned int), unsigned int arg)
{
    SLAVE_BOX[2] = (unsigned int)fn;
    SLAVE_BOX[3] = arg;
    SLAVE_BOX[0] = SLAVE_MAGIC;
    SLAVE_BOX[1] = ++slaveSeq;
}
MV_IN bool slave_wait(unsigned int vbls)
{
    const unsigned int v0 = VBLANK_COUNT;
    while (SLAVE_BOX[4] != slaveSeq) {
        if (VBLANK_COUNT - v0 > vbls)
            return false;
        unsigned int k = 64; /* (the bus stays free for the second SH2) */
        __asm__ __volatile__("0:\n\tdt %0\n\tbf 0b" : "+r"(k) : : "t");
    }
    return true;
}
#define MV_FN __attribute__((section("movie_text"), noinline))
#define MV_REC(slot) ((const unsigned char *)(0x02380000u + ((unsigned int)(slot) << 15)))
#define MV_SLOTS 14
#define MV_TOP 20 /* the first of its 184 lines on the screen's 224 */
static const char mvNames[4][16] __attribute__((section("movie_data"))) = { "Opening", "Pencil_Test", "Good_Ending", "Bad_Ending" };
static const char mvGlobal[3][24] __attribute__((section("movie_data"))) = { "Options.Soundtrack", "Options.AttractMode", "Options.DemoNumber" };
struct MvJob {
    const unsigned char *rec;
    int lo, hi; /* the lines left */
};
MV_FN static void mv_rows(const unsigned char *rec, int y, int n)
{
    const unsigned int *ix      = (const unsigned int *)(rec + 0xB00 + y * 160);
    volatile unsigned int *p    = (volatile unsigned int *)(0x24000000u + PM_FB_PIXELS + (unsigned int)(MV_TOP + y) * PM_STRIDE);
    for (; n; --n, ++y) {
        const unsigned short *cb = (const unsigned short *)(rec + 0x300 + (y >= 138 ? 1536 : y >= 92 ? 1024 : y >= 46 ? 512 : 0));
        for (int x = 40; x; --x) {
            const unsigned int v = *ix++;
            *p++ = (unsigned int)cb[v >> 24] << 16 | cb[v >> 16 & 0xFF];
            *p++ = (unsigned int)cb[v >> 8 & 0xFF] << 16 | cb[v & 0xFF];
        }
        p += (PM_STRIDE - 320) / 4;
    }
}
MV_FN static void mv_slave(unsigned int a) /* (the job past the cache: both change it; a part taken twice is the same picture) */
{
    volatile MvJob *j        = (volatile MvJob *)(a | 0x20000000u);
    const unsigned char *rec = j->rec;
    for (int y; (y = j->hi) > j->lo;) {
        j->hi = y - 4;
        mv_rows(rec, y - 4, 4);
    }
}
MV_FN static void mv_picture(const unsigned char *rec)
{
    MvJob job;
    volatile MvJob *j = (volatile MvJob *)((unsigned int)&job | 0x20000000u);
    j->rec = rec, j->lo = 0, j->hi = 184;
    *(volatile unsigned char *)0xFFFFFE92 = 0x11; /* purge the cache: the places in the cart are filled again and again */
    const bool two = slave_ready();
    if (two)
        slave_post(mv_slave, (unsigned int)&job);
    for (int y; (y = j->lo) < j->hi;) {
        j->lo = y + 4;
        mv_rows(rec, y, 4);
    }
    if (two && !slave_wait(30)) {
        slaveState = -1; /* (it is gone: its lines here) */
        mv_rows(rec, 0, 184);
    }
}
static inline int mv_pieces(int pics) { return pics ? (8 + 2940 * pics + 4095) >> 12 : 0; } /* 4 KB pieces of sound in the
                                                                                              first records */
MV_FN static bool mv_load(int k, bool pic) /* record k */
{
    comm_idle();
    const bool snd = mv_pieces(k + 1) != mv_pieces(k);
    if (!snd && !pic)
        return true;
    SC_COMM2  = (unsigned short)k;
    SC_COMM8_32 = (unsigned int)(k % MV_SLOTS) << 16; /* (COMM8's own word) */
    SC_COMM12 = (unsigned short)((snd ? 1 : 0) | (pic ? 2 : 0));
    return sd_cmd(62) >= 0 && SC_COMM12 == 0;
}
MV_FN static unsigned int mv_pad(unsigned int *held) /* the buttons pressed since the last look */
{
    if (padPending && comm0_free())
        pad_take();
    const unsigned int now = padNow & (PAD_A | PAD_B | PAD_C | PAD_START), was = *held;
    if (!padPending && comm0_free()) {
        SC_COMM0   = 48;
        padPending = true;
    }
    *held = now;
    return now & ~was;
}
int scd_music_1993(); /* (scd_menus.cpp) */
MV_FN static bool movie_play(int number) /* false: it is not on the card */
{
    const bool us = GetGlobalVariableByName(mvGlobal[0]) != 0;
    if (number == 0 && !us && scd_music_1993())
        number = 4; /* R20: the opening with its song as it was sung */
    if (sdfx_core())
        sdfx_music_off();
    comm_idle();
    SC_COMM2    = (unsigned short)(number | (us ? 0x2000 : 0));
    SC_COMM8_32 = 0;
    if (sd_cmd(61) < 0)
        return false;
    int count = (int)SC_COMM8_32;
    if (!count && number == 4) { /* (no 1993 opening on the card: the 2011 one) */
        comm_idle();
        SC_COMM2    = (unsigned short)(us ? 0x2000 : 0);
        SC_COMM8_32 = 0;
        if (sd_cmd(61) < 0)
            return false;
        count = (int)SC_COMM8_32;
    }
    if (count < MV_SLOTS)
        return false;
    const unsigned short side = MARS_VDP_FBCTL & 1; /* (a scene's layouts are in the frame buffer: the same side back) */
    mdgInCart = 0; /* (the acts' file's place) */
    MARS_VDP_DISPMODE = (unsigned short)(MARS_VDP_DISPMODE & 0x8000);
    splashUp          = false;
    sub_cmd(52, 0); /* the Genesis display off */
    genesisOff = true;
    for (int i = 0; i < 256; ++i) SC_CRAM[i] = 0x8000;
    for (int k = 0; k < 2; ++k) {
        pm_buffer_setup(0);
        flip_wait();
    }
    int have = 0, k = 0, state = 1; /* records read; the picture to show */
    unsigned int held = PAD_A | PAD_B | PAD_C | PAD_START;
    while (have < MV_SLOTS - 1 && state) {
        if (!mv_load(have, true))
            state = 0;
        ++have;
    }
    unsigned int shown = 0, used = 0, first = 0;
    unsigned short rp = 0;
    bool sound = false;
    while (state && k < count) {
        mv_picture(MV_REC(k % MV_SLOTS));
        unsigned int due = 2;
        if (k) {
            if (sound) { /* the core's place in the sound against the picture's (735 stereo frames a vertical blank) */
                const unsigned short r = FX_CART(0x3FFE10);
                used += (unsigned int)(unsigned short)(r - rp) << 2;
                rp = r;
                if (!(FX_CART(0x3FFE04) & 0x100))
                    sound = false, first = VBLANK_COUNT - 2u * (unsigned int)k; /* (its last moments: the blanks alone) */
            }
            /* what the sound will be at when the blank after `shown + 2` starts, less the picture's time */
            const int now = sound ? (int)used + (int)(shown + 2 - VBLANK_COUNT) * 735 : (int)(shown + 2 - first) * 735;
            const int off = now - k * 1470;
            due = off > 735 ? 1 : off < -735 ? 3 : 2;
        }
        while (k && VBLANK_COUNT - shown < due - 1) {
        }
        flip_wait(); /* shown from this vertical blank */
        const unsigned int *pal    = (const unsigned int *)(const void *)(MV_REC(k % MV_SLOTS) + 0x100);
        volatile unsigned int *crm = (volatile unsigned int *)(unsigned long)SC_CRAM;
        for (int i = 0; i < 128; ++i) crm[i] = pal[i] | 0x80008000u;
        const unsigned int t = VBLANK_COUNT;
        if (!k) {
            MARS_VDP_DISPMODE = (unsigned short)((MARS_VDP_DISPMODE & 0x8000) | MARS_VDP_MODE_256);
            first = t;
            if (sdfx_core()) {
                fx_b(0xD0), fx_b(FX_MUSIC_VOL), fx_b(4); /* the ring from its start, once */
                sound = true;
            }
        }
        shown = t;
        ++k;
        if (t - first > 2u * (unsigned int)k + 4 && !sound)
            first = t - 2u * (unsigned int)k;
        if (sound) { /* two pictures or more behind: on to the one the sound is at */
            const int at = ((int)used + 735) / 1470;
            if (at > k + 2 && at < count)
                k = at;
        }
        for (int n = have - k < 6 ? 2 : 1; n && have < count && have - k < MV_SLOTS - 1; --n) { /* (the picture on its
                                                                       way to the screen has its place until then) */
            while (have < k) /* (left out: their sound only) */
                if (!mv_load(have++, false))
                    state = 0;
            if (!mv_load(have++, true))
                state = 0;
        }
        while (have <= k && have < count && state) /* (never a picture that is not here) */
            if (!mv_load(have++, true))
                state = 0;
        if (mv_pad(&held))
            break;
    }
    if (state && k >= count)
        while (VBLANK_COUNT - shown < 2) {
        }
    if (sdfx_core())
        sdfx_music_off();
    flip_wait(); /* (a vertical blank) */
    for (int i = 0; i < 256; ++i) SC_CRAM[i] = 0x8000;
    if ((MARS_VDP_FBCTL & 1) != side)
        flip_wait();
    for (unsigned int v = VBLANK_COUNT; padNow && VBLANK_COUNT - v < 60;) mv_pad(&held); /* (the button that ended it is not
                                                                                           the next screen's) */
    *(volatile unsigned char *)0xFFFFFE92 = 0x11;
    return true;
}
void PlayVideoFile_none(char *filePath); /* (engine/Video.cpp: a line in the log) */
MV_FN void PlayVideoFile(char *name) /* the scripts' LoadVideo */
{
    int n = 0;
    while (n < 4 && !name_is(name, mvNames[n])) ++n;
    if (n == 4) {
        PlayVideoFile_none(name);
        return;
    }
    if (!pmReady || !scdPicture || floorHW) /* (only the menus' scene asks: one the 32X draws) */
        return;
    const unsigned char track = musicTrack;
    const unsigned short arg  = sdfxArg;
    pm_end(false);
    movie_play(n);
    scdPicture = true;
    pm_begin(); /* the scene goes on (or ends: a new game's movie) */
    if (track) { /* its music again - held a moment: a scene's load that comes next stops it unheard */
        musicCmd   = 45;
        musicArg   = arg;
        musicTrack = track;
        musicHold  = (unsigned char)(0x80u | ((VBLANK_COUNT + 60) & 0x7Fu));
    }
}
MV_FN static void mv_global(int k, int value)
{
    for (int v = 0; v < globalVariablesCount; ++v)
        if (StrComp(mvGlobal[k], globalVariableNames[v]))
            globalVariables[v] = value;
}
/* the title was left alone: the opening movie, every other time a demo. The last word before the stack's 8 KB (nothing
   has it; not cleared at the start: any other value is "no movie yet") */
#define MV_TURN (*(volatile unsigned int *)0x0603D3FC)
MV_FN static bool movie_attract()
{
    if (!pmReady || !floorHW || !flrTitle || GetGlobalVariableByName(mvGlobal[1]) == 0)
        return false;
    if (MV_TURN == 0x4D4F5631u) {
        MV_TURN = 0;
        return false; /* this time the game's own demo */
    }
    pm_end(false);
    if (!movie_play(0))
        return false;
    MV_TURN = 0x4D4F5631u;
    /* the title again, and the demo it had chosen the next time */
    mv_global(1, 0);
    const int d = GetGlobalVariableByName(mvGlobal[2]);
    mv_global(2, d > 0 ? d - 1 : 4);
    activeStageList   = STAGELIST_PRESENTATION;
    stageListPosition = 0;
    ResetCurrentStageFolder();
    return true;
}
void scd_menus_loading();       /* (scd_menus.cpp) */
bool plat_stage_loading_r17(); /* (plat_mars.cpp: a scene's load) */
MV_FN bool plat_stage_loading()
{
    movie_attract();
    scd_menus_loading();
    musicHold = 0; /* (a track held back for the scene that ends) */
    return plat_stage_loading_r17();
}
