/*
 * Sonic2011_32X_SDFX: the 68000's side of the game with no Sega CD.  The master SH2 asks in COMM0 exactly as it asks
 * the disc game's Sub-CPU (cd32x/sub_main.c: the same command numbers, the same registers); here the Genesis answers
 * them itself from the Mega EverDrive PRO's SD card, through the cart's MCU (krikzz's edio protocol, MIT -
 * SDCard-DeepStorage, medpro/).  The method and the MCU routines are OpenLara32X_SDFX's (sd/ol_sd.c).
 *
 *   38  COMM2 = file -> its length in COMM8 (0: not on the card); the file is the one 46 reads
 *         0x100 + list * 0x100 + scene   IMG/L<list>S<scene>.IMG   a scene's cart image        -> cart 0x080000
 *         0x1100 + list * 0x100 + scene  MDG/G<list>S<scene>.MDG   an act's Genesis planes     -> cart 0x380000
 *         (21 the engine, 22 the data pack and the first scene are in the .32x itself: never asked for)
 *   46  COMM2 = first 32 KB chunk | (more chunks) << 8 -> the cart, copied by the MCU itself; COMM12 = 0 done
 *       COMM2 = 0xF0nn: the opened file goes to 128 KB slot nn instead; 0xF8nn (a page switch): not answered
 *   45  COMM2 = track (bit 15: it plays once, bit 14: 128 KB first, bit 13: the US soundtrack's - MUSU/) -> MUS/MUSnn.BIN opened, its first pieces in the
 *       sound core's ring; COMM12 = 0 found, COMM8 = the bytes in the ring        47  the next piece (8 KB)
 *   48  the pad in COMM8        52  the Genesis display on / off        54  the music's feed off
 *   53  SFXBANK.BIN -> the sound core's memory (cart 0x800000); COMM12 = 1 there
 *   56 / 59  the save file's piece COMM2 (0 the progress, 1 the records) into / out of the buffer; COMM12 = 1 done
 *   57 / 58  a word of the buffer out / in (COMM2 = word, COMM8 = value)
 *   68  the Genesis planes: COMM2 = 1 on (COMM8 = the act file's cart offset), 2 off; COMM12 = 1 done
 *   80  the special stages' sky on the Genesis planes (the disc game's command; its floor was the Sega CD's graphics
 *       chip - here the cart's FPGA draws it into the 32X picture, and this side has the sky only): COMM2 low byte
 *         0  begin, COMM2 high byte = special stage 1-8: FLR/SKYn.BIN -> the VDP; COMM12 = 1 done, 0 not
 *         6  the palette index of CRAM slot COMM2 high byte -> COMM8        7  end
 *         8  special stage 1's swirl: its picture COMM8 (0-15)              9  a picture of the FPGA's floor: COMM12 = 9
 *            while the sky is on (0: it was ended)                          1-4 (the chip's values): COMM12 = 0
 *   82  (COMM2 bit 15: the title's clouds' tiles, FLR/TTLC.BIN whole; COMM8 = its length) the floor engine's tiles: COMM8 (32 bits) = their place in the file command 38 opened last (the scene's
 *       image), COMM2 = how many (256 bytes each) -> the cart's second memory chip at 0xD00000; COMM12 = 0 done
 *   60  (diagnostic) the last failure: COMM8 = command << 16 | step, COMM12 = the MCU's answer
 *
 * The rules (console, SDCard-DeepStorage): the MCU's registers answer only with RV = 1, and with RV = 1 nothing may
 * read the cart.  So everything here is in work RAM (.data), uses no table or string from the cart, runs the MCU with
 * the 68000's interrupts off, and both SH2s wait in SDRAM meanwhile (sd_park: the command interrupt, sdfx/sh2/crt0.s).
 * tools/sdfx_lint.py checks the linked program.
 */
#include <stdint.h>

typedef volatile uint8_t  vu8;
typedef volatile uint16_t vu16;
typedef volatile uint32_t vu32;

extern vu16 sd_pad;                     /* crt0.s: the vblank's pad 1 */
extern void md_init_hw(void);
extern void md_clear_planes(void);
extern void md_copy_vram(int vram, const void *src, int words);
extern void md_set_palette(const void *src, int first, int count);

#define SD_ATTR __attribute__((section(".data"), aligned(2), noinline))
#define SD_DATA __attribute__((section(".data.sonicsd")))

#define COMM0    (*(vu16 *)0xA15120)
#define COMM2    (*(vu16 *)0xA15122)
#define COMM6    (*(vu16 *)0xA15126)
#define COMM8    (*(vu16 *)0xA15128)
#define COMM8L   (*(vu32 *)0xA15128)
#define COMM12   (*(vu16 *)0xA1512C)
#define COMM14   (*(vu16 *)0xA1512E)
#define MARS_INT (*(vu16 *)0xA15102)
#define MARS_BANK (*(vu16 *)0xA15104)
#define VDP_CTRL (*(vu16 *)0xC00004)
#define VDP_CTRLL (*(vu32 *)0xC00004)
#define VDP_DATA (*(vu16 *)0xC00000)
#define VDP_DATAL (*(vu32 *)0xC00000)

#define ED_DATA   (*(vu8  *)0xA130D1)
#define ED_FSTAT  (*(vu16 *)0xA130D2)
#define ED_SYS    (*(vu16 *)0xA130D4)
#define ED_TIMER  (*(vu16 *)0xA130D6)

#define RV_ON(sr)  __asm__ volatile("move.w %%sr,%0\n\tmove.w #0x2700,%%sr\n\tmove.b #1,0xA15107" : "=d"(sr) : : "memory", "cc")
#define RV_OFF(sr) __asm__ volatile("move.b #0,0xA15107\n\tmove.w %0,%%sr" : : "d"(sr) : "memory", "cc")

#define WAIT_LIMIT  600000UL
#define SLOT_SHIFT  17                  /* a file's place in the cart: slot x 128 KB, as on the disc */
#define SCENE_SLOT  4                   /* 0x080000 */
#define MDG_SLOT    28                  /* 0x380000 */
#define SKY_CART  0x380000UL
#define GAME_FIRST  0x080000UL          /* below: the engine (the .32x) - never written */
#define GAME_END    0x3F0000UL          /* from here: the floor engine's and the sound core's windows */
#define SFX_FCI     0x800000UL          /* the sound core's memory: the cart's second chip */
#define SFX_MAX     0x600000UL          /* (banks 28-31 are never used) */

/* the SGB_ words of cd32x/kobo/hw_md.s (work RAM) */
#define SGB_FLAG  (*(vu16 *)0xFF8000)
#define SGB_LAST  (*(vu16 *)0xFF8002)
#define SGB_READY (*(vu16 *)0xFF8004)
#define SGB_BAD   (*(vu16 *)0xFF8006)

