# Retro 506 firmware for STM32F103C8T6

This bare-metal C firmware targets the [Retro 506 v1.3C mainboard](../../sch/retro_506_mcu/README.md) and also supports the earlier v1.2B board. It uses the STM32F1 registers directly. The HSE crystal (Y1) must match the PLL settings in both the [bootloader](boot.c) and the [application](main.c) to produce the 72 MHz system clock and 48 MHz USB clock. The RTC uses a 32.768 kHz LSE.

A board with a valid LI3301A ROM can run the calculator or show the time. Without a ROM, it starts as a clock. Both configurations support the USB numeric keypad, serial commands, [WebHID settings](#webhid-settings) and [firmware recovery](#update-and-recovery).

## Build

Run the commands from this directory with Python 3.10 or later. The tested toolchain is Clang 22 with LLD, `llvm-objcopy` and `llvm-size` on `PATH`. The script selects the Arm GNU Toolchain if available. If that toolchain produces a loader larger than 3 KiB, the link fails. In that case use the tested Clang toolchain. The native tests also require a host GCC.

To build and test the clock, USB interfaces and other peripherals without a ROM, run

```sh
python build.py --test
```

This produces `build/clock.bin`. For a full calculator image, supply your own 4,096-byte ROM. Replace the path below with its local path if needed.

```sh
python build.py --test --rom build/li3301a.rom
```

This produces `build/calculator.bin`. The repository excludes the ROM. The build checks the [documented SHA-256 digest](../../../README.md), and the application verifies the ROM CRC32 at startup. Omit `--test` to build without running the tests.

| Output | Use |
|---|---|
| `build/clock.bin` or `build/calculator.bin` | Full 64 KiB image for initial programming over SWD |
| `build/boot.bin` | Standalone HID loader |
| `build/retro506.r506` | Application update for WebHID. Both builds generate the same package with the same source and toolchain. |

Use `--version 1.2.3` to specify the version. The build extracts the embedded parts of the [simulator core](../../../simulator/li3301a_core.h) into a temporary header. It removes desktop file loading and the trace buffer from that copy. Keep the extraction logic in [build.py](build.py) in sync with changes to the core's functions and data structures.

## First installation

1. Before connecting to a computer USB port, follow the board instructions for R13. Inserting the battery powers the board. Use a 3.3 V SWD probe. Starting at the square pad, the J1 pins are VTref, SWDIO, SWCLK and GND. The revised header omits NRST.
2. **Back up any existing firmware and ROM.** Programming a full image overwrites all 64 KiB, including the last four ROM pages. Write the generated `.bin` at `0x08000000` over SWD and verify the contents. The packaging step adds boot metadata that the application ELF lacks. Subsequent standard updates use USB.
3. Connect via USB CDC or the J3 debug port. Send `STATUS` and look for `ROM=1` on a calculator build. If the response includes `S1=1 CLOCK`, send `CALC` to switch immediately. Set S1 low to start in calculator mode on the next boot.
4. Set the clock on first use or after complete power loss. Send `TIME 09:30:00` and read it back with `TIME`, or sync from the WebHID page.
5. Compare `BRIGHT 25` and `BRIGHT 100`. If the optional buzzer is fitted, `BEEP` should produce a tone for about 100 ms. Without a buzzer, check for a 4 kHz signal with a 50% duty cycle on the MCU side of R21.

## WebHID settings

Run `python serve_webhid.py` and open [the local control page](http://127.0.0.1:8765/) in desktop Chrome or Edge. Refresh any tab that still has the previous version. Click **Connect device** and select **Retro 506**.

- **Brightness** has 20 levels from 5% to 100% in 5% steps, both on the device and on the page. Release the slider to save.
- **Device time** uses `HH-MM-SS` on the page and on the display. Both separators stay lit while you edit the time. For a manual change, choose the UTC offset and click **Set zone** before entering local time and clicking **Set time**.
- **Time zone** accepts whole hours from UTC−12 to UTC+14. Changing the zone alone converts the displayed time and wraps across midnight. The RTC keeps UTC. The menu, serial port and HID snapshot report local time. When upgrading from firmware without zone support, the device starts at UTC+00 and preserves the displayed time.
- **Sync with computer** sets the time and whole-hour offset. If the computer uses a fractional offset, the page keeps the device zone, converts the time to that zone and shows a notice. The device uses a fixed offset. Sync again after daylight saving changes.

Backup registers DR2 and DR3 retain brightness and time zone through resets and normal HID updates while the battery supplies power. After complete power loss, brightness returns to 75%, the zone returns to UTC+00 and the clock needs to be set again.

### On-device menu

Wake the board with **ON/C** if necessary. In calculator, clock or keypad mode, **hold 2F for about 1.2 seconds** and release it when `br` appears. The menu pauses calculation and keyboard output. WebHID also pauses remote changes while the menu is open.

Tap **2F** or **×** to move forward and **÷** to go back. Press **+** or **−** to adjust a value. Hold the key to repeat. Press **=** to save and exit. **CE**, **ON/C**, moving S1 or 60 seconds of inactivity cancels the changes. **OFF** cancels and puts the board to sleep.

| Display | Action |
|---|---|
| `br` | Preview brightness in 5% steps. If the previous value falls between steps, the first press moves to the next step in that direction. Low battery limits actual brightness to 25%. |
| `UtC` | Change the offset by one hour per step. Negative offsets show a minus sign. |
| Hours, minutes, seconds | Each page blinks the selected pair of digits. Each field wraps independently. Press **=** to write the edited time to the RTC. |
| `SYnC` | Keep the WebHID page connected and press **=**. A successful sync also saves brightness and keypad settings, then exits. If no reply arrives in about six seconds, `no PC` appears. Retry or move to another item. |
| `PC ON` / `PC OFF` | Press **÷** from `br` to jump here. Press **+** for ON or **−** for OFF and **=** to confirm. The seven-segment display renders ON as `On`. The keypad defaults to OFF after reset. Clock sync, WebHID controls and updates remain available. |

In calculator mode, tapping and releasing 2F invokes the ROM's second function. Press EXP next to display π. A long press opens the menu without sending 2F to the ROM. Clock and keypad modes recognize only a long press.

## Update and recovery

Start `python serve_webhid.py` in this directory. Use `--port 8766` to choose a different port. The local server serves the page assets and `build/retro506.r506` only. The browser communicates directly with the device over [WebHID](https://developer.chrome.com/docs/capabilities/hid). The server provides no USB proxy, full flash image or ROM.

1. Connect a USB data cable. On the [control page](http://127.0.0.1:8765/), click **Connect device** and select **Retro 506**. If the board is already in update mode, select **Retro 506 Loader**.
2. Open **Firmware**. Click **Use local build** or choose a trusted `.r506` file. Check the version, size and CRC32. Click **Enter update mode** if the application is running. The display goes dark and the CDC and keyboard interfaces disappear while the loader runs.
3. The browser may ask for separate permission to use **Retro 506 Loader** on the first switch. Select it, confirm the package and click **Write firmware**. Keep the board powered. The loader verifies flash and restarts. The page reconnects and checks the MCU identity, version, size and CRC32. Select **Retro 506** again if prompted.
4. If an update stops, reconnect to **Retro 506 Loader** and write the entire package again. The MCU stays in the loader if the application has no valid marker or fails the length, vector or CRC32 checks.
5. If an application passes verification but stops responding, hold **CE** (K38, PA1 / PB15) while resetting the MCU or cycling all power. Release CE when the loader appears. With a battery installed, reconnecting USB alone leaves the MCU running.

**The first write erases the first page of the current application.** There is one application slot and no rollback copy. The replacement becomes bootable only after a successful commit. CRC32 detects accidental corruption. Packages are unsigned, so install firmware only from trusted sources. The loader accepts offsets within the application area and cannot overwrite itself through its update protocol. Hardware write protection is disabled. A full SWD erase or code running on the MCU can still modify the loader.

### Flash layout

| Address range | Size | Purpose |
|---|---:|---|
| `0x08000000–0x08000BFF` | 3 KiB | Resident HID loader, installed or replaced via SWD |
| `0x08000C00–0x0800FFFF` | 61 KiB | Contiguous application area, with no extra settings page or backup slot |
| `0x0800F000–0x0800FFFF` | 4 KiB | Last four pages of the application area. The calculator reserves these for the LI3301A ROM, leaving 57 KiB for code and data. |

A custom application can use all 61 KiB. Link it at `0x08000C00` with an 8-byte-aligned initial MSP within the 20 KiB SRAM or at its upper boundary. Point the reset vector to Thumb code inside the application. Leave vector table words 7 through 10 (zero-based) at zero or all ones. Package the binary with

```sh
python build.py --pack app.bin --version 2.0.0 --out build/custom
```

A package larger than 57 KiB of application data overlaps the ROM. The page requests confirmation before writing it. If a custom application omits the control protocol, verify its startup separately and use CE to return to the loader.

### Update protocol

The application and loader expose a vendor HID collection on usage page `0xFF00`, usage 1. IN and OUT reports are 64 bytes each without a report ID. The browser calls `sendReport(0, bytes)` and waits for `inputreport` before issuing another request. All multibyte integers are little-endian.

- **Request.** The eight-byte header contains `0xA5`, the opcode, payload length, a zero byte and a 32-bit relative offset. Up to 56 data bytes follow.
- **Opcodes.** 1 queries the device, 2 starts an update, 3 writes data, 4 commits, 5 cancels, 6 enters the loader and 7 starts a valid application. Opcode 6 carries the ASCII string `R506HID2`. The application sets the first SRAM word and requests a software reset to enter the independent loader. Only the loader accepts flash writes.
- **Package.** The first 28 bytes of the `.r506` file form the start payload. They contain the eight-byte `R506HID2` identifier, base address, size, version, image CRC32 and CRC32 of the first 24 header bytes. The application follows.
- **Write and commit.** Use four-byte-aligned offsets and lengths. Each block must stay within a single 1 KiB page. The first block must contain at least 44 bytes. Check the acknowledged offset after each write. The four reserved vector words store size, version, CRC32 and the `R506` marker. The image CRC32 skips bytes 36 through 43, which contain the CRC and marker. The loader writes the marker last.
- **Reply.** The first byte is `0x5A`, followed by the opcode, status (zero for success), loader flag, next offset, version, CRC32, size, flags, base and capacity. Offset 32 holds the eight-byte protocol identifier. Offset 40 holds the 12-byte MCU ID. See [protocol.js](webhid/protocol.js) and [image.h](image.h) for validation details.

## USB keypad and HID control

The application exposes CDC on interfaces 0 and 1, a standard keyboard on interface 2 and vendor HID on interface 3. Windows uses its built-in drivers. The application and loader use the test IDs [1209:0001](https://pid.codes/1209/0001/) and [1209:0002](https://pid.codes/1209/0002/), respectively. Replace these IDs before distribution. The page checks the product name and usage, then compares the MCU ID before and after each update.

### Using the keypad

The keypad starts off after every reset. Use the **Numeric keypad** switch on the page, the `PC` menu, or the `HID ON` command over USB or serial. In clock mode with USB connected, you can also hold K1 for about 1.2 seconds. Release all keys to begin typing. The display shows `PC` and local calculation pauses.

- The dot beside **P** flashes for 120 ms when the USB host acknowledges a changed report containing a valid key. The dot beside **C** stays on when the host reports Num Lock enabled.
- With Num Lock on, digits and the decimal point use keypad codes. With Num Lock off or unknown, they use the main keyboard digit and period codes to avoid navigation and Delete. An LED change during a held key does not repeat the digit. Only an explicit K2 press toggles Num Lock.
- The four arithmetic operators use keypad codes. **=** sends keypad Enter and **CE** sends Backspace.
- Press **ON/C** or send `HID OFF` to exit. Changing S1, selecting clock or calculator mode, USB suspend, unplugging USB and resetting the board also disable the keypad.

To test input, click **Key test** or focus a text editor and press `123.45` on the board. The test field displays characters delivered by the operating system, including input from other keyboards. It clears when you leave keypad mode or disconnect the page.

**If P flashes but a Remote Desktop window receives no digits**, connect USB to the computer running the Remote Desktop client. Re-enable PC mode, try a local text editor, then focus the remote window. A keyboard plugged into the remote host normally belongs to its physical console. WebHID can still communicate with the control interface from the remote session. If the board must remain on the host, test at its physical console. See [Microsoft's console and remote terminal guide](https://learn.microsoft.com/en-us/windows/win32/termserv/consoles-vs-terminals).

### Control reports

The vendor HID interface accepts the same commands as the serial port. Each output report carries one ASCII command of up to 39 bytes, padded with zeros to 64 bytes. Reading feature report 0 returns a 32-byte snapshot.

| Byte offsets | Contents |
|---|---|
| 0 | Format version 1 |
| 1 | Bits 0–7 indicate clock mode, ROM present, RTC ready, low battery, S1 high, keypad active, menu open and clock sync requested |
| 2–3 | Battery millivolts |
| 4 | Brightness percentage |
| 5 | Keyboard LED state |
| 6–8 | Local hours, minutes and seconds |
| 9–18 | Key matrix columns |
| 19–31 | Display buffer |

The optional [hid_ctl.py](hid_ctl.py) utility uses the Python `hidapi` package. The browser page works independently of this package. Typical commands include

```sh
python hid_ctl.py INFO
python hid_ctl.py SNAPSHOT
python hid_ctl.py HID OFF
python hid_ctl.py --loader INFO
```

## Board operation

### Mode switch and sleep

S1.2 connects to PB4. Moving S1 toward pin 1 grounds the input and selects calculator mode. Moving it toward pin 3 pulls it to 3.3 V through R25 and selects clock mode. The firmware reads S1 at startup and debounces changes for about 25 ms. Without a valid ROM, both positions select the clock. `STATUS` still reports the switch level.

With a valid ROM, hold ON/C for about one second or send `CLOCK` or `CALC` for a temporary change. Moving S1 overrides that selection. ON/C may clear the current entry, so use S1 to switch without pressing ON/C. Without a ROM, holding ON/C cycles brightness in 5% steps.

OFF puts the board into Stop mode. With USB unplugged, the board also sleeps after about 120 seconds of inactivity. Stop mode retains SRAM and the RTC and turns off display power. Press ON/C, move S1 or connect USB to wake the board. Pressing OFF with USB attached disconnects the data interface until wake. The calculator ROM's own display timeout leaves USB active. Press ON/C or send `CALC` to wake the calculator. S1 leaves the battery connected. Removing the battery or tripping its protection circuit can reset the clock.

### Battery, display and buzzer

The low-battery warning starts at 3.40 V and clears at 3.50 V. A minus sign blinks on the left in clock mode. The firmware limits brightness to 25% while the warning is active. The thresholds are provisional. Readings assume a nominal 1.20 V internal reference and a 1:1 divider. Calibrate the first board with a multimeter.

PB3 enables U4 to connect the cell to two 47 kΩ resistors during measurements. Sampling starts at boot and wake, then repeats every five seconds. After a 25 ms delay for C17 to settle, the ADC reads PB1 and the internal reference. Both U4 and the ADC turn off before Stop mode.

On v1.3C, a 0 Ω R26 can replace U4. **Fit only one of U4 and R26.** The bypass works with the same firmware but draws about 39–45 µA through the divider in standby at 3.7–4.2 V.

TIM1 generates active-low PWM with a blanking interval before each scan position. SPI1 shifts out the segment pattern, then the high and low COM selection bytes. The 13 positions include signs and status indicators. TIM2 channel 1 drives the optional buzzer, which starts silent.

## USB CDC and debug serial commands

J3 pins from pin 1 are GND, TXD and RXD. Use 115200 baud, 8N1. USB CDC accepts the same text commands. Send uppercase ASCII terminated by CR or LF. Wait for each response before sending the next command.

| Command | Response or effect |
|---|---|
| `STATUS` | Battery millivolts, low-battery flag, target brightness, ROM and RTC status, S1 level and current mode |
| `TIME` | Local time in 24-hour `HH:MM:SS` format |
| `TIME 14:05:09` | Set local time from 00:00:00 to 23:59:59 |
| `TZ`, `TZ +08`, `TZ -08` | Read or set the UTC offset from −12 to +14. Include the sign and two hour digits. |
| `SYNC 14:05:09 +08` | Set local time and whole-hour offset together after validating both fields |
| `PCSYNC 14:05:09 +08` | Reply to a pending `SYnC` menu request. The WebHID page normally sends this automatically. |
| `BRIGHT 0` through `BRIGHT 100` | Set target brightness. Values below 5% are clamped to 5%, including older saved values. OFF and sleep can still blank the display. |
| `BEEP` | Play one 4 kHz tone |
| `KEYS` | Ten hex digits for COL1 through COL10. Bits 0–3 represent ROW1 through ROW4. A set bit indicates a pressed key. |
| `CLOCK` | Show the clock |
| `CALC` | Select calculator mode with a valid ROM or wake the calculator after its display timeout |
| `HID` | Report keypad state, USB configuration, Num Lock, total keyboard acknowledgments (`ACK`) and acknowledged changes containing valid keys (`DATA`). DATA excludes empty reports, idle repeats and rollover errors. |
| `HID ON` / `HID OFF` | Enable or disable the numeric keypad |

Successful changes return `OK`. An unknown command, invalid argument or incompatible device state returns `ERR`. USART1 interrupts buffer complete commands. The USB CDC receiver checks the packet length again before parsing. For USB problems, check the battery, the 3.3 V rail, VBUS detection, the D+ pull-up and the HSE oscillator.

## Verification

- **Host tests.** `build.py --test` exercises mode debounce, sample timing, counter wraparound, all 40 keys, 96 LCD mapping bits, Stop and wake, 13-position scanning, PWM, midnight rollover, time zones, saving and canceling settings, USB descriptors, key mapping, report parsing and application image validation. Adding `--rom` tests automatic display timeout, wake, 2F followed by EXP for π and a long 2F press that preserves calculator state.
- **Calculator and board.** The embedded core passed the simulator's 19 ROM checks with ROM CRC32 `B88AF670`. Board tests covered 64 KiB flash readback, USART1 and USB CDC in both modes. Simulated key events over SWD and display-buffer checks verified `1+2=3`, `7×8=56` and ON/C clear. Physical key response, display wiring order and current consumption need separate measurements.
- **Recovery.** An update interrupted after 1,136 bytes returned to the loader after reset and could restart over HID. Corrupting application data caused CRC verification to fail and left the valid marker erased. The same JavaScript protocol used by the page completed a hardware update through a local HID test transport. Full flash readback matched the image. Edge tests used a simulated device. The browser's native device picker requires manual selection.
- **v1.2.0.** Hardware tests covered all 27 offsets, midnight rollover, invalid arguments, computer sync, brightness readback and retention of the RTC, offset and brightness across reset. SWD tests covered 2F, π, menu entry, brightness preview and timeout cancellation. Edge tests covered settings, device-initiated sync and firmware updates.
- **v1.2.3.** A hardware HID update passed the 64 KiB readback check. SWD verified the `PC On` and `PC OFF` display buffers. The host acknowledged all-keys-up reports on entry and exit. Tests covered all 40 matrix positions with Num Lock on and off, LED changes while a key was held, release and ON/C exit. The Windows HID parser decoded 76 test reports offline using the board's keyboard descriptor. To check the physical input path, type into **Key test** and compare the `DATA` counter from `python hid_ctl.py HID` before and after typing.
