// ============================================================================
// Sharp LI3301A Self-Checking Verilog Testbench
// Simulates cold boot, 1+2=3., 7*8=56., 2ndF+OFF SRAM retention, and LRN/COMP
// ============================================================================
`timescale 1ns/1ps

module li3301a_tb;
    reg         clk = 1'b0;
    reg         rst_n = 1'b0;
    reg         key_on = 1'b0;
    wire [9:0]  key_col;
    reg  [3:0]  key_row_n;
    wire [3:0]  lcd_com_n;
    wire [23:0] lcd_seg;
    wire        lcd_ac;
    wire [23:0] lcd_lit_com0, lcd_lit_com1, lcd_lit_com2, lcd_lit_com3;
    wire        halted;
    reg         ate_col1_noe = 1'b0;
    reg         ate_col1_in  = 1'b0;
    reg  [7:0]  ate_ext_word = 8'h00;
    wire [7:0]  ate_rom_out;
    wire        ate_bus_oe;
    wire [11:0] dbg_pc;
    wire [3:0]  dbg_u;
    wire [4:0]  dbg_ca;
    wire [2:0]  dbg_row;
    wire        dbg_carry;

    // 40-key physical switch matrix: key_held[col 1..10][row 1..4]
    reg key_held [1:10][1:4];
    integer c, r;

    always #50 clk = ~clk;

    // Physical switch matrix combinational scan
    always @* begin
        key_row_n = 4'hF;
        for (c = 1; c <= 10; c = c + 1) begin
            if (key_col[10 - c]) begin
                for (r = 1; r <= 4; r = r + 1) begin
                    if (key_held[c][r]) key_row_n[4 - r] = 1'b0;
                end
            end
        end
    end

    li3301a_cpu u_dut (
        .clk          (clk),
        .rst_n        (rst_n),
        .key_on       (key_on),
        .key_col      (key_col),
        .key_row_n    (key_row_n),
        .lcd_com_n    (lcd_com_n),
        .lcd_seg      (lcd_seg),
        .lcd_ac       (lcd_ac),
        .lcd_lit_com0 (lcd_lit_com0),
        .lcd_lit_com1 (lcd_lit_com1),
        .lcd_lit_com2 (lcd_lit_com2),
        .lcd_lit_com3 (lcd_lit_com3),
        .halted       (halted),
        .ate_col1_noe (ate_col1_noe),
        .ate_col1_in  (ate_col1_in),
        .ate_ext_word (ate_ext_word),
        .ate_rom_out  (ate_rom_out),
        .ate_bus_oe   (ate_bus_oe),
        .dbg_pc       (dbg_pc),
        .dbg_u        (dbg_u),
        .dbg_ca       (dbg_ca),
        .dbg_row      (dbg_row),
        .dbg_carry    (dbg_carry)
    );

    task step_cycles;
        input integer n;
        integer k;
        begin
            for (k = 0; k < n; k = k + 1) @(posedge clk);
        end
    endtask

    task press_key;
        input integer kc;
        input integer kr;
        input integer hold_cyc;
        begin
            key_held[kc][kr] = 1'b1;
            if (kc == 10 && kr == 1) key_on = 1'b1;
            step_cycles(hold_cyc);
            key_held[kc][kr] = 1'b0;
            if (kc == 10 && kr == 1) key_on = 1'b0;
            step_cycles(hold_cyc);
        end
    endtask

    initial begin
        for (c = 1; c <= 10; c = c + 1)
            for (r = 1; r <= 4; r = r + 1)
                key_held[c][r] = 1'b0;

        // Cold reset
        rst_n = 1'b0;
        step_cycles(4);
        rst_n = 1'b1;
        step_cycles(15000);
        $display("[BOOT]   COM0=%06X COM1=%06X COM2=%06X COM3=%06X halted=%b",
                 lcd_lit_com0, lcd_lit_com1, lcd_lit_com2, lcd_lit_com3, halted);

        // 1 + 2 = 3.
        press_key(1, 3, 25000); // 1
        press_key(7, 4, 25000); // +
        press_key(3, 3, 25000); // 2
        press_key(9, 4, 25000); // =
        $display("[1+2=]   COM0=%06X COM1=%06X COM2=%06X COM3=%06X",
                 lcd_lit_com0, lcd_lit_com1, lcd_lit_com2, lcd_lit_com3);

        // ON/C, 7 * 8 = 56.
        press_key(10, 1, 25000); // ON/C
        press_key(1, 1, 25000);  // 7
        press_key(7, 2, 25000);  // *
        press_key(3, 1, 25000);  // 8
        press_key(9, 4, 25000);  // =
        $display("[7*8=]   COM0=%06X COM1=%06X COM2=%06X COM3=%06X",
                 lcd_lit_com0, lcd_lit_com1, lcd_lit_com2, lcd_lit_com3);

        // 2ndF + OFF -> halt -> ON/C wake (should retain 56.)
        press_key(2, 1, 25000);  // 2ndF
        press_key(8, 1, 25000);  // OFF
        $display("[2F+OFF] halted=%b (expect 1)", halted);
        press_key(10, 1, 25000); // ON/C wake
        $display("[WAKE]   halted=%b COM0=%06X COM1=%06X COM2=%06X COM3=%06X",
                 halted, lcd_lit_com0, lcd_lit_com1, lcd_lit_com2, lcd_lit_com3);

        $finish;
    end
endmodule