/* ---- data (all of it in work RAM: SD_DATA, or gcc puts what is never written into the cart) ---- */
static char sd_root[] SD_DATA = "/";
static char sd_path[] SD_DATA = "/Sonic2011_32X_SDFX/";
#define SD_FOLDERLEN 20
static char n_img[13] SD_DATA = "L0S000.IMG";
static char n_mdg[13] SD_DATA = "G0S000.MDG";
static char n_mus[13] SD_DATA = "MUS00.BIN";
static char n_sfx[13] SD_DATA = "SFXBANK.BIN";
static char n_sav[13] SD_DATA = "SONICCD.SAV";
static char n_sky[13] SD_DATA = "SKY0.BIN";
static char n_mov[13] SD_DATA = "MOV0.BIN";
static char d_mov[8] SD_DATA = "MOV/";
static char d_musj[8] SD_DATA = "MUSJ/";   /* R20: the 1993 game's: Japan's, */
static char d_muss[8] SD_DATA = "MUSS/";   /*      the US one's (command 63) */
static uint16_t mus93 = 0;
static char n_ttl[13] SD_DATA = "TTLC.BIN";
static char d_sky[8] SD_DATA = "FLR/";
static uint16_t sky_regs[16] SD_DATA = {
    0x8134,                   /* display off while it is set up */
    0x8004, 0x8230,           /* plane A 0xC000 (the sky's layer 2) */
    0x8330, 0x8407,           /* the window on plane A's table (its rows 15-27: empty), plane B 0xE000 (layer 1 / the swirl) */
    0x857C, 0x8D3F,           /* sprites 0xF800 (none), h-scroll 0xFC00 */
    0x8700, 0x8AFF, 0x8B03,   /* backdrop colour 0, h-scroll a line at a time */
    0x8C81, 0x8E00, 0x8F02,   /* H40, no shadow / highlight, auto-increment 2 */
    0x9001, 0x9100, 0x928F    /* planes 64 x 32; the window: rows 15 to the bottom */
};
static char d_img[8] SD_DATA = "IMG/";
static char d_mdg[8] SD_DATA = "MDG/";
static char d_music[8] SD_DATA = "MUS/";
static char d_musu[8] SD_DATA = "MUSU/";   /* the US soundtrack's tracks, the same numbers */
static char d_none[2] SD_DATA = { 0, 1 };
static uint16_t sgb_regs[16] SD_DATA = {
    0x8134,                   /* display off, vertical blank interrupt stays on */
    0x8004, 0x8230,           /* plane A 0xC000 */
    0x8334, 0x8407,           /* window 0xD000 (unused), plane B 0xE000 */
    0x857C, 0x8D3F,           /* sprites 0xF800, h-scroll 0xFC00 */
    0x8700, 0x8AFF, 0x8B03,   /* backdrop colour 0, line h-scroll, full v-scroll */
    0x8C81, 0x8E00, 0x8F02,   /* H40, no shadow / highlight, auto-increment 2 */
    0x9001, 0x9100, 0x9200    /* planes 64 x 32, no window */
};

static uint8_t  sd_ready = 0;           /* the MCU answered once */
static uint8_t  sd_dead = 0;            /* ... or never did */
static int8_t   sd_open = 0;            /* the MCU's one file: 1 the one in f_path, -1 the music's, 0 none */
static char     f_path[48] SD_DATA = { 1 };     /* the file 38 named */
static char     x_path[48] SD_DATA = { 1 };     /* the effects' bank, the save file (the music's keeps m_path) */
static uint32_t f_len = 0;
static uint32_t f_base = 0;             /* where it goes in the cart */
uint16_t sd_diag[4] SD_DATA = { 0, 0, 0, 0 };   /* the last failure: command, step, the MCU's answer; [3] parks missed */
#define SV_BYTES 512                    /* a save file's piece (the disc game's BRAM_BYTES) */
static uint8_t  sv_buf[SV_BYTES] __attribute__((aligned(2))) SD_DATA = { 1 };

static void sd_park(void) SD_ATTR;
static void sd_unpark(void) SD_ATTR;
static void put16(uint16_t v) SD_ATTR;
static void put32(uint32_t v) SD_ATTR;
static void ed_str(const char *s) SD_ATTR;
static int ed_rd(void *p, uint16_t n) SD_ATTR;
static void ed_cmd(uint8_t c) SD_ATTR;
static void ed_flush(void) SD_ATTR;
static int ed_status(void) SD_ATTR;
static int ed_finfo(const char *p, uint32_t *size) SD_ATTR;
static int ed_go(uint32_t dest, uint32_t size) SD_ATTR;
static int ed_init(void) SD_ATTR;
static void ed_close(void) SD_ATTR;
static int m_piece(uint32_t fpos, uint32_t n, uint8_t *hdr, uint32_t dest) SD_ATTR;
static uint32_t m_next(void) SD_ATTR;
static uint16_t m_line(void) SD_ATTR;
static void c_next(void) SD_ATTR;
static void name_to(char *dst, const char *sub, const char *name) SD_ATTR;
static uint16_t tens(uint16_t v) SD_ATTR;
static void digits3(char *d, uint16_t v) SD_ATTR;
static void fail(uint16_t cmd, uint16_t step, int r) SD_ATTR;
static void c_open(void) SD_ATTR;
static void c_chunk(void) SD_ATTR;
static void c_music(void) SD_ATTR;
static void c_movie(void) SD_ATTR;
static void c_mpic(void) SD_ATTR;
static void c_bank(void) SD_ATTR;
static void c_save(uint16_t write) SD_ATTR;
static void c_planes(void) SD_ATTR;
static void c_tiles(void) SD_ATTR;
static int sky_begin(uint16_t stage) SD_ATTR;
static void c_eyes(void) SD_ATTR;
static void sky_end(void) SD_ATTR;
static void c_floor(void) SD_ATTR;
void sd_step(void) SD_ATTR;
void sd_cmd(uint16_t c) SD_ATTR;

/* both SH2s into their SDRAM loop: the command interrupt, each answers with its byte of COMM14 (A5 master, 5A slave) */
static void sd_park(void)
{
    uint32_t n;
    MARS_INT = 3;
    for (n = 0; n < 2000000UL; n++)
        if (COMM14 == 0xA55A && COMM14 == 0xA55A)
            return;
    sd_diag[3]++;                       /* an SH2 never came (its interrupts masked?) */
}
static void sd_unpark(void) { COMM14 = 0; }

static void put16(uint16_t v) { ED_DATA = (uint8_t)(v >> 8); ED_DATA = (uint8_t)v; }
static void put32(uint32_t v) { put16((uint16_t)(v >> 16)); put16((uint16_t)v); }
static void ed_str(const char *s) { uint16_t n = 0; while (s[n]) n++; put16(n); while (*s) ED_DATA = (uint8_t)*s++; }
static void ed_cmd(uint8_t c) { ED_DATA = '+'; ED_DATA = (uint8_t)('+' ^ 0xFF); ED_DATA = c; ED_DATA = (uint8_t)(c ^ 0xFF); }

static int ed_rd(void *p, uint16_t n)
{
    uint8_t *d = p;
    while (n) {
        uint32_t w = 0;
        uint16_t k;
        while (((k = ED_FSTAT) & 0x8000) || (k & 0x7FF) == 0)
            if (++w > WAIT_LIMIT)
                return -1;
        k &= 0x7FF;
        if (k > n)
            k = n;
        n -= k;
        while (k--)
            *d++ = ED_DATA;
    }
    return 0;
}

static void ed_flush(void)
{
    uint32_t i;
    uint16_t t0;
    ED_DATA = 0;
    ED_DATA = 0;
    t0 = ED_TIMER;
    for (i = 0; i < 400000 && (uint16_t)(ED_TIMER - t0) < 10; i++) { }
    for (i = 0; i < 8192 && !(ED_FSTAT & 0x8000); i++)
        (void)ED_DATA;
}

static int ed_status(void)
{
    uint8_t s[2];
    ed_cmd(0x10);
    if (ed_rd(s, 2))
        return -1;
    if (s[0] != 0xA5 && s[0] != 0x5A)
        return -1;
    return s[1];
}

static int ed_finfo(const char *p, uint32_t *size)
{
    uint8_t r, inf[9];
    uint16_t n;
    ed_cmd(0xD0);
    ed_str(p);
    if (ed_rd(&r, 1))
        return -1;
    if (r)
        return r;
    if (ed_rd(inf, 9) || ed_rd(&n, 2))
        return -1;
    while (n) {
        uint8_t x;
        if (ed_rd(&x, 1))
            return -1;
        n--;
    }
    *size = (uint32_t)inf[0] << 24 | (uint32_t)inf[1] << 16 | (uint32_t)inf[2] << 8 | inf[3];
    return 0;
}

