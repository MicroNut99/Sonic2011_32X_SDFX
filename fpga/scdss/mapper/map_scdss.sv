// map_scdss.sv - Sonic CD 2011 CD32X: krikzz's SSF mapper (map_ssf.sv, unchanged) with the special stages' floor
// engine beside it (ssx_core.sv). Built as the owner's cores that work on the console are built (ares_android
// README-FPGA-FINDINGS.md section 2).
//
// map_ssf runs as always; this module only takes over:
//  - the PSRAMs, while the console is not using them (the engine reads the floor's tiles there: TILE);
//  - the SRAM (map_ssf never uses it): the engine's map, tiles and pictures; the console reads it in window 7;
//  - the console's reads of cart window 7 (0x380000-0x3FFFFF), once the engine is on (the key: ssx.h).
// Off (power-on, reset, until the key), every output is map_ssf's.
//
// The SSF banks are shadowed here from the same register writes map_ssf takes (the same logic), so map_ssf.sv
// stays krikzz's byte for byte.
//
// MIT licence (as krikzz's mega-ed-pub, which this sits beside); Sonic CD 2011 CD32X, 2026. See fpga/scdss/README.md.

module map_scdss(

    input  MapIn mai,
    output MapOut mout
);

    wire clk = mai.clk;
    CpuBus cpu;
    assign cpu = mai.cpu;
    SSTBus sst;
    assign sst = mai.sst;

    MapOut mout_ssf;
    map_ssf ssf_inst(mai, mout_ssf);

//************************************************************************************* the banks, as map_ssf has them
    reg [4:0] bank[8];
    wire ssf_regs_ce = !cpu.tim & {cpu.addr[7:4], 4'd0} == 8'hF0;
    wire ssf_regs_we;
    sync_edge sync_inst(.clk(clk), .ce(ssf_regs_ce & !cpu.we_lo), .sync(ssf_regs_we));

    always @(posedge clk)
    if (mai.map_rst) begin
        bank[0] <= 0; bank[1] <= 1; bank[2] <= 2; bank[3] <= 3;
        bank[4] <= 4; bank[5] <= 5; bank[6] <= 6; bank[7] <= 7;
    end else if (sst.act) begin
        if (sst.we_map & sst.addr < 8) bank[sst.addr[2:0]] <= sst.dato;
    end else if (ssf_regs_we) begin
        if (cpu.addr[3:0] == 0 & cpu.data[15]) bank[0][4:0] <= cpu.data[4:0];
        if (cpu.addr[3:0] != 0) bank[cpu.addr[3:1]][4:0] <= cpu.data[4:0];
    end

//************************************************************************************* the engine
    wire        x_on, x_win_rd, x_cmd_win, con_psram, con_sram;
    wire [15:0] x_status;
    wire        e_rom1, e_rom_oe, e_sram_oe, e_sram_we;
    wire [22:0] e_rom_addr, e_sram_addr;
    wire [15:0] e_sram_di;

    ssx_core ssx_inst(
        .clk(clk),
        .rst(mai.map_rst),
        .a(cpu.addr[21:1]),
        .ce_lo_n(cpu.ce_lo),
        .oe_n(cpu.oe),
        .we_lo_n(cpu.we_lo),
        .we_hi_n(cpu.we_hi),
        .banks({bank[7], bank[6], bank[5], bank[4], bank[3], bank[2], bank[1], bank[0]}),
        .on(x_on),
        .win_rd(x_win_rd),
        .cmd_win(x_cmd_win),
        .status(x_status),
        .con_psram(con_psram),
        .con_sram(con_sram),
        .e_rom1(e_rom1),
        .e_rom_addr(e_rom_addr),
        .e_rom_oe(e_rom_oe),
        .rom0_do(mai.rom0_do),
        .rom1_do(mai.rom1_do),
        .e_sram_addr(e_sram_addr),
        .e_sram_di(e_sram_di),
        .e_sram_oe(e_sram_oe),
        .e_sram_we(e_sram_we),
        .sram_do(mai.sram_do)
    );

//************************************************************************************* the outputs
    always_comb begin
        mout = mout_ssf;
        if (x_on) begin
            if (!con_psram) begin                               // the PSRAMs: the engine's while the console is off them
                mout.rom0.addr  = e_rom_addr;
                mout.rom0.dati  = 16'h0000;
                mout.rom0.oe    = e_rom_oe & !e_rom1;
                mout.rom0.we_lo = 0;
                mout.rom0.we_hi = 0;
                mout.rom1.addr  = e_rom_addr;
                mout.rom1.dati  = 16'h0000;
                mout.rom1.oe    = e_rom_oe & e_rom1;
                mout.rom1.we_lo = 0;
                mout.rom1.we_hi = 0;
            end
            if (con_sram) begin                                 // the console reads the SRAM: straight from its pins
                mout.sram.addr  = {4'd0, cpu.addr[18:1], 1'b0};
                mout.sram.dati  = 16'h0000;
                mout.sram.oe    = 1;
                mout.sram.we_lo = 0;
                mout.sram.we_hi = 0;
            end else begin                                      // the engine's
                mout.sram.addr  = e_sram_addr;
                mout.sram.dati  = e_sram_di;
                mout.sram.oe    = e_sram_oe;
                mout.sram.we_lo = e_sram_we;
                mout.sram.we_hi = e_sram_we;
            end
            if (x_win_rd) begin                                 // window 7: the status, or the SRAM
                mout.map_oe = 1;
                mout.map_do = x_cmd_win ? x_status : mai.sram_do;
            end
        end
    end

endmodule
