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

The default version is 1.2.6. Use `--version` to override it. The build extracts the embedded parts of the [simulator core](../../../simulator/li3301a_core.h) into a temporary header. It removes desktop file loading and the trace buffer from that copy. Keep the extraction logic in [build.py](build.py) in sync with changes to the core's functions and data structures.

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
- **Auto power off** (v1.2.11 and later) lets you choose 1–999 minutes or **Never** independently for Calculator and Clock. Click **Save timers** to store and verify both. Leaving the board menu refreshes the page with the saved settings.
- **Time zone** accepts whole hours from UTC−12 to UTC+14. Changing the zone alone converts the displayed time and wraps across midnight. The RTC keeps UTC. The menu, serial port and HID snapshot report local time. When upgrading from firmware without zone support, the device starts at UTC+00 and preserves the displayed time.
- **Sync with computer** sets the time and whole-hour offset. If the computer uses a fractional offset, the page keeps the device zone, converts the time to that zone and shows a notice. The device uses a fixed offset. Sync again after daylight saving changes.

On v1.2.15, brightness, UTC offset, key sound and both timers survive power loss in Flash. The RTC still needs backup power. Versions up to v1.2.14 use backup registers DR2–DR3 for brightness and zone. From v1.2.11, DR4–DR7 hold the timers. v1.2.15 mirrors those registers for downgrade compatibility. Without a saved value the defaults are 75% brightness, UTC+00, two minutes per mode and muted keys.

### On-device menu

Wake the board with **ON/C** if necessary. In calculator, clock or keypad mode, **hold 2F for about 1.2 seconds** and release it when `br` appears. The menu pauses calculation and keyboard output. WebHID also pauses remote changes while the menu is open.

Tap **2F** or **×** to move forward and **÷** to go back. Press **+** or **−** to adjust a value. Hold the key to repeat. Press **=** to save and exit. **CE**, **ON/C**, moving S1 or 60 seconds of inactivity cancels the changes. **OFF** cancels and puts the board to sleep.

| Display | Action |
|---|---|
| `br` | Preview brightness in 5% steps. If the previous value falls between steps, the first press moves to the next step in that direction. Low battery limits actual brightness to 25%. |
| `UtC` | Change the offset by one hour per step. Negative offsets show a minus sign. |
| Hours, minutes, seconds | Each page blinks the selected pair of digits. Each field wraps independently. Press **=** to write the edited time to the RTC. |
| `SYnC` | Keep the WebHID page connected and press **=**. A successful sync also saves pending brightness, timer and keypad changes, then exits. If no reply arrives in about six seconds, `no PC` appears. Retry or move to another item. |
| `CALC` | Calculator auto-off in minutes (v1.2.11+). Press **÷** three times from `br`. Enter 1–999 with the number keys, or **0** for OFF. You can also use **+** and **−**. |
| `CLoC` | Clock auto-off in minutes (v1.2.11+). Press **÷** twice from `br`. Use the same controls as for `CALC`. Press **=** to save both. |
| `bEEP` | v1.2.15+. Press **÷** four times from `br`, then **+** for ON or **−** for OFF and **=** to save. |
| `PC ON` / `PC OFF` | Press **÷** from `br` to jump here. Press **+** for ON or **−** for OFF and **=** to confirm. The seven-segment display renders ON as `On`. On v1.2.15 the keypad activates automatically in clock mode after USB configuration. Clock sync, WebHID controls and updates remain available. |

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
| `0x08000C00–0x0800DFFF` | 53 KiB | Standard application from v1.2.19 |
| `0x0800E000–0x0800E7FF` | 2 KiB | Two rotating calculator save pages. Part of the application area through v1.2.18. |
| `0x0800E800–0x0800EFFF` | 2 KiB | Two rotating settings pages from v1.2.15 |
| `0x0800F000–0x0800FFFF` | 4 KiB | LI3301A ROM. Through v1.2.14 the standard application may use 57 KiB before this region. |

A custom application can use all 61 KiB. Link it at `0x08000C00` with an 8-byte-aligned initial MSP within the 20 KiB SRAM or at its upper boundary. Point the reset vector to Thumb code inside the application. Leave vector table words 7 through 10 (zero-based) at zero or all ones. Package the binary with

```sh
python build.py --pack app.bin --version 2.0.0 --out build/custom
```

A custom package larger than 55 KiB overlaps the settings pages. Above 57 KiB it also overlaps the ROM. The page requests confirmation before writing it. If a custom application omits the control protocol, verify its startup separately and use CE to return to the loader.

### Update protocol