/* FRD_MEM: size bytes of the open file, from its place, straight into the cart's memory at dest (the MCU's copy,
   about 5 MB/s): krikzz's ed_halt_app - SYSSTAT 2, the go byte, then SYSSTAT's strobe with busy clear */
static int ed_go(uint32_t dest, uint32_t size)
{
    uint16_t s;
    uint32_t n;
    ed_cmd(0xCB); put32(dest); put32(size);
    ED_SYS = 0x02;
    ED_DATA = 0;
    for (n = 0; n < 9000000UL; n++) {
        s = ED_SYS; if ((s & 0xFFF8) != 0x55A8) continue;
        s = ED_SYS; if ((s & 0xFFF8) != 0x55A0) continue;
        if (!(s & 0x02))
            return 0;
    }
    return 0x300;
}

/* once (RV = 1): the MCU's status - its first one after a game starts may not answer (the probe on the console),
   so up to four tries - then the card mounted */
static int ed_init(void)
{
    int k, ok = 0;
    uint8_t args = 0;
    if (sd_ready)
        return 0;
    if (sd_dead)
        return -1;                      /* it did not answer before: not asked again (each try is seconds) */
    if ((ED_SYS & 0xFFF0) != 0x55A0) {  /* the MCU's registers are not there at all (open bus): no tries */
        sd_dead = 1;
        return -1;
    }
    {                                   /* ... or its millisecond timer stands still */
        uint32_t i;
        uint16_t t0 = ED_TIMER;
        for (i = 0; i < 200000UL && ED_TIMER == t0; i++) { }
        if (i == 200000UL) {
            sd_dead = 1;
            return -1;
        }
    }
    for (k = 0; k < 4 && !ok; k++) {
        uint8_t s2[2];
        ed_flush();
        ed_cmd(0x10);
        if (ed_rd(s2, 2) == 0)
            ok = s2[0] == 0xA5 || s2[0] == 0x5A;
    }
    if (!ok) {
        sd_dead = 1;
        return -1;
    }
    ed_flush();
    ed_cmd(0xC5);                       /* DIR_LD "/": is the card mounted? */
    ED_DATA = args;
    ed_str(sd_root);
    if (ed_status() != 0) {
        ed_cmd(0xC0);                   /* DISK_INIT if not */
        (void)ed_status();
    }
    sd_ready = 1;
    return 0;
}

static void ed_close(void)              /* (RV = 1) the MCU's one file closed, whichever it is */
{
    if (sd_open) {
        ed_cmd(0xCE);                   /* FCLOSE */
        (void)ed_status();
        sd_open = 0;
    }
}

static void name_to(char *dst, const char *sub, const char *name)
{
    uint16_t i;
    for (i = 0; i < SD_FOLDERLEN; i++)
        dst[i] = sd_path[i];
    while (*sub)
        dst[i++] = *sub++;
    while (*name)
        dst[i++] = *name++;
    dst[i] = 0;
}

/* (no / or % here: on a 68000 they are library calls, and the library is in the cart) */
static uint16_t tens(uint16_t v) { uint16_t t = 0; while (v >= 10) { v -= 10; t++; } return t; }
static void digits3(char *d, uint16_t v)
{
    uint16_t h = 0, t;
    while (v >= 100) { v -= 100; h++; }
    t = tens(v);
    d[0] = (char)('0' + h);
    d[1] = (char)('0' + t);
    d[2] = (char)('0' + (v - (t << 3) - (t << 1)));
}

static void fail(uint16_t cmd, uint16_t step, int r)
{
    sd_diag[0] = cmd; sd_diag[1] = step; sd_diag[2] = (uint16_t)r;
}

/* 38: COMM2 = the file's number */
static void c_open(void)
{
    uint16_t sr, f = COMM2;
    uint32_t size = 0;
    int r;
    const char *sub;
    char *name;

    f_len = 0;
    f_base = 0;
    if (f >= 0x100 && f < 0x500) {
        name = n_img; sub = d_img;
        name[1] = (char)('0' + ((f >> 8) - 1));
        f_base = (uint32_t)SCENE_SLOT << SLOT_SHIFT;
    } else if (f >= 0x1100 && f < 0x1500) {
        name = n_mdg; sub = d_mdg;
        name[1] = (char)('0' + (((f >> 8) & 0xF) - 1));
        f_base = (uint32_t)MDG_SLOT << SLOT_SHIFT;
    } else {                            /* the engine, the data pack: in the .32x - nothing else is on the card */
        fail(38, f, 0x7FE);
        COMM8L = 0;
        return;
    }
    digits3(name + 3, f & 0xFF);
    name_to(f_path, sub, name);

    sd_park();
    RV_ON(sr);
    r = ed_init();
    if (!r) {
        ed_close();
        r = ed_finfo(f_path, &size);
        if (!r) {
            ed_cmd(0xC9); ED_DATA = 0x01; ed_str(f_path);   /* FOPN, FA_READ */
            r = ed_status();
        }
        if (r)
            ed_flush();
    }
    RV_OFF(sr);
    sd_unpark();
    if (r) {
        fail(38, f, r);
        size = 0;
    } else {
        sd_open = 1;
        f_len = size;
    }
    COMM8L = size;
}

/* 46: COMM2 = the first 32 KB chunk | (more chunks) << 8 - one copy by the MCU for them all.  COMM12 = 0 done, 1
   failed.  0xF0nn: the opened file's slot.  0xF8nn: a page of MicroNut99's big cart - there are none here, and COMM12
   is left as the SH2 set it (0xFFFF), which is how the engine finds no page mapper. */
static void c_chunk(void)
{
    uint16_t sr, c = COMM2, bad = 0;
    uint32_t off, n = 0, dest;
    int r = 0;

    if ((c & 0xF800) == 0xF800)
        return;
    if ((c & 0xFF00) == 0xF000) {
        f_base = (uint32_t)(c & 0x1F) << SLOT_SHIFT;
        COMM12 = 0;
        return;
    }
    off = (uint32_t)(c & 0xFF) << 15;
    if (off < f_len) {
        n = ((uint32_t)(c >> 8) + 1) << 15;
        if (n > f_len - off)
            n = f_len - off;
    }
    dest = f_base + off;
    if (n && (f_base < GAME_FIRST || dest + n > GAME_END))      /* never the engine, never the sound core's window */
        n = 0, bad = 1;
    if (n) {
        sd_park();
        RV_ON(sr);
        if (sd_open < 0)                /* the music's file is open: this one takes the handle */
            ed_close();
        if (!sd_open) {
            ed_cmd(0xC9); ED_DATA = 0x01; ed_str(f_path);
            r = ed_status();
            if (!r)
                sd_open = 1;
        }
        if (!r) {
            ed_cmd(0xCF);               /* FPTR */
            put32(off);
            r = ed_status();
        }
        if (!r)
            r = ed_go(dest, n);
        if (r)
            ed_flush();
        RV_OFF(sr);
        sd_unpark();
        if (r) {
            fail(46, c, r);
            bad = 1;
        }
    } else if (!bad && !f_len)
        bad = 1;                        /* no file is open */
    COMM12 = bad;
}

