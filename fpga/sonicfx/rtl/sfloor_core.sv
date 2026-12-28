// sfloor_core.sv - Sonic2011_32X_SDFX: the special stages' floor on the Mega EverDrive PRO's FPGA: the engine
//
// What it does, to the bit: model/sfloor.h (the reference model, sfloor.c, is what this is checked against: sim/).
// This file: how.  It is Sonic CD 2011 CD32X's 'scdss' engine (R7FP: ssx_core.sv) with other memories - that one
// shared the console's own chips and decided "again or done" from the console's raw strobes, which is how a core
// comes to wait for ever (SDCard-DeepStorage medpro/README.md section 4; the owner's console, 14 Nov 2026: the special
// stage stopped).  This one has NO memory in common with the console:
//  - the tiles and the map are in the cart's second PSRAM (banks 16-31), which the console never maps in this game.
//    The sound core (sonicfx_snd.sv) reads the same chip and comes first: `snd` is up while the chip's pins are, or
//    are about to be, its own (map_sonicfx.sv) - an engine access `snd` came into is done again.  `snd` is a
//    flip-flop of this clock: nothing is decided from an asynchronous signal.
//  - the picture is block RAM: written here, read by the console through its address pins (a registered read: the
//    word is there two clocks after the address, and the console's read lasts hundreds of nanoseconds).
//  - commands are reads: a read's address bits A1-A13 in the command port are a 13-bit word, taken on the third clock
//    of the read as the sound core takes its bytes (console-proven: SDCard-DeepStorage fpga/doomsfx); a 1024-word
//    queue; a command never lost while the queue has room (FULL in the status).
//
// The clock is the EverDrive's 50 MHz (20 ns).  PSRAM reads: address and OE 7 clocks, the data taken at the 7th
// (as the sound core's), handed over two clocks later; writes: address and data a clock, WE 3 clocks, three clocks off.
//
// MIT licence (as krikzz's mega-ed-pub, which this sits beside); Sonic2011_32X_SDFX, 2026.

module sfloor_core(
    input             clk,
    input             rst,              // map_rst | sys_rst

    // the cart bus (the pins)
    input      [23:0] addr,
    input             ce_lo_n,
    input             oe_n,
    output            area_rd,          // the console reads the engine's part of the cart: answer with q
    output     [15:0] q,

    // the second PSRAM (byte address in the chip; cart 0x800000 = 0)
    input             snd,              // the sound core has the chip (or takes it at this clock)
    output reg [22:0] m_addr,
    output reg [15:0] m_di,
    output reg        m_oe,
    output reg        m_we,
    input      [15:0] m_do
);

