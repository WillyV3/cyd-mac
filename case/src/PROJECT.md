# mini_deck — bifold clamshell pocket gadget

A 150 × 80 × 49.5 mm closed-envelope clamshell for travel. Bottom shell holds:
a removable kb cradle (LEFT side) for a Rii mini 107×58×10 mm keyboard; a
PiSugar 3 mounted on 4 standoffs under the cradle (USB-C + 2 onboard switches
exposed via a recessed control-panel cluster on the front wall); a Pi Zero 2W
loose in a ~29 mm-wide strip on the RIGHT. Lid holds: a removable bronze
faceplate carrying a CYD ESP32-2432S028R 2.8" touchscreen with 4 thicker
M2.5 standoffs (asymmetric nudge toward the power button), screen aperture
framed by a raised+chamfered bezel, and a 7 mm power push-button in a
concave dish bezel on the user-facing side.

## File map

```
mini_deck/
  mini_deck_v0_bifold.py        # SOURCE of truth (build123d)
  mini_deck_v0_bifold.step      # generated STEP — DO NOT hand-edit
  .mini_deck_v0_bifold.step.js  # STEP-module sidecar (sliders + animation)
  export_print_stl.py           # one-shot: splits compound -> per-part STL
  PROJECT.md                    # this file
  fold_test/                    # old fold-angle STEPs (stale)
~/projects/cad-lab/
  clamshell_hinge.py            # REUSABLE hinge module (extracted from this project)
~/bambulabs/mini_deck/          # STL output dir (re-run export_print_stl.py to refresh)
```

## Rebuild & inspect

```bash
# Regenerate STEP (closed pose for sidecar to animate from)
cd ~/projects/cad-lab
LID_OPEN_DEG=0 ./.venv/bin/python \
  .claude/skills/cad/scripts/step/__main__.py \
  mini_deck/mini_deck_v0_bifold.py

# Re-export all 6 STLs to ~/bambulabs/mini_deck/
./.venv/bin/python mini_deck/export_print_stl.py

# View in CAD Explorer (start with the render skill's dev:ensure)
# http://127.0.0.1:4178/?file=mini_deck/mini_deck_v0_bifold.step
```

## Compound child order (matters for `o1.N` selectors)

| `o1.N` | label                     | swings? | notes |
|--------|---------------------------|---------|-------|
| o1.1   | bottom_shell              | no      | case body + rim + 7 L-B-L-B-L-B-L knuckles + 4 cradle mount bosses + 4 PiSugar standoffs + 4 cord pass-throughs (middle B-pillar skipped — cable conduit) + USB-C + 2 switch cutouts in recessed front panel + cable conduit bezel on back wall |
| o1.2   | top_shell                 | yes     | lid shell + 4 L knuckles + 4 corner bosses for faceplate + back-top R=8 fillet roll + soap-bar fillets on front/sides/verts/bot + cable conduit bezel on back face |
| o1.3   | faceplate                 | yes     | bronze, removable: CYD aperture w/ raised bezel + chamfer, 4 thicker (OD=7) CYD standoffs with asymmetric X nudge, 7mm power button well with concave dish bezel, 4 corner clearance holes with concave dish bezels |
| o1.4   | kb_cradle                 | no      | bronze, removable: 115mm-wide dais + 3 walls (front open) + thumb notch + 4 stepped countersink screw holes |
| o1.5   | hinge_pin_L_3mm_steel     | no      | 3mm music wire, ~72 mm long, slides in from left |
| o1.6   | hinge_pin_R_3mm_steel     | no      | same, from right |

## Sidecar parameters

- `lid_open_deg` (0–130°, default 110)
- `faceplate_lift_mm` (0–40 mm, default 0) — validates screws disengage cleanly

**Hinge axis: Y=36.5, Z=29.25** (mirror Python `Y_HINGE`/`Z_HINGE`; sidecar
constants are hardcoded — update when geometry shifts).

## Hard-won geometry traps (READ if you touch this code)

1. **ShapeList silent-fail trap.** When `shell += part` is called with a part
   that doesn't touch shell material, the result is a `ShapeList` instead of
   a fused Solid, and `_as_part()` silently drops every floating element
   except the main solid. **ALWAYS anchor `+=` additions to existing shell
   material** (e.g., standoffs from Z=WALL up, not Z=cavity_floor up).

2. **Fillet cascade ordering.** Big fillets and small fillets fight each
   other. The lid perimeter cascade that works:
   `verts -> front+side top -> front+side bot -> back-top R=8 LAST`. Doing
   back-top first breaks the verts/top filters with phantom edges.

3. **Cavity overcut.** Cavity Z_bot extends 1mm BELOW the lid bottom face
   so the cavity cleanly cuts through. The inner cavity edges then appear
   at Z=LID_Z_BASE — filter the outer bot-edge fillet with X/Y range to
   exclude these.

4. **Back-top narrow filter.** The R=8 back-top fillet only works when
   filtered to the central back-top edge (`abs(Y-33)<0.5 AND length>15`).
   L-pillar tab top remnants pollute a broader filter.