/* 45 (the sound core's stream, as OpenLara32X_SDFX V4 / DOOM32X_SDFX V18): COMM2 = the track (bit 15: it plays
   once) -> MUS/MUSnn.BIN opened, its header read, and its first pieces put at the start of the cart's 512 KB SRAM chip
   (the MCU's 0x1000000: a ring the core plays from through a queue of its own; krikzz's mapper does not use that
   chip).  Bit 14: 128 KB before it plays (a load may follow), else 32 KB.  COMM12 = 0: the file is there, and COMM8
   (32 bits) = the bytes in the ring.
   47: the next piece (8 KB, or what is left before the ring's or the file's end) after the last, round the ring; at
   the file's end a looping track goes on with its samples from byte 8.  COMM8 (32 bits) = the Genesis' lines the SH2s
   stood still for it << 16 | its size (0: the track is over, or the card failed).
   The MCU has one file open: the track's stays open from piece to piece (sd_open -1) until a scene's or the save's
   file takes the handle; the next piece then opens it again and sets its place. */
#define MS_RING   0x80000UL
#define MS_PIECE  0x2000UL
#define MS_SMALL  0x1000UL      /* R21: one piece now and then - the ring is well filled: half of it, half as long a stop of the
                                   SH2s (the Time Attack menu has a 25th of its time to spare, 8 KB took more) */
extern volatile uint32_t sd_ticks;      /* crt0.s: the vertical blanks */
#define MS_FCI    0x1000000UL
static uint8_t  ms_on = 0, ms_loop = 0;
static uint32_t ms_tick = 0;
static uint32_t ms_pos = 0, ms_w = 0, ms_end = 0;      /* the file's place, the ring's, the end of the file's samples */
static uint32_t ms_fp = 0;                              /* where the MCU's file pointer is (with sd_open -1) */
static char     m_path[48] SD_DATA = { 1 };

/* (both SH2s parked, RV = 1) n bytes of the track (R18: or movie) from fpos to dest; hdr: the file opened and its 8
   header bytes read first */
static int m_piece(uint32_t fpos, uint32_t n, uint8_t *hdr, uint32_t dest)
{
    int r = 0;
    uint8_t r1 = 0;
    if (sd_open != -1 || hdr) {
        ed_close();
        ed_cmd(0xC9); ED_DATA = 0x01; ed_str(m_path);
        r = ed_status();
        ms_fp = 0;
        if (!r)
            sd_open = -1;
    }
    if (!r && hdr) {
        ed_cmd(0xCA); put32(8);         /* FRD: the header */
        if (ed_rd(&r1, 1) || r1 || ed_rd(hdr, 8))
            r = 0x500;
        ms_fp = 8;
    }
    if (!r && n && ms_fp != fpos) {
        ed_cmd(0xCF); put32(fpos);      /* FPTR */
        r = ed_status();
    }
    if (!r && n) {
        r = ed_go(dest, n);
        ms_fp = fpos + n;
    }
    if (r) {
        ed_cmd(0xCE);
        (void)ed_status();
        ed_flush();
        sd_open = 0;
    }
    return r;
}

/* the next piece; its size (0: none) */
static uint32_t m_next(void)
{
    uint16_t sr;
    uint32_t n;
    int r;
    if (!ms_on)
        return 0;
    n = ms_end - ms_pos;
    {
        const uint32_t now = sd_ticks, lim = now - ms_tick < 2 ? MS_PIECE : MS_SMALL;   /* (one after the other: the ring is filling) */
        ms_tick = now;
        if (n > lim) n = lim;
    }
    if (n > MS_RING - ms_w) n = MS_RING - ms_w;
    sd_park();
    RV_ON(sr);
    r = m_piece(ms_pos, n, 0, MS_FCI + ms_w);
    RV_OFF(sr);
    sd_unpark();
    if (r) {
        fail(47, 0, r);
        ms_on = 0;
        return 0;
    }
    ms_pos += n;
    ms_w = (ms_w + n) & (MS_RING - 1);
    if (ms_pos >= ms_end) {
        if (ms_loop) ms_pos = 8;        /* the samples again (the core's decoders start again there) */
        else ms_on = 0;
    }
    return n;
}

/* the line the Genesis' VDP draws, from its V counter (NTSC: 0x00-0xEA then 0xE5-0xFF; a value that comes twice is
   taken as its first time) */
static uint16_t m_line(void)
{
    uint16_t v = *(volatile uint8_t *)0xC00008;
    if (*(volatile uint8_t *)0xA10001 & 0x40)       /* PAL */
        return v;
    return v > 0xEA ? v + 6 : v;
}

static void c_next(void)
{
    uint16_t pal = *(volatile uint8_t *)0xA10001 & 0x40, a = m_line(), b, d;
    uint32_t n = m_next();
    b = m_line();
    if (b >= a) d = b - a;
    else d = b + (pal ? 313 : 262) - a;
    COMM8L = ((uint32_t)d << 16) | n;
}

static void c_music(void)
{
    uint16_t sr, t = COMM2 & 0x1FFF, us = COMM2 & 0x2000, now = COMM2 & 0x4000, once = COMM2 & 0x8000;
    uint32_t got = 0, n, want = now ? 0x20000UL : 0x8000UL;   /* (1.5 s / 0.4 s of music: each 8 KB piece stops the SH2s a moment - 384 KB froze the title's Sonic for half a second) */
    uint8_t h[8];
    int r;

    ms_on = 0;
    COMM8L = 0;
    if (t > 99) { COMM12 = 0x400; return; }
    {
        uint16_t t10 = tens(t);
        n_mus[3] = (char)('0' + t10);
        n_mus[4] = (char)('0' + (t - (t10 << 3) - (t10 << 1)));
    }
    name_to(m_path, mus93 ? (us ? d_muss : d_musj) : us ? d_musu : d_music, n_mus);

    sd_park();
    RV_ON(sr);
    r = ed_init();
    if (!r)
        r = m_piece(0, 0, h, 0);
    if (r && mus93 && sd_ready) {       /* not in the 1993 set (Time Attack's; or no such folder on the card): 2011's */
        name_to(m_path, us ? d_musu : d_music, n_mus);
        r = m_piece(0, 0, h, 0);
    }
    if (r && us && sd_ready) {          /* no US file on the card: the track of the other soundtrack */
        name_to(m_path, d_music, n_mus);
        r = m_piece(0, 0, h, 0);
    }
    RV_OFF(sr);
    sd_unpark();
    if (!r && (h[0] != 'M' || h[1] != 'U'))
        r = 0x600;
    if (r) {
        fail(45, t, r);
        COMM12 = (uint16_t)((r & 0xFF) | 0x8000);
        return;
    }
    {   /* a word: two stereo frames, or four mono samples; kit 7's 8-bit codes (word 1 bit 2): a word is a stereo
           frame, or two mono samples */
        uint32_t len = (uint32_t)h[4] << 24 | (uint32_t)h[5] << 16 | (uint32_t)h[6] << 8 | h[7];
        uint32_t words = (h[3] & 4) ? ((h[3] & 1) ? len : (len + 1) >> 1)
                                    : ((h[3] & 1) ? (len + 1) >> 1 : (len + 3) >> 2);
        if (!words) { COMM12 = 0x8600; return; }
        ms_end = 8 + (words << 1);
    }
    ms_pos = 0; ms_w = 0; ms_loop = once ? 0 : 1; ms_on = 1;    /* (the header first: the core reads it from the ring) */
    while (got < want && (n = m_next()) != 0)
        got += n;
    COMM8L = got;
    COMM12 = 0;
}

/* R18, the movies (tools/sdfx_movie.py has the file's format).
   61: COMM2 = the movie's number (bit 13: the US soundtrack) -> MOV/MOVn.BIN opened; COMM8 (32 bits) = its pictures
   (0: not on the card).  The music's stream ends: the movie has its file handle and its ring.
   62: COMM2 = a picture's number, COMM8 = its place at 0x380000 (0-13, 32 KB each), COMM12 bit 0: the 4 KB of sound
   beside it go into the ring, bit 1: the picture is wanted.  COMM12 = 0 done.  One stop of the SH2s for both. */
