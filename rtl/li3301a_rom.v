// ============================================================================
// Sharp LI3301A 4,096-Byte Masked ROM (32 rows x 128 cols)
// Synthesizable Verilog-2001
// Address format: addr[11:0] = {rom_row[4:0], rom_col[6:0]}
// ============================================================================
`timescale 1ns/1ps

module li3301a_rom #(
    parameter ROM_FILE = "li3301a_rom.hex"
) (
    input  wire [11:0] addr,
    output wire [7:0]  data
);
    reg [7:0] mem [0:4095];

    initial begin
        $readmemh(ROM_FILE, mem);
    end

    assign data = mem[addr];
endmodule