//***************************************************************************************** the bus
    wire in_area = !ce_lo_n & addr[21:16] == 6'h3F & addr[15:10] != 6'h3F;   // 0x3F0000-0x3FFBFF
    wire in_pic  = !addr[15];                                    // 0x3F0000-0x3F7FFF
    wire in_cmd  = addr[15:14] == 2'b10;                         // 0x3F8000-0x3FBFFF
    assign area_rd = in_area & !oe_n;

    // the picture (block RAM): the console's read port from its address pins
    wire [15:0] pic_q;
    reg         pic_hi;
    reg  [13:0] pic_wa;
    reg  [15:0] pic_wd;
    reg         pic_we;
    sfl_ram #(16, 14) pic_inst(.clk(clk), .we(pic_we), .wa(pic_wa), .wd(pic_wd), .ra(addr[14:1]), .q(pic_q));
    always @(posedge clk) pic_hi <= addr[14:1] >= 14'd16000;
    reg  [15:0] status_r;
    wire [15:0] status;
    always @(posedge clk) status_r <= status;
    assign q = in_pic ? (pic_hi ? 16'h0000 : pic_q) : status_r;

//***************************************************************************************** the command port
    reg  [3:0] cst;
    wire       cmd_ev = cst[2:0] == 3'b011;
    always @(posedge clk) cst <= {cst[2:0], area_rd & in_cmd};
    wire [12:0] cmd_a = addr[13:1];

    reg [12:0] cq [0:1023];                                     // the queue
    reg [10:0] q_wr, q_rd;
    wire [10:0] q_n   = q_wr - q_rd;
    wire        q_full = q_n >= 11'd768;
    reg         exec;                                           // a command (or its words) being worked on
    wire        mem_quiet;
    reg  [3:0] ping;
    reg        toggle;
    assign status = {8'hC6, ping, toggle, 1'b0, q_full, (q_n != 0) | exec | !mem_quiet};

    always @(posedge clk) begin
        if (rst) q_wr <= 0;
        else if (cmd_ev && q_n != 11'd1024) begin
            cq[q_wr[9:0]] <= cmd_a;
            q_wr <= q_wr + 1'd1;
        end
    end
    reg [12:0] q_out;                                           // (loaded by the commands' state machine: S_IDLE)

//***************************************************************************************** the remap table (block RAM)
    // Each entry: the physical tile (bits 0-9) and, from IDENT / REMAP, that tile's 4 x 4-pixel blocks that have a pixel
    // (bits 10-25, sfloor.h Sfl's rmask): a sample in an empty block is 0 with no memory read.
    wire [25:0] rmp_q;
    reg   [9:0] rmp_wa;
    reg  [25:0] rmp_wd;
    wire  [9:0] rmp_ra;                                         // (the pixel loop's: the entry it has now)
    reg         rmp_we;
    sfl_ram #(26, 10) rmp_inst(.clk(clk), .we(rmp_we), .wa(rmp_wa), .wd(rmp_wd), .ra(rmp_ra), .q(rmp_q));
    // each physical tile's blocks with a pixel (sfloor.h Sfl's tmask: TMASK works them out; all set after a reset)
    wire [15:0] tm_q;
    reg   [9:0] tm_wa;
    reg  [15:0] tm_wd;
    wire  [9:0] tm_ra;
    reg         tm_we;
    sfl_ram #(16, 10) tm_inst(.clk(clk), .we(tm_we), .wa(tm_wa), .wd(tm_wd), .ra(tm_ra), .q(tm_q));

//***************************************************************************************** the PSRAM channel
    // sr_go (a clock): read chip word sr_a; sr_vld (a clock): sr_q is it.  wq_push: queue a write of wq_d to word wq_a.
    // One port: reads first, writes from a 16-entry queue.  `snd` seen at any clock of an access: the access again,
    // once `snd` is down.  (A write the sound core came into may have reached the chip or not: writing it again is
    // right either way - map_sonicfx.sv takes WE off a clock before the address leaves.)
    reg        sr_go, sr_vld, sr_pend;
    reg [21:0] sr_a, sr_pa;
    reg [15:0] sr_q;
    reg        wq_push;
    reg [21:0] wq_a;
    reg [15:0] wq_d;
    reg [37:0] wq [0:15];
    reg  [4:0] wq_wr, wq_rd;
    wire [4:0] wq_n    = wq_wr - wq_rd;
    wire       wq_full = wq_n >= 5'd14;
    wire       wq_empty = wq_n == 0;
    reg  [3:0] s_cnt;
    reg        s_busy, s_rd, s_wait;
    reg [15:0] s_q;
    always @(posedge clk) begin
        sr_vld <= 0;
        if (rst) begin
            wq_wr <= 0; wq_rd <= 0; s_busy <= 0; sr_pend <= 0; m_oe <= 0; m_we <= 0; s_wait <= 0;
        end else begin
            if (wq_push) begin wq[wq_wr[3:0]] <= {wq_a, wq_d}; wq_wr <= wq_wr + 1'd1; end
            if (sr_go & s_busy) begin sr_pend <= 1; sr_pa <= sr_a; end   // (asked while busy: when it is done)
            if (!s_busy) begin
                if (sr_go | sr_pend) begin                      // a read first
                    sr_pend <= 0;
                    s_busy <= 1; s_rd <= 1; s_cnt <= 0;
                    m_addr <= {sr_go ? sr_a : sr_pa, 1'b0};
                    m_oe <= !snd; m_we <= 0; s_wait <= snd;
                end else if (!wq_empty) begin                   // address and data a clock before WE
                    s_busy <= 1; s_rd <= 0; s_cnt <= 0;
                    m_addr <= {wq[wq_rd[3:0]][37:16], 1'b0}; m_di <= wq[wq_rd[3:0]][15:0];
                    m_oe <= 0; m_we <= 0; s_wait <= snd;
                    wq_rd <= wq_rd + 1'd1;
                end
            end else if (s_wait) begin                          // the sound core has the chip: from the start after it
                m_oe <= 0; m_we <= 0; s_cnt <= 0;
                if (!snd) begin s_wait <= 0; m_oe <= s_rd; end
            end else if (snd) begin                             // it came in: again
                m_oe <= 0; m_we <= 0; s_wait <= 1;
            end else begin
                s_cnt <= s_cnt + 1'd1;
                // (done two clocks after the data is taken / WE is off: `snd` carries the MCU's use of the chip two
                // flip-flops late - an access it came into in those clocks is done again as well)
                if (s_rd) begin
                    if (s_cnt == 6) begin s_q <= m_do; m_oe <= 0; end
                    if (s_cnt == 8) begin sr_q <= s_q; sr_vld <= 1; s_busy <= 0; end
                end else begin
                    m_we <= s_cnt <= 2;                         // (WE clocks 1-3)
                    if (s_cnt == 6) s_busy <= 0;
                end
            end
        end
    end
    assign mem_quiet = wq_empty & !wq_push & !s_busy & !sr_pend & !sr_go;

//***************************************************************************************** the row unit
    // For output row rk it works out both sample rows (h 0: i = 8 + FRAME's arg + 2 rk, h 1: i + 1): q = Y / (i << 8); xb = q * -cos
    // >> 9; yb = sin * q >> 9; x0 = X + (3 sin q >> 2) - 320 xb; y0 = Z + (3 cos q >> 2) - 320 yb (all 32-bit,
    // wrapping, >> arithmetic). One 32-step divider and one 17-step multiplier, a row ahead of the pixels.
    reg  [31:0] fX, fZ, fY;                                     // the FRAME's values
    reg  [15:0] fS, fC;
    reg   [7:0] fA;                                             // FRAME's arg: the first sample row above 8
    wire  [8:0] u_i0 = 9'd8 + {1'b0, fA} + {1'b0, ru_row, 1'b0}; // (462 at most)
    reg         ru_go, ru_rdy;                                  // start row ru_row / its values are ready
    reg   [6:0] ru_row;
    reg  [31:0] ru_x0 [0:1], ru_y0 [0:1], ru_dx [0:1], ru_dy [0:1];
    reg   [3:0] u_st;
    reg         u_h;
    reg  [31:0] u_n, u_qt;                                      // the divider: dividend (|Y|), quotient
    reg  [17:0] u_r;                                            // remainder
    reg  [16:0] u_d;                                            // divisor (i << 8)
    reg   [5:0] u_i;
    reg  [31:0] u_q, u_qs, u_acc;                               // q; q shifted; the multiplier's sum
    reg  [16:0] u_m;                                            // |the factor|
    reg         u_neg;
    reg   [1:0] u_k;                                            // which product
    reg  [31:0] u_p0, u_p1, u_p2, u_p3;
    reg  [31:0] u_xb, u_yb, u_aa, u_bb;
    wire [17:0] s18 = {{2{fS[15]}}, fS}, c18 = {{2{fC[15]}}, fC};
    wire [17:0] u_v = u_k == 0 ? 18'd0 - c18 : u_k == 1 ? s18 : u_k == 2 ? (s18 << 1) + s18 : (c18 << 1) + c18;
    wire [17:0] r_sh = {u_r[16:0], u_n[31]};                    // (the next step's remainder before the subtraction)
    wire [31:0] u_pk = u_neg ? 32'd0 - u_acc : u_acc;           // (the product just made)
    localparam U_IDLE = 0, U_DIV = 1, U_MUL0 = 2, U_MUL = 3, U_MUL1 = 4, U_END = 5, U_END2 = 6;
    always @(posedge clk) begin
        if (rst | ru_go) ru_rdy <= ru_go ? 1'b0 : ru_rdy;
        if (rst) u_st <= U_IDLE;
        else case (u_st)
        U_IDLE: if (ru_go) begin u_h <= 0; u_st <= U_DIV; u_i <= 0; u_r <= 0;
                    u_n <= fY[31] ? 32'd0 - fY : fY; u_d <= {u_i0, 8'd0}; end
        U_DIV: begin                                            // restoring division, a bit a clock
            if (r_sh >= {1'b0, u_d}) begin u_r <= r_sh - {1'b0, u_d}; u_qt <= {u_qt[30:0], 1'b1}; end
            else begin u_r <= r_sh; u_qt <= {u_qt[30:0], 1'b0}; end
            u_n <= {u_n[30:0], 1'b0};
            u_i <= u_i + 1'd1;
            if (u_i == 31) u_st <= U_MUL0;
        end
        U_MUL0: begin                                           // q, then the four products
            u_q <= fY[31] ? 32'd0 - u_qt : u_qt;
            u_k <= 0; u_i <= 0; u_st <= U_MUL;
        end
        U_MUL: begin                                            // q x the factor, a bit of it a clock
            if (u_i == 0) begin
                u_m <= u_v[17] ? 17'd0 - u_v[16:0] : u_v[16:0]; u_neg <= u_v[17];
                u_acc <= 0; u_qs <= u_q; u_i <= 1;
            end else begin
                if (u_m[0]) u_acc <= u_acc + u_qs;
                u_m <= u_m >> 1;
                u_qs <= {u_qs[30:0], 1'b0};
                u_i <= u_i + 1'd1;
                if (u_i == 17) u_st <= U_MUL1;
            end
        end
        U_MUL1: begin
            case (u_k)
            0: u_p0 <= u_pk;
            1: u_p1 <= u_pk;
            2: u_p2 <= u_pk;
            default: u_p3 <= u_pk;
            endcase
            u_i <= 0;
            if (u_k == 3) u_st <= U_END; else begin u_k <= u_k + 1'd1; u_st <= U_MUL; end
        end
        U_END: begin                                            // xb = q * -cos >> 9, yb = sin * q >> 9, 3 sin q >> 2, ...
            u_xb <= {{9{u_p0[31]}}, u_p0[31:9]};
            u_yb <= {{9{u_p1[31]}}, u_p1[31:9]};
            u_aa <= {{2{u_p2[31]}}, u_p2[31:2]};
            u_bb <= {{2{u_p3[31]}}, u_p3[31:2]};
            u_st <= U_END2;
        end
        U_END2: begin
            ru_dx[u_h] <= u_xb;
            ru_dy[u_h] <= u_yb;
            ru_x0[u_h] <= fX + u_aa - ((u_xb << 8) + (u_xb << 6));
            ru_y0[u_h] <= fZ + u_bb - ((u_yb << 8) + (u_yb << 6));
            if (!u_h) begin
                u_h <= 1; u_st <= U_DIV; u_i <= 0; u_r <= 0;
                u_n <= fY[31] ? 32'd0 - fY : fY; u_d <= {u_i0 + 9'd1, 8'd0};
            end else begin u_st <= U_IDLE; ru_rdy <= 1; end
        end
        default: u_st <= U_IDLE;
        endcase
    end

//***************************************************************************************** the commands, the floor
    localparam OP_SIZE = 4'd1, OP_MAPR = 4'd2, OP_TMASK = 4'd3, OP_REMAP = 4'd4, OP_IDENT = 4'd5, OP_FRAME = 4'd6,
               OP_PING = 4'd14;
    localparam [21:0] TILE_W = 22'h280000, MAP_W = 22'h2A0000;  // the chip's words of cart 0xD00000, 0xD40000

    reg  [3:0] c_op;
    reg  [7:0] c_arg;
    reg  [3:0] c_n, c_need;
    reg  [8:0] c_mn;                                            // MAPR: entries so far
    reg [11:0] c [0:12];
    reg  [5:0] xsize, ysize;

    reg  [5:0] st;
    reg [10:0] id_i;                                            // IDENT
    reg [17:0] t_i, t_n;                                        // TMASK: words so far, words in all
    reg [15:0] t_m;                                             // ... this tile's blocks with a pixel so far

    // the floor's pixel loop
    reg  [6:0] rk;                                              // the output row (0-99)
    reg  [8:0] px;                                              // its pixel
    reg [31:0] XA, YA, XC, YC, dx0, dy0, dx1, dy1;              // samples A (row 1, odd) and C (row 0, odd)
    reg  [1:0] smp;                                             // the pixel's sample: 0 A, 1 B, 2 C, 3 D
    reg [31:0] sX, sY;                                          // ... its position
    reg  [7:0] c0;                                              // the pair's first pixel
    reg [15:0] e_c [0:1];                                       // the map entry cache, per sample row: entry
    reg [15:0] e_t [0:1];                                       // ... its cell {my, mx}
    reg        e_v [0:1];
    reg [16:0] w_t [0:1];                                       // the tile word cache, per sample row: its word address
    reg [15:0] w_c [0:1];                                       // ... the word
    reg        w_v [0:1];
    reg [11:0] s_e;                                             // the sample's map entry
    reg  [3:0] s_tx, s_ty;
    wire       s_h = !smp[1];                                   // the sample row of samples A, B (1) and C, D (0)
    assign rmp_ra = st == S_FMAPW ? sr_q[9:0] : e_c[s_h][9:0];
    assign tm_ra  = st == S_IDENT ? id_i[9:0] : c[1][9:0];
    wire [19:0] tx20 = sX[31:12], ty20 = sY[31:12];
    wire [13:0] pic_at = {rk, 7'd0} + {2'd0, rk, 5'd0} + {6'd0, px[8:1]};   // 160 rk + px / 2

    // the sample's value v: the pixel (v not 0, or the fourth sample), or the next sample
    task automatic f_next(input [7:0] v);
        if (v == 0 && smp != 3) begin
            smp <= smp + 1'd1;
            case (smp)
            0: begin sX <= XA - dx1; sY <= YA - dy1; end        // B: row 1, the even sample
            1: begin sX <= XC; sY <= YC; end                    // C: row 0, the odd sample
            default: begin sX <= XC - dx0; sY <= YC - dy0; end  // D: row 0, the even sample
            endcase
            st <= S_FSMP;
        end else begin
            if (!px[0]) c0 <= v;                                // the pair's first pixel: kept
            else begin pic_wa <= pic_at; pic_wd <= {c0, v}; pic_we <= 1; end   // the pair: one word into the picture
            f_step();
        end
    endtask
    task automatic f_step();                                    // the next pixel's first sample, or the row's end
        reg [31:0] na, nb2;
        na = XA + {dx1[30:0], 1'b0};
        nb2 = YA + {dy1[30:0], 1'b0};
        XA <= na; YA <= nb2;
        XC <= XC + {dx0[30:0], 1'b0}; YC <= YC + {dy0[30:0], 1'b0};
        px <= px + 1'd1;
        smp <= 0; sX <= na; sY <= nb2;
        if (px == 319) begin rk <= rk + 1'd1; st <= S_FROW; end
        else st <= S_FSMP;
    endtask

    localparam S_IDLE = 0, S_GATHER = 1, S_RUN = 2, S_DONE = 3, S_IDENT = 4, S_TM = 5, S_TMW = 6,
               S_IDENT2 = 8, S_REMAP2 = 9, S_FROW = 10, S_FPIX = 11, S_FSMP = 12, S_FMAPW = 13, S_FRMP2 = 15,
               S_FPIXW = 16, S_RST = 19;

    always @(posedge clk) begin
        sr_go <= 0;
        wq_push <= 0;
        ru_go <= 0;
        rmp_we <= 0;
        tm_we <= 0;
        pic_we <= 0;
        if (rst) begin
            st <= S_RST; exec <= 1; q_rd <= 0; c_op <= 0; c_n <= 0; ping <= 0; toggle <= 0;
            xsize <= 1; ysize <= 1; id_i <= 0;
        end else case (st)
        S_RST: begin                                            // the remap table: the identity (as sfl_reset)
            rmp_we <= 1; rmp_wa <= id_i[9:0]; rmp_wd <= {16'hFFFF, id_i[9:0]};
            tm_we <= 1; tm_wa <= id_i[9:0]; tm_wd <= 16'hFFFF;
            id_i <= id_i + 1'd1;
            if (id_i == 1023) begin st <= S_IDLE; exec <= 0; end
        end
        S_IDLE: if (q_n != 0) begin q_out <= cq[q_rd[9:0]]; q_rd <= q_rd + 1'd1; st <= S_GATHER; end
        S_GATHER: begin
            if (q_out[12]) begin                                // a command (one still waiting for words: dropped)
                c_op <= q_out[11:8]; c_arg <= q_out[7:0]; c_n <= 0; c_mn <= 0;
                case (q_out[11:8])
                OP_SIZE, OP_TMASK: begin c_need <= 1; st <= S_IDLE; end
                OP_REMAP: begin c_need <= 2; st <= S_IDLE; end
                OP_FRAME: begin c_need <= 13; st <= S_IDLE; end
                OP_MAPR:  begin c_need <= 0; st <= S_IDLE; end   // (its 256 words: c_mn)
                default:  begin c_need <= 0; exec <= 1; st <= S_RUN; end
                endcase
            end else if (c_op == OP_MAPR && c_mn != 256) begin
                if (!wq_full) begin                             // the entry into the map
                    wq_a <= MAP_W | {6'd0, c_arg, c_mn[7:0]}; wq_d <= {4'd0, q_out[11:0]}; wq_push <= 1;
                    c_mn <= c_mn + 1'd1;
                    if (c_mn == 255) c_op <= 0;
                    st <= S_IDLE;
                end
            end else if (c_op != 0 && c_op != OP_MAPR && c_n < c_need) begin
                c[c_n] <= q_out[11:0]; c_n <= c_n + 1'd1;
                if (c_n + 1'd1 == c_need) begin exec <= 1; st <= S_RUN; end else st <= S_IDLE;
            end else st <= S_IDLE;                              // a word with no command: dropped
        end
        S_RUN: begin
            c_op <= 0;
            case (c_op)
            OP_SIZE: begin
                xsize <= c_arg[5:0] == 0 ? 6'd1 : c_arg[5:0] > 32 ? 6'd32 : c_arg[5:0];
                ysize <= c[0][5:0] == 0 ? 6'd1 : c[0][5:0] > 32 ? 6'd32 : c[0][5:0];
                st <= S_DONE;
            end
            OP_REMAP: st <= S_REMAP2;                           // (tm_ra is c[1] now: its blocks next clock)
            OP_IDENT: begin id_i <= 0; st <= S_IDENT; end
            OP_PING:  begin ping <= c_arg[3:0]; st <= S_DONE; end
            OP_TMASK: begin t_i <= 0; t_n <= {c[0][9:0], 7'd0} + 18'd128; st <= S_TM; end
            OP_FRAME: begin
                fX <= {c[2][7:0], c[1], c[0]}; fZ <= {c[5][7:0], c[4], c[3]}; fY <= {c[8][7:0], c[7], c[6]};
                fS <= {c[10][3:0], c[9]}; fC <= {c[12][3:0], c[11]}; fA <= c_arg;
                e_v[0] <= 0; e_v[1] <= 0; w_v[0] <= 0; w_v[1] <= 0;
                rk <= 0; ru_row <= 0; ru_go <= 1; st <= S_FROW;
            end
            default: st <= S_DONE;
            endcase
        end
        S_DONE: begin exec <= 0; st <= S_IDLE; end
        S_IDENT: st <= S_IDENT2;                                // (tm_ra is id_i now: its blocks next clock)
        S_IDENT2: begin
            rmp_we <= 1; rmp_wa <= id_i[9:0]; rmp_wd <= {tm_q, id_i[9:0]};
            id_i <= id_i + 1'd1;
            st <= id_i == 1023 ? S_DONE : S_IDENT;
        end
        S_REMAP2: begin rmp_we <= 1; rmp_wa <= c[0][9:0]; rmp_wd <= {tm_q, c[1][9:0]}; st <= S_DONE; end

        // ---- TMASK: count x 128 words of the tiles in the PSRAM - each tile's blocks with a pixel
        S_TM: begin
            if (t_i == t_n) begin if (mem_quiet) st <= S_DONE; end
            else begin sr_a <= TILE_W | {4'd0, t_i}; sr_go <= 1; st <= S_TMW; end
        end
        S_TMW: if (sr_vld) begin : tmw
            reg [15:0] m;                                       // (word w of a tile: block bit {w[6:5], w[2:1]})
            m = (t_i[6:0] == 0 ? 16'd0 : t_m) | (sr_q != 0 ? 16'd1 << {t_i[6:5], t_i[2:1]} : 16'd0);
            t_m <= m;
            if (t_i[6:0] == 127) begin tm_we <= 1; tm_wa <= t_i[16:7]; tm_wd <= m; end
            t_i <= t_i + 1'd1; st <= S_TM;
        end

        // ---- FRAME: row rk's values from the row unit, then its 320 pixels
        S_FROW: begin
            if (rk == 100) begin
                if (mem_quiet) begin toggle <= !toggle; st <= S_DONE; end
            end else if (ru_rdy && !ru_go) begin
                XA <= ru_x0[1] + ru_dx[1]; YA <= ru_y0[1] + ru_dy[1];
                XC <= ru_x0[0] + ru_dx[0]; YC <= ru_y0[0] + ru_dy[0];
                dx1 <= ru_dx[1]; dy1 <= ru_dy[1]; dx0 <= ru_dx[0]; dy0 <= ru_dy[0];
                px <= 0;
                if (rk != 99) begin ru_row <= rk + 1'd1; ru_go <= 1; end   // (the next row while these pixels go)
                st <= S_FPIX;
            end
        end
        S_FPIX: begin                                           // the row's first pixel: its first sample (A)
            smp <= 0; sX <= XA; sY <= YA; st <= S_FSMP;
        end
        S_FSMP: begin                                           // the sample (sX, sY) of sample row s_h
            if (tx20 >= {xsize, 7'd0} || ty20 >= {ysize, 7'd0}) f_next(8'd0);   // outside the map: 0
            else begin
                s_tx <= tx20[3:0]; s_ty <= ty20[3:0];
                if (e_v[s_h] && e_t[s_h] == {ty20[11:4], tx20[11:4]}) begin
                    s_e <= e_c[s_h][11:0]; st <= S_FRMP2;       // (rmp_ra is the entry: its tile next clock)
                end else begin
                    sr_a <= MAP_W | {6'd0, ty20[11:4], tx20[11:4]}; sr_go <= 1;
                    e_t[s_h] <= {ty20[11:4], tx20[11:4]};
                    st <= S_FMAPW;
                end
            end
        end
        S_FMAPW: if (sr_vld) begin                              // (rmp_ra is sr_q now: its tile next clock)
            e_c[s_h] <= {4'd0, sr_q[11:0]}; e_v[s_h] <= 1;
            s_e <= sr_q[11:0]; st <= S_FRMP2;
        end
        S_FRMP2: begin : frmp                                   // the tile: the word with the pixel
            reg [3:0] ux, uy;
            reg [16:0] wa;
            ux = s_tx ^ {4{s_e[10]}};
            uy = s_ty ^ {4{s_e[11]}};
            wa = {rmp_q[9:0], uy, ux[3:1]};
            s_tx <= ux;                                         // (its bit 0 picks the byte)
            if (!rmp_q[10 + {uy[3:2], ux[3:2]}]) f_next(8'd0);  // (its 4 x 4 block has no pixel: no read)
            else if (w_v[s_h] && w_t[s_h] == wa) f_next(ux[0] ? w_c[s_h][7:0] : w_c[s_h][15:8]);
            else begin sr_a <= TILE_W | {5'd0, wa}; sr_go <= 1; w_t[s_h] <= wa; st <= S_FPIXW; end
        end
        S_FPIXW: if (sr_vld) begin
            w_c[s_h] <= sr_q; w_v[s_h] <= 1;
            f_next(s_tx[0] ? sr_q[7:0] : sr_q[15:8]);
        end
        default: st <= S_IDLE;
        endcase
    end
endmodule

// a block RAM of 2^AW words of W bits: one write port and one read port, the read registered (M9K).  Its own
// module, Quartus's simple dual-port template (written in place Quartus 25.1 made such a table registers: the owner's
// PC, 14 Nov 2026)
module sfl_ram #(parameter W = 10, parameter AW = 10) (
    input               clk,
    input               we,
    input      [AW-1:0] wa,
    input       [W-1:0] wd,
    input      [AW-1:0] ra,
    output reg  [W-1:0] q
);
    (* ramstyle = "M9K" *) reg [W-1:0] ram [(1 << AW) - 1:0];
    always @(posedge clk) begin
        if (we) ram[wa] <= wd;
        q <= ram[ra];
    end
endmodule
