# retro_sharp506

Retro 506 pairs a large LED display with a mechanical keypad. The original build uses the **LI3301A**, a scientific calculator IC from 1985. The STM32 version shares its LI3301A CPU core with the desktop simulator. This repository also documents the original silicon, down to the transistor level.

[Enclosure and print files](#enclosure-and-print-files) · [3D assembly viewer](https://geekvan007.github.io/retro_sharp506/assembly/) · [STM32 firmware](#part-3-stm32-firmware-and-webhid) · [WebHID controls and recovery](#webhid-controls-and-recovery) · [ATE tests](#li3301a-factory-tests-ate)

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

### Enclosure and print files

The two-piece enclosure measures **151 × 186 × 50.4 mm** and uses the same mounting points on the v1.1, v1.2 and v1.3C mainboards. Four M2.5 screws pass through the lower shell and the mainboard into brass inserts in the upper shell.

![Render of the Retro 506 with a translucent blue upper shell, a dark base and a tilted LED display](cad/enclosure/assembled.jpg)

Print one of each shell and bracket at **100% scale**. All STL dimensions are in millimeters. The two brackets are mirror images, each oriented with its flat base at Z = 0.

Before printing both shells, use the rear test pieces to check your USB-C plug, the power switch and the two charging indicators. The [rear view](cad/enclosure/rear.jpg) shows how they line up.

| Part | Files |
|---|---|
| Enclosure | [Upper shell (STL)](cad/enclosure/upper.stl) · [Lower shell (STL)](cad/enclosure/lower.stl) |
| LED board brackets | [Left bracket (STL)](cad/left_bracket_v1.1.stl) · [Right bracket (STL)](cad/right_bracket_v1.1.stl) |
| Rear panel fit test | [Upper STL](cad/enclosure/fit-rear-upper.stl) · [Lower STL](cad/enclosure/fit-rear-lower.stl) |
| Front left corner fit test | [Upper STL](cad/enclosure/fit-left-upper.stl) · [Lower STL](cad/enclosure/fit-left-lower.stl) |
| Front right corner fit test | [Upper STL](cad/enclosure/fit-right-upper.stl) · [Lower STL](cad/enclosure/fit-right-lower.stl) |
| Brass insert sizing gauge | [STL](cad/enclosure/insert-gauge.stl) |
| Optional clear display cover | [STL](cad/enclosure/lens-optional.stl) · [DXF](cad/enclosure/lens-optional.dxf) |

#### Exploded view of the v1.3C assembly

**[Open the interactive 3D assembly online](https://geekvan007.github.io/retro_sharp506/assembly/)** to rotate the model, adjust the spacing between parts, or hide the upper shell to see how the display mounts.

The [left bracket](cad/left_bracket_v1.1.FCStd) and [right bracket](cad/right_bracket_v1.1.FCStd) hold the 1.0 mm LED board at 33.3° above the 1.2 mm mainboard. Fit the keycaps after fastening the shells.

![Exploded view of the keycaps, upper shell, LED board, two display brackets, v1.3C mainboard and lower shell](cad/enclosure/exploded/506-exploded-en.png)

[Display dimensions](cad/assembly/README.md) · [Printing and assembly guide](cad/enclosure/README.md) · [Enclosure STEP](cad/enclosure/enclosure.step) · [FreeCAD model](cad/enclosure/enclosure-usb69.FCStd) · [Exploded FreeCAD model](cad/enclosure/exploded/506-exploded.FCStd)

---

## Part 2: Silicon Die Digital Preservation (LI3301A)
To preserve the 1985 **LI3301A** chip permanently, the silicon die was decapped, imaged across both metal (`TOP`) and delayered poly/diffusion (`ST`) layers, and reverse-engineered into open preservation artifacts:

- **Interactive Online Die Viewer (`docs/die-viewer/`)**: Browse both `TOP` (Metal) and `ST` (Poly/Diffusion) layers with smooth cross-fade blending, pan/zoom, micron coordinate readout, and toggleable parsed overlays (47 bond pads, functional blocks, and 60 extracted transistor subsystems across 19,060 devices).
  - Ready for GitHub Pages (`/docs`) out of the box (29.5 MB dual-layer WebP pyramid) — see [`docs/die-viewer/HOSTING.md`](docs/die-viewer/HOSTING.md).
- **Cycle-Accurate Win32 C Simulator (`simulator/`)**: Pure hardware-level execution with zero `<math.h>`, restored unbranded faceplate, replaceable external `logo.png`, external ROM loader, ROM-bound state persistence, and a collapsible live hardware inspector (click the top faceplate area).
- **Synthesizable Verilog-2001 RTL (`rtl/`)**: Drop-in FPGA core (`li3301a_cpu.v` + `li3301a_rom.v` + testbench) fitting in ~350–550 LUT4s + BRAM.
- **Instruction & Architecture Manual ([`docs/LI3301A_Instruction_Manual.pdf`](docs/LI3301A_Instruction_Manual.pdf))**: Complete user manual, silicon hardware architecture block diagram, and ISA reference (brand-free and ROM-free).
- **Preserved 4 KB Masked ROM Archive**: Archived separately on the Internet Archive at https://archive.org/details/li3301a_rom (`4096 bytes`, CRC32 `B88AF670`, SHA-256 `afa5ba0931ead4895b81ab1a44c3ffa4109e415b9602f82eb6c633b10a0e368d`).

### LI3301A factory tests (ATE)

The [C simulator](simulator/li3301a_core.h) and [Verilog CPU](rtl/li3301a_cpu.v) both model the factory interface for automated test equipment (ATE). The `COL1_NOE` and `COL1` signals select how the chip uses the eight lines COL3–COL10.

| COL1_NOE | COL1 | Mode |
|---|---|---|
| 0 | Either | Normal operation. The CPU fetches instructions from the internal ROM. |
| 1 | 0 | ROM readout. The chip drives each fetched ROM byte onto COL3–COL10. |
| 1 | 1 | External instruction mode. The CPU executes the byte supplied on COL3–COL10. |

The [ATE test program](simulator/li3301a_ate_test.c) runs five suites against the C core. They check ROM readout, arithmetic and carry operations, both SRAM banks, all four LCD commons, and keyboard scanning with STOP and wake. The [RTL testbench](rtl/li3301a_tb.v) connects the same signals and keeps them in normal mode for its calculator regression tests.

To run the five suites without a physical board, place your own 4,096-byte ROM at `simulator/li3301a.rom` and run these commands from the repository root with GCC.

```sh
cd simulator
gcc -std=c11 -O2 li3301a_ate_test.c -o ate_test.exe
./ate_test.exe li3301a.rom
```

A successful run reports `PASSED (5/5 SUITES)` and exits with status zero.

---

## Part 3: STM32 Firmware and WebHID

The [Retro 506 v1.3C mainboard](hw/sch/retro_506_mcu/README.md) runs [bare-metal STM32F103C8T6 firmware](hw/firmware/stm32f103/README.md). With a valid LI3301A ROM, switch S1 selects the calculator or the clock. Without a ROM, the board starts as a clock. Both builds support USB serial commands and a USB numeric keypad. In v1.2.15 and later, the keypad starts automatically when a computer connects in clock mode.

Follow the [toolchain setup](hw/firmware/stm32f103/README.md#build), then run the following commands from the repository root to build and test the clock without a ROM.

```sh
cd hw/firmware/stm32f103
python build.py --test
```

For the calculator, run `python build.py --test --rom ../../../simulator/li3301a.rom` from the firmware directory. The [first installation](hw/firmware/stm32f103/README.md#first-installation) uses SWD and the full `build/clock.bin` or `build/calculator.bin` image. Back up any existing ROM first. A full flash write replaces the entire 64 KiB.

### WebHID controls and recovery

**[Device controls](https://geekvan007.github.io/retro_sharp506/webhid/)** · **[Quick updater](https://geekvan007.github.io/retro_sharp506/firmware/)** · [Install v1.2.22](https://geekvan007.github.io/retro_sharp506/firmware/?version=1.2.22)

| Firmware | Download | Use |
|---|---|---|
| v1.2.22 | [Latest test package](https://geekvan007.github.io/retro_sharp506/firmware/retro506-v1.2.22.r506) | Default on both pages. Checks for lost USB power after unplugging a computer or charger. See the [battery test](https://geekvan007.github.io/retro_sharp506/webhid/?version=1.2.22#powerTest). |
| v1.2.21 | [Wake diagnostics](https://geekvan007.github.io/retro_sharp506/firmware/retro506-v1.2.21.r506) | Includes two calculator save slots, ON/C wake checks and a standby report. |
| v1.2.18 | [PC keys](https://geekvan007.github.io/retro_sharp506/firmware/retro506-v1.2.18.r506) | Keeps the clock visible in automatic PC mode and adds lock indicators, media controls, key sound and saved settings. |
| v1.2.9 | [Stable package](https://geekvan007.github.io/retro_sharp506/firmware/retro506-v1.2.9.r506) | Previous stable version |
| v1.2.10 | [Power test package](https://geekvan007.github.io/retro_sharp506/firmware/retro506-v1.2.10.r506) | Battery calculator mode drops to 12 MHz while waiting for input and returns to 72 MHz on key activity |
| v1.2.12 | [Wake test package](https://geekvan007.github.io/retro_sharp506/firmware/retro506-v1.2.12.r506) | Adds separate calculator and clock timers. Press ON/C once after a calculator timeout to resume, then release and press again to clear. |

The hosted updater works with the 3 KiB R506HID2 loader on Retro 506 v1.2B and v1.3C. It preserves the installed calculator ROM. Set S1 to clock mode before connecting in desktop Chrome or Edge. Allow **Retro 506 Loader** when prompted. In calculator mode the USB connection can fail to return after a verified write. Wait 45 seconds, keep the battery connected, unplug USB for 10 seconds, then reconnect and verify the version before considering another write.

On v1.2.12 or later, open **Settings → Auto power off** in [Device controls](https://geekvan007.github.io/retro_sharp506/webhid/?version=1.2.22). Choose 1–999 minutes or **Never** for each mode and click **Save timers**. Both start at 2 minutes and apply only on battery. On the board, hold **2F** until `br` appears. Press **÷** twice for `CLoC` (clock) or three times for `CALC` (calculator). Enter minutes or **0** to disable the selected timer, then press **=** to save.

In v1.2.18 and later, K1, K2 and x² toggle Caps Lock, Num Lock and Scroll Lock. Their indicators run from top to bottom on the LED board. M+ lowers the volume and RM raises it. Open the **PC key map** in Device controls to see the full layout. The **Firmware** tab also supports [running a trusted program in RAM](hw/firmware/stm32f103/README.md#run-a-trusted-sram-program).

Use **Device controls** to adjust brightness, sync the clock, test the keypad or install a package. To measure battery current on v1.2.10 or later, finish the update, disconnect USB, SWD and UART, and move S1 to calculator mode. Compare at the same brightness and with the same digits displayed. Reconnecting USB restores 72 MHz. The **Last battery clock** field reports the last speed sampled before reconnecting.

To run the controls on a local server, follow these steps.

Run `python serve_webhid.py` from `hw/firmware/stm32f103`. Open [the local WebHID page](http://127.0.0.1:8765/) in desktop Chrome or Edge, click **Connect device** and select **Retro 506**.

- **Settings** lets you adjust brightness from 5% to 100% in 5% steps, select a whole-hour offset from UTC−12 to UTC+14, sync the clock with your computer and test the numeric keypad. On the board, hold **2F** for 1.2 seconds to open the [settings menu](hw/firmware/stm32f103/README.md#on-device-menu). Select `PC ON` to enable the keypad.
- **Firmware** installs `build/retro506.r506` over USB. The standard package updates the application and preserves the ROM on the board.
- **Recovery** uses a resident 3 KiB HID loader. If a write stops, reconnect to **Retro 506 Loader** and write the complete package again. If the application is unresponsive, hold **CE** while resetting the MCU to force loader mode.

See the [update and recovery guide](hw/firmware/stm32f103/README.md#update-and-recovery) for the flash layout and recovery steps, or browse the [WebHID source](hw/firmware/stm32f103/webhid/).

---

## Legal & Preservation Notice
*This is a non-commercial educational and historical preservation project. No proprietary ROM binaries or third-party trademarks are distributed in this GitHub repository; users can obtain the preserved 4,096-byte ROM from the Internet Archive (https://archive.org/details/li3301a_rom) or supply their own dump (`li3301a.rom` / `li3301a_rom.hex`) and optional custom `logo.png`. Any brand names mentioned are trademarks of their respective owners and are used purely for historical identification.*
