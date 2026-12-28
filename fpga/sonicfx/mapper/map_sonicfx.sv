// map_sonicfx.sv - Sonic2011_32X_SDFX's core: krikzz's SSF mapper (map_ssf.sv, unchanged), the sound core
// (rtl/sonicfx_snd.sv: SDCard-DeepStorage's doomsfx kit 7 without its reverb line) and the special stages' floor
// engine (rtl/sfloor_core.sv) beside it.
//
// map_ssf runs as always (the .bat copies krikzz's own file in).  This module takes over only:
//   - the console's reads of cart 0x3F0000-0x3FFBFF (the floor engine: its picture, its command port, its status)
//     and of 0x3FFE00-0x3FFFFF (the sound core's status words); reads of 0x3FFC00-0x3FFDFF are the sound core's
//     commands and still answered by map_ssf (the game has nothing there);
//   - the second PSRAM's pins (banks 16-31: the game's 4 MB never maps them): the sound core's bank (the MCU copied
//     it there from the SD card: SFXBANK.BIN, cart 0x800000) and the floor engine's tiles and map (cart 0xD00000,
//     0xD40000).  The two share the pins on this module's one clock - the sound core first:
//         sel   the pins are the sound core's: its OE, a clock later (a flip-flop)
//         snd   to the floor engine: the sound core has the pins or takes them at this clock (its OE, or sel) - an
//               access of the engine's that sees it is done again.  The engine's WE is off the pins the moment the
//               sound core's OE comes; the address follows a clock later (sel), so a write is never cut short with
//               its address already gone.
//     The sound core's read is its 7 clocks as before, the last 6 of them on the pins: 120 ns for a 70 ns part.
//     While the MCU copies into this chip (krikzz's mem_ctrl: the chip is the MCU's ahead of any mapper - the bank
//     at the game's start, the tiles at a special stage's) the engine waits too: `snd` also carries that, through two
//     flip-flops.  No decision here or in the engine is taken from a signal that is not a flip-flop of this clock.
//   - the SRAM chip's pins: the sound core's music ring, as in fpga/doomsfx;
//   - the mapper's sound (mout.dac): the sound core's, through krikzz's dac_controller at 44,100 Hz, as MD+'s.
// Nothing of the first PSRAM (the game's cart) is touched: the console's own cycles go through map_ssf as on
// krikzz's core, whatever the engines do.
//
// MIT licence (as krikzz's mega-ed-pub, beside which it sits). Sonic2011_32X_SDFX, 2026.

module map_sonicfx(

    input  MapIn mai,
    output MapOut mout
);

    wire clk = mai.clk;
    CpuBus cpu;
    assign cpu = mai.cpu;

    MapOut mout_ssf;
    map_ssf ssf_inst(mai, mout_ssf);

    DacBus dac;
    wire signed [15:0] snd_l, snd_r;
    dac_controller dac_inst(
        .clk(clk),
        .rst(mai.map_rst),
        .snd_on(1'b1),
        .rate(16'd44100),
        .snd_l(snd_l),
        .snd_r(snd_r),
        .dac(dac)
    );

    // ---- the sound core
    wire        fx_rd, fx_oe;
    wire [15:0] fx_q;
    wire [22:0] fx_addr;
    wire [17:0] fx_saddr;
    wire        fx_soe;
    wire        sram_mcu = (mai.pi.oe | mai.pi.we) & mai.pi.addr[24:23] == 2'd2 & mai.pi.addr[22:19] == 4'd0;
    sonicfx_snd fx(
        .clk(clk),
        .rst(mai.map_rst | mai.sys_rst),
        .tick(dac.next_sample),
        .addr(cpu.addr),
        .ce_lo_n(cpu.ce_lo),
        .oe_n(cpu.oe),
        .area_rd(fx_rd),
        .q(fx_q),
        .r_addr(fx_addr),
        .r_oe(fx_oe),
        .rom1_do(mai.rom1_do),
        .s_addr(fx_saddr),
        .s_oe(fx_soe),
        .sram_do(mai.sram_do),
        .s_busy(sram_mcu),
        .snd_l(snd_l),
        .snd_r(snd_r)
    );

    // ---- the floor engine
    reg         sel;
    reg  [1:0]  mcu1;
    always @(posedge clk) begin
        sel  <= fx_oe;
        mcu1 <= {mcu1[0], mai.pi.map.ce_rom1};
    end
    wire        fl_rd, fl_oe, fl_we;
    wire [15:0] fl_q, fl_di;
    wire [22:0] fl_addr;
    sfloor_core fl(
        .clk(clk),
        .rst(mai.map_rst | mai.sys_rst),
        .addr(cpu.addr),
        .ce_lo_n(cpu.ce_lo),
        .oe_n(cpu.oe),
        .area_rd(fl_rd),
        .q(fl_q),
        .snd(fx_oe | sel | mcu1[1]),
        .m_addr(fl_addr),
        .m_di(fl_di),
        .m_oe(fl_oe),
        .m_we(fl_we),
        .m_do(mai.rom1_do)
    );

    always_comb begin
        mout = mout_ssf;
        mout.dac = dac;
        mout.rom1.addr  = sel ? fx_addr : fl_addr;
        mout.rom1.dati  = fl_di;
        mout.rom1.oe    = sel ? 1'b1 : fl_oe;
        mout.rom1.we_lo = fl_we & !sel & !fx_oe;
        mout.rom1.we_hi = fl_we & !sel & !fx_oe;
        mout.sram.addr  = {4'd0, fx_saddr, 1'b0};
        mout.sram.dati  = 16'h0000;
        mout.sram.oe    = fx_soe;
        mout.sram.we_lo = 1'b0;
        mout.sram.we_hi = 1'b0;
        if (fx_rd) begin
            mout.map_oe = 1'b1;
            mout.map_do = fx_q;
        end
        if (fl_rd) begin
            mout.map_oe = 1'b1;
            mout.map_do = fl_q;
        end
    end

endmodule
