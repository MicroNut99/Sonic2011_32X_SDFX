# make: the Verilator check of the engine through the console's pins (map_scdss.sv + krikzz's map_ssf.sv) against
# the model (../ssx.c). KRIKZZ = krikzz/mega-ed-pub's fpga/mapper (MIT; not in this repository: git clone it).
KRIKZZ ?= ../../../../krikzz_med/fpga/mapper
SV = sim_structs.sv $(KRIKZZ)/lib_base/var.sv $(KRIKZZ)/map_ssf/map_ssf.sv \
     ../mapper/map_scdss.sv ../rtl/ssx_core.sv tb_top.sv
all: obj_dir/Vtb_top
sim_structs.sv: order_structs.py
	python3 order_structs.py $(KRIKZZ)/lib_base sim_structs.sv
obj_dir/Vtb_top: tb.cpp ../ssx.c ../ssx.h $(SV)
	verilator --cc --exe --build -O3 -Wno-fatal -Wno-WIDTHEXPAND -Wno-WIDTHTRUNC -Wno-MULTIDRIVEN -Wno-UNOPTFLAT \
		--top-module tb_top -I$(KRIKZZ)/lib_base $(SV) tb.cpp ../ssx.c -CFLAGS "-O2 -I$(CURDIR)/.." -o Vtb_top
clean:
	rm -rf obj_dir