static uint16_t mv_us = 0;
static void c_movie(void)
{
    uint16_t sr;
    uint8_t h[8];
    int r;
    ms_on = 0; ms_w = 0;
    mv_us = COMM2 & 0x2000;
    COMM8L = 0;
    n_mov[3] = (char)('0' + (COMM2 & 7));
    name_to(m_path, d_mov, n_mov);
    sd_park();
    RV_ON(sr);
    r = ed_init();
    if (!r)
        r = m_piece(0, 0, h, 0);
    RV_OFF(sr);
    sd_unpark();
    if (!r && (h[0] != 'M' || h[1] != 'O' || h[2] != 'V' || h[3] != '1'))
        r = 0x600;
    if (r)
        fail(61, COMM2, r);
    else
        COMM8L = (uint32_t)h[4] << 24 | (uint32_t)h[5] << 16 | (uint32_t)h[6] << 8 | h[7];
}

static void c_mpic(void)
{
    uint16_t sr, k = COMM2, slot = COMM8, what = COMM12, i;
    uint32_t at = 0x1000UL + ((uint32_t)k << 15) + ((uint32_t)k << 13);     /* (40 KB a record) */
    int r = 0;
    if (slot > 13) { COMM12 = 0xFFFF; return; }
    sd_park();
    RV_ON(sr);
    for (i = 0; i < 2 && !r; i++) {     /* in the order they are in the file */
        if (i == (mv_us ? 0 : 1)) {
            if (what & 2)
                r = m_piece(at + 0x1000UL, 0x8000UL, 0, SKY_CART + ((uint32_t)slot << 15));
        } else if (what & 1) {
            r = m_piece(at + (mv_us ? 0x9000UL : 0), 0x1000UL, 0, MS_FCI + ms_w);
            ms_w = (ms_w + 0x1000UL) & (MS_RING - 1);
        }
    }
    RV_OFF(sr);
    sd_unpark();
    if (r)
        fail(62, k, r);
    COMM12 = r ? 0xFFFF : 0;
}

/* 53: the effects.  SFXBANK.BIN (tools/sdfx_audio.py: every effect of the game, the sound core's bank format) into
   the cart's second memory chip, where the core plays from.  COMM12 = 1 there, 0 not; COMM8 = its length */
static void c_bank(void)
{
    uint16_t sr;
    uint32_t size = 0;
    int r;
    name_to(x_path, d_none, n_sfx);
    sd_park();
    RV_ON(sr);
    r = ed_init();
    if (!r) {
        ed_close();
        r = ed_finfo(x_path, &size);
        if (!r && (size < 16 || size > SFX_MAX))
            r = 0x400;
        if (!r) {
            ed_cmd(0xC9); ED_DATA = 0x01; ed_str(x_path);
            r = ed_status();
            if (!r) {
                r = ed_go(SFX_FCI, size);
                ed_cmd(0xCE);
                (void)ed_status();
            }
        }
        if (r)
            ed_flush();
    }
    RV_OFF(sr);
    sd_unpark();
    if (r)
        fail(53, 0, r);
    COMM8L = r ? 0 : size;
    COMM12 = r ? 0 : 1;
}

/* 56 / 59: the saves.  SONICCD.SAV on the card (1 KB, shipped with the game so its size never changes: a save
   rewrites 512 bytes of it in place, nothing is created or grown): piece 0 the progress, piece 1 the time attack's
   records - the disc game's two backup RAM files (engine/scd_save.h).  56: the piece into the buffer; 59: the buffer
   into the piece (FOPN read + write, FPTR, FWR, FCLOSE).  COMM12 = 1 done, 0 not (no file: the game plays on and
   starts new next time) */
static void c_save(uint16_t write)
{
    uint16_t sr, k;
    uint32_t off = (COMM2 & 1) ? SV_BYTES : 0, size = 0;
    uint8_t resp = 0;
    int r;
    name_to(x_path, d_none, n_sav);     /* (the music's file is closed here: its next piece opens it again) */
    sd_park();
    RV_ON(sr);
    r = ed_init();
    if (!r) {
        ed_close();
        r = ed_finfo(x_path, &size);
        if (!r && size < 2 * SV_BYTES)
            r = 0x400;
    }
    if (!r) {
        ed_cmd(0xC9); ED_DATA = write ? 0x03 : 0x01; ed_str(x_path);
        r = ed_status();
        if (!r) {
            ed_cmd(0xCF); put32(off);
            r = ed_status();
            if (!r && write) {
                ed_cmd(0xCC); put32(SV_BYTES);          /* FWR: an answer, then the block */
                if (ed_rd(&resp, 1))
                    r = 0x2FF;
                else if (resp)
                    r = 0x200 | resp;
                else {
                    for (k = 0; k < SV_BYTES; k++)
                        ED_DATA = sv_buf[k];
                    r = ed_status();
                    if (r)
                        r |= 0x300;
                }
            } else if (!r) {
                ed_cmd(0xCA); put32(SV_BYTES);          /* FRD: an answer, then the block */
                if (ed_rd(&resp, 1) || resp || ed_rd(sv_buf, SV_BYTES))
                    r = 0x500;
            }
            ed_cmd(0xCE);                               /* FCLOSE: the card has it */
            if (ed_status() && !r)
                r = 0x4FF;
        }
    }
    if (r)
        ed_flush();
    RV_OFF(sr);
    sd_unpark();
    if (r)
        fail(write ? 59 : 56, (uint16_t)off, r);
    COMM12 = r ? 0 : 1;
}

/* 68: the Genesis planes (md/sgb.h; the disc game's Sub-CPU did this through its listener - cd32x/sub_main.c).
   COMM2 = 1: the act file at cart offset COMM8 (the SH2 loaded it: 0x380000) - VDP registers, the cells into VRAM,
   the colours, planes and tables cleared, then the records on (crt0.s sgb_poll / sgb_vblank).  COMM2 = 2: the planes
   off, the text mode back.  The file is read through the 32X's bank window (0x900000) with RV = 0. */