The application and loader expose a vendor HID collection on usage page `0xFF00`, usage 1. IN and OUT reports are 64 bytes each without a report ID. The browser calls `sendReport(0, bytes)` and waits for `inputreport` before issuing another request. All multibyte integers are little-endian.

- **Request.** The eight-byte header contains `0xA5`, the opcode, payload length, a zero byte and a 32-bit relative offset. Up to 56 data bytes follow.
- **Opcodes.** 1 queries the device, 2 starts an update, 3 writes data, 4 commits, 5 cancels, 6 enters the loader and 7 starts a valid application. Opcode 6 carries the ASCII string `R506HID2`. The application sets the first SRAM word and requests a software reset to enter the independent loader. Only the loader accepts application image writes.
- **Package.** The first 28 bytes of the `.r506` file form the start payload. They contain the eight-byte `R506HID2` identifier, base address, size, version, image CRC32 and CRC32 of the first 24 header bytes. The application follows.
- **Write and commit.** Use four-byte-aligned offsets and lengths. Each block must stay within a single 1 KiB page. The first block must contain at least 44 bytes. Check the acknowledged offset after each write. The four reserved vector words store size, version, CRC32 and the `R506` marker. The image CRC32 skips bytes 36 through 43, which contain the CRC and marker. The loader writes the marker last.
- **Reply.** The first byte is `0x5A`, followed by the opcode, status (zero for success), loader flag, next offset, version, CRC32, size, flags, base and capacity. Offset 32 holds the eight-byte protocol identifier. Offset 40 holds the 12-byte MCU ID. See [protocol.js](webhid/protocol.js) and [image.h](image.h) for validation details.

## USB keypad and HID control

