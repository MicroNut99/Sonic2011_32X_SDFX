/* Sonic2011_32X_SDFX - the SH2s' resident loader of the cartridge (the disc game's cd32x/sh2_engboot.c without a disc).
 *
 * The .32x holds everything the game starts with: the engine (cart SDFX_ENGINE), the first scene's image (0x080000)
 * and the data pack (0x300000) - the Mega EverDrive PRO puts the file into its memory before the console starts, so
 * nothing is loaded here.  This program sets the boot record up as the disc game's loader does and starts the engine;
 * it stays in SDRAM for
 *   - the vertical-blank clock and the PC sampler (the engine's STATE readings),
 *   - scd_load_file: a whole file from the SD card into its cart place (boot record [6]) - the engine calls it for
 *     the acts' Genesis files; the 68000 answers commands 38 and 46 (sdfx/md/sonic_sd.c: the cart's MCU copies),
 *   - the second SH2's job loop,
 *   - the command interrupt, where both SH2s wait while the 68000 uses the MCU (crt0.s: no cart read then).
 * The engine's interface (boot record, mailbox) is the disc game's, word for word. */
#include <stddef.h>
#include <stdint.h>
#include "32x.h"

const char sh2_build_marker[] = "SH2-SDFX";

#define SC_COMM2 (*(volatile uint16_t *)0x20004022)
#define SC_COMM8_32 (*(volatile uint32_t *)0x20004028)
#define SC_COMM12 (*(volatile uint16_t *)0x2000402C)
#define SC_CMD_CLR (*(volatile uint16_t *)0x2000401A)
#define SC_SYS_ADAPTER_B (*(volatile uint8_t *)0x20004000)
#define SC_VDP_DISPMODE (*(volatile uint16_t *)0x20004100)
#define SC_CCR (*(volatile uint8_t *)0xFFFFFE92)
#define BOOT_RECORD ((volatile uint32_t *)0x06001F00)
#define VBLANK_COUNT (*(volatile uint32_t *)0x06001F10) /* the engine's clock */

#define CMD_OPEN_FILE 38
#define CMD_CHUNK_TO_CART 46
#define FILE_FIRST_SCENE 0x100 /* IMG/L0S000.IMG - also in the .32x at cart 0x080000 */
#define CHUNK_BYTES 32768
#define RUN_CHUNKS 16          /* one command 46: 512 KB, about a tenth of a second of the MCU's copy */
#define CART_U 0x22000000      /* the cart, cache-through */
#ifndef SDFX_ENGINE
#error "SDFX_ENGINE: the engine image's cart offset (sdfx/build.sh)"
#endif
#define ENGINE_ENTRY (0x02000000 + SDFX_ENGINE) /* the cart, cached: the engine's code */
#define PAK_STAGE 0x080000
#define PAK_DATA 0x300000
#define SDFX_INFO ((const volatile uint32_t *)(CART_U + SDFX_ENGINE - 32)) /* tools/sdfx_rom.py: 'SDFX', the engine's,
                                                                              the scene's, the data pack's length, the
                                                                              scene's fingerprint */

/* PC SAMPLING (the disc game's): once the engine runs, a stub in vector 70 (V blank) saves the interrupted PC and
   chains to the start-up's pri_irq with every register unchanged; every 30 vertical blanks this handler posts it in
   COMM12.  In SDRAM, never in the cart. */
volatile uint32_t scdLastPC = 0, scdOrigVBI = 0, scdSampling = 0, scdLastPR = 0;
void scd_vbi_sample(void);
__asm__(".text\n"
        "    .align 2\n"
        "    .global _scd_vbi_sample\n"
        "_scd_vbi_sample:\n"
        "    mov.l r0,@-r15\n"
        "    mov.l r1,@-r15\n"
        "    mov.l @(8,r15),r0\n"   /* the interrupted PC (the CPU pushed PC, then SR) */
        "    mov.l 1f,r1\n"
        "    mov.l r0,@r1\n"
        "    sts pr,r0\n"            /* the interrupted code's PR (its caller, inside a leaf) */
        "    mov.l 3f,r1\n"
        "    mov.l r0,@r1\n"
        "    mov.l @r15+,r1\n"
        "    mov.l 2f,r0\n"
        "    mov.l @r0,r0\n"         /* the original V-blank vector (pri_irq) */
        "    jmp @r0\n"
        "    mov.l @r15+,r0\n"       /* delay slot: r0 restored; the jump target was read before */
        "    .align 2\n"
        "1:  .long _scdLastPC\n"
        "2:  .long _scdOrigVBI\n"
        "3:  .long _scdLastPR\n");