static void c_planes(void)
{
    uint16_t op = COMM2 & 0x0F, ok = 0, i;
    uint32_t fill = (uint32_t)(COMM2 >> 4) & 0x0EEEUL;  /* R7: an act's first colour (0 = black) */
    uint32_t off = COMM8L;
    uint16_t filePal = COMM2 & 0x10;
    if (op == 1) {
        const vu8 *base = (const vu8 *)(0x900000UL + (off & 0xFFFFFUL));
        uint32_t magic, size, oCell, oZero, oCram;
        uint16_t ver, cells;
        SGB_FLAG = 0;                                   /* records off while loading */
        MARS_BANK = (uint16_t)((off >> 20) & 3);
        magic = *(const vu32 *)base;
        ver   = *(const vu16 *)(base + 4);
        cells = *(const vu16 *)(base + 6);
        size  = *(const vu32 *)(base + 8);
        oCell = *(const vu32 *)(base + 12);
        oZero = *(const vu32 *)(base + 28);
        oCram = *(const vu32 *)(base + 32);
        if (!(off & 1) && magic == 0x53434D47UL && ver == 1 && cells > 0 && cells <= 1536 &&
            (off & 0xFFFFFUL) + size <= 0x100000UL && oCell < size && oZero < size && oCram < size) {
            if (fill) {                                 /* R8: the display is off while the cells load and shows colour 0,
                                                           which planes-off left black for the border: the hold colour */
                VDP_CTRLL = 0xC0000000UL;
                VDP_DATAL = fill << 16 | fill;
            }
            for (i = 0; i < 16; i++)
                VDP_CTRL = sgb_regs[i];
            md_copy_vram(0xC000, (const void *)(base + oZero), 0x1000);     /* planes, sprite table, h-scroll table */
            md_copy_vram(0xE000, (const void *)(base + oZero), 0x1000);
            VDP_CTRLL = 0x40000010UL;                   /* VSRAM 0 */
            VDP_DATAL = 0;                              /* plane A, plane B: 0 */
            md_copy_vram(0x0000, (const void *)(base + oCell), (int)cells * 16);
            /* R6: the 64 colours black, not the file's. The act's first record is the largest there is (both planes
               whole, the sprites) and its colours are its last part: the 68000 was still writing cells when the
               picture began, and the new level showed for a frame in the file's full colours before the record's
               own (black: the level's fade) arrived - the flash in every black gap before a level. The SH2 sends
               all 64 with the first record (plat_mars.cpp cramSync). */
            (void)oCram;
            VDP_CTRLL = 0xC0000000UL;                   /* R7: or the colour the last scene faded to (a time warp's
                                                           white: no cut to black around the load) */
            for (i = 0; i < 32; i++)                    /* R9: COMM2 bit 4 - the file's own colours (the Options Menu:
                                                           its records carry none; black on black since R6) */
                VDP_DATAL = filePal ? *(const vu32 *)(base + oCram + 4 * i) : (fill << 16 | fill);
            SGB_LAST = 0;
            SGB_READY = 0;
            SGB_BAD = 0;
            SGB_FLAG = 1;
            COMM6 = 0;                                  /* no record's id yet */
            VDP_CTRL = 0x8174;                          /* display on */
            ok = 1;
        }
        MARS_BANK = 0;
    } else if (op == 2) {
        SGB_FLAG = 0;
        fill = off & 0x0EEEUL;                          /* R7: one colour everywhere while the next scene loads */
        if (fill) {
            /* R8: the colour first and nothing else. R7 set the text mode up before it (md_init_hw: its own
               colours, VRAM cleared) and the screen was black for 6 frames in the middle of a time warp's white
               (the owner's video of 19:56). With every colour the same the act's old picture is that colour;
               the next act's set-up (op 1) replaces all of it. The H-int does nothing while SGB_FLAG is 0. */
            VDP_CTRLL = 0xC0000000UL;
            VDP_DATAL = fill;                           /* colour 0 black: the border stays dark (the picture covers the screen) */
            for (i = 1; i < 32; i++)
                VDP_DATAL = fill << 16 | fill;
        } else {
            md_init_hw();                               /* the VDP's text set-up, font, colours; VRAM cleared */
            md_clear_planes();
        }
        ok = 1;
    }
    COMM12 = ok;
}

/* 82: the floor engine's tiles (fpga/sonicfx/model/sfloor.h: 1024 x 256 bytes at cart 0xD00000, the second chip).  They
   are in the scene's image on the card - the SH2 knows where (the image's tile part) and opens the file with 38
   first.  COMM2 tiles from COMM8, in 4 KB units (the MCU's), never past the file's end or the tiles' place. */
#define FL_TILES 0xD00000UL
static void c_tiles(void)
{
    uint16_t sr, bad = 1;
    uint32_t off = COMM8L, n = (((uint32_t)COMM2 << 8) + 4095) & ~4095UL;
    int r = 0;
    if (COMM2 & 0x8000) {               /* the title: its clouds' tiles are a file of their own (FLR/TTLC.BIN, whole) */
        uint32_t size = 0;
        name_to(x_path, d_sky, n_ttl);
        sd_park();
        RV_ON(sr);
        r = ed_init();
        if (!r) {
            ed_close();
            r = ed_finfo(x_path, &size);
            if (!r && (size < 256 || size > 0x40000UL))
                r = 0x400;
            if (!r) {
                ed_cmd(0xC9); ED_DATA = 0x01; ed_str(x_path);
                r = ed_status();
                if (!r) {
                    r = ed_go(FL_TILES, size);
                    ed_cmd(0xCE);
                    (void)ed_status();
                }
            }
            if (r)
                ed_flush();
        }
        RV_OFF(sr);
        sd_unpark();
        if (r)
            fail(82, 1, r);
        COMM8L = r ? 0 : size;
        COMM12 = r ? 1 : 0;
        return;
    }
    if (n > 0x40000UL)
        n = 0x40000UL;
    if (sd_open == 1 && f_len && off < f_len && !(off & 1)) {
        if (n > f_len - off)
            n = f_len - off;
        sd_park();
        RV_ON(sr);
        ed_cmd(0xCF);                   /* FPTR */
        put32(off);
        r = ed_status();
        if (!r)
            r = ed_go(FL_TILES, n);
        if (r)
            ed_flush();
        RV_OFF(sr);
        sd_unpark();
        if (r)
            fail(82, 0, r);
        else
            bad = 0;
    }
    COMM12 = bad;
}

/* 80: the special stages' sky (the disc game's cd32x/sub_main.c floor_begin / floor_step / floor_end, without the Sega
   CD: no graphics chip, no Word RAM).  FLR/SKYn.BIN is tools/build_floor.py's sky part of FLOORn.BIN ('SKY2': the
   colours' palette indices, the blocks for video RAM - cells and name tables of planes A and B - and, special stage
   1, the swirl's 16 pictures of 240 cells and where each of its two buffers' pieces go).  The MCU copies it to cart
   0x380000 (the acts' files' place: a special stage has none) and it is read from there through the 32X's bank
   window.  Then the SH2's records are on (crt0.s sgb_poll / sgb_vblank): each picture it sends the planes' scroll and
   the colours.  The swirl: the picture the SH2 asks for goes into the hidden buffer 60 cells a vertical blank (after
   the blank's own work, so no VDP address of this side's is ever cut by the interrupt's), then plane B shows that
   buffer.  Any command that loads into the cart ends the sky first. */
#define SKY_WIN   0x980000UL            /* ... through the bank window, MARS_BANK 3 */
#define SKY_HEAD  0x8000UL
#define SKY_PIC   (240 * 32)
uint16_t sd_sky SD_DATA = 0;            /* the sky is on (crt0.s: sd_step is called then) */
static uint8_t  sky_swirl = 0, sky_show = 0, sky_ready = 0, sky_buf = 0;
static int8_t   sky_want = -1, sky_staged = -1, sky_cur = -1, sky_dk = 0;
/* R13: the swirl's picture and its colours change in the same blank.  Twice a colour cycle, at its brightest, the game
   changes the picture and the palette in one frame (the new picture in the old palette is the other colour).  The
   colours went to the VDP in the next blank, the picture when its 240 cells were loaded - five blanks and more later,
   and a picture or two behind when the SH2 is quick: for 4-9 frames the whole sky stood in the other colour, red in the
   middle of blue, blue in the middle of red; on the console and in the emulator alike, never in the 2011 game (read
   off all 60 frames a second of both).  Now the SH2 marks the sky's colours (CRAM 1-47) 0x40 in its record; crt0.s
   sgb_vblank keeps them in sky_pend (all of them: the palette as of that record); after each record the palette is
   filed under the picture that frame asked for (the request comes first, the record at the frame's end), and goes to
   the VDP in the blank that picture is switched to - which waits for it. */
