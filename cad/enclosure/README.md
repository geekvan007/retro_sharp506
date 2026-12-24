# Retro 506 enclosure

The two shells measure **151 × 186 × 50.4 mm** together, excluding the switch lever, USB plug and feet. This version keeps the stepped USB-C opening and adds 0.60 mm above and below the outer recess. **If you already have the original lower shell with a straight rear edge, replace only the upper shell.**

[Print files](#print-files) · [USB-C fit](#usb-c-fit) · [Assembly](#assembly) · [Display and bracket dimensions](../assembly/README.md)

![Render of the translucent blue upper shell, dark gray base and optional orange paint](assembled.jpg)

The mainboard sits 3.00 mm inside each outer edge. The walls and floor are 2.40 mm thick, leaving a nominal 0.60 mm gap around the board. The base tapers inward by 1.65 mm and ends in a 0.48 mm chamfer at 45°. The front and side chamfers around the keypad measure 1.60 and 1.80 mm respectively. The display, key legends, colors and transparency in the renders are illustrative.

![Tapered base, chamfered edges and four recessed screw heads](underside.jpg)

## Exploded view

[Online 3D viewer](https://geekvan007.github.io/retro_sharp506/assembly/) · [Full-resolution drawing](exploded/506-exploded-en.png) · [Offline viewer](exploded/506-exploded.html) · [FreeCAD assembly](exploded/506-exploded.FCStd)

Open the online viewer or download the HTML file for offline use. Drag to rotate, scroll to zoom, and move the slider to separate the parts. Select a part name to hide or show it. For a side view of the display assembly, select **Assembled**, hide the keycaps and upper shell, then select **Side**.

The model uses the v1.3C production STEP file for the board outline, holes and available components. The board thickness follows the physical build at 1.20 mm. The KiCad layout supplies additional mounting and switch positions. The orange brackets support the 1.00 mm LED board at 33.3°. The battery holder, switches, keycaps and some electronic components use simplified shapes. The view omits wiring and screws. Follow the [assembly steps](#assembly) for the actual insertion sequence.

## Board compatibility

The v1.1, v1.2 and v1.3C boards share the same mounting arrangement. A comparison of the [v1.1 layout](../../hw/sch/retro_sharp506_v1.1/retro_sharp506_v1.1.kicad_pcb), [v1.2C mechanical data](v1.2C-mechanical.json) and [v1.3C layout](../../hw/sch/retro_506_mcu/retro_506_mcu.kicad_pcb) confirmed the 145 × 180 mm outline, 22 large holes and 40 key switch locations. S1, U9, D2, D3, U16 and J2 also share the same positions and orientations.

The v1.2 comparison uses a local KiCad history snapshot (`1c88dc6`) with v1.2C on the silkscreen. Compatibility with other minor revisions follows the reported physical build. Reference designators may vary. The capacitor under the v1.1 display clears the installed assembly, so the upper shell has a continuous wall beside the right bracket.

## Print files

All dimensions are in millimeters. Print at **100% scale**. Each STL has its lowest point at Z = 0. Use the STEP file for assembled positions. Start with the rear panel samples and your actual charging cable.

| Part | Files | What to check |
|---|---|---|
| Two shells | [Upper](upper.stl) · [Lower](lower.stl) | Print one of each. |
| LED board brackets | [Left](../left_bracket_v1.1.stl) · [Right](../right_bracket_v1.1.stl) | Print the two mirrored parts. The PCB slot is 1.10 mm high. |
| Insert gauge | [STL](insert-gauge.stl) | From the clipped end, the holes are Ø3.20, 3.30, 3.40, 3.50 and 3.60, all 3.60 deep. Use the same material, orientation and finishing process as the upper shell. |
| Rear panel | [Upper](fit-rear-upper.stl) · [Lower](fit-rear-lower.stl) | Align the rear right mounting hole. Test plug insertion, switch travel, both indicators and the corner fastener. |
| Front left corner | [Upper](fit-left-upper.stl) · [Lower](fit-left-lower.stl) | Check the screw and insert fit and press the nearby keys fully. |
| Front right corner | [Upper](fit-right-upper.stl) · [Lower](fit-right-lower.stl) | Repeat at the right corner. The cut faces on all three test pieces mark the limits of the samples. |
| Optional clear cover | [DXF](lens-optional.dxf) · [STL](lens-optional.stl) | 111.8 × 35.2 × 1.0 with 2.50 corner cuts. The seat is 1.30 deep with 0.35 clearance per side. The inner face sits 2.20 above the displays. |

The [STEP file](enclosure.step) contains three solids for the two shells and the cover. The [FreeCAD model](enclosure-usb69.FCStd) also shows both boards, brackets, displays, keycaps, switches, connectors and fasteners. See the [mounting drawing](mounting.svg) and [build script](build.py) for details.

### Brass inserts and screws

Use four **M2.5 × 3 mm** knurled brass inserts with a maximum outside diameter of **3.60 mm**. Each pilot hole is Ø3.40 mm, 3.60 mm deep, with a short lead-in chamfer. Seat the inserts flush with the upper shell's PCB contact surface. The model shows the 0.20 mm diametral interference before installation and 0.60 mm of space below each insert.

- **Thermoplastic suitable for heat setting.** Test the gauge first, then the front corner samples. Check that each insert sits flush, resists rotation and leaves no raised rim on the boss.
- **Standard clear SLA resin.** Wash and fully post-cure the part. Use the gauge to find a slip fit with room for a thin adhesive layer. Enlarge the pilots concentrically to that diameter, keeping the 3.60 mm depth. Bond the inserts and keep adhesive out of the threads. Avoid heat setting or forcing them in. See [Formlabs' guide to threaded inserts](https://formlabs.com/blog/adding-screw-threads-3d-printed-parts/).
- **Fasteners.** Use four PWM2.5 × 6 × 6 screws. The lower shell has Ø3.00 through holes and Ø6.70 flat-bottom counterbores 6.20 deep. A 6.00 shank passes through 2.00 of plastic and 1.20 of PCB, leaving 2.80 of thread engagement. The model assumes Ø6.00 heads, 2.50 high. Check the actual head size, shank length and usable thread depth before assembly. Keep the existing bracket fasteners.

## Mounting and clearances

![Inside faces of the upper and lower shells](interior.jpg)

![Corner screws, center pins, edge supports and rear panel openings](mounting.svg)

The origin is the top surface at the rear left corner of the mainboard. X increases to the right, Y toward the keypad and Z upward. The FreeCAD and STEP files use **negative Y** toward the keypad.

| Feature | Dimensions and location |
|---|---|
| Four corner screws | X 3.048 or 141.986, Y 2.962 or 176.952. Each screw passes through the lower shell and an existing Ø3.50 PCB hole into an upper shell insert. Only the corners take screws. |
| Three locating pins | X 62.992, Y 72.050, 117.008 and 161.966. The lower supports end at Z −1.20. The Ø2.00 pins pass through Ø2.50 board holes and end at Z 1.80. The upper stops sit at Z 0.12. Their Ø2.50 blind holes end at Z 2.30, leaving 0.50 above the pins. |
| Edge supports | X 0 to 2.40 and 142.60 to 145, Y 78 to 102. Each unthreaded support measures 2.40 × 24 with 0.12 clearance above the PCB. |
| Keycaps and front bosses | Standard caps measure 18 × 18 and double caps 18 × 36.5. Both are 9 high. The 0 key is horizontal and the equals key vertical. At full travel, the skirt sits at Z 5.40 and the front boss at Z 4.40, leaving 1.00. The minimum modeled clearance across all 40 keycaps during travel is about 0.976. |
| Display | The 1.00 LED board sits at 33.3° with both 3661AGG modules flush against it. The 108.50 × 31.90 opening covers the digits and indicators. CON2 and its cable face the back of the board. |

## Rear panel

![Rear of the enclosure](rear.jpg)

![USB-C port, charging indicators D2 and D3, and S1 slide switch](indicators.jpg)

The upper shell surrounds both openings. The seam stays at Z −2.40. The inner USB-C opening, switch opening and indicator holes retain their original sizes.

| Feature | Location and opening |
|---|---|
| U9 USB-C receptacle | X 129.528. The measured metal housing is 9.00 × 3.30. With its bottom on the mainboard, the center is at Z 1.65. The inner opening is **9.90 × 4.20**, Z −0.45 to 3.75. |
| USB-C recess | The outer opening increased from 13.35 × 6.40 to **13.35 × 7.60**, Z −2.15 to 5.45. The recess remains 1.60 deep. At the shoulder, the opening increased from 12.90 × 6.10 to **12.90 × 7.30**, Z −2.00 to 5.30. |
| S1 slide switch | X 104.382. The [SS12F23 drawing (English redraw)](../../hw/sch/retro_506_mcu/Sharp506.pretty/SS12F23.jpg) shows a 3.00 square lever with 3.50 travel, sweeping a width of 6.50. The **7.30 × 3.90** opening spans Z 0.80 to 4.70, centered on the 5.50 body. The outer recess is 1.25 deep. |
| D2 and D3 indicators | X 120.638 and 118.098, Y 3.304, pitch 2.54. Two **Ø1.50** holes slope up 22° toward the rear from the LED surface at Z 0.80. View from slightly above. A thin filter film can be fitted inside. |

### USB-C fit

![Rear opening and center section showing the plug against the shoulder](usb-fit.svg)

A centered **6.90 mm** plug overmold has 0.35 mm clearance above and below at the mouth and 0.20 mm at the shoulder. The height check used an 11.60 mm wide gauge. A plug that stays **14.00 mm wide** at its nose will catch on the sides. Check the width and corner radii over the first 1.60 mm of the overmold.

The footprint puts the receptacle face about 0.456 mm beyond the PCB edge. This leaves **0.94 mm** between the shoulder and the receptacle. Fully insert the cable into the bare board and measure the gap from the overmold to the receptacle face. If it is less than 0.94 mm, the shoulder may limit insertion. Verify insertion depth and charging with the printed samples.

The narrow strip above the seam measures 0.25 mm at the mouth and 0.40 mm at the shoulder. The inner sill is 0.80 mm thick and 1.95 mm high. Keep print supports away from the thin outer edge. Use the straight rear edge on the lower shell. If you have a lower shell with a local notch from the through-opening revision, use the [current lower shell](lower.stl).

## Assembly

1. Install the inserts and place the upper shell upside down on a soft pad. Leave the lower shell, keycaps and cover off. Fit the switches, brackets and display to the mainboard and tuck the display cable behind it.
2. **Insert the connector edge first.** Raise the keypad edge about 7.5°. Start with the board about 3 mm toward the keypad so the lever clears the rear wall. Align the connectors with their openings and slide the tilted board toward the rear. Lower the keypad edge slowly. Keep pressure off the lever.
3. Check that the board sits on all four corners and both edge supports. Align all three pins with the center holes and lower them straight into the upper shell's blind holes. Allow for solder joints, bracket screws and wiring. The space under the PCB is 5.80 mm above the floor and 4.35 mm above the center rib.
4. Start all four screws from below, then tighten gently in a diagonal pattern. If the seam opens, check the pins and wiring. Turn the unit upright and install the keycaps and optional cover. Press every key fully and check the switch, USB-C cable and charging indicators.

## Verification and rebuild

FreeCAD 1.1.4 checks covered the four corner holes, three locating holes, support surfaces, both shells, cover and six display assembly solids. The checks also included all 40 switches and keycap travel, both SM1 positions, a simplified Ø12.2 × 6.5 envelope for BZ1 on the MCU board, the screw paths, both rear sills and the two indicator light paths.

The insertion check found no interference at 26 sampled positions during approach, rearward travel and lowering. The model assumes 4 mm of key travel and omits some components, solder joints and wiring. The samples do not establish clearance throughout the full motion, printing tolerances or part strength. The enclosure has yet to be physically test-printed.

The script reads two mainboard layouts, the v1.2C mechanical data, the LED layout and the reference model in [assembly](../assembly/README.md). It builds the shells, clear cover, fit samples and insert gauge, checks that the STL meshes are watertight and reopens the STEP export for comparison. The illustrations and exploded views are generated separately.

Run the following command from this directory in PowerShell. Adjust the path to the Python interpreter bundled with FreeCAD.

```powershell
& 'D:\FreeCAD\FreeCAD_1.1.4-Windows-x86_64-py311\bin\python.exe' -B .\build.py --motion
```