The application exposes CDC on interfaces 0 and 1, a standard keyboard on interface 2 and vendor HID on interface 3. From v1.2.17, interface 4 provides Consumer Control. Windows uses its built-in drivers. The application and loader use the test IDs [1209:0001](https://pid.codes/1209/0001/) and [1209:0002](https://pid.codes/1209/0002/), respectively. Replace these IDs before distribution. The page checks the product name and usage, then compares the MCU ID before and after each update.

### Using the keypad

From v1.2.15, entering clock mode with a configured USB host activates the keypad. A charge-only connection leaves the clock visible. Calculator mode stays local by default. For manual control use the **Numeric keypad** switch on the page, the `PC` menu, or the `HID ON` command over USB or serial. In clock mode with USB connected, you can also hold K1 for about 1.2 seconds. Release all keys to begin typing. From v1.2.16, automatic keypad activation keeps the LED clock running in HH-MM-SS format. Key reports and Num Lock changes leave the time visible. Press ON/C to stop typing and keep the clock. Enabling the keypad manually after exiting shows `PC` and pauses local calculation.

- When the display reads `PC`, the dot beside **P** flashes for 120 ms when the USB host acknowledges a changed report containing a valid key. Through v1.2.16 the dot beside **C** indicates Num Lock. In v1.2.17 the separate RAD lamp shows this state.
- With Num Lock on, digits and the decimal point use keypad codes. With Num Lock off or unknown, they use the main keyboard digit and period codes to avoid navigation and Delete. An LED change during a held key does not repeat the digit. K2 sends the Num Lock key.
- The four arithmetic operators use keypad codes. **=** sends keypad Enter and **CE** sends Backspace.
- Press **ON/C** or send `HID OFF` to exit. A manual exit lasts until clock mode is selected again or USB reconfigures. Switching to calculator mode or unplugging USB releases the keyboard. USB suspend releases all keys. Resume restores automatic PC mode if it was active.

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
| 5 | Host keyboard LED state. Bits 0, 1 and 2 give Num Lock, Caps Lock and Scroll Lock. |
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

OFF puts the board into Stop mode. With USB unplugged, the board also sleeps after 2 minutes of inactivity by default. Firmware v1.2.11 adds a separate setting for each mode. Stop mode retains SRAM and the RTC and turns off display power. Press ON/C, move S1 or connect USB to wake the board. Pressing OFF with USB attached disconnects the data interface until wake. On older firmware the calculator ROM can turn off the display while USB stays active. Press ON/C or send `CALC` to wake the calculator. S1 leaves the battery connected. Removing the battery or tripping its protection circuit can reset the clock.

### USB transition checks for v1.2.6

The host test in `test_ep0.c` exercises the application control endpoint with emulated registers, packet memory and host tokens. It covers address acknowledgement, descriptor truncation and multi-packet reads, string descriptors, stall recovery, paired RX/TX events, a bus reset during a transfer and configuration. It does not simulate physical signaling, Windows enumeration or a hub.

The loader and application have different product IDs. After starting with VBUS present, the application holds PA6 low through the 1.5 kΩ R9 for 1.5 seconds before resetting the USB peripheral and advertising full speed. PA11 and PA12 are never driven as GPIO outputs. The firmware releases PA6 on VBUS loss and before Stop. If the host does not configure the device within 8 seconds, the application tries twice more with a 3-second disconnect before each attempt. Once configured it leaves the connection alone. Entering the loader from the application still has a 450 ms disconnect.

The loader verifies Flash before acknowledging commit. Check application mode, MCU UID, version, length and CRC32 again after USB returns. `USB` reports per-attachment retries. `USBLOG` keeps the number of attempts, failures and observed VBUS drops in RAM across cable replug until reset. The LAST field shows the furthest stage of the last failed attempt. Ignore LAST when FAIL is zero. NOW indicates the furthest stage of this attempt.

| Stage | Event seen |
|---|---|
| 0 | No USB bus reset seen |
| 1 | USB bus reset |
| 2 | Control SETUP received |
| 3 | USB address applied |
| 4 | Host selected the configuration |

### USB power detection in v1.2.22

Build with `python build.py --version 1.2.22 --test`. Install `build/power-1222/retro506.r506` using the [quick updater](https://geekvan007.github.io/retro_sharp506/firmware/?version=1.2.22) or [Device controls](https://geekvan007.github.io/retro_sharp506/webhid/?version=1.2.22#powerTest). The application preserves the loader, ROM, settings and both calculator save slots.

After three seconds of continuous suspend on a configured computer, the firmware releases the D+ pull-up on PA6 and checks PB5 with the USB peripheral and display still powered. If PB5 rises, the board switches to battery operation. If PB5 stays low for three seconds, the board keeps external-power mode and restarts USB. A sleeping computer may re-enumerate the device.

A charger may never configure USB. After the initial enumeration attempts, the firmware also releases PA6 on a quiet bus. With external power still present it periodically advertises again so a host can connect later. Only the PB5 reading starts battery timing. A quiet charger can increment the enumeration failure count.

To test, keep the battery connected and the clock visible. Unplug the computer for 20 seconds, reconnect and check **Last battery clock** for 12 MHz. For a power-only charger, unplug the computer for 10 seconds, connect the charger for 50 seconds, then unplug it for 15 seconds before reconnecting the computer. Compare **Last battery session** and **Standby report** before and after each test. A reset clears the counters. CPU speed alone cannot establish battery current.

### Wake and PB5 diagnostic build v1.2.21

Run `python build.py --version 1.2.21 --test` to build the local test image. The loader, timer values, calculator saves and ROM layout are unchanged. The v1.2.22 build retains the wake and PB5 diagnostics.

After the original four COL10 checks, two isolated ROW1 scans must both show only K37. Any extra column, including F↔E on COL6, disqualifies a keyboard wake. A valid S1 or USB transition can still wake the device. A held key cannot be identified if it produces no interrupt and the MCU stays asleep. The wake report keeps the last accepted source and the most recent rejection separately until reset.

PB5 reads low when Q1 detects USB power. After USB configuration, the firmware checks that PB5 remains low under a brief internal pull-up. If it does, a continuous 500 ms USB suspend with PB5 still low permits one more weak pull-up check per suspend. A high result leaves the input pull-up enabled until reset. An active host, a charger without enumeration and a suspended host that holds the pin low all continue to block automatic Stop. Suspend alone cannot establish cable removal. A delayed change on PB5 also cannot identify a specific faulty component.

Select Calculator and set its timer to one minute. Keep the battery connected and unplug the board from an active PC. Leave all keys released for 70 seconds. Reconnect to the same port, click Connect device and copy **Last battery session → Standby report**. Avoid a reset or a RAM program between measurements. Check the report even if the idle record is empty. USBV shows PB5 edge counts and awake milliseconds with PB5 high. USBX MS counts awake milliseconds since boot and excludes Stop. Both logs are in RAM.

### Battery standby check v1.2.20

Build with `python build.py --version 1.2.20 --test`. Both timers still run on battery only. A live VBUS signal blocks automatic Stop immediately, including on a charger. VBUS that disappears before the first USB attach window (1.5 seconds) no longer resets elapsed idle time or clears the battery log. After Stop the firmware checks S1 for 25 ms and VBUS for 50 ms before turning the display on. ON/C keeps its matrix check.

For an intermittent failure, set the active mode to one minute and unplug USB. Release the keys and close the menu. After 65 seconds, reconnect without resetting. Check **Last battery session**. The latest idle interval, last key and longest continuous key hold help explain why a timer restarted. A long hold includes the release debounce. Simultaneous keys are represented by the first tracked contact. A short VBUS count can also reflect a quick cable insertion. The diagnostic log remains in SRAM and does not update the calculator saves.

### Calculator saves v1.2.19

Build with `python build.py --version 1.2.19 --test` and install `build/power-1219/retro506.r506`. Use a board with the supported calculator ROM. Choose **Settings → Calculator saves** in WebHID. Each slot stores the LI3301A registers, instruction context, RAM including memory and pending operands, return stack and display latches. Physical keys and USB state start released.

1. Select **Calculator** and enter a calculation. **Save** or **Replace** captures it in slot 1 or 2. **Load** replaces the live calculation. Saving or loading selects that slot for automatic restore each time the MCU starts.
2. On the board, hold **2F** until **br**, release it and press **÷** five times for **StAt**. Press **1** or **2**. **Auto** identifies the startup slot, **On** the other occupied slot and **OFF** an empty slot. Press **+** to save, **RM** to load or **−** to clear. Press **=** to confirm or **CE** to cancel. Leaving the page drops the pending slot action.
3. **Clear** leaves the current calculation running. The remaining saved slot becomes the startup slot. Clear both to start fresh. The clock and PC modes can access the paused calculator. S1 still selects the display on power-up. Standby preserves live progress. Unsaved changes are lost on reset.

Both slots and the startup selection fit in one 784-byte record. The MCU alternates between two 1 KiB pages, verifies each write and programs the format marker last. At boot it selects the newest valid sequence with matching format, ROM ID and CRC32. A failed write leaves the previous page available. A full SWD erase or oversized custom application can destroy both saves. State writes are manual and blocked on low battery or during an update.

For a bench check, enter **12 +** and save slot 1. Finish with **3 =**, then save slot 2. Reset and check for **15**. Load slot 1, reset and enter **4 =** to get **16**. Clear slot 1 and reset to verify **15** returns from slot 2.

### PC controls and LED board v1.2.18

Build with `python build.py --version 1.2.18 --test` and install `build/power-1218/retro506.r506`. The diagram in WebHID follows the MCU board's physical switch coordinates. The two blocks are separated by a gap. The zero key spans two columns and Enter spans two rows.

In PC mode, M+ lowers the volume and RM raises it. WebHID shows the opposite assignments when connected to v1.2.17. Calculator memory operations are unchanged.

| Left 1 | Left 2 | Left 3 | Right 1 | Right 2 | Right 3 | Right 4 |
|---|---|---|---|---|---|---|
| COMP · Calculator | OFF · Sleep | ON/C · Exit PC | 2ndF · Hold for menu | x→M · Mute | M+ · Volume down | RM · Volume up |
| DRG · Esc | F↔E · Tab | K1 · Caps Lock | CE · Backspace | +/− · Space | ÷ | × |
| sin · Previous | tan · Next | K2 · Num Lock | 7 | 8 | 9 | − |
| cos · Play/pause | yˣ · Stop | x² · Scroll Lock | 4 | 5 | 6 | + |
| ln · Home | EXP · Up | √ · End | 1 | 2 | 3 | = · Enter |
| log · Left | ( · Down | ) · Right | 0 | 0 (same key) | . | = (same key) |

The left stack of the LED board is wired to COM13. The HID keyboard output report on interface 2 controls these lamps in PC mode. A key press sends its usage to the computer and waits for the host to report the lock state. Changes from another keyboard on the same host work when the OS shares LED state. Calculator mode keeps the angle indicators. The charging lamps and the four other status lamps have no lock function.

| Position | LED board | Segment | MCU key | Host function | HID LED bit |
|---|---|---|---|---|---|
| Top | D3 GRAD | E | K1 (K32) | Caps Lock | 1 |
| Middle | D1 RAD | G | K2 (K40) | Num Lock | 0 |
| Bottom | D2 DEG | F | x² (K24) | Scroll Lock | 2 |

The new Consumer Control interface uses interrupt IN endpoint 0x85 with an independent single-byte report and no report ID. The 157-byte USB configuration retains the existing CDC, boot keyboard and vendor HID interface numbers. Media keys follow the [USB-IF HID Usage Tables](https://www.usb.org/sites/default/files/hut1_5.pdf). The active player and operating system decide how to handle them. Switching away from PC, opening the settings menu and USB suspend clear both reports.

For a bench check, connect in clock mode and type digits while the clock advances. Toggle each lock once from the board and once from the computer. Check the lamps against the table and `python hid_ctl.py SNAPSHOT`. Play a track and try the transport and volume controls. Press ON/C and verify that the LEDs clear, then switch S1 to calculator mode and check DRG.

### Clock display during USB input v1.2.16

Run `python build.py --version 1.2.16 --test`. The update is `build/power-1216/retro506.r506`. With S1 in clock mode, connect to a computer and wait for USB configuration. Check that seconds advance on the board while typing 123 into a text field. WebHID shows **CLOCK · PC** and **Numeric keypad ON**. Open and close the settings menu and verify the clock returns. Press ON/C to disable typing. The clock remains visible.

### Settings and key sound v1.2.15

Build with `python build.py --version 1.2.15 --test`. The output directory is `build/power-1215`. Use the .r506 file for updates. A full SWD image can replace the settings pages, bootloader and ROM.

On first boot, the application imports valid backup settings from older versions. Brightness, UTC offset, both auto-off timers and key sound are stored together. Changed values append a 16-byte record containing a sequence number, CRC32 and a final commit halfword. Each page has 64 slots. Rollover erases only the inactive page, leaving the last complete record readable. The firmware enables HSI while programming, then restores the previous clock state. See [ST PM0075, Flash memory programming](https://www.st.com/resource/en/programming_manual/pm0075-stm32f10xxx-flash-memory-programming-stmicroelectronics.pdf). If saving fails, a remote write returns `ERR` and the local menu displays `Err`. Retry with **=** or cancel with **CE**.

Key sound starts muted. Set **Key sound** on the page, or hold **2F**, release at **br**, then press **÷** four times. On **bEEP**, **+** previews and enables the tone, **−** mutes it, **=** saves and **CE** cancels. A debounced press produces one 18 ms, 4 kHz burst with the optional buzzer installed. OFF and a consumed calculator wake stay silent. The standalone `BEEP` test remains available.

### Run a trusted SRAM program

In the running v1.2.15 application, choose **Firmware → Run a program in RAM**. Select a local .bin, then **Run in RAM**. In the firmware directory the equivalent CLI command is

```sh
python hid_ctl.py --ram-run build/power-1215/ram-demo.bin
```

The example in [ram_demo.c](ram_demo.c) displays 506 for about two seconds and requests a software reset. The transfer does not program Flash. The downloaded program runs with full MCU privileges, so only run trusted code. The CRC checks transfer integrity. Starting a program ends the current calculation and USB session. Reset the board to return to the installed firmware if a custom program does not restart it. A battery-powered board may stay on when USB is unplugged.

Link the image with [ram.ld](ram.ld). Keep vectors, code, initialized data and BSS in the 14 KiB window at `0x20001000–0x200047FF`. Use a vector table of at least 16 words, initial MSP `0x20005000` and an in-image Thumb reset handler. At entry, VTOR points to the image, IRQs are masked, SysTick and USB are stopped, the display and speaker are off and SYSCLK is 72 MHz. The program must clear BSS, install any required exception handlers and enable its own interrupts. Initialized data is already in SRAM. Keep the first SRAM word reserved for the recovery loader.

The application accepts these four vendor HID operations with the usual 64-byte packets. Integer fields use little endian. The temporary image shares memory with USB enumeration logs. Starting a transfer discards that trace. A reset, disconnect, USB suspend or ten seconds without data cancels an incomplete transfer.

| Operation | Request |
|---|---|
| 16 BEGIN | Offset 0. Send `R506RAM1`, base address, padded length and CRC32. The three numbers are 32-bit words. Pad to four bytes with zeros. |
| 17 DATA | Use the next acknowledged offset. Send 4–56 bytes in multiples of four. |
| 18 RUN | Use total length as the offset and send CRC32 again. The board checks the vectors and CRC, then waits for the reply acknowledgement before handing off. A reply confirms acceptance only. |
| 19 CANCEL | Offset 0 with no data. |

### Battery idle diagnostics v1.2.14

Build with `python build.py --version 1.2.14 --test`. The update keeps the saved timers, bootloader and calculator ROM. A raw contact still boosts the CPU. A key must pass eight consecutive scans to restart the timer. Held keys keep it awake. A new contact at expiry gets up to eight more milliseconds for debounce. VBUS still inhibits sleep immediately. A pulse shorter than 25 ms during the initial USB disconnect gap no longer restarts the timer when it ends. Read-only queries and invalid commands do not count as activity. Successful control commands still restart the timer.

For an intermittent failure, set one mode to one minute, save and unplug USB. Leave the menu closed and wait 65 seconds after the last key release. Reconnect USB without resetting the board and check **Last battery session** in WebHID before unplugging again. The timer and peak refer to the latest mode and timer setting. Counts cover the battery session across mode changes and Stop. A new battery session after a stable USB connection, a reset or power loss clears the RAM record. Short pulses are filtered observations and do not establish why a device stayed awake.

An automatic request records the decision to enter Stop. Compare the **Stop exits since boot** count with a prior reading to check for hardware exits. A rejected edge can also increase this count. Repeat in the other mode and restore the preferred settings.

### Keyboard wake check v1.2.13

Build locally with `python build.py --version 1.2.13 --test`. The application package is `build/power-1213/retro506.r506`. Add `--rom <path-to-li3301a.rom>` for the calculator tests. The application package does not include a ROM.

The reported false wakes on **9**, **F↔E** and **÷** share ROW1 with ON/C. In Stop, PB6–PB14 use weak pull-ups. PB15 (COL10) stays open drain and low. Before restoring display power, the firmware checks four times that PA0 goes high when COL10 is released and low when it is asserted. An unconfirmed edge sends the MCU back to Stop without resuming the calculator. S1 and USB have independent wake inputs.

For a bench check, set a one-minute calculator timeout and disconnect USB. Enter **12 + 3 =**, wait for the display to blank, then press and release **9**, **F↔E** and **÷** separately. The display should stay dark. ON/C should restore 15 and **+ 4 =** should produce 19. Repeat the three-key check after manual OFF and in clock mode. Check S1 and USB separately. Compare settled Stop current with the same board running v1.2.12 at the same battery voltage.

### Calculator wake test build v1.2.12

Run `python build.py --version 1.2.12 --test` for `build/power-1212/retro506.r506`. Add `--rom <path-to-li3301a.rom>` to run the calculator regression tests.

On calculator timeout the STM32 enters Stop with the emulator paused at the input loop. A wake on PA0 (K37) consumes ON/C until eight consecutive 1 ms samples show release. This press reaches neither the ROM nor the long-press mode switch. A new ON/C press works as usual. Manual OFF, clock-mode sleep, S1 and USB wakes retain their previous behavior.

To check on hardware, set the calculator timer to 1 minute, disconnect USB and enter **12 + 3 =**. Wait for the display to turn off. Press ON/C and check that 15 remains. Continue with **+ 4 =** for 19. Press ON/C again to check that it clears. Repeat the timeout with an incomplete entry or a pending operator.

### Auto power off test build v1.2.11

Run `python build.py --version 1.2.11 --test` to produce `build/power-1211/retro506.r506`. Use **Choose file** in WebHID for this package. It retains the v1.2.10 calculator clock scaling and leaves the loader and calculator ROM intact.

The timer starts over on key activity, mode changes, menu exit, wake or USB removal. Connecting USB prevents automatic Stop. At the input loop the emulator pauses the ROM timer even on USB. Manual **OFF** still works when either or both timers are disabled. The 60-second menu cancellation timeout is separate.

To check both modes, save 1 minute for Calculator and **Never** for Clock. Disconnect USB, wait over 2 minutes in Clock and confirm the display stays on. Select Calculator and press a key after 45 seconds. Check for Stop about 1 minute after release. Wake with ON/C, reverse the settings and repeat. Reconnect USB and check that both values survive a reset with the battery connected.

### Calculator power test build v1.2.10

Build with `python build.py --version 1.2.10 --test --rom <path-to-li3301a.rom>`. The application package is `build/power-1210/retro506.r506`. This leaves the v1.2.9 release and its USB diagnostics intact. The WebHID page accepts this package through **Choose file**.

On battery, the emulator runs at 72 MHz through startup, key presses and calculations. The first raw contact requests full speed before the key passes the 8-sample debounce. The controller stays fast for at least 150 ms after release. It then looks for 32 successive keyboard polls alternating between (9,100) and (19,100), 37 instructions apart, in the validated ROM. Waiting through this sequence lets the ROM finish its own release debounce. A long calculation keeps full speed until it reaches the input loop.

While waiting, firmware leaves the next keyboard read pending, selects 12 MHz with the PLL off and sleeps between interrupts. The key matrix, RTC, LED refresh, PWM and battery monitor stay active. The MCU's two-minute inactivity timeout still enters Stop. The emulated ROM's instruction-count timeout pauses with the emulation. USB always selects 72 MHz, including during enumeration.

To check a board, remove USB and SWD. Use the 115200 baud J3 UART for `POWER`. Expect `MHz=12` at a stable result and `MHz=72` while a digit is held. Check 30 followed by sin in DEG mode, repeated digits, OFF and ON/C. Reconnect USB after an idle measurement to check `MHz=72 BAT_MHz=12`. Measure current separately with UART disconnected, matching display contents, battery voltage and brightness. A reduction in CPU clock does not scale LED current.

### Power checks for v1.2.4

On battery the clock view runs from the 12 MHz crystal with the PLL off. Calculator mode and all USB sessions use 72 MHz. The firmware changes speed before attaching D+ and after disconnecting USB. The RTC stays on LSE. The debug port stays at 115200 baud. Each switch waits for the last transmitted UART character, so wait for a response before sending the next command.

| Operating mode | CPU | Digit slot | Blanking at full brightness | Frame rate | SPI1 |
|---|---:|---:|---:|---:|---:|
| Clock on battery | 12 MHz | 300 µs | 30 µs | 256 Hz | 1.5 MHz |
| Calculator or USB present | 72 MHz | 100 µs | 10 µs | 769 Hz | 2.25 MHz |

The battery clock polls all four rows together while idle. It resumes scanning individual columns at the first press and keeps scanning through release debounce. In Stop, PA1–3 use analog input mode. PB6–14 use analog inputs through v1.2.12 and weak pull-ups from v1.2.13. PA0 and PB15 remain active for ON/C.

1. Select Clock and disconnect USB, SWD and UART. With U4 fitted and R26 empty, compare battery current at the same cell voltage, temperature and brightness. The initial measurements were 22 mA in Clock, 37 mA in Calculator and 70–80 µA in Stop.
2. Press OFF, release all keys, wait for the reading to settle and measure again. Confirm that TP3 and TP6 are close to ground. Repeat with the two-minute idle timeout.
3. Reconnect USB and send `POWER` before changing modes. Expect `MHz=72 BAT_MHz=12`, a higher Stop count and EXTI bit 5 for a USB wake. Repeat using ON/C and S1. Verify RTC continuity, all display positions, brightness, low battery sensing and a 4 kHz tone at both speeds. Current must be measured externally.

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
| `USB` | VBUS, configured flag and initial enumeration retry count for this attachment (v1.2.5 and later) |
| `USBLOG` | Attempts, failed attempts, last failed and current USB stages and observed VBUS drops since boot (v1.2.6 and later) |
| `IDLE` | v1.2.14+. Returns `NONE` before the first battery sample or `CALC 1 60 3 1 2 0 1 0`. In order, the fields give mode (`CALC` or `CLOCK`), minutes (0 disables), peak idle seconds, rejected key pulses, accepted presses, brief VBUS pulses, mode changes, automatic Stop requests and manual Stop requests. Event counts saturate at 65535. |
| `WAKE` | v1.2.21 and v1.2.22. SRC indicates the last accepted wake (0 none, 1 ON/C, 2 S1, 3 USB sense). IRQ is the pending EXTI mask for that decision. REJECT counts failed ROW1 checks. ROW is the last rejected column mask, bits 0–9 for COL1–10, bit 10 for a low row with all columns released. ROW=32 means F↔E, distinct from IRQ=32 for PB5. |
| `USBCHK` | v1.2.22. PC and DC count checks after configured suspend and unconfigured silence. UP counts PB5 rises during the three-second PA6 check. MS is the most recent such delay in milliseconds. EXT counts checks that ended with external power still detected. Later charger removals appear in USBV and USBLOG without incrementing UP. |
| `USBPIN` | v1.2.21 and v1.2.22. REF and TEST give PB5 during the active USB and suspend pull-up checks (0 untested, 1 low, 2 high). N counts suspend checks. GAP is the longest observed configured suspend with PB5 low, in awake ms. CR and ODR show the current GPIO mode and latch. CR=4 is floating input. CR=8 with ODR=1 is input pull-up. |
| `IDLEWHY` | v1.2.20+. Awake seconds and last idle seconds on battery, last pressed K number, longest held K number and duration in milliseconds. A zero K number means no contact recorded. |
| `POWER` | Current MHz, last battery-only MHz (0 until observed), hardware Stop exits since boot, and last EXTI mask in decimal. ROW1 = 1, S1 = 16, USB = 32. An EXTI flag identifies a line. It cannot identify a key. From v1.2.13 a rejected edge can count as a hardware Stop exit while the display stays off. |
| `TIME` | Local time in 24-hour `HH:MM:SS` format |
| `TIME 14:05:09` | Set local time from 00:00:00 to 23:59:59 |
| `TZ`, `TZ +08`, `TZ -08` | Read or set the UTC offset from −12 to +14. Include the sign and two hour digits. |
| `SYNC 14:05:09 +08` | Set local time and whole-hour offset together after validating both fields |
| `PCSYNC 14:05:09 +08` | Reply to a pending `SYnC` menu request. The WebHID page normally sends this automatically. |
| `AUTO_OFF`, `AUTO_OFF 5 0` | v1.2.11+. Read both timers as `CALC=5 CLOCK=0`, or set calculator then clock in minutes. Each accepts 0–999, with 0 disabling that timer. Invalid pairs and writes with the board menu open return `ERR` and preserve both values. |
| `BRIGHT 0` through `BRIGHT 100` | Set target brightness. Values below 5% are clamped to 5%, including older saved values. OFF and sleep can still blank the display. |
| `STATE?` | v1.2.19+. Read slot occupancy, startup slot (0 if empty) and availability. Example response is `S1=1 S2=0 BOOT=1 READY`. Other status values are `INIT`, `LOW` and `NO_ROM`. |
| `STATE SAVE n`, `STATE LOAD n`, `STATE CLEAR n` | v1.2.19+. Use slot 1 or 2. Release the keys and close the menu first. Read back with `STATE?`. |
| `BEEP` | Play one 100 ms, 4 kHz test tone regardless of the saved key sound setting. |
| `BEEP?`, `BEEP ON`, `BEEP OFF` | v1.2.15+. Query or persist key sound. Enabling plays a short preview. |
| `KEYS` | Ten hex digits for COL1 through COL10. Bits 0–3 represent ROW1 through ROW4. A set bit indicates a pressed key. |
| `CLOCK` | Show the clock |
| `CALC` | Select calculator mode with a valid ROM or wake the calculator after its display timeout |
| `HID` | Report keypad state, USB configuration, Num Lock, Caps and Scroll Lock (v1.2.17+), total keyboard acknowledgments (`ACK`) and acknowledged changes containing valid keys (`DATA`). DATA excludes empty reports, idle repeats and rollover errors. |
| `HID ON` / `HID OFF` | Enable or disable the numeric keypad |

Successful changes return `OK`. An unknown command, invalid argument or incompatible device state returns `ERR`. USART1 interrupts buffer complete commands. The USB CDC receiver checks the packet length again before parsing. For USB problems, check the battery, the 3.3 V rail, VBUS detection, the D+ pull-up and the HSE oscillator.

## Verification

- **Host tests.** `build.py --test` exercises mode debounce, sample timing, counter wraparound, all 40 keys, 96 LCD mapping bits, Stop and wake, 13-position scanning, PWM, midnight rollover, time zones, saving and canceling settings, USB descriptors, key mapping, report parsing and application image validation. Adding `--rom` tests automatic display timeout, wake, 2F followed by EXP for π and a long 2F press that preserves calculator state.
- **Calculator and board.** The embedded core passed the simulator's 19 ROM checks with ROM CRC32 `B88AF670`. Board tests covered 64 KiB flash readback, USART1 and USB CDC in both modes. Simulated key events over SWD and display-buffer checks verified `1+2=3`, `7×8=56` and ON/C clear. Physical key response, display wiring order and current consumption need separate measurements.
- **Recovery.** An update interrupted after 1,136 bytes returned to the loader after reset and could restart over HID. Corrupting application data caused CRC verification to fail and left the valid marker erased. The same JavaScript protocol used by the page completed a hardware update through a local HID test transport. Full flash readback matched the image. Edge tests used a simulated device. The browser's native device picker requires manual selection.
- **v1.2.0.** Hardware tests covered all 27 offsets, midnight rollover, invalid arguments, computer sync, brightness readback and retention of the RTC, offset and brightness across reset. SWD tests covered 2F, π, menu entry, brightness preview and timeout cancellation. Edge tests covered settings, device-initiated sync and firmware updates.
- **v1.2.3.** A hardware HID update passed the 64 KiB readback check. SWD verified the `PC On` and `PC OFF` display buffers. The host acknowledged all-keys-up reports on entry and exit. Tests covered all 40 matrix positions with Num Lock on and off, LED changes while a key was held, release and ON/C exit. The Windows HID parser decoded 76 test reports offline using the board's keyboard descriptor. To check the physical input path, type into **Key test** and compare the `DATA` counter from `python hid_ctl.py HID` before and after typing.