uint16_t sky_pend[64] SD_DATA = { 0 };
uint16_t sky_pendf SD_DATA = 0;
static uint16_t sky_pcol[16][48] SD_DATA = { { 0 } };
static uint16_t sky_pseq[16] SD_DATA = { 0 };
static uint16_t sky_seq SD_DATA = 0, sky_wseq SD_DATA = 0, sky_sseq SD_DATA = 0, sky_lrec SD_DATA = 0, sky_rtick SD_DATA = 0;
static uint8_t  sky_cnow SD_DATA = 0;
static void sky_cram(const uint16_t *c) SD_ATTR;
static void sky_cram(const uint16_t *c)
{
    uint16_t k;
    VDP_CTRL = 0x8F02;
    VDP_CTRLL = 0xC0020000UL;
    for (k = 1; k < 48; k++) VDP_DATA = c[k];
}
static int16_t  sky_drem = -1, sky_doff = 0;
static uint16_t sky_pieces[2] SD_DATA = { 0, 0 };
static uint16_t sky_piece[2][4][3] SD_DATA = { { { 0 } } };
static uint16_t sky_eyes[1 + 3 * 8] SD_DATA = { 0 };  /* R21: the title's raised brow (tools/sdfx_title.py): how many sprites, then
                                                           each one's place in the table, its cells without it, with it */
static uint16_t sky_pidx[48] SD_DATA = { 0 };
static uint32_t sky_pics = 0;           /* the swirl's pictures (the 68000's address) */
static uint16_t sky_tick = 0;
extern volatile uint32_t sd_ticks;      /* crt0.s: the vertical blanks */

static void sky_end(void)
{
    if (!sd_sky)
        return;
    SGB_FLAG = 0;                       /* the SH2's records off first */
    sd_sky = 0;
    VDP_CTRL = 0x8134;
    md_init_hw();                       /* the text set-up back (as command 68's off) */
    md_clear_planes();
    VDP_CTRL = 0x8134;                  /* the display off again (nothing to show between scenes) */
    MARS_BANK = 0;
}

/* R14: the menus' background picture (FLR/MENU.BIN, tools/sdfx_menu.py) into the cart where the sky's file goes: the
   SH2 reads it there (command 80 op 11). Nothing of the Genesis's is touched. */
static char n_mnu[13] SD_DATA = "MENU.BIN";
static char n_glb[13] SD_DATA = "GLOBE.BIN";     /* R17: COMM2 bits 8-15 = 1, the D.A. Garden's planet */
static char n_hlp[13] SD_DATA = "HELP.BIN";      /* ... 2, the Help's font */
static int menu_load(uint16_t which) SD_ATTR;
static int menu_load(uint16_t which)
{
    uint16_t sr;
    uint32_t size = 0;
    int r;
    sky_end();
    name_to(x_path, d_sky, which == 1 ? n_glb : which == 2 ? n_hlp : n_mnu);
    sd_park();
    RV_ON(sr);
    r = ed_init();
    if (!r) {
        ed_close();
        r = ed_finfo(x_path, &size);
        if (!r && (size < 0x100 || size > 0x60000UL))
            r = 0x400;
        if (!r) {
            ed_cmd(0xC9); ED_DATA = 0x01; ed_str(x_path);
            r = ed_status();
            if (!r) {
                r = ed_go(SKY_CART, size);
                ed_cmd(0xCE);
                (void)ed_status();
            }
        }
        if (r)
            ed_flush();
    }
    RV_OFF(sr);
    sd_unpark();
    return r ? 0 : 1;                   /* (no file: no fault - the SH2 draws the menus as before) */
}

/* 64  R21: COMM2 = 1: the title's Sonic with his brow up (the sprites' other cells), 0: as he was */
static void c_eyes(void)
{
    uint16_t sr, k;
    const uint16_t *e = sky_eyes + 1, on = COMM2 ? 1 : 0;
    if (!sd_sky)
        return;
    __asm__ volatile("move.w %%sr,%0\n\tmove.w #0x2700,%%sr" : "=d"(sr) : : "memory", "cc");
    for (k = sky_eyes[0]; k; k--, e += 3) {
        VDP_CTRL = (uint16_t)(0x4000 | ((0xF800 + (e[0] << 3) + 4) & 0x3FFF));      /* video RAM 0xF800: the sprites */
        VDP_CTRL = 3;
        VDP_DATA = e[1 + on];
    }
    __asm__ volatile("move.w %0,%%sr" : : "d"(sr) : "memory", "cc");
}
static int sky_begin(uint16_t stage)
{
    uint16_t sr, i, k, b;
    uint32_t size = 0, at;
    const vu16 *e = (const vu16 *)SKY_WIN;
    int r;
    sky_end();
    if (stage < 1 || stage > 9)             /* R11: 9 - the title's mountains and water (FLR/SKY9.BIN, plane B) */
        return 0;
    n_sky[3] = (char)('0' + stage);
    name_to(x_path, d_sky, n_sky);
    sd_park();
    RV_ON(sr);
    r = ed_init();
    if (!r) {
        ed_close();
        r = ed_finfo(x_path, &size);
        if (!r && (size < SKY_HEAD || size > 0x60000UL))
            r = 0x400;
        if (!r) {
            ed_cmd(0xC9); ED_DATA = 0x01; ed_str(x_path);
            r = ed_status();
            if (!r) {
                r = ed_go(SKY_CART, size);
                ed_cmd(0xCE);
                (void)ed_status();
            }
        }
        if (r)
            ed_flush();
    }
    RV_OFF(sr);
    sd_unpark();
    if (r) {
        fail(80, stage, r);
        return 0;
    }
    MARS_BANK = 3;
    if (e[0] != 0x534B || e[1] != 0x5932) {     /* 'SKY2' */
        MARS_BANK = 0;
        fail(80, stage, 0x600);
        return 0;
    }
    sky_swirl = (uint8_t)(e[2] & 1);
    for (k = 0; k < 48; k++) sky_pidx[k] = (k & 15) ? e[32 + k] : 0;
    sky_eyes[0] = 0;
    if (stage == 9 && e[99] <= 8)
        for (k = 0; k < 25; k++) sky_eyes[k] = e[99 + k];
    for (b = 0; b < 2; b++) {
        sky_pieces[b] = sky_swirl ? e[6 + b] : 0;
        if (sky_pieces[b] > 4)
            sky_pieces[b] = 0, sky_swirl = 0;
        for (k = 0; k < sky_pieces[b]; k++) {
            sky_piece[b][k][0] = e[8 + 12 * b + 3 * k];
            sky_piece[b][k][1] = e[9 + 12 * b + 3 * k];
            sky_piece[b][k][2] = e[10 + 12 * b + 3 * k];
        }
    }
    if (sky_swirl) {                    /* (the file's own offset of the pictures counts from FLOORn.BIN's start: its
                                           first 0x40000 bytes, the chip's part, are not in SKYn.BIN) */
        uint32_t off = ((uint32_t)e[80] << 16 | e[81]) - 0x40000UL, bytes = (uint32_t)e[82] << 16 | e[83];
        if (bytes != 16UL * SKY_PIC || off + bytes > size || (off & 1))
            sky_swirl = 0;
        sky_pics = SKY_WIN + off;
    }
    for (i = 0; i < 16; i++)
        VDP_CTRL = sky_regs[i];
    VDP_CTRLL = 0x40000000UL;           /* all of video RAM zero */
    for (at = 0; at < 0x4000; at++)
        VDP_DATAL = 0;
    {   /* the sky's blocks: (video RAM address, words, the words) ... (0, 0) */
        const vu16 *p = (const vu16 *)(SKY_WIN + 0x100);
        uint32_t left = ((stage == 9 ? size : SKY_HEAD) - 0x100) >> 1;   /* (R12: the title's cells are more than a sky's) */
        for (i = 0; i < 64; i++) {
            const uint16_t a = p[0], n = p[1];
            if ((!a && !n) || (uint32_t)n + 2 > left)
                break;
            md_copy_vram(a, (const void *)(p + 2), n);
            p += 2 + n;
            left -= 2 + (uint32_t)n;
        }
    }
    VDP_CTRLL = 0x40000010UL;           /* v-scroll 0 */
    VDP_DATAL = 0;
    VDP_CTRLL = 0xC0000000UL;           /* the colours black (the SH2's records bring them) */
    for (i = 0; i < 32; i++)
        VDP_DATAL = 0;
    sky_want = sky_staged = sky_cur = -1;
    { uint16_t k; for (k = 0; k < 64; k++) sky_pend[k] = 0; for (k = 0; k < 16; k++) sky_pseq[k] = 0;
      sky_pendf = 0; sky_cnow = 0; sky_seq = 1; sky_wseq = sky_sseq = 0; sky_lrec = SGB_LAST; }
    sky_buf = 0; sky_ready = 0; sky_dk = 0; sky_drem = -1; sky_doff = 0;
    if (stage == 9)
        VDP_CTRL = 0x9200;              /* R12: the title - no window (a sky's rows 15-27): plane A whole, the emblem's */
    sky_show = 1;                       /* the Genesis display on with the first picture (op 9) */
    SGB_LAST = 0;
    SGB_READY = 0;
    SGB_BAD = 0;
    COMM6 = 0;                          /* no record's id yet */
    SGB_FLAG = 1;
    sd_sky = 1;
    return 1;
}

