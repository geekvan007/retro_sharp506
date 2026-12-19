# Retro 506 STM32 mainboard v1.3C

[KiCad 10 project](retro_506_mcu.kicad_pro) · [Schematic PDF](../renders/main-v1.3C-schematic.pdf) · [Schematic source](retro_506_mcu.kicad_sch) · [PCB layout](retro_506_mcu.kicad_pcb) · [Bill of materials](BOM.csv) · [Firmware and operating guide](../../firmware/stm32f103/README.md)

The v1.3C mainboard uses a two-layer PCB, follows the v1.1 keypad routing pattern and provides R26 as a bypass for the battery-sense switch. It keeps the pinout and firmware of v1.2B. S1 selects calculator or clock mode. The real-time clock (RTC) keeps running in standby.

The board retains the USB-C receptacle U9, the charging circuit, the 4 × 10 keypad and the direct connection to the [LED display board](../retro_sharp506_led).

**Prototype status.** The board passes the [electrical and design rule checks](#verification) and still needs bench testing. Review the [battery-sense options](#battery-sensing) and [USB charging limits](#usb-and-charging) before assembly.

![Front of the v1.3C mainboard. Some custom footprints have no 3D model.](../renders/main-v1.3C-front.png)

[View the back of the v1.3C mainboard](../renders/main-v1.3C-back.png)

## Assembly options

### Battery sensing

**Fit exactly one of U4 and R26.** R26 connects `VBAT` to `BAT_SENSE`. U4 pin 5 (QOD) connects to pin 6 (OUT). Fitting both parts would let the battery discharge continuously through U4's internal discharge path whenever the switch is off. See the [TPS22919 quick output discharge description](https://www.ti.com/lit/ds/symlink/tps22919.pdf).

| Configuration | U4 | R26 (0603) | Divider in standby |
| --- | --- | --- | --- |
| Low power, as listed in the BOM | TPS22919DCKR | Do not populate (DNP) | Off, with leakage only |
| Bypass | DNP | 0 Ω | Always on, about 39.4 µA at 3.7 V or 44.7 µA at 4.2 V |

Fit R16, R17 and C17 in either configuration. Both use the same firmware. With R26 fitted, divide the cell voltage by 94 kΩ to estimate the divider current. This excludes the MCU and regulator currents. Leaving both U4 and R26 open disables battery sensing.

### Board and mechanical fit

- The board measures 145 × 180 mm and is 1.2 mm thick to match the display assembly. The v1.1 KiCad design specified 1.6 mm. Ground pours on `F.Cu` and `B.Cu` connect through stitching vias. Traces distribute 3.3 V, with two small copper areas under U1. The USB pair runs on the front. Signal and power traces interrupt parts of the ground reference on the back. Ask the fabricator to verify differential impedance and annular rings against the actual stackup.
- Some custom footprints lack 3D models. U9 retains the UTC-0002S00 part designation and the UTC-0003S pad pattern. Check the contact order, locating posts and shell dimensions against a sample before ordering.
- The clearance check for J1 and J3 used 8.7 mm tall straight headers and the display and enclosure STEP models. Two 3.10 mm wide plugs leave an estimated 1.10 mm between their sides. J3 has at least 1.05 mm clearance to the display bracket during vertical insertion and removal. Test the fit with real connectors and cables to account for assembly tolerances and cable bends.
- C14 and C18 use 10 µF ceramic capacitors in 1206 packages. The recommended type is 16 V X7R. Check effective capacitance under DC bias.
- Y1 is the high-speed external (HSE) crystal. Choose its frequency to match the clock settings in both the bootloader and application. The design assumes a 20 pF load with 33 pF C0G capacitors at C3 and C4. Y2 is a 32.768 kHz crystal with an assumed 12.5 pF load and 18 pF C0G capacitors at C5 and C6. Verify oscillator startup and daily RTC drift on the prototype.

### Optional buzzer

Fit or omit BZ1, Q2, R21, R22 and R23 as a group. The current BOM includes all five parts. BZ1 is an externally driven [TDK PS1240P02BT piezoelectric sounder](https://product.tdk.com/en/search/sw_piezo/sw_piezo/piezo-buzzer/info?part_no=PS1240P02BT) with a 5 mm lead pitch. PA15 drives a BSS138 through 100 Ω. A 2.2 kΩ gate pull-down suppresses startup clicks, and a 1 kΩ resistor across the piezo element discharges it. The keypad and SWD pin assignments stay the same. Do not substitute an electromagnetic buzzer directly.

The center of BZ1 is 38.5 mm from the left edge and 31 mm from the rear edge. A cylinder 12.2 mm in diameter and 6.5 mm high leaves about 6.47 mm to the nearest solid in the display and enclosure models. This estimate excludes solder joints, wiring and assembly tolerances. Keep the sound port facing up and clear of obstructions.

## USB and charging

**For initial testing on a computer USB port, leave R13 unpopulated and power the board from the battery.** The TP4056 uses R13 (1.2 kΩ) to set a typical charging current of about 1 A. The charger does not reduce that current during USB enumeration. A standard USB 2.0 downstream port supplies at most 500 mA. Check the port's current allowance and the total load before using data and charging together. Never connect two 5 V sources directly in parallel.

[TP4056 datasheet](https://toppwr.com/uploadfile/file/20240130/65b892bb04a3c.pdf) · [USB-IF power policies](https://compliance.usb.org/index.asp?Format=Standard&UpdateFile=Policies)

- CC1 and CC2 each have a 5.1 kΩ pull-down for connection detection. U3 provides ESD protection. PA11 (D−) and PA12 (D+) each use a 22 Ω series resistor.
- VBUS feeds the base of Q1 at `VBUS_B` through R10 (47 kΩ). R14 (100 kΩ) pulls the base low. R15 (47 kΩ) pulls the collector node `VBUS_N` up to 3.3 V. When VBUS is present, Q1 turns on and PB5/EXTI5 reads low. A charger also triggers this input. Check the USB protocol state to determine whether enumeration has completed.
- On VBUS detection, PA6 pulls D+ high through R9 (1.5 kΩ) to signal a full-speed device. It releases the pull-up on disconnect. See [Figure 8 of ST AN4879](https://www.st.com/resource/en/application_note/an4879-introduction-to-usb-hardware-and-pcb-guidelines-using-stm32-mcus-stmicroelectronics.pdf). Data works in both S1 positions. Operation from USB alone without a battery is unverified.
- The firmware uses development USB identifiers and declares a self-powered data interface. The charger circuit lacks USB current negotiation, power-path management and independent cell overdischarge protection. For prototype testing, use a protected single Li-ion cell rated for a 4.2 V charge voltage and the configured charging current. Check temperature rise and charge termination while the board is running.
- The v1.3C board omits the FP6291 and the onboard 5 V boost converter. USB VBUS remains available for charging, protection and detection.

## Connectors and pin assignments

### J1 and J3

Two straight 2.54 mm headers sit at the upper left when viewed from the component side. J3 (UART) is on the left and J1 (SWD) is on the right. Their centerlines are 4.20 mm apart. The square pads mark pin 1 toward the battery edge. J3 pin 1 aligns with J1 pin 2.

| Pin | J1 · SWD | J3 · UART |
| --- | --- | --- |
| 1 | VTref / 3.3 V | GND |
| 2 | PA13 / SWDIO | PA9 / TXD |
| 3 | PA14 / SWCLK | PA10 / RXD |
| 4 | GND | No pin |

J1 supplies a voltage reference to the debugger. **Do not power the board through J1.** J1 omits SWO and NRST.

J3 runs at 3.3 V, 115200 baud, 8N1. From the board edge toward the keypad, the pins are GND, TXD and RXD. The signal names are relative to the MCU. Connect the adapter's RX to TXD and its TX to RXD, and share ground.

### J2 display connector

Connect J2 to CON2 on the display board pin for pin. **J2 pin 1 carries USB VBUS whenever USB power is present, even in standby.** CON2 pin 1 is unused on the original LED board. CON2 pin 7 is labeled `+5V` on that board, but J2 pin 7 supplies switched 3.3 V. Never short pins 1 and 7 or feed power back into USB through the ribbon cable.

| J2 pin | Signal | Connection |
| --- | --- | --- |
| 1 | VBUS | Direct from USB-C VBUS |
| 2 | LED_OE_N | PA8 / TIM1_CH1, active low |
| 3 | LED_SCK | PA5 / SPI1_SCK through R3 |
| 4 | LED_LATCH | PA4 / STCP |
| 5, 8 | GND | Common ground |
| 6 | LED_SDI | PA7 / SPI1_MOSI through R4 |
| 7 | LED_3V3 | PB0 controls U2, which actively discharges the rail when off |

### Keypad and shared pins

ROW1–ROW4 connect to PA0–PA3, and COL1–COL10 connect to PB6–PB15. K37 is at ROW1, COL10. PB1 serves as ADC1_IN9, PB2 as BOOT1, PB3 as BAT_EN and PB4 as MODE_SEL. The firmware disables JTAG to use PA15 for TIM2_CH1 while retaining SWD.

### Programming and recovery

Use SWD on J1 for normal programming. R19 pulls BOOT0 low, so no button press is necessary. For recovery through the factory system-memory bootloader, follow these steps.

1. Disconnect power and short TP1 (BOOT0) to TP4 (3V3). R20 holds PB2/BOOT1 low.
2. Connect a 3.3 V serial adapter to J3. Cross TX and RX and connect ground.
3. Restore power and program through USART1.
4. Disconnect power, remove the short and power up again.

The STM32F103C8 factory bootloader supports USART1. The application's USB CDC interface does not provide ROM DFU. See [ST AN2606](https://www.st.com/resource/en/application_note/an2606-stm32-microcontroller-system-memory-boot-mode-stmicroelectronics.pdf) and the [firmware update and recovery guide](../../firmware/stm32f103/README.md#update-and-recovery).

## Power and display brightness

U7 is a [TPS7A0233PDBVR](https://www.ti.com/lit/ds/symlink/tps7a02.pdf) 3.3 V regulator rated for 200 mA with a typical quiescent current of 25 nA. It supplies the MCU, USB transceiver and display power switch. Check peak load, dropout and thermal margin on the prototype. The [ZL6105 datasheet](https://www.zlg.cn/data/upload/software/Microelectronics/ZL6105-sjsc.pdf) lists a typical quiescent current of 50 µA, the main reason for replacing the original U7.

| Cell voltage | Ideal efficiency of the 3.3 V LDO | Regulator loss at 25 mA output |
| --- | --- | --- |
| 4.2 V | 78.6% | 22.5 mW |
| 3.7 V | 89.2% | 10 mW |

The example uses a 25 mA load and neglects quiescent current. At 3.7 V, a 90% efficient buck converter would save less than 1 mW. Measure current in each operating mode before deciding whether to use a switching regulator. As the cell approaches 3.3 V, the LDO enters dropout. Check USB operation and display brightness at low battery voltage.

### Display current and timing

The display has no separate DC-DC converter. With 20 kΩ segment resistors, a 3.3 V supply and up to eight segments lit at once, the upper bound on total segment current is 1.32 mA if the LED forward voltage is ignored. A 2.1 V forward drop gives about 0.48 mA for eight segments. Allow for the dynamic current of the three [74HC595 shift registers](https://assets.nexperia.com/documents/data-sheet/74HC_HCT595.pdf) and about 1.5 mA through the OE pull-up when OE stays low. Verify the resistor values, LED color and brightness on the assembled unit.

TIM1 selects a digit every 100 µs and blanks the display for the first 10 µs of each slot. The 13-digit refresh rate is about 769 Hz. The three registers share OE for brightness control. At 100% brightness, each digit can light for up to 90 µs per slot. At 0%, OE keeps the display blank. R2 and the display board's existing 10 kΩ pull-down keep the display off while the GPIO is in its high-impedance state.

On software shutdown, the firmware clears the display and drives the four signals low. PB0 then turns off the [TPS22919](https://www.ti.com/lit/ds/symlink/tps22919.pdf) at U2. QOD connects to the output to discharge the display supply. Measure this rail at TP6. Do not supply separate power through the display cable.

### S1, RTC and standby current

On the earlier board, opening S1 grounded `VBAT_OUT` and stopped the `BAT_ADC` divider from drawing battery current. U11 kept the RTC running separately. During software standby with the switch closed, the two 330 kΩ resistors still drew 5.61 µA at 3.7 V or 6.36 µA at 4.2 V.

On v1.3C, U7 stays on. U1's VBAT and VDD pins both connect to `VCC3V3`, with C7 next to the backup supply pin. **The MCU's VBAT pin has no direct connection to the raw cell net `VBAT`.** U11 and C9 are no longer fitted. Moving S1 or pressing OFF preserves the RTC. Removing the battery or tripping the cell protection circuit can reset it. See [ST AN2586](https://www.st.com/resource/en/application_note/an2586-getting-started-with-stm32f10xxx-hardware-development-stmicroelectronics.pdf).

S1 pin 2 connects to PB4. Pin 1 grounds the input for calculator mode. Pin 3 pulls it up to 3.3 V through R25 for clock mode. Neither position needs a permanent voltage divider. The firmware debounces S1 for 25 ms. Moving the switch wakes the board. Without a valid calculator ROM, both positions show the time.

With U4 fitted, PB3 enables the TPS22919 for battery measurements. R24 holds it off during reset. The output `BAT_SENSE` feeds R16 and R17 only during a measurement. QOD discharges the output afterward. The two 47 kΩ resistors and C17 give a time constant of 2.35 ms.

The firmware samples at startup and wake, then every five seconds while active. Each sample takes about 25 ms. At 4.2 V, the divider draws about 44.7 µA while enabled, or about 0.22 µA averaged over time. This estimate excludes the switch, charging transients and MCU. The firmware disables U4 and the ADC before entering Stop mode and suspends sampling. It compares PB1 with the internal reference to estimate cell voltage. The warning starts at 3.40 V and clears at 3.50 V. Calibrate the prototype with a multimeter.

The [STM32F103C8 datasheet](https://www.st.com/resource/en/datasheet/stm32f103c8.pdf#page=44) gives a typical Stop current of about 14 µA with the low-power regulator enabled. Each [TPS22919](https://www.ti.com/lit/ds/symlink/tps22919.pdf) draws a typical 2 nA when off. Measure standby current on the complete board to include the RTC, LSE oscillator, charger, cell protection circuit and leakage through GPIOs and capacitors. Use software shutdown for normal operation. Remove the battery for long-term storage and set the clock after reinstalling it.

## PCB rules and routing

The [custom KiCad rules](retro_506_mcu.kicad_dru) and [project net classes](retro_506_mcu.kicad_pro) are self-contained. The layout builds on the v1.1 copper routing and a two-layer design profile. KiCad can check the board without the original local rule library.

| Net class | Nets |
| --- | --- |
| `Power_Main_HighCurrent` | `VBUS`, `VBAT` |
| `Power_Digital_Rails` | `VCC3V3`, `LED_3V3`, `BAT_SENSE` |
| `USB_Diff_90Ohm` | `MCU_DP`, `MCU_DM`, `USB_DP`, `USB_DM` |

| Net | Trace widths in this layout | Routing notes |
| --- | --- | --- |
| VBAT | 0.45–1.00 mm | The routes from U16 to U8, U7 and U4 stay on the front layer. The rule minimum is 0.40 mm. |
| VBUS | 0.35–1.00 mm | The feed connects U9 to J2 pin 1 and the charger. It uses both layers, with a branch to U3. The rule minimum is 0.30 mm. |
| LED_3V3 | 0.40–1.00 mm | The 1.00 mm feed runs directly from U2 to J2 pin 7 on the front. A 0.9144 mm branch feeds C2, and a 0.50 mm trace connects C2 to TP6. |
| USB_DP and USB_DM | 0.15 mm | Both traces stay on the front without signal vias. The main pair targets a 0.15 mm gap and 90 Ω ±10% differential impedance. The fabricator still needs to confirm the stackup and impedance. |
| COL1 and ROW4 | 0.16–0.305 mm | The keypad area uses wider traces than the controller breakout. The pair has a dedicated 1.00 mm clearance rule. |

The keypad retains the v1.1 row and column order, with horizontal runs on the front and vertical runs on the back. The design requires at least 0.60 mm from a trace to a keypad locating hole and 0.75 mm from a locked mounting ring to a trace on another net. Copper must stay at least 0.25 mm from the board edge.

The rule `(constraint track_angle (min 121))` checks the inside angle between connected traces on the same layer. Standard bends use 135°. KiCad 10 takes the angle without a unit suffix. See the [KiCad PCB Editor manual](https://docs.kicad.org/10.0/en/pcbnew/pcbnew.html).

The silkscreen rule applies to printed markings, solder mask openings and pads. This scope avoids counting covered copper, tracks and assembly graphics as silkscreen. Both the board setting and the custom rule specify 0.10 mm clearance. The local Y2 footprint retains KiCad's 3215 crystal pads and shortens two silkscreen lines.

The PCB file contains 226 via objects. Of these, 119 are on GND, including the 22 locked mounting rings. SWCLK has two vias and SWDIO has one. The LED clock and data signals run in parallel on the back for part of their route. Ground vias near U8's exposed pad help spread heat. Verify copper thickness, header contact ratings, temperature rise and impedance before fabrication.

## Verification

KiCad CLI 10.0.8 reported the following results for the v1.3C mainboard. The schematic and BOM list 117 components. Only R26 is marked DNP.

| Check | Result |
| --- | --- |
| Electrical rules (ERC) | 0 violations |
| PCB design rules (DRC) | 0 violations |
| Unconnected items | 0 |
| Schematic and PCB differences | 0 |

The `LED_3V3` route uses 135° bends. DRC passed both with the saved copper fills and after refilling all zones. Run these commands from this directory to repeat the checks. Both should return exit code 0.

```sh
kicad-cli sch erc --format json --exit-code-violations -o erc.json retro_506_mcu.kicad_sch
kicad-cli pcb drc --format json --all-track-errors --refill-zones --schematic-parity --exit-code-violations -o drc.json retro_506_mcu.kicad_pcb
```

Tests on separate copies confirmed that DRC detected 45° and 90° bends, insufficient clearance around locating holes and mounting rings, insufficient spacing between COL1 and ROW4, and undersized VBAT traces. The mechanical comparison against v1.1 covered the orientation, position, pads and hole diameters of 46 fixed components. The 22 mounting holes, board outline and row and column assignments of all 40 keys matched v1.1.

### Prototype checklist

1. Check polarity and look for shorts. Power up with a current limit and measure the supply rails.
2. Test SWD, both USB-C plug orientations, the keypad matrix, display digit order, PWM waveforms, RTC retention, buzzer operation and temperature rise during charging.
3. Disconnect USB and the debugger. Measure standby current. J2 pin 7 and the four display signals should be close to 0 V. TP3 should read close to 0 V with U4 fitted or about half the cell voltage with R26 fitted.
4. Keep the battery installed and connect a USB source that supports the charging load. In standby, confirm that the display stays dark with J2 pin 1 powered. During operation, check that PB3 returns low after each sampling interval of about 25 ms.
5. Repeat the checks at low and full charge.

Hardware validation, USB compliance testing and production approval remain open for this layout.

[STM32F103C8 datasheet](https://www.st.com/resource/en/datasheet/stm32f103c8.pdf) · [RM0008 reference manual](https://www.st.com/resource/en/reference_manual/rm0008-.pdf) · [AN4879 USB hardware design](https://www.st.com/resource/en/application_note/an4879-introduction-to-usb-hardware-and-pcb-guidelines-using-stm32-mcus-stmicroelectronics.pdf)