static uint16_t sample_code(uint32_t pc)
{
    if (pc >= 0x02000000u && pc < 0x02080000u)
        return (uint16_t)(0x8000 | ((pc - 0x02000000u) >> 4));
    if (pc >= 0x06000000u && pc < 0x06040000u)
        return (uint16_t)(0x7000 | ((pc - 0x06000000u) >> 6));
    return 0x6FFF;
}
void pri_vbi_handler(void)
{
    static uint32_t n = 0;
    VBLANK_COUNT++;
    if (scdSampling && ++n >= 30) {
        static uint32_t k = 0;
        n = 0;
        *(volatile uint16_t *)0x20004028 = sample_code(scdLastPR);
        SC_COMM12 = (++k & 1) ? sample_code(scdLastPC) : (uint16_t)(0x6000 | ((k >> 1) & 0x7FF));
    }
}
void pri_cmd_handler(void) {} /* (crt0.s: the command interrupt is the park - these are never called) */
void sec_cmd_handler(void) {}
void sec_dma1_handler(void) {}
volatile unsigned mars_pwdt_ovf_count = 0;
volatile unsigned mars_swdt_ovf_count = 0;
void *memset(void *d, int c, size_t n)
{
    volatile uint8_t *p = (volatile uint8_t *)d;
    while (n--) *p++ = (uint8_t)c;
    return d;
}
void *memcpy(void *d, const void *s, size_t n)
{
    volatile uint8_t *p       = (volatile uint8_t *)d;
    const volatile uint8_t *q = (const volatile uint8_t *)s;
    while (n--) *p++ = *q++;
    return d;
}
/* the second SH2 runs the engine's jobs (the disc game's mailbox, cd32x/sh2_engboot.c) */
#define SLAVE_BOX ((volatile uint32_t *)0x26001F40)
#define SLAVE_MAGIC 0x534C5631
void secondary(void)
{
    uint32_t seen = 0;
    MARS_SYS_INTMSK |= 0x0002;
    __asm__ __volatile__("ldc %0,sr" : : "r"(0) : "memory");
    SLAVE_BOX[0] = 0;
    SLAVE_BOX[1] = 0;
    SLAVE_BOX[2] = 0;
    SLAVE_BOX[3] = 0;
    SLAVE_BOX[4] = 0;
    while (1) {
        uint32_t seq = SLAVE_BOX[1];
        if (SLAVE_BOX[0] == SLAVE_MAGIC && seq != seen) {
            void (*fn)(uint32_t) = (void (*)(uint32_t))SLAVE_BOX[2];
            uint32_t arg         = SLAVE_BOX[3];
            seen                 = seq;
            SC_CCR               = 0x11; /* purge + enable */
            fn(arg);
            SLAVE_BOX[4] = seq;
        }
        else {
            uint32_t k = 256;
            __asm__ __volatile__("0:\n\tdt %0\n\tbf 0b" : "+r"(k) : : "t");
        }
    }
}

static void show_status(uint16_t code) { SC_COMM12 = code; }
static void comm_pause(void) /* never hammer a COMM register */
{
    volatile int k;
    for (k = 0; k < 64; k++) {
    }
}
static void wait_cmd(uint16_t cmd) /* waited for until it is done (the 68000 always answers: its waits are limited) */
{
    MARS_SYS_COMM0 = cmd;
    while (MARS_SYS_COMM0 != 0 || MARS_SYS_COMM0 != 0) comm_pause(); /* twice: a read during the 68000's write */
}
static void halt(uint16_t code)
{
    show_status(code);
    while (1) {
    }
}
uint32_t scd_cart_sum(uint32_t at, uint32_t bytes) __attribute__((used, noinline));
uint32_t scd_cart_sum(uint32_t at, uint32_t bytes) /* the disc game's load_sum over the cart (big-endian 32-bit words) */
{
    const volatile uint32_t *p = (const volatile uint32_t *)(0x02000000 + at); /* cached, purged first */
    uint32_t a = 0, b = 0, n = bytes >> 2;
    SC_CCR = 0x11;
    while (n--) {
        a += *p++;
        b += a;
    }
    return a ^ ((b << 13) | (b >> 19));
}
/* the resident load routine (SDRAM): file `number` from the SD card into its cart place.  Returns the bad run count,
   -1 = not on the card.  Shows STATE:5Dnn per run.  Called by the engine (boot record [6]) and below. */
