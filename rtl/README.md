# LI3301A Synthesizable Verilog-2001 RTL

Cycle-accurate Verilog-2001 RTL implementation of the 1985 **LI3301A** 4-bit scientific calculator MCU.

## Files
- `li3301a_cpu.v` — Synthesizable MCU core (63-state LFSR PC, 4×12-bit stack, 4-bit active-low BCD ALU, dual-bank 256×4 SRAM, 10×4 keyboard scanner, 28-pin LCD driver, `0xFD` STOP with SRAM retention).
- `li3301a_rom.v` — Parameterized 4,096×8-bit ROM wrapper (`$readmemh`).
- `li3301a_tb.v` — Self-checking testbench with 40-key switch matrix.

## Running Simulation
Download the preserved 4,096-byte ROM from the Internet Archive (https://archive.org/details/li3301a_rom, CRC32 `B88AF670`) or provide your own `li3301a_rom.hex` (one hex byte per line) in this folder, then run:
```bash
iverilog -o li3301a_tb.vvp li3301a_rom.v li3301a_cpu.v li3301a_tb.v
vvp li3301a_tb.vvp
```

## LUT4 FPGA Resource Estimate
- **Core CPU + Peripherals**: ~320–480 LUT4s, ~155–250 FFs.
- **With synchronous BRAM ROM & RAM**: fits comfortably on a Lattice iCE40HX1K (~40% LUT4, 9 EBR), Gowin GW1N-1 (~40% LUT4, 3 BSRAM), or Intel Cyclone IV EP4CE6 (~8% LEs, 5 M9K).
