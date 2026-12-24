# Retro 506 display assembly

The mainboard, two brackets, LED board and two 3661AGG displays occupy **145.00 × 180.00 × 36.16 mm**. The highest point on the display face sits **34.96 mm above the mainboard**. These measurements exclude the keycaps, switches, connectors, indicators, battery holder, wiring, solder joints, screw heads and enclosure.

[STEP assembly](sharp506-display.step) · [FreeCAD model](sharp506-display.FCStd) · [Dimensioned drawing](display-dimensions.svg) · [3661AGG package drawing](LED_3661AGG.webp) · [Enclosure and printing guide](../enclosure/README.md)

![Side view, display face, mainboard plan and window dimensions](display-dimensions.svg)

## Board thickness and mounting

**Use a 1.20 mm mainboard and a 1.00 mm LED board.** These are the board thicknesses used in the physical assembly. The two original KiCad files specify 1.60 mm, but the bracket slots are only 1.10 mm high. Specify both thicknesses when ordering boards.

The reference model uses the v1.1 mainboard outline and mounting holes. The v1.2C and v1.3C layouts share those dimensions. See the [compatibility notes](../enclosure/README.md#board-compatibility) for differences between revisions.

Fit the left and right brackets flush with the outer edges of the mainboard. Center the LED board between them and align all four mounting holes. The display slopes **33.3°** from the mainboard, with the high edge toward the battery. Route the CON2 header and cable behind the LED board.

| Bracket | Print file | Parametric model |
|---|---|---|
| Left | [Left STL](../left_bracket_v1.1.stl) | [Left FreeCAD file](../left_bracket_v1.1.FCStd) |
| Right | [Right STL](../right_bracket_v1.1.stl) | [Right FreeCAD file](../right_bracket_v1.1.FCStd) |

The physical build uses M2.5 fasteners at six base holes and four holes on the inclined rails. The nominal Ø2.50 mm PCB holes leave no radial clearance for an ideal Ø2.50 mm shank. With the brackets centered, the largest modeled offset between base and board hole centers is about 0.131 mm. Check the finished holes, thread diameter and available adjustment before tightening. The original hole sizes are unchanged.

## Reference coordinates

All dimensions below are in millimeters. The origin is the **top surface at the rear left corner of the mainboard**. X increases to the right, Y toward the keypad and Z upward. **Negate Y when entering these coordinates in FreeCAD or STEP.**

| Component | X range | Y from rear edge | Z range |
|---|---:|---:|---:|
| Mainboard | 0 to 145 | 0 to 180 | −1.20 to 0 |
| Left bracket | 0 to 13.50 | 10 to 55 | 0 to 26.71 |
| Right bracket | 131.50 to 145 | 10 to 55 | 0 to 26.71 |
| LED board | 5.25 to 139.75 | 15.40 to 47.50 | 7.77 to 29.34 |
| U1 display | 28.70 to 72.20 | 16.29 to 31.83 | 21.43 to 34.96 |
| U2 display | 72.70 to 116.20 | 16.29 to 31.83 | 21.43 to 34.96 |

Each display is modeled as a **43.50 × 14.00 × 7.00 mm** body seated flush against the LED board. Each additional 1.00 mm of standoff perpendicular to that board raises the display face by 0.836 mm and moves it 0.549 mm toward the keypad.

## Display window

The display centers are 44.00 mm apart with a 0.50 mm gap between packages. In the plane of the display, the two faces span **87.50 × 14.00 mm**. Their projection onto the mainboard is 87.50 × 11.70 mm. The combined center is 0.052 mm left of the mainboard centerline.

Measured from the upper left corner of the LED board along its face, the centers of U1 and U2 are (45.198, 7.404) and (89.198, 7.404). The following points use the mainboard coordinates defined above.

| Point on the display face | X | Y | Z |
|---|---:|---:|---:|
| A, midpoint of upper edge | 72.448 | 20.130 | 34.964 |
| C, center of both displays | 72.448 | 25.981 | 31.121 |
| B, midpoint of lower edge | 72.448 | 31.831 | 27.278 |

In FreeCAD, use the front face of U1 or U2 as a reference plane. The combined center is **(72.448, −25.981, 31.121)** and the outward unit normal is **(0, −0.549023, 0.835807)**. Offset the plane along this normal, keeping the long edge parallel to the mainboard X axis.

- A window for the two displays alone would measure **88.50 × 15.00 mm** with 0.50 mm clearance on each edge. Check the visible area, corner radii and tolerances on a sample.
- With the inside of a clear cover 1.00 mm above the display face along the normal, its center moves to (72.448, −26.530, 31.957). Its upper edge reaches Z 35.80 before adding the cover thickness. The window extends 0.096 mm beyond the upper edge of the LED board. Keep the retaining lip clear.
- The rear CON2 pin row sits at X 120.437. The pin nearest the keypad is about 15.95 mm above the mainboard. Allow room for the cable bend.
- Indicators D1 through D7 sit below the two displays. The [matching enclosure](../enclosure/README.md) uses a larger **108.50 × 31.90 mm** opening so the indicators are visible too.

## Source files and verification

The model uses the [LED board layout](../../hw/sch/retro_sharp506_led/retro_sharp506_led.kicad_pcb), [v1.1 mainboard layout](../../hw/sch/retro_sharp506_v1.1/retro_sharp506_v1.1.kicad_pcb) and the two bracket models linked above. The [3661AGG package drawing](LED_3661AGG.webp) is an English redraw of the R3661 reference. Use the printed dimensions for layout. Each 14-pad footprint has a 2.54 mm pitch and 10.72 mm row spacing.

The STEP and FreeCAD files each contain six solids. All 15 pairs had zero overlap volume in FreeCAD 1.1.4. Reopening the STEP file confirmed the solid count, volumes, centers of mass and overall dimensions. The PCB models include selected mounting, display and header holes. The models omit the other components and fasteners.
