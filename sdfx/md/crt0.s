| Sonic2011_32X_SDFX - the 68000's program of the cartridge (no Sega CD).
| Start-up and main loop: Chilly Willy's SEGA 32X support code for the 68000 (MIT), as OpenLara32X_SDFX uses it.
| VDP set-up, font, pads: Chilly Willy's MD hardware calls (cd32x/kobo/hw_md.s), unchanged in what they do.
| The Genesis planes (sgb_poll, sgb_vblank, sgb_water, hint_int, sgb_runs): taken from cd32x/kobo/hw_md.s when
| this is built (Makefile: sgb_gen.inc) - one source for the disc game's listener and for this one.
|
| What is different from the disc game: there is no Sub-CPU.  The master SH2's commands (COMM0) are answered
| here: sd_cmd (sonic_sd.c), from the Mega EverDrive PRO's SD card through the cart's MCU.  Everything after
| the start-up runs in work RAM (.data): with RV = 1 (the MCU's registers) nothing may run from the cart.

        .include "sgb_equ.inc"          /* the SGB_ equates of cd32x/kobo/hw_md.s */

        .text

| 0x880800 - entry point for reset/cold-start

        .global _start
_start:

| Clear Work RAM
        moveq   #0,d0
        move.w  #0x3FFF,d1
        suba.l  a1,a1
1:
        move.l  d0,-(a1)
        dbra    d1,1b

| Copy initialized variables from ROM to Work RAM
        lea     __text_end,a0
        move.w  #__data_size,d0
        lsr.w   #1,d0
        subq.w  #1,d0
2:
        move.w  (a0)+,(a1)+
        dbra    d0,2b

        lea     __stack,sp              /* set stack pointer to top of Work RAM */

        bsr     init_hardware           /* initialize the console hardware */

        jmp     do_main                 /* the main loop, in work RAM */

        .align  64

| 0x880840 - 68000 General exception handler: the backdrop purple, the exception's number kept (sd_exc), stop.
| (A fault here is this program's: the game is the SH2s'.)

        move.w  #0x2700,sr
        move.l  (sp),d0                 /* jump table return address */
        sub.w   #0x206,d0               /* 0 = BusError, 6 = AddrError, etc */
        move.w  d0,sd_exc
        move.w  #0x8F02,0xC00004
        move.l  #0xC0000000,0xC00004
        move.w  #0x0E0E,0xC00000
        move.w  #0x8144,0xC00004        /* display on, no interrupts */
9:
        bra.b   9b

        .align  64

| 0x880880 - 68000 Level 4 interrupt handler - HBlank IRQ (the water line: hint_int, work RAM)

        jmp     hint_int

        .align  64

| 0x8808C0 - 68000 Level 6 interrupt handler - VBlank IRQ (vblank_int, work RAM)

        jmp     vblank_int


| Initialize the MD side to a known state for the game

init_hardware:
        move.w  #0x2700,sr
        jsr     md_init_hw              /* (work RAM is filled: the routine is there) VDP, font, colours, FM, PSG */
        move.w  #0x2700,sr

| wait on Mars side
        move.b  #0,0xA15107             /* clear RV - allow SH2 to access ROM */
0:
        cmp.l   #0x4D5F4F4B,0xA15120    /* M_OK */
        bne.b   0b                      /* wait for master ok */
1:
        cmp.l   #0x535F4F4B,0xA15124    /* S_OK */
        bne.b   1b                      /* wait for slave ok */
        rts


        .data

| From here on: work RAM.

        .global do_main
do_main:
        move.w  #0x2700,sr
        move.b  #1,0xA15107             /* set RV */
        move.w  #0x8000,0xA130F0        /* the EverDrive PRO's SSF mapper: bank 0 in window 0, write off */
        move.b  #0,0xA15107             /* clear RV */

        move.w  0xA15100,d0
        or.w    #0x8000,d0
        move.w  d0,0xA15100             /* set FM - allow SH2 access to MARS hw */
        move.l  #0,0xA15128             /* COMM8 / COMM10 */
        move.l  #0,0xA1512C             /* COMM12 / COMM14 */
        move.l  #0,0xA15124             /* COMM4 / COMM6: no plane record */
        move.l  #0,0xA15120             /* let Master SH2 run */
        move.w  #0x2000,sr

main_loop:
        tst.w   SGB_FLAG                /* a plane record from the SH2? */
        beq.b   1f
        bsr.w   sgb_poll
        tst.w   sd_sky                  /* a special stage's sky: the swirl's next piece (sonic_sd.c) */
        beq.b   1f
        jsr     sd_step
1:
        move.w  0xA15120,d0             /* get COMM0 */
        beq.b   main_loop
        cmp.w   0xA15120,d0             /* the same twice - not a torn read */
        bne.b   main_loop
        andi.l  #0xFFFF,d0
        move.l  d0,-(sp)
        jsr     sd_cmd                  /* sonic_sd.c: answers and clears COMM0 */
        addq.l  #4,sp
        bra.b   main_loop

| ---- the vertical blank: the planes' record, the pad, the clock
vblank_int:
        movem.l d0-d2/a0-a1,-(sp)
        tst.w   SGB_FLAG
        beq.b   vbl_dry
        bsr.w   sgb_water               /* the water line first (the normal colours back) */
        bsr.w   sgb_vblank
        bra.b   vbl_pads
vbl_dry:
        clr.w   SGB_HON
        clr.w   SGB_WON
        clr.w   SGB_WLINE
vbl_pads:
        lea     0xA10003,a0
        bsr.w   get_pad
        move.w  d2,sd_pad
        addq.l  #1,sd_ticks
        btst    #0,0xA15101             /* only once the 32X is on (ADEN bit) */
        beq.b   1f
        tst.w   SGB_FLAG                /* COMM6 answers the plane records then */
        bne.b   1f
        move.w  sd_ticks+2,0xA15126     /* the 68000's heartbeat (as the disc game's listener) */
1:
        movem.l (sp)+,d0-d2/a0-a1
        rte

| get current pad value (Chilly Willy)
| entry: a0 = pad control port
| exit:  d2 = pad value (0 0 0 1 M X Y Z S A C B R L D U) or (0 0 0 0 0 0 0 0 S A C B R L D U)
get_pad:
        bsr.b   get_input       /* - 0 s a 0 0 d u - 1 c b r l d u */
        move.w  d0,d1
        andi.w  #0x0C00,d0
        bne.b   no_pad
        bsr.b   get_input       /* - 0 s a 0 0 d u - 1 c b r l d u */
        bsr.b   get_input       /* - 0 s a 0 0 0 0 - 1 c b m x y z */
        move.w  d0,d2
        bsr.b   get_input       /* - 0 s a 1 1 1 1 - 1 c b r l d u */
        andi.w  #0x0F00,d0      /* 0 0 0 0 1 1 1 1 0 0 0 0 0 0 0 0 */
        cmpi.w  #0x0F00,d0
        beq.b   common          /* six button pad */
        move.w  #0x010F,d2      /* three button pad */
common:
        lsl.b   #4,d2           /* - 0 s a 0 0 0 0 m x y z 0 0 0 0 */
        lsl.w   #4,d2           /* 0 0 0 0 m x y z 0 0 0 0 0 0 0 0 */
        andi.w  #0x303F,d1      /* 0 0 s a 0 0 0 0 0 0 c b r l d u */
        move.b  d1,d2           /* 0 0 0 0 m x y z 0 0 c b r l d u */
        lsr.w   #6,d1           /* 0 0 0 0 0 0 0 0 s a 0 0 0 0 0 0 */
        or.w    d1,d2           /* 0 0 0 0 m x y z s a c b r l d u */
        eori.w  #0x1FFF,d2      /* 0 0 0 1 M X Y Z S A C B R L D U */
        rts
no_pad:
        move.w  #0xF000,d2
        rts
get_input:
        move.b  #0x00,(a0)
        nop
        nop
        move.b  (a0),d0
        move.b  #0x40,(a0)
        lsl.w   #8,d0
        move.b  (a0),d0
        rts

| ---- void md_init_hw(void): the listener's VDP set-up - text mode, font, colours (cd32x/kobo/hw_md.s md_init_hw)
        .global md_init_hw
md_init_hw:
        movem.l d2-d7/a2-a5,-(sp)
        move.w  sr,-(sp)
        move.w  #0x2700,sr

| init joyports
        lea     0xA10000,a5
        move.b  #0x40,0x09(a5)
        move.b  #0x40,0x0B(a5)
        move.b  #0x40,0x03(a5)
        move.b  #0x40,0x05(a5)

        lea     0xC00000,a3
        lea     0xC00004,a4

| wait on VDP DMA
        move.w  #0x8114,(a4)
0:
        move.w  (a4),d0
        btst    #1,d0
        bne.b   0b

        moveq   #0,d0
        move.w  #0x8000,d5
        move.w  #0x0100,d7

| Set VDP registers
        lea     InitVDPRegs,a5
        moveq   #18,d1
1:
        move.b  (a5)+,d5
        move.w  d5,(a4)
        add.w   d7,d5
        dbra    d1,1b

| clear VRAM
        move.w  #0x8F02,(a4)
        move.l  #0x40000000,(a4)
        move.w  #0x7FFF,d1
2:
        move.w  d0,(a3)
        dbra    d1,2b

| Clear CRAM
        lea     InitVDPRAM,a5
        move.l  (a5)+,(a4)
        move.l  (a5)+,(a4)
        moveq   #31,d3
3:
        move.l  d0,(a3)
        dbra    d3,3b

| Clear VSRAM
        move.l  (a5)+,(a4)
        moveq   #19,d4
4:
        move.l  d0,(a3)
        dbra    d4,4b

| halt Z80 and init FM chip
        move.w  #0x100,0xA11100
        move.w  #0x100,0xA11200

| reset YM2612
        lea     FMReset,a5
        lea     0xA00000,a0
        move.w  #0x4000,d1
        moveq   #26,d2
5:
        move.b  (a5)+,d1
        move.b  (a5)+,0(a0,d1.w)
        nop
        nop
        dbra    d2,5b

        moveq   #0x30,d0
        moveq   #0x5F,d2
6:
        move.b  d0,0x4000(a0)
        nop
        nop
        move.b  #0xFF,0x4001(a0)
        nop
        nop
        move.b  d0,0x4002(a0)
        nop
        nop
        move.b  #0xFF,0x4003(a0)
        nop
        nop
        addq.b  #1,d0
        dbra    d2,6b

| reset PSG
        lea     PSGReset,a5
        lea     0xC00000,a0
        move.b  (a5)+,0x0011(a0)
        move.b  (a5)+,0x0011(a0)
        move.b  (a5)+,0x0011(a0)
        move.b  (a5),0x0011(a0)

| load font tile data
        move.w  #0x8F02,(a4)
        move.l  #0x40000000,(a4)
        lea     font_data,a0
        move.w  #0x6B*8-1,d2
7:
        move.l  (a0)+,d0
        andi.l  #0x11111111,d0
        move.l  d0,(a3)
        dbra    d2,7b

| set default palette: white text (line 0), green (line 1), red (line 2)
        move.l  #0xC0000000,(a4)
        move.l  #0x00000CCC,(a3)
        move.l  #0xC0200000,(a4)
        move.l  #0x000000A0,(a3)
        move.l  #0xC0400000,(a4)
        move.l  #0x0000000A,(a3)

        move.w  #0x8174,(a4)
        move.w  (sp)+,sr
        movem.l (sp)+,d2-d7/a2-a5
        rts

InitVDPRegs:
        .byte   0x04, 0x14, 0x30, 0x2C, 0x07, 0x54, 0x00, 0x00
        .byte   0x00, 0x00, 0x00, 0x00, 0x81, 0x2B, 0x00, 0x01
        .byte   0x01, 0x00, 0x00

        .align  2

InitVDPRAM:
        .word   0x8104, 0x8F01
        .word   0xC000, 0x0000
        .word   0x4000, 0x0010

FMReset:
        .byte   0,0x22, 1,0x00
        .byte   0,0x27, 1,0x00
        .byte   0,0x28, 1,0x00, 1,0x04, 1,0x01, 1,0x05, 1,0x02, 1,0x06
        .byte   0,0x2A, 1,0x80, 0,0x2B, 1,0x00
        .byte   0,0xB4, 1,0x00, 0,0xB5, 1,0x00, 0,0xB6, 1,0x00
        .byte   2,0xB4, 3,0x00, 2,0xB5, 3,0x00, 2,0xB6, 3,0x00

PSGReset:
        .byte   0x9f, 0xbf, 0xdf, 0xff

        .align  4

        .include "font.s"

        .align  4

| ---- void md_clear_planes(void): both name tables empty (hw_md.s clear_b, clear_a)
        .global md_clear_planes
md_clear_planes:
        moveq   #0,d0
        lea     0xC00000,a0
        move.w  #0x8F02,4(a0)
        move.l  #0x60000003,4(a0)
        move.w  #64*32-1,d1
1:
        move.w  d0,(a0)
        dbra    d1,1b
        move.l  #0x40000003,4(a0)
        move.w  #64*32-1,d1
2:
        move.w  d0,(a0)
        dbra    d1,2b
        rts

| ---- void md_copy_vram(int vram, const void *src, int words) (hw_md.s copy_vram; words up to 65536)
        .global md_copy_vram
md_copy_vram:
        lea     0xC00000,a1
        move.w  #0x8F02,4(a1)
        move.l  4(sp),d1
        lsl.l   #2,d1
        lsr.w   #2,d1
        swap    d1
        ori.l   #0x40000000,d1
        move.l  d1,4(a1)
        movea.l 8(sp),a0
        move.l  12(sp),d0
        subq.w  #1,d0
0:
        move.w  (a0)+,(a1)
        dbra    d0,0b
        rts

| ---- void md_set_palette(const void *src, int first, int count) (hw_md.s set_palette)
        .global md_set_palette
md_set_palette:
        movea.l 4(sp),a0
        move.l  8(sp),d0
        move.l  12(sp),d1
        add.w   d0,d0
        swap    d0
        ori.l   #0xC0000000,d0
        subq.w  #1,d1
        lea     0xC00000,a1
        move.w  #0x8F02,4(a1)
        move.l  d0,4(a1)
0:
        move.w  (a0)+,(a1)
        dbra    d1,0b
        rts

| ---- void md_put_str(const char *str, int color, int x, int y) (hw_md.s put_str)
        .global md_put_str
md_put_str:
        movea.l 4(sp),a0
        move.l  8(sp),d0
        lea     0xC00000,a1
        move.w  #0x8F02,4(a1)
        move.l  16(sp),d1
        lsl.l   #6,d1
        or.l    12(sp),d1
        add.w   d1,d1
        swap    d1
        ori.l   #0x40000003,d1
        move.l  d1,4(a1)
1:
        move.b  (a0)+,d0
        subi.b  #0x20,d0
        move.w  d0,(a1)
        tst.b   (a0)
        bne.b   1b
        rts

| ---- the Genesis planes: cd32x/kobo/hw_md.s sgb_poll ... sgb_runs (Makefile)
        .set    SDFX_SKY_PEND,1         /* R13: hw_md.s sgb_vblank - the swirl's colours wait for its picture */
        .include "sgb_gen.inc"

        .align  4
        .global sd_pad
sd_pad:
        dc.w    0xF000
        .global sd_exc
sd_exc:
        dc.w    0xFFFF
        .global sd_ticks
sd_ticks:
        dc.l    0

        .align  4
