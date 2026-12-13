# LI3301A Cycle-Accurate Desktop Simulator (Win32 C)

Pure hardware-level, cycle-by-cycle simulator for the 1985 **LI3301A** 4-bit scientific calculator IC.
Contains **zero** `<math.h>` or high-level floating-point math emulation—every calculation executes instruction-by-instruction on the external 4,096-byte ROM.

## Files Included
- `li3301a_core.h` — Cycle-accurate CPU, LFSR PC, 4×12-bit hardware stack, 4-bit active-low BCD ALU, 256×4 SRAM, 10×4 key matrix, 28-pin LCD controller, and external ROM loader.
- `li3301a_sim.c` — Win32 GUI with 4× SSAA slanted LCD rendering, collapsible live hardware inspector (click the top faceplate area above the LCD), ROM-bound automatic state persistence (`<rom_stem>.state`), and external `logo.png` overlay.
- `skin_el506.png` + `prepare_skin.py` — Restored, unbranded brushed-aluminum faceplate (`build.bat` automatically runs `prepare_skin.py` to generate `li3301a_skin.h` before compiling).
- `logo.png` — Neutral `LI3301A` transparent PNG logo (replace with any PNG of your choice; left-aligned and vertically centered automatically).
- `build.bat` — MinGW64 GCC build script (`-lgdi32 -luser32 -lgdiplus`).

## Supplying the External ROM
For copyright compliance, no proprietary ROM binary is included in this repository.
You can download the preserved 4,096-byte ROM from the Internet Archive:
- https://archive.org/details/li3301a_rom
- Size: `4096 bytes` | CRC32: `B88AF670` | SHA-256: `afa5ba0931ead4895b81ab1a44c3ffa4109e415b9602f82eb6c633b10a0e368d`

Place `li3301a.rom` (or `li3301a_rom.bin` / `li3301a_rom.hex`) in the working directory, or pass its path on the command line:
```bat
build.bat
li3301a_sim.exe li3301a.rom
```
