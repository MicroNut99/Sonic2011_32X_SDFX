# make: the Verilator checks of Sonic2011_32X_SDFX's core.
#   obj_snd/tb_snd   the sound core alone against its model (SDCard-DeepStorage's bench)
#   obj_dir/Vtb_top  the whole mapper through the console's pins: the floor engine against its model while the sound
#                    core plays (against its model), the console reads the cart and the MCU copies
# KRIKZZ = krikzz/mega-ed-pub's fpga/mapper (MIT; not in this repository: git clone https://github.com/krikzz/mega-ed-pub)
KRIKZZ ?= ../../../../mega-ed-pub/fpga/mapper
SV = sim_structs.sv sim_var.sv $(KRIKZZ)/map_ssf/map_ssf.sv \
     ../mapper/map_sonicfx.sv ../rtl/sonicfx_snd.sv ../rtl/sfloor_core.sv tb_top.sv
all: obj_dir/Vtb_top obj_snd/tb_snd
# (krikzz's var.sv as Verilator takes it: an output assigned in an always block declared reg.  Simulation only)
sim_var.sv: $(KRIKZZ)/lib_base/var.sv
	sed -e 's/output \[8:0\]phase/output reg [8:0]phase/' $< > $@
sim_structs.sv: order_structs.py
	python3 order_structs.py $(KRIKZZ)/lib_base sim_structs.sv
obj_dir/Vtb_top: tb.cpp ../model/sfloor.c ../model/sfloor.h ../model/doomsfx.c $(SV)
	verilator --cc --exe --build -O3 -Wno-fatal -Wno-WIDTH -Wno-lint -Wno-MULTIDRIVEN -Wno-UNOPTFLAT \
		--top-module tb_top -I$(KRIKZZ)/lib_base $(SV) tb.cpp ../model/sfloor.c ../model/doomsfx.c \
		-CFLAGS "-O2 -DSFX_NO_REVERB -I$(CURDIR)/../model" -o Vtb_top
obj_snd/tb_snd: tb_snd.cpp ../rtl/sonicfx_snd.sv ../model/doomsfx.c
	verilator --cc --exe --build -O3 -Wno-fatal -Wno-WIDTH -Wno-lint --Mdir obj_snd ../rtl/sonicfx_snd.sv tb_snd.cpp \
		../model/doomsfx.c -CFLAGS "-O2 -DSFX_NO_REVERB" -o tb_snd
clean:
	rm -rf obj_dir obj_snd sim_structs.sv sim_var.sv
