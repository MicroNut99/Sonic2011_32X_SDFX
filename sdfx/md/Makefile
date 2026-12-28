# Sonic2011_32X_SDFX - the 68000's program of the cartridge: crt0.s (Chilly Willy's start-up, the VDP set-up, the Genesis
# planes' routines taken from cd32x/kobo/hw_md.s) + sonic_sd.c (the SH2's commands answered from the SD card).
# sonic_sd.c's code and constants go into .data, so crt0.s copies them to work RAM: with RV = 1 nothing may run from the
# cart.  No C library, no libgcc call (tools/sdfx_lint.py checks the result).
ROOTDIR ?= /opt/toolchains/sega
PREFIX   = $(ROOTDIR)/m68k-elf/bin/m68k-elf-
CC       = $(PREFIX)gcc
AS       = $(PREFIX)as
OBJC     = $(PREFIX)objcopy
KOBO     = ../../cd32x/kobo
B        = build
CCFLAGS  = -m68000 -Wall -O1 -c -fomit-frame-pointer -ffreestanding -fno-builtin -fno-jump-tables -fno-tree-loop-distribute-patterns
ASFLAGS  = -m68000 --register-prefix-optional -I$(B) -I$(KOBO)
LINKFLAGS = -T $(ROOTDIR)/ldscripts/mars-md.ld -Wl,-Map=$(B)/output.map -Wl,--build-id=none -nostdlib -nostartfiles

all: $(B)/m68k.bin

$(B):
	mkdir -p $(B)

# the Genesis planes' code and equates: one source, the disc game's listener
$(B)/sgb_gen.inc: $(KOBO)/hw_md.s | $(B)
	awk '/^sgb_poll:/{on=1} /^md_init_end:/{on=0} on' $< > $@
	@grep -q '^sgb_runs:' $@ && grep -q '^hint_int:' $@ && grep -q '^sgb_vblank:' $@ && grep -q '^sgb_water:' $@ || { echo "*** sgb_gen.inc: a routine is missing"; exit 1; }
	@! grep -n '0xA12' $@ || { echo "*** sgb_gen.inc: a Sega CD register"; exit 1; }
$(B)/sgb_equ.inc: $(KOBO)/hw_md.s | $(B)
	grep -E '^[[:space:]]+\.equ[[:space:]]+SGB_' $< > $@

$(B)/crt0.o: crt0.s $(B)/sgb_gen.inc $(B)/sgb_equ.inc $(KOBO)/font.s
	$(AS) $(ASFLAGS) $< -o $@
$(B)/sonic_sd.o: sonic_sd.c | $(B)
	$(CC) $(CCFLAGS) $< -o $@
$(B)/sonic_sd_ram.o: $(B)/sonic_sd.o
	$(OBJC) --rename-section .text=.data --rename-section .rodata=.data --rename-section .rodata.str1.1=.data \
	        --rename-section .data.sonicsd=.data $< $@

$(B)/m68k.elf: $(B)/crt0.o $(B)/sonic_sd_ram.o
	$(CC) $(LINKFLAGS) $^ -o $@
	@! $(PREFIX)nm $@ | grep -q ' U ' || { $(PREFIX)nm $@ | grep ' U '; echo "*** undefined symbols"; exit 1; }
$(B)/m68k.bin: $(B)/m68k.elf
	$(OBJC) -O binary $< $@

clean:
	rm -rf $(B)
.PHONY: all clean
