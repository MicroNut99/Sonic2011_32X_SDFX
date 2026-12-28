/* Sonic2011_32X_SDFX - the cartridge's head and the SH2s' resident loader.
   .romhdr: the cart from 0 - headers, the 68000's program (crt0.s).
   .text/.data: SDRAM 0x06000000 (the 32X's boot ROM copies them there: the 32X header's source, destination, size) -
   the vector tables, the interrupt handlers and sdboot.c.  Under 0x06001F00: the boot record is there, the second
   SH2's mailbox at 0x06001F40, and the engine's own data starts at 0x06002000 (cd32x/engine/engine_sdfx.ld).
   The engine is not linked here: its image follows in the cart at SDFX_ENGINE (tools/sdfx_rom.py). */
OUTPUT_ARCH(sh)
ENTRY(_main)
MEMORY {
    rom   (rx) : ORIGIN = 0x02000000, LENGTH = 0x00008000
    sdram (wx) : ORIGIN = 0x06000000, LENGTH = 0x00001F00
}
SECTIONS {
    .romhdr 0x02000000 : AT ( 0x00000000 ) {
        KEEP(*(.romhdr))
        . = ALIGN(16);
        __rom_end = .;
    } > rom
    .text 0x06000000 : AT ( __rom_end - 0x02000000 ) {
        __text_start = .;
        *(.text)
        *(.text.*)
        *(.rodata)
        *(.rodata.*)
        . = ALIGN(4);
        __text_end = .;
    } > sdram
    .data : AT ( __rom_end - 0x02000000 + SIZEOF(.text) ) {
        __data_start = .;
        *(.data)
        *(.data.*)
        *(.sdata)
        *(.sdata.*)
        . = ALIGN(4);
        __data_end = .;
    } > sdram
    __code_size = SIZEOF(.text) + SIZEOF(.data);
    __image_end = __rom_end - 0x02000000 + __code_size;
    .bss (NOLOAD) : {
        __bss_start = .;
        *(.bss)
        *(.bss.*)
        *(.sbss)
        *(.sbss.*)
        *(COMMON)
        . = ALIGN(4);
        __bss_end = .;
    } > sdram
    _bss_end = __bss_end;
    ASSERT(__bss_end <= 0x06001F00, "the resident loader reaches the boot record (0x06001F00)")
    /DISCARD/ : { *(.eh_frame .eh_frame_hdr .comment .note*) }
}