int scd_load_file(uint16_t number, uint32_t *bytes) __attribute__((used, noinline));
int scd_load_file(uint16_t number, uint32_t *bytes)
{
    uint32_t len, nchunks, c;
    int bad = 0;
    SC_COMM2 = number;
    wait_cmd(CMD_OPEN_FILE);
    len = SC_COMM8_32;
    if ((int32_t)len <= 0)
        return -1;
    *bytes  = len;
    nchunks = (len + CHUNK_BYTES - 1) >> 15;
    for (c = 0; c < nchunks;) {
        uint32_t k = nchunks - c < RUN_CHUNKS ? nchunks - c : RUN_CHUNKS;
        SC_COMM2  = (uint16_t)(c | (k - 1) << 8);
        SC_COMM12 = 0xFFFF;
        wait_cmd(CMD_CHUNK_TO_CART);
        if (SC_COMM12 != 0)
            bad++;
        c += k;
        show_status((uint16_t)(0x5D00 | ((c - 1) & 0xFF)));
    }
    SC_CCR = 0x11; /* the cart's contents changed */
    return bad;
}
static uint32_t scene_fp(void) /* FNV-1a over the first 4 KB of the scene image in the cart (its header: the parts and
                                  every chunk's CRCs - no two scenes share it) */
{
    const volatile uint32_t *p = (const volatile uint32_t *)(CART_U + PAK_STAGE);
    uint32_t h = 0x811C9DC5u, i;
    for (i = 0; i < 1024; i++) h = (h ^ p[i]) * 0x01000193u;
    return h;
}

int main(void)
{
    uint32_t engineLen, sceneLen, dataLen;
    MARS_SYS_COMM0 = 0;
    MARS_SYS_INTMSK |= 0x0002; /* the command interrupt: the park */
    __asm__ __volatile__("ldc %0,sr" : : "r"(0) : "memory");
    SC_SYS_ADAPTER_B = 0x80; /* FM: the SH2s have the 32X's video */
    while ((MARS_SYS_INTMSK & 0x8000) == 0) {
    }
    SC_VDP_DISPMODE = 0x0000; /* the 32X layer blank until the engine draws */

    if (SDFX_INFO[0] != 0x53444658u) /* 'SDFX': not a .32x of tools/sdfx_rom.py */
        halt(0x5CE3);
    engineLen = SDFX_INFO[1];
    sceneLen  = SDFX_INFO[2];
    dataLen   = SDFX_INFO[3];
    show_status(0x5C03);
    /* the first scene is in the cart as the .32x came - unless this is a reset: the cart then holds the scene that
       was played, and the first one comes from the card again (IMG/L0S000.IMG) */
    if (scene_fp() != SDFX_INFO[4]) {
        uint32_t n = 0;
        if (scd_load_file(FILE_FIRST_SCENE, &n) != 0 || n != sceneLen || scene_fp() != SDFX_INFO[4])
            halt(0x5CE1);
    }
    show_status(0x5C04);

    BOOT_RECORD[0]  = 0x53434442; /* "SCDB"; [1] engine, [2] data pack, [3] scene bytes */
    BOOT_RECORD[1]  = engineLen;
    BOOT_RECORD[2]  = dataLen;
    BOOT_RECORD[3]  = sceneLen;
    BOOT_RECORD[5]  = FILE_FIRST_SCENE;            /* the scene now in the cart */
    BOOT_RECORD[6]  = (uint32_t)scd_load_file;     /* the engine loads the acts' files through this (SDRAM) */
    BOOT_RECORD[7]  = (uint32_t)&scdSampling;      /* the engine switches the PC sampler on / off */
    BOOT_RECORD[8]  = (uint32_t)scd_cart_sum;
    BOOT_RECORD[9]  = 0;                           /* (not 'SUM1': the engine's loads take the 68000's answer - the
                                                      MCU's copy needs no checksum run) */
    BOOT_RECORD[10] = 0x06001F40;                  /* the second SH2's mailbox (secondary()) ... */
    BOOT_RECORD[11] = SLAVE_MAGIC;                 /* ... 'SLV1' */
    BOOT_RECORD[12] = 0x53444658;                  /* 'SDFX': this loader (the engine is built for it anyway) */
    show_status(0x5C05);
    SC_CCR = 0x11; /* purge + enable the cache: the engine runs from the cart */
    {              /* PC sampling from here on (vector 70 = V blank; the start-up's handler stays, chained) */
        volatile uint32_t *vbr = (volatile uint32_t *)0x06000000;
        scdOrigVBI             = vbr[70];
        vbr[70]                = (uint32_t)scd_vbi_sample;
        scdSampling            = 0;
    }
    ((void (*)(void))ENGINE_ENTRY)();
    halt(0x5CE6);
    return 0;
}