static void c_floor(void)
{
    uint16_t arg = COMM2, op = arg & 0xFF, hi = arg >> 8;
    if (op == 0)
        COMM12 = (uint16_t)sky_begin(hi);
    else if (op == 9) {
        COMM12 = sd_sky ? 9 : 0;
        if (sd_sky && sky_show) {
            VDP_CTRL = 0x8174;          /* (one word: the blank's own VDP work is never cut by it) */
            sky_show = 0;
        }
    }
    else if (op == 8) {
        if (sd_sky && sky_swirl) {
            const int8_t w = (int8_t)(COMM8L & 15);
            if (w != sky_want)
                sky_wseq = sky_seq;     /* (R13: its colours are the next record's) */
            sky_want = w;
        }
    }
    else if (op == 6)
        COMM8L = (sd_sky && hi >= 1 && hi <= 47) ? sky_pidx[hi] : 0;
    else if (op == 7)
        sky_end();
    else if (op == 11)
        COMM12 = (uint16_t)menu_load(hi);
    else
        COMM12 = 0;                     /* 1-4: the chip's floor - there is none */
}

/* crt0.s main_loop, every pass while the sky is on: the swirl */
void sd_step(void)
{
    uint16_t v, tick = (uint16_t)sd_ticks;
    if (!sd_sky)
        return;
    v = *(vu8 *)0xC00008;
    if (!sky_swirl) {
        if (sky_pendf && v >= 0xE0 && v <= 0xE8)
            sky_pendf = 0, sky_cram(sky_pend);
        return;
    }
    if (SGB_LAST != sky_lrec && SGB_READY == 0) {       /* a record went into the VDP: the palette of its picture */
        uint16_t k;
        sky_lrec = SGB_LAST;
        if (sky_want >= 0) {
            uint16_t *d = sky_pcol[sky_want];
            for (k = 1; k < 48; k++) d[k] = sky_pend[k];
            sky_pseq[sky_want] = ++sky_seq;
            if (sky_want == sky_cur && sky_pendf)       /* (the picture shown: its colours in the next blank) */
                sky_cnow = 1;
        }
        sky_pendf = 0;
    }
    if (sky_cnow && sky_cur >= 0 && v >= 0xE0 && v <= 0xE8)
        sky_cnow = 0, sky_cram(sky_pcol[sky_cur]);
    if (sky_ready) {                    /* the new picture is in the hidden buffer: plane B shows it from a blank on */
        /* (R13: with its colours - or after 20 blanks, should no record come) */
        const uint8_t have = (uint8_t)((int16_t)(sky_pseq[sky_staged] - sky_sseq) > 0);
        if (tick != sky_tick && v >= 0xE0 && v <= 0xE8 && (have || (uint16_t)(tick - sky_rtick) > 20)) {
            if (have)
                sky_cram(sky_pcol[sky_staged]);
            sky_cnow = 0;
            sky_buf ^= 1;
            VDP_CTRL = sky_buf ? 0x8405 : 0x8407;   /* plane B 0xA000 / 0xE000 */
            sky_cur = sky_staged;
            sky_ready = 0;
        }
        return;
    }
    if (sky_drem < 0) {
        if (sky_want < 0 || sky_want == sky_cur)
            return;
        sky_staged = sky_want;
        sky_sseq = sky_wseq;
        sky_rtick = tick;
        sky_dk = 0; sky_doff = 0;
        sky_drem = (int16_t)sky_piece[sky_buf ^ 1][0][2];
    }
    /* at most 60 cells a vertical blank, begun in the blank's first lines - the blank's own work (crt0.s vblank_int:
       the SH2's record) is done by then, the next blank is a frame away */
    if (tick != sky_tick && v >= 0xE0 && v <= 0xEA && SGB_READY == 0) {
        const uint16_t h = sky_buf ^ 1;
        const int16_t n = sky_drem > 60 ? 60 : sky_drem;
        sky_tick = tick;
        md_copy_vram(sky_piece[h][sky_dk][0] + ((uint16_t)sky_doff << 5),
                     (const void *)(sky_pics + (uint32_t)SKY_PIC * (uint32_t)sky_staged + (((uint32_t)sky_piece[h][sky_dk][1] + (uint32_t)sky_doff) << 5)),
                     n << 4);
        sky_doff += n;
        sky_drem -= n;
        if (sky_drem == 0) {
            if (++sky_dk < (int8_t)sky_pieces[h]) {
                sky_doff = 0;
                sky_drem = (int16_t)sky_piece[h][sky_dk][2];
            } else {
                sky_drem = -1;
                sky_ready = 1;
                sky_tick = tick;
            }
        }
    }
}

/* crt0.s main_loop: COMM0 was not 0 */
void sd_cmd(uint16_t c)
{
    uint16_t lo = c & 0xFF;
    if (sd_sky && (c == 38 || c == 46 || c == 53 || c == 61 || c == 68 || c == 82))
        sky_end();                      /* (a load into the cart, the planes: the sky's file is not safe there) */
    if (lo == 48)                       /* (its upper byte: the disc game's effect number - the SH2 plays them here) */
        COMM8 = sd_pad;
    else if (c == 38)
        c_open();
    else if (c == 46)
        c_chunk();
    else if (c == 45)
        c_music();
    else if (c == 47)
        c_next();
    else if (c == 54)
        ms_on = 0;
    else if (c == 61)
        c_movie();
    else if (c == 62)
        c_mpic();
    else if (c == 63)                   /* R20: COMM2 = 1: the 1993 game's music from the next track on, 0: the 2011 one's */
        mus93 = COMM2;
    else if (c == 64)
        c_eyes();
    else if (c == 53)
        c_bank();
    else if (c == 56)
        c_save(0);
    else if (c == 59)
        c_save(1);
    else if (c == 57)
        COMM8 = (uint16_t)(sv_buf[(COMM2 & 0xFF) << 1] << 8 | sv_buf[((COMM2 & 0xFF) << 1) + 1]);
    else if (c == 58) {
        uint16_t w = (COMM2 & 0xFF) << 1, v = COMM8;
        sv_buf[w] = (uint8_t)(v >> 8);
        sv_buf[w + 1] = (uint8_t)v;
    }
    else if (c == 52)
        VDP_CTRL = (COMM2 & 1) ? 0x8174 : 0x8134;
    else if (c == 68)
        c_planes();
    else if (c == 80)
        c_floor();
    else if (c == 82)
        c_tiles();
    else if (c == 60) {                 /* (diagnostic) the last failure */
        COMM8L = (uint32_t)sd_diag[0] << 16 | sd_diag[1];
        COMM12 = sd_diag[2];
    }
    COMM0 = 0;
}
