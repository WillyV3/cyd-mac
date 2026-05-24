# Case — mini_deck v0

3D-printed bifold clamshell. Closed envelope **150 × 80 × 49.5 mm**
(52 mm at the screen-bump). Pocket-sized handheld profile when shut,
laptop-pose when open.

![open](../docs/images/mini_deck_open.png)

## Files

```
stl/
  bottom_shell.stl                 case body + PiSugar standoffs + USB-C cutout + 2 switch cutouts + cradle bosses
  top_shell.stl                    lid with CYD-shaped 5mm hump for board clearance + back-top fillet roll
  faceplate.stl                    removable: screen aperture + bezel + 4 CYD standoffs + 7mm power button well
  kb_cradle.stl                    removable: 115 mm wide, fits Rii mini BT keyboard
  hinge_pin_L_3mm_steel.stl        printable hinge pin, left half
  hinge_pin_R_3mm_steel.stl        printable hinge pin, right half
src/
  mini_deck_v0_bifold.py           build123d source — main model
  clamshell_hinge.py               reusable piano-hinge module
  PROJECT.md                       dimensional decisions, geometry traps, rebuild commands
```

## Renders

| | |
|---|---|
| ![open](../docs/images/mini_deck_open.png) | ![closed](../docs/images/mini_deck_closed.png) |
| Open, 110° (laptop pose) — main view | Closed (handheld profile) — screen-bump visible |
| ![exploded](../docs/images/mini_deck_exploded.png) | ![open90](../docs/images/mini_deck_open90.png) |
| Exploded — faceplate lifted 35 mm | Side profile, 90° |

## Design notes (read before printing)

- **Hinge.** 7-knuckle printed piano hinge with a 2-piece 3 mm pin —
  slides in from either end so the print stays single-pass. The printable
  pin files work. **3 mm steel music wire works better** if you have any.
- **CYD mount.** Standoff pitch is **79 mm**, not the CYD PCB's nominal
  80 mm (asymmetric nudge: right +2 mm, left +3 mm toward the power
  button). To bolt down, slightly enlarge the right-side mount holes on
  the PCB, or run unbolted.
- **Power button.** 7 mm panel-mount push button, sunk into a concave
  dish on the faceplate. Wire it inline on PiSugar 5V to kill all power,
  or on CYD 5V to kill just the screen.
- **PiSugar 3.** Mounts UNDER the keyboard cradle (Pi Zero footprint, 58
  × 23 mm pitch). USB-C charging port + 2 onboard switches expose through
  a recessed cluster on the front wall.
- **Pi Zero 2W** is **loose storage** in the right-side strip (no mount,
  no Pi USB cutout). To reflash, pull it out.
- **Cable conduit.** Bezeled 10 × 6 mm holes in the middle B-knuckle gap
  on BOTH the lid back face AND the bottom-shell back wall. Run a small
  ribbon or 3-wire harness across the hinge gap through these.

## Building from source

```sh
pip install build123d
cd case/src
python mini_deck_v0_bifold.py    # generates STLs
```

See [`src/PROJECT.md`](src/PROJECT.md) for dimensional rationale + rebuild flow.

## Print settings

- 0.2 mm layer height, 4 walls, 15-20 % infill
- PETG or ABS recommended (the hinge fatigues in PLA)
- All parts fit a Bambu A1 Mini bed (180 × 180 mm)

## BOM (beyond the electronics)

| Qty | Part |
|---|---|
| 4 | M2 × 6 self-tapping screws (board mounts) |
| 4 | M2.5 × 8 self-tapping screws (case halves) |
| 1 | 7 mm panel-mount tactile push button (power) |
| 1 | 3 mm × ~115 mm steel music wire (hinge pin — optional, replaces printed pin) |
| 1 | PiSugar 3 (battery + UPS for the Pi) — optional but recommended |
