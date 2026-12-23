# Actua case (draft)

A two-piece, support-free printable case for the joint board.

| Part | What it is | Print it |
|---|---|---|
| `frame` | low ring behind the PCB (7 mm deep, motor side). It protects the lead tails and carries the catch grooves | PCB face down |
| `cover` | one shell over the components, with the snap arms, connector openings and the Studio Sanka logo | roof down, on a textured plate for the matte look |

Files are in `out/`: `cover_print.stl` and `frame_print.stl` (already in print orientation), `cover.step`, `frame.step`, `assembly.step` and `preview.png`.

<img src="../../docs/images/actua-exploded.webp" alt="Exploded render: cover, driver module, board, standoffs, frame, motor" width="260"> <img src="../../docs/images/actua-enclosure-iso.webp" alt="Render of the cover" width="420">

**Status: not printed yet.** Everything below is checked in software only (see "What was checked"). Print the small test first (see "Before the full print").

## Design

- **Click-on cover.** Four snap arms (two per long side), each 12 mm wide with a 0.7 mm barb. The barb catches a groove in the frame. The retaining face is 45°, so it clicks on and pulls off by hand. Estimated strain is about 1% in PETG.
- **Connector openings** are notches open to the rim, so nothing bridges, and their edges are rounded (R0.7 to 0.8 mm). The motor-lead opening runs straight into the two left clip arms, with no thin wall between: 24 V and CAN in (top), USB-C (top), 24 V and CAN out (bottom), the three right-angle servo headers (bottom), the motor lead (left).
- **Roof** has a 16 × 24 mm window over the TMC2209 module (long, because its heatsink can sit anywhere along the module), vent slots over the buck regulator, and the logo.
- **Motor.** The frame is a ring with an open middle, so the two M3 standoffs, the AS5600 and the magnet gap are untouched. It stops 2.5 mm short of the motor face.
- **Frame ring** has pockets where lead tails of through-hole parts land on it (found from the KiCad pad positions).

## Clean PCB model and full assembly

`python build_clean_pcb.py` writes `out/Actua_v1.3_clean.step`: the board with a drilled hole for every pad (round holes, the AS5600 slots and the standoff holes) and every part placed from the KiCad footprints. `python build_case_assembly.py` then wraps the cover and frame around it and writes `out/Actua_v1.3_in_case.step` (about 2 minutes).

What the clean model fixes compared with the raw KiCad export:
- CIN1, COUT_LD1, UCN1 and R2 were sunk into the board because their library models do not stand on the origin. They are lifted so the body rests on the board.
- JDR3, JPW1, JPW2, UBK1, ULD1 and DBK1 had their pins off their holes by 0.5 to 3.55 mm. Each part is shifted in x/y so its leads land in its holes.
- Lead tails are cut to 1.5 mm behind the board, and the AS5600 header pins are cut to a 1.5 mm tail in front.
- The motor has the rear face (the end with the connector) 9.5 mm behind the board, the shaft pointing away, and the connector on the left (JDR3) side.
- The AS5600 module sits with its header pins in the seven slots, plastic against the board back face.

The KiCad standard-library models are not in the repository, so the sockets (JDR1, JDR2, JMC1, JMC2), servo headers (J1 to J3) and COUT1 are stand-ins with real pins through the holes. The ESP32-C6, TMC2209 and TMC heatsink are stand-ins. All are named "(simplified)". No XL4016 heatsink is modelled.

Checked in software only: every part overlaps the drilled board by under 0.3 mm³ (square pins in round holes), no two parts overlap above 0.5 mm³, and no component touches the cover or frame. The motor orientation was set from the model geometry and compared by its bounding box, not against a render.

## Blender file

`out/Actua_v1.3_in_case.blend` has the case, board and every component without the motor, one object per part, in three collections (Case, Board, Parts). Units are metres, the board is centred on the origin, and the render engine is Cycles. The cover material is translucent so the board shows through; set its Transmission Weight to 0 for an opaque cover. Rebuild with `python export_blender.py` and then `blender -b -P make_blend.py` (made with Blender 5.2).

## How the case holds the board

The cover clips onto the frame with four snap arms, and the frame ring sits under the board edge. Three clamp pads inside the cover walls (left at y 10 to 18 and 42 to 50, right at y 32.5 to 39, in KiCad-local y from the top) press on the PCB front face with 0.05 mm of preload, so the board is held between the pads and the frame ring and cannot slide up or down. The board itself is held to the motor by the two M3 screws. The pads are 45 degree gussets, so they print without supports. The pads sit where no component or pad is, from the real part geometry.

## Assumptions to replace with measurements

There was no assembled board to measure, so these are deliberate overestimates.

- `H = 30` mm roof height above the PCB. It is set by the buck regulator with a heatsink (assumed 28 mm), CIN1 (20 mm) and the TMC2209 module with heatsink (assumed 22 mm). Measure these and lower `H` in `build_case.py`.
- With these numbers the TMC heatsink sits below the roof, so the window is a vent and not a protruding heatsink. If the real heatsink is taller than `H`, it will poke through the window.
- Servo headers J1 to J3 are modelled as right-angle with pins pointing out of the bottom edge (confirmed by the board owner, pin length unknown). The notch is 30 mm wide and 9 mm tall.
- Board corner radius 4 mm is read off the render. Check the real board.
- The TMC2209 module, ESP32 module and screw-terminal heights are typical values, not measured.

## Logo

The Studio Sanka logo ("sanka_") is on the roof. It was traced from the website's `sanka-logo.png` with potrace (`brand/sanka-logo.svg`) and turned into solids by `logo.py`. The letters stand flush with the roof and are outlined by a 1 mm groove, 0.8 mm deep, so they read as raised. Letters proud of the roof cannot print on a roof-down part. Change `LOGO_W` (mm) in `build_case.py` to resize it.

## What was checked

Run `python build_case.py` (needs `cadquery`, `numpy`). It reads the KiCad board for pad positions.

- Both solids are valid and single-body.
- Zero overlap between cover, frame, PCB, motor, standoffs and the lead tails behind the PCB.
- No collision between the cover and the overestimated part boxes, except one false hit on D1 (0.84 mm³): the box corner pokes into the rounded corner of the cover, the diode itself does not.
- Overhang scan in print orientation: nothing steeper than 45° except the items below.

What the scan still flags:
- The first 0.7 mm of the cover's rounded top edge (R2.5). This is the stair-stepped start of the fillet on the bed. If it prints rough, reduce `TOP_FILLET`.
- The 0.8 mm groove around the logo letters, which prints as a short bridge.
- The frame's 0.55 mm shoulder and the 12 small pockets for lead tails.

**Not checked:** how the snap arms feel and hold, tolerances on your printer, and the real fit around the parts. These need a print.

## Before the full print

1. Print the frame first (small, fast) and check it sits on the board with no collisions on the back.
2. Print the cover in PETG or ASA. PLA is not suitable: the buck regulator dissipates about 5 W and PLA softens near 55 °C.
3. If the arms are too tight or loose, change `GAP`, the barb depth in `barb` and the groove depth in `groove`.

## Files

- `build_case.py` – the model, checks and exports.
- `pcb_data.py` – reads pad positions from `hardware/pcb/kicad/`.
- `logo.py` – turns the traced logo into CAD faces.
- `brand/sanka-logo.svg` – the traced logo.
- `preview.py` – makes `out/preview.png`.