5. **VAIO vert fillets MUST be pre-union.** The L-pillar tab's 4 vertical
   corners must be filleted BEFORE the cylindrical knuckle is unioned in.
   Post-union, the vert edges terminate against the cylinder tangent curve
   and OCC chokes. Done inside `_back_pillar()` / `clamshell_hinge.back_pillar()`.

6. **CYD standoff asymmetric nudge breaks board fit.** Right standoffs are
   at X=+30, left at X=-49 → effective pitch 79mm (vs CYD PCB's fixed 80mm).
   You'll need to drill out the right-side PCB holes or accept a friction
   fit.

7. **Cradle countersink depth must be LESS than dais thickness.** With
   KB_CRADLE_RAISE=1.5 and COUNTERSINK_DEPTH=1.5 (old value), the countersink
   ate the entire dais leaving no shoulder — cradle slid right past the
   5mm bosses. Now DEPTH=0.7 leaves a 0.8mm shoulder.

8. **Faceplate Power-text orientation is hard** — text written on Plane.XY
   reads mirrored from the user side of the lid AND rotates with the lid.
   The "Power" label was REMOVED rather than nail this; if you re-add it,
   use `Plane(x_dir=(1,0,0), z_dir=(0,0,-1))` and verify in the OPEN pose.

9. **Concave bezels = Sphere subtraction.** Use the spherical-cap formula
   `R = (a² + h²) / (2h)` to compute sphere radius for a given cap dia (2a)
   and depth (h). Used for power button + 4 faceplate corner screw heads.

## Current locked dimensions

```python
OUTER_W = 150.0; OUTER_D = 80.0
BOTTOM_SHELL_H = 22.5; TOP_SHELL_H = 13.0
LID_OUTER_WALL = 4.0           # thicker than case WALL=2.5 for fillet headroom
LID_CLEARANCE = 0.5             # lid flush against rim
RIM_RAISE = 13.0; MAX_LID_OPEN_DEG = 130.0

KB_W=107, KB_D=58, KB_H=10
KB_POCKET_CLEAR_X = 3.0        # tray is 2mm wider than min
KB_CRADLE_RAISE = 1.5
KB_CRADLE_X_CENTER = -15.6     # LEFT side
KB_CRADLE_Y_CENTER = -5.1

CRADLE_CLEAR_ID = 2.7          # M2.5 shaft (smaller than 5mm boss)
CRADLE_COUNTERSINK_OD = 5.0
CRADLE_COUNTERSINK_DEPTH = 0.7 # leaves 0.8mm shoulder

CYD_X_CENTER = -12.0; CYD_Y_CENTER = -5.0
CYD_MOUNT_PITCH_X = 80.0; CYD_MOUNT_PITCH_Y = 42.0
CYD_STANDOFF_OD = 7.0          # thicker, stronger
CYD_STANDOFF_H = 3.0
CYD_RIGHT_STANDOFF_NUDGE_X = 2.0  # both +X (toward power button)
CYD_LEFT_STANDOFF_NUDGE_X = 3.0   # left moves MORE; effective pitch = 79mm

PISUGAR_X_CENTER = -15.0; PISUGAR_Y_CENTER = -22.5
PISUGAR_MOUNT_PITCH_X = 58.0   # Pi Zero standard; long axis along case X
PISUGAR_MOUNT_PITCH_Y = 23.0
PISUGAR_STANDOFF_H = 4.0

PWR_BTN_DIA = 7.0; PWR_BTN_RECESS_DEPTH = 4.0
PWR_BEZEL_OUTER_DIA = 14.0; PWR_BEZEL_SINK_DEPTH = 2.0   # CONCAVE (spherical cap)
PWR_BTN_X = 45.0; PWR_BTN_Y = -5.0

FACEPLATE_SCREW_BEZEL_DIA = 8.0; FACEPLATE_SCREW_BEZEL_DEPTH = 1.0  # concave

CABLE_HOLE_W=10, CABLE_HOLE_H=6, CABLE_BEZEL_RAISE=0.8
CABLE_HOLE_X = 0 (lid: Z=42.5, bottom: Z=17)

# Hinge geometry (Y/Z computed from above)
Y_HINGE ~ 36.5; Z_HINGE ~ 29.25
```

## Open issues / TBD

- **Pi storage strip shrunk to 29.2mm** after cradle widened to 115mm; Pi
  Zero 2W is 30mm. Either bump OUTER_W 150→152 or accept Pi stored
  elsewhere. **Willy hasn't decided.**
- Power-switch wiring still undecided (kills all power vs CYD-only).
- Power button position on faceplate may move (currently X=+45, Y=-5).
- Tape printing not yet validated; pin tolerances and standoff sizes need
  first-print confirmation.

## Reusing the hinge in other projects

The piano-hinge design (alternating L/B knuckles, two-piece pin, VAIO vert
fillets, cable conduit) was extracted to `~/projects/cad-lab/clamshell_hinge.py`.
Import it and call its functions to add the same hinge to any new clamshell
case without copying code. See module docstring for usage.
