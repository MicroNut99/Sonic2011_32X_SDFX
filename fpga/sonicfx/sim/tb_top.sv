// tb_top.sv - the Verilator check's top: map_sonicfx (krikzz's map_ssf inside it, unchanged, the sound core and the
// floor engine) with its structs flattened into plain ports. The memories, the console and the MCU are the C++
// testbench's (tb.cpp).
// MIT licence; Sonic2011_32X_SDFX, 2026.

module tb_top(
    input         clk,
    input         rst,
    input  [23:0] cpu_addr,
    input  [15:0] cpu_data,
    input         cpu_ce_lo, cpu_oe, cpu_we_lo, cpu_we_hi, cpu_tim,
    input  [15:0] rom0_do, rom1_do, sram_do, bram_do,
    input         mcu_sram,                 // the MCU writes the SRAM chip (its copy of the stream's next piece)
    input         mcu_rom1,                 // the MCU copies into the second PSRAM
    output [22:0] rom0_addr, rom1_addr, sram_addr,
    output        rom0_oe, rom1_oe, sram_oe,
    output        rom0_we_lo, rom0_we_hi, rom1_we_lo, rom1_we_hi, sram_we_lo, sram_we_hi,
    output [15:0] rom0_dati, rom1_dati, sram_dati,
    output        map_oe,
    output [15:0] map_do,
    output        dac_next,
    output [15:0] snd_l, snd_r
);
    MapIn  mai;
    MapOut mout;
    always_comb begin
        mai = '{default: 0};
        mai.clk = clk;
        mai.map_rst = rst;
        mai.rom0_do = rom0_do;
        mai.rom1_do = rom1_do;
        mai.sram_do = sram_do;
        mai.bram_do = bram_do;
        mai.cpu.addr = cpu_addr;
        mai.cpu.data = cpu_data;
        mai.cpu.ce_lo = cpu_ce_lo;
        mai.cpu.ce_hi = 1;
        mai.cpu.oe = cpu_oe;
        mai.cpu.we_lo = cpu_we_lo;
        mai.cpu.we_hi = cpu_we_hi;
        mai.cpu.tim = cpu_tim;
        mai.cpu.as = cpu_ce_lo & cpu_tim;
        mai.pi.we = mcu_sram;
        mai.pi.addr = mcu_sram ? 32'h01000000 : 32'h00000000;
        mai.pi.map.ce_sram = mcu_sram;
        mai.pi.map.ce_rom1 = mcu_rom1;
    end

    map_sonicfx dut(mai, mout);

    assign rom0_addr = mout.rom0.addr;  assign rom0_oe = mout.rom0.oe;  assign rom0_dati = mout.rom0.dati;
    assign rom0_we_lo = mout.rom0.we_lo; assign rom0_we_hi = mout.rom0.we_hi;
    assign rom1_addr = mout.rom1.addr;  assign rom1_oe = mout.rom1.oe;  assign rom1_dati = mout.rom1.dati;
    assign rom1_we_lo = mout.rom1.we_lo; assign rom1_we_hi = mout.rom1.we_hi;
    assign sram_addr = mout.sram.addr;  assign sram_oe = mout.sram.oe;  assign sram_dati = mout.sram.dati;
    assign sram_we_lo = mout.sram.we_lo; assign sram_we_hi = mout.sram.we_hi;
    assign map_oe = mout.map_oe;
    assign map_do = mout.map_do;
    assign dac_next = mout.dac.next_sample;
    assign snd_l = mout.dac.snd_l;
    assign snd_r = mout.dac.snd_r;
endmodule
