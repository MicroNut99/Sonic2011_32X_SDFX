# Sonic2011_32X_SDFX - the cartridge's head: headers + the 68000's program (../md) + the SH2s' resident loader.
#   make SDFX_ENGINE=0x8000   -> build/boot.bin (the cart from 0 up to the engine's place)
ROOTDIR ?= /opt/toolchains/sega
SH       = $(ROOTDIR)/sh-elf/bin/sh-elf-
KOBO     = ../../cd32x/kobo/sh2
B        = build
SDFX_ENGINE ?= 0x8000
SH2FLAGS = -c -std=c11 -m2 -mb -O2 -Wall -ffunction-sections -fdata-sections -D__32X__ -DMARS -I$(KOBO) -DSDFX_ENGINE=$(SDFX_ENGINE)

all: $(B)/boot.bin

$(B):
	mkdir -p $(B)
../md/build/m68k.bin: FORCE
	$(MAKE) -C ../md ROOTDIR=$(ROOTDIR)
$(B)/crt0.o: crt0.s ../md/build/m68k.bin | $(B)
	$(SH)gcc $(SH2FLAGS) -Wa,-I../md/build $< -o $@
$(B)/sdboot.o: sdboot.c Makefile | $(B)
	$(SH)gcc $(SH2FLAGS) $< -o $@
$(B)/boot.elf: $(B)/crt0.o $(B)/sdboot.o boot.ld
	$(SH)gcc -m2 -mb -nostdlib -T boot.ld -Wl,-Map=$(B)/boot.map $(B)/crt0.o $(B)/sdboot.o -lgcc -o $@
$(B)/boot.bin: $(B)/boot.elf
	$(SH)objcopy -O binary $< $@
	@n=$$(stat -c %s $@); lim=$$(( $(SDFX_ENGINE) - 32 )); [ $$n -le $$lim ] || { echo "*** the cart's head is $$n bytes: over $$lim (SDFX_ENGINE)"; exit 1; }; echo "boot.bin: $$n bytes (the engine at $(SDFX_ENGINE))"

clean:
	rm -rf $(B)
	$(MAKE) -C ../md clean
FORCE:
.PHONY: all clean FORCE
