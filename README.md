# retro_sharp506
Retro an old-school calculator, using LED and mechanical keyboard — plus full silicon-level digital preservation of the 1985 **LI3301A** calculator IC.

## Part 1: Hardware Build (LED Display & Mechanical Keypad)
For several years, I was seeking a scientific calculator with a big screen and mechanical keyboard, so I built a retro one powered by a real vintage calculator ASIC.

![](https://i.postimg.cc/0rZ6tzN7/IMG-8854.jpg)
[Full image](https://postimg.cc/0rZ6tzN7)

![](https://i.postimg.cc/KRz1CmKw/IMG-8855.jpg)
[Full image](https://postimg.cc/KRz1CmKw)

![](https://i.postimg.cc/crbvSPwH/IMG-8856.jpg)
[Full image](https://postimg.cc/crbvSPwH)

![](https://i.postimg.cc/rDRKFgN9/IMG-8857.jpg)
[Full image](https://postimg.cc/rDRKFgN9)

[Demo video](https://www.youtube.com/shorts/Iv_z6_ydeSI)

---

## Part 2: Silicon Die Digital Preservation (LI3301A)
To preserve the 1985 **LI3301A** chip permanently, the silicon die was decapped, imaged across both metal (`TOP`) and delayered poly/diffusion (`ST`) layers, and reverse-engineered into open preservation artifacts:

- **Interactive Online Die Viewer (`docs/die-viewer/`)**: Browse both `TOP` (Metal) and `ST` (Poly/Diffusion) layers with smooth cross-fade blending, pan/zoom, micron coordinate readout, and toggleable parsed overlays (47 bond pads, functional blocks, and 60 extracted transistor subsystems across 19,060 devices).
  - Ready for GitHub Pages (`/docs`) out of the box (29.5 MB dual-layer WebP pyramid) — see [`docs/die-viewer/HOSTING.md`](docs/die-viewer/HOSTING.md).
- **Cycle-Accurate Win32 C Simulator (`simulator/`)**: Pure hardware-level execution with zero `<math.h>`, restored unbranded faceplate, replaceable external `logo.png`, external ROM loader, ROM-bound state persistence, and a collapsible live hardware inspector (click the top faceplate area).
- **Synthesizable Verilog-2001 RTL (`rtl/`)**: Drop-in FPGA core (`li3301a_cpu.v` + `li3301a_rom.v` + testbench) fitting in ~350–550 LUT4s + BRAM.
- **Instruction & Architecture Manual ([`docs/LI3301A_Instruction_Manual.pdf`](docs/LI3301A_Instruction_Manual.pdf))**: Complete user manual, silicon hardware architecture block diagram, and ISA reference (brand-free and ROM-free).
- **Preserved 4 KB Masked ROM Archive**: Archived separately on the Internet Archive at https://archive.org/details/li3301a_rom (`4096 bytes`, CRC32 `B88AF670`, SHA-256 `afa5ba0931ead4895b81ab1a44c3ffa4109e415b9602f82eb6c633b10a0e368d`).

### Legal & Preservation Notice
*This is a non-commercial educational and historical preservation project. No proprietary ROM binaries or third-party trademarks are distributed in this GitHub repository; users can obtain the preserved 4,096-byte ROM from the Internet Archive (https://archive.org/details/li3301a_rom) or supply their own dump (`li3301a.rom` / `li3301a_rom.hex`) and optional custom `logo.png`. Any brand names mentioned are trademarks of their respective owners and are used purely for historical identification.*
