// ============================================================================
// Sharp LI3301A (1985 Levis / EL-506) 4-Bit Scientific Calculator MCU RTL
// Synthesizable Verilog-2001 — Cycle-Accurate Silicon Architecture
//
// Features:
//  - 4,096-byte masked ROM (32x128) with 6-bit 63-state LFSR PC
//  - 4-level x 12-bit hardware call/return stack (48-bit H0..H3)
//  - Page 60 (cols 120-121) vectored CALL_PG (bank 11 / bank 15)
//  - 4-bit active-low BCD accumulator U, 111-MOS adder/subtractor, RRC, C flag
//  - Dual-bank West/East 32x8x4-bit SRAM (CA[4:0], Row[2:0]) + 0xDC override
//  - 28-pin (4 COM x 24 SEG) LCD shift/latch controller (B, Q, COM, AC D)
//  - 10x4 physical keyboard matrix scanner (X28 cols, Z[3:0] active-low rows)
//  - 0xFD STOP oscillator halt with full SRAM retention and ON/C wake
// ============================================================================
`timescale 1ns/1ps

module li3301a_cpu #(
    parameter ROM_FILE = "li3301a_rom.hex"
) (
    input  wire        clk,          // Instruction clock (64 kHz - 256 kHz nominal)
    input  wire        rst_n,        // Active-low ACL cold reset -> PC=(0,127)
    input  wire        key_on,       // Active-high ON/C hardware wake pin
    output wire [9:0]  key_col,      // X28 10-col active-high strobe ([9]=COL1..[0]=COL10)
    input  wire [3:0]  key_row_n,    // Z[3:0] 4-row active-low inputs ([3]=ROW1..[0]=ROW4)

    output wire [3:0]  lcd_com_n,    // Active-low 4-COM backplane mask (E/D/B/7)
    output wire [23:0] lcd_seg,      // 24-bit latched segment outputs Q (SEG3..SEG26)
    output wire        lcd_ac,       // LCD AC drive phase D
    output reg  [23:0] lcd_lit_com0, // Decoded lit pixels for COM0 (SEG3..SEG26)
    output reg  [23:0] lcd_lit_com1, // Decoded lit pixels for COM1
    output reg  [23:0] lcd_lit_com2, // Decoded lit pixels for COM2
    output reg  [23:0] lcd_lit_com3, // Decoded lit pixels for COM3

    output wire        halted,       // 1 when halted by 0xFD STOP
    input  wire        ate_col1_noe, // QFP48 Pin 8: 0=Normal, 1=ATE Test Mode (X5_O=!COL1_NOE)
    input  wire        ate_col1_in,  // When ate_col1_noe=1: 0=ROM Readout, 1=Ext Instruction Inject
    input  wire [7:0]  ate_ext_word, // External opcode on COL3..COL10 when X20_Y=1
    output wire [7:0]  ate_rom_out,  // Internal ROM word driven on COL3..COL10 when NOE=1,COL1=0
    output wire        ate_bus_oe,   // 1 when internal ROM drivers (M13..M16) are enabled (!X20_Y)
    output wire [11:0] dbg_pc,       // {rom_row[4:0], rom_col[6:0]}
    output wire [3:0]  dbg_u,        // Accumulator U[3:0]
    output wire [4:0]  dbg_ca,       // RAM column address CA[4:0]
    output wire [2:0]  dbg_row,      // RAM row pointer Row[2:0]
    output wire        dbg_carry     // Unified carry/flag C
);

    // Pipeline context states
    localparam [2:0] CTX_NONE        = 3'd0;
    localparam [2:0] CTX_FAR_GATE    = 3'd1; // Skip next cycle
    localparam [2:0] CTX_THIRD_GATE  = 3'd2; // CALL_PG vector fetch cycle 2
    localparam [2:0] CTX_SPEC_ENABLE = 3'd3; // 2-byte LJMP/LCALL cycle 2
    localparam [2:0] CTX_SPEC_WRITE  = 3'd4; // 0xE8 TREAD cycle 2

    // ------------------------------------------------------------------------
    // Bit-reversal & helper functions
    // ------------------------------------------------------------------------
    function [1:0] map_bb;
        input [1:0] bb;
        begin
            map_bb = {bb[0], bb[1]};
        end
    endfunction

    function [2:0] bitrev3;
        input [2:0] v;
        begin
            bitrev3 = {v[0], v[1], v[2]};
        end
    endfunction

    function [3:0] bitrev4;
        input [3:0] v;
        begin
            bitrev4 = {v[0], v[1], v[2], v[3]};
        end
    endfunction

    function [4:0] bitrev5;
        input [4:0] v;
        begin
            bitrev5 = {v[0], v[1], v[2], v[3], v[4]};
        end
    endfunction

    // ------------------------------------------------------------------------
    // Architectural state registers
    // ------------------------------------------------------------------------
    reg [4:0]  rom_row;
    reg [6:0]  rom_col;
    reg [2:0]  ctx_flag;
    reg [3:0]  ctx_west;
    reg        ctx_from_x0;
    reg [7:0]  prev_word;
    reg        prev_en;

    reg [3:0]  U;
    reg [4:0]  ca;
    reg [2:0]  row;
    reg        mode;
    reg        carry;
    reg        row_zero_next;
    reg        lba_last;
    reg        lba_chain;
    reg        run;
    reg        wake_latch;

    // 4-level x 12-bit hardware stack
    reg [11:0] stack0, stack1, stack2, stack3;

    // Dual-bank 32-col x 8-row x 4-bit SRAM (256 nibbles)
    reg [3:0]  ram [0:255];

    // LCD & keyboard hardware registers
    reg        lcd_d;
    reg [3:0]  com_mask;
    reg [3:0]  lcd_shift_cnt;
    reg [23:0] lcd_b;
    reg [23:0] lcd_q;
    reg [9:0]  x28_cols;

    // ------------------------------------------------------------------------
    // Masked ROM instantiation + Silicon ATE Bus Mux (X5, X7, X20, X21, X23, M13..M16)
    // ------------------------------------------------------------------------
    wire [7:0] rom_w;
    li3301a_rom #(.ROM_FILE(ROM_FILE)) u_rom (
        .addr ({rom_row, rom_col}),
        .data (rom_w)
    );
    wire       ate_x20_y = ate_col1_noe & ate_col1_in; // 1 = External Instruction Injection
    wire [7:0] w         = ate_x20_y ? ate_ext_word : rom_w;

    // ------------------------------------------------------------------------
    // Combinational decode & next-state logic
    // ------------------------------------------------------------------------
    wire       en       = (ctx_flag == CTX_NONE);
    wire [4:0] eff_ca   = row_zero_next ? (ca | 5'h10) : ca;
    wire [2:0] eff_row  = row_zero_next ? 3'd0 : row;
    wire [7:0] ram_addr = {eff_ca, eff_row};
    wire [3:0] op       = ram[ram_addr];

    // 6-bit LFSR sequential next PC
    wire       cur_eq   = (rom_row[0] == rom_row[1]);
    wire [4:0] lfsr_r   = {~rom_col[0], rom_row[4:1]};
    wire [6:0] lfsr_c   = {rom_col[6:1], ~cur_eq};

    // Popped stack return PC
    wire [4:0] pop_r    = stack0[11:7];
    wire [6:0] pop_c    = stack0[6:0];
    wire       pop_eq   = (pop_r[0] == pop_r[1]);
    wire [4:0] ret_r    = (stack0 != 12'hFFF) ? {~pop_c[0], pop_r[4:1]} : 5'd0;
    wire [6:0] ret_c    = (stack0 != 12'hFFF) ? {pop_c[6:1], ~pop_eq}   : 7'd126;

    // Combinational next values
    reg [3:0]  nu;
    reg [4:0]  nca;
    reg [2:0]  nr;
    reg        nm;
    reg        ncarry;
    reg        next_rz;
    reg        next_lba;
    reg        next_chain;
    reg        skip_next;
    reg        ram_we;
    reg [3:0]  ram_wdata;
    reg        do_stop;

    reg [4:0]  next_row;
    reg [6:0]  next_col;
    reg [2:0]  next_flag;
    reg [3:0]  next_west;
    reg        next_from_x0;
    reg        do_push;
    reg        do_pop;

    // Temporary arithmetic wires
    reg [4:0]  alu_sum;
    reg [1:0]  bit_idx;

    always @* begin
        nu           = U;
        nca          = ca;
        nr           = row;
        nm           = 1'b0;
        ncarry       = carry;
        next_rz      = 1'b0;
        next_lba     = 1'b0;
        next_chain   = 1'b0;
        skip_next    = 1'b0;
        ram_we       = 1'b0;
        ram_wdata    = op;
        do_stop      = 1'b0;
        alu_sum      = 5'd0;
        bit_idx      = map_bb(w[7:6]);

        // 1. Datapath / ALU / RAM / I/O decode
        if (en) begin
            if (mode) begin
                // 0x18 prefix operand: direct load of row & CA (inhibited if chained)
                if (!lba_chain) begin
                    nr  = bitrev3(w[3:1]);
                    nca = {(w[3:0] == 4'h2) ? 1'b0 : 1'b1, bitrev4(~w[7:4])};
                end
                next_lba = 1'b1;
            end else begin
                if (w == 8'hFD) begin
                    if (!(wake_latch || key_on)) begin
                        do_stop = 1'b1;
                    end
                end else if (w == 8'hFF) begin
                    nu = ~U; // 15 - U
                end else if (w[3:0] == 4'h6) begin
                    // LAX: skip consecutive LAX
                    if (!(prev_en && (prev_word[3:0] == 4'h6))) begin
                        nu = bitrev4(~w[7:4]);
                    end
                end else if (w[3:0] == 4'hE) begin
                    // ADDI: (~U) + bitrev4(w[7:4]); skip on carry except 0x5E
                    alu_sum = {1'b0, ~U} + {1'b0, bitrev4(w[7:4])};
                    nu      = ~alu_sum[3:0];
                    if (w != 8'h5E && alu_sum[4]) skip_next = 1'b1;
                end else if (w[3:0] == 4'h2) begin
                    // LD / XCH / XCHD / XCHI
                    if (w[5:4] == 2'd1) begin
                        nu = op;
                    end else begin
                        ram_we    = 1'b1;
                        ram_wdata = U;
                        nu        = op;
                        if (w[5:4] == 2'd0) begin
                            // CA-- with dual boundary wrap/skip at lo==0 or lo==3
                            nca = {ca[4], ca[3:0] - 4'd1};
                            if (ca[3:0] == 4'h0 || ca[3:0] == 4'h3) skip_next = 1'b1;
                        end else if (w[5:4] == 2'd2) begin
                            // CA++ with wrap/skip at lo==15
                            nca = {ca[4], ca[3:0] + 4'd1};
                            if (ca[3:0] == 4'hF) skip_next = 1'b1;
                        end
                    end
                    nr = row ^ {1'b0, map_bb(w[7:6])};
                end else if ((w & 8'h33) == 8'h30) begin
                    // LB: skip consecutive LB; West col = {13,11,12,10}
                    if (!(prev_en && ((prev_word & 8'h33) == 8'h30))) begin
                        nr  = {1'b0, map_bb(w[3:2])};
                        nca = {3'b100, ~w[6], ~w[7]};
                    end
                end else if ((w & 8'h3F) == 8'h0C) begin
                    ram_we    = 1'b1;
                    ram_wdata = op | (4'd1 << bit_idx);
                end else if ((w & 8'h3F) == 8'h2C) begin
                    ram_we    = 1'b1;
                    ram_wdata = op & ~(4'd1 << bit_idx);
                end else if ((w & 8'h3F) == 8'h24) begin
                    if (((op >> bit_idx) & 4'd1) == 4'd0) skip_next = 1'b1;
                end else begin
                    case (w)
                        8'h04: nca = {ca[4], U};
                        8'h84: begin nr = ~U[2:0]; nca = {U[3], ca[3:0]}; end
                        8'hDC: next_rz = 1'b1;
                        8'h44: if (U == 4'hF) skip_next = 1'b1;
                        8'hC4: if (U == op)   skip_next = 1'b1;
                        8'h00: begin
                            nu     = {~carry, U[3:1]};
                            ncarry = ~U[0];
                        end
                        8'h10: if (carry) skip_next = 1'b1;
                        8'h18: begin nm = 1'b1; next_chain = lba_last; end
                        8'h98: nm = 1'b0;
                        8'h1C: nu = com_mask;
                        8'h9C: nu = com_mask;
                        8'h20: nu = ca[3:0];
                        8'h54, 8'h90, 8'h60: ncarry = 1'b0;
                        8'hD4, 8'hE0:        ncarry = 1'b1;
                        8'h5C: nu = key_row_n;
                        8'h08: begin
                            nca = {ca[4], ca[3:0] - 4'd1};
                            if (ca[3:0] == 4'h0 || ca[3:0] == 4'h3) skip_next = 1'b1;
                        end
                        8'h28: begin
                            nca = {ca[4], ca[3:0] + 4'd1};
                            if (ca[3:0] == 4'hF) skip_next = 1'b1;
                        end
                        8'h48, 8'hC8: begin
                            alu_sum = {1'b0, ~U} + {1'b0, ~op} + ((w == 8'hC8) ? {4'd0, carry} : 5'd0);
                            nu      = ~alu_sum[3:0];
                            if (w == 8'hC8) begin
                                ncarry = alu_sum[4];
                                if (alu_sum[4]) skip_next = 1'b1;
                            end
                        end
                        8'h88, 8'hA8: begin
                            nca = {ca[4], ca[3:0] - 4'd1};
                        end
                        8'hA0: nu = {ca[4], ~eff_row};
                        8'h94: ; // NOP (unused opcode; appears only 3x as data/operand in ROM)
                        default: ;
                    endcase
                end
            end
        end else if (ctx_flag == CTX_SPEC_WRITE) begin
            // 0xE8 TREAD cycle 2: write RAM and load U from ROM constant byte
            ram_we    = 1'b1;
            ram_wdata = bitrev4(~w[7:4]);
            nu        = bitrev4(~w[3:0]);
        end

        // 2. Next PC / HistoryFetch / Stack control
        next_row     = lfsr_r;
        next_col     = lfsr_c;
        next_flag    = CTX_NONE;
        next_west    = 4'd0;
        next_from_x0 = 1'b0;
        do_push      = 1'b0;
        do_pop       = 1'b0;

        if (en && !mode && (w == 8'h58 || w == 8'hD8)) begin
            do_pop   = 1'b1;
            next_row = ret_r;
            next_col = ret_c;
            if (w == 8'hD8) next_flag = CTX_FAR_GATE;
        end else if (!en && ctx_flag == CTX_SPEC_ENABLE) begin
            if (ctx_from_x0) do_push = 1'b1;
            next_row = bitrev5(w[7:3]);
            next_col = {ctx_west, ~w[0], ~w[1], ~w[2]};
        end else if (!en && ctx_flag == CTX_THIRD_GATE) begin
            next_row = bitrev5(w[7:3]);
            next_col = {ctx_west, ~w[0], ~w[1], ~w[2]};
        end else if (!en && ctx_flag == CTX_SPEC_WRITE) begin
            do_pop   = 1'b1;
            next_row = ret_r;
            next_col = ret_c;
        end else if (en && !mode && (w[1:0] == 2'b01) && (w != 8'hFD)) begin
            next_row = bitrev5(w[7:3]);
            next_col = {rom_col[6:1], ~w[2]};
        end else if (en && !mode && (w[3:0] == 4'hA)) begin
            next_flag    = CTX_SPEC_ENABLE;
            next_west    = bitrev4(~w[7:4]);
            next_from_x0 = 1'b0;
        end else if (en && !mode && (w == 8'h40 || w == 8'h80 || w == 8'hC0)) begin
            next_flag    = CTX_SPEC_ENABLE;
            next_west    = bitrev4(~w[7:4]);
            next_from_x0 = 1'b1;
        end else if (en && !mode && (w[1:0] == 2'b11) && (w != 8'hFF)) begin
            do_push   = 1'b1;
            next_row  = bitrev5(w[7:3]);
            next_col  = (w[2:0] == 3'b011) ? 7'd121 : 7'd120;
            next_flag = CTX_THIRD_GATE;
            next_west = w[5] ? 4'd11 : 4'd15;
        end else if (en && !mode && (w == 8'h68)) begin
            if (rom_row == 5'd25 && rom_col == 7'd120) begin
                next_row = 5'd0;
                next_col = {rom_col[6:3], ~U[3], ~U[2], ~cur_eq};
            end else begin
                next_row = {~U[0], ~ca[3:0]};
                next_col = {rom_col[6:3], U[3:1]};
            end
        end else if (en && !mode && (w == 8'hE8)) begin
            do_push   = 1'b1;
            next_row  = {~U[0], ~ca[3:0]};
            next_col  = {rom_col[6:3], U[3:1]};
            next_flag = CTX_SPEC_WRITE;
        end else begin
            if (en && skip_next) next_flag = CTX_FAR_GATE;
        end
    end

    // ------------------------------------------------------------------------
    // Sequential state update
    // ------------------------------------------------------------------------
    integer i;
    always @(posedge clk or negedge rst_n) begin
        if (!rst_n) begin
            rom_row       <= 5'd0;
            rom_col       <= 7'd127;
            ctx_flag      <= CTX_NONE;
            ctx_west      <= 4'd0;
            ctx_from_x0   <= 1'b0;
            prev_word     <= 8'h00;
            prev_en       <= 1'b0;
            U             <= 4'hF;
            ca            <= 5'h10;
            row           <= 3'd0;
            mode          <= 1'b0;
            carry         <= 1'b0;
            row_zero_next <= 1'b0;
            lba_last      <= 1'b0;
            lba_chain     <= 1'b0;
            run           <= 1'b1;
            wake_latch    <= 1'b0;
            stack0        <= 12'hFFF;
            stack1        <= 12'hFFF;
            stack2        <= 12'hFFF;
            stack3        <= 12'hFFF;
            lcd_d         <= 1'b0;
            com_mask      <= 4'hE;
            lcd_shift_cnt <= 4'd0;
            lcd_b         <= 24'd0;
            lcd_q         <= 24'd0;
            lcd_lit_com0  <= 24'd0;
            lcd_lit_com1  <= 24'd0;
            lcd_lit_com2  <= 24'd0;
            lcd_lit_com3  <= 24'd0;
            x28_cols      <= 10'h3FF;
            for (i = 0; i < 256; i = i + 1) begin
                ram[i] <= 4'hF;
            end
        end else if (!run) begin
            // Halted by 0xFD STOP: SRAM retained; ON/C line wakes oscillator
            if (key_on) begin
                run        <= 1'b1;
                wake_latch <= 1'b1;
            end
        end else if (do_stop) begin
            // Enter STOP state (hold PC on 0xFD, blank LCD, retain SRAM)
            run          <= 1'b0;
            lcd_lit_com0 <= 24'd0;
            lcd_lit_com1 <= 24'd0;
            lcd_lit_com2 <= 24'd0;
            lcd_lit_com3 <= 24'd0;
            prev_word    <= w;
            prev_en      <= en;
        end else begin
            // RAM write
            if (ram_we) begin
                ram[ram_addr] <= ram_wdata;
            end

            // LCD & Keyboard I/O side effects (mode == 0)
            if (en && !mode) begin
                case (w)
                    8'h14: lcd_d <= ~lcd_d;
                    8'h50: x28_cols <= {x28_cols[8:0], 1'b0};
                    8'hD0: x28_cols <= {x28_cols[8:0], 1'b1};
                    8'h1C: begin
                        lcd_q         <= lcd_b;
                        com_mask      <= U;
                        lcd_shift_cnt <= 4'd0;
                        if (lcd_d && (lcd_shift_cnt >= 4'd12)) begin
                            case (U)
                                4'hE: lcd_lit_com0 <= lcd_b;
                                4'hD: lcd_lit_com1 <= lcd_b;
                                4'hB: lcd_lit_com2 <= lcd_b;
                                4'h7: lcd_lit_com3 <= lcd_b;
                                default: ;
                            endcase
                        end
                    end
                    8'h88: begin
                        lcd_b <= {lcd_d ? {~op[0], ~op[1]} : 2'b00, lcd_b[23:2]};
                        if (lcd_shift_cnt < 4'd15) lcd_shift_cnt <= lcd_shift_cnt + 4'd1;
                    end
                    8'hA8: begin
                        lcd_b <= {lcd_d ? {~op[2], ~op[3]} : 2'b00, lcd_b[23:2]};
                        if (lcd_shift_cnt < 4'd15) lcd_shift_cnt <= lcd_shift_cnt + 4'd1;
                    end
                    default: ;
                endcase
            end

            // Hardware 4-level stack push / pop
            if (do_push) begin
                stack3 <= stack2;
                stack2 <= stack1;
                stack1 <= stack0;
                stack0 <= {rom_row, rom_col};
            end else if (do_pop) begin
                stack0 <= stack1;
                stack1 <= stack2;
                stack2 <= stack3;
                stack3 <= 12'hFFF;
            end

            // Core register commit
            prev_word     <= w;
            prev_en       <= en;
            U             <= nu;
            ca            <= nca;
            row           <= nr;
            mode          <= nm;
            carry         <= ncarry;
            row_zero_next <= next_rz;
            if (en) begin
                lba_last  <= next_lba;
                lba_chain <= next_chain;
                if (w != 8'hFD) wake_latch <= 1'b0;
            end
            rom_row       <= next_row;
            rom_col       <= next_col;
            ctx_flag      <= next_flag;
            ctx_west      <= next_west;
            ctx_from_x0   <= next_from_x0;
        end
    end

    // Output assignments
    assign key_col   = x28_cols;
    assign lcd_com_n = com_mask;
    assign lcd_seg   = lcd_q;
    assign lcd_ac    = lcd_d;
    assign halted      = ~run;
    assign ate_rom_out = rom_w;
    assign ate_bus_oe  = ~ate_x20_y;
    assign dbg_pc      = {rom_row, rom_col};
    assign dbg_u     = U;
    assign dbg_ca    = ca;
    assign dbg_row   = row;
    assign dbg_carry = carry;

endmodule
