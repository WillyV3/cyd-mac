"""mini_deck v0 — bifold clamshell frame (shells + hinge only).

Mechanical
----------
Bifold clamshell. 5-knuckle printed piano hinge (B-L-B-L-B), 3 mm steel
music-wire pin. Knuckle ID = 3.1 mm for moderate friction (lid holds at
any angle). Leftmost knuckle capped on outer end; pin retained at right
end by owner choice (glue / printed plug).

Coordinate convention
---------------------
Units: mm. Origin: center of bottom-shell outer base.
+X long axis (parallel to hinge), +Y toward hinge (back), +Z up.
"""

import math
import os

from build123d import (
    Box,
    Compound,
    Cylinder,
    FontStyle,
    Part,
    Plane,
    Pos,
    Rotation,
    Sphere,
    Text,
    extrude,
    fillet,
)


# Max lid open angle. Used both as the sidecar slider cap AND as the basis
# for how shallow the back-wall cuts at L positions can be.
MAX_LID_OPEN_DEG = 130.0


def _as_part(shape, label, color):
    p = Part(shape.wrapped if hasattr(shape, "wrapped") else shape)
    p.label = label
    p.color = color
    return p


# ---------------------------------------------------------------------------
# Shell + hinge geometry
# ---------------------------------------------------------------------------

WALL = 2.5
FRONT_WALL = 2.5
SIDE_WALL = 2.5

# CYD mount standoffs (M2.5). Shifted closer to center of lid (but still
# slightly biased left so the case still has Pi room on the left strip).
CYD_X_CENTER = -12.0
CYD_Y_CENTER = -5.0
CYD_MOUNT_PITCH_X = 80.0
CYD_MOUNT_PITCH_Y = 42.0
CYD_STANDOFF_H = 3.0   # shorter, so LCD glass sits ~flush with the inner wall
CYD_STANDOFF_OD = 7.0  # was 5.0; thicker wall (2.25mm vs 1.25mm) so the
                        # standoff doesn't snap under M2.5 self-tap torque
CYD_STANDOFF_ID = 2.5

# Asymmetric nudges (both shift in +X toward the power button). The right
# standoffs move +2mm, the left move +3mm -- net effect: the whole CYD
# slides right AND the standoff pitch shrinks from 80mm to 79mm. The CYD
# PCB has a fixed 80mm pitch, so the holes won't line up cleanly without
# enlarging the PCB tap holes.
CYD_RIGHT_STANDOFF_NUDGE_X = 2.0
CYD_LEFT_STANDOFF_NUDGE_X = 3.0

# CYD-shaped HUMP on the outer top of the lid (VAIO-style screen-bump):
# raises the local outer surface AND extends the cavity ceiling up into
# the hump, giving back-side components (BOOT/RESET buttons, USB-C body)
# the clearance they need without crushing them when the faceplate closes.
# Centered on the BOARD (between asymmetric standoffs), not CYD_X_CENTER.
CYD_HUMP_X = (CYD_X_CENTER - CYD_MOUNT_PITCH_X / 2 + CYD_LEFT_STANDOFF_NUDGE_X
              + CYD_X_CENTER + CYD_MOUNT_PITCH_X / 2
              + CYD_RIGHT_STANDOFF_NUDGE_X) / 2   # = -9.5
CYD_HUMP_Y = CYD_Y_CENTER
# Outer hump (visible on top of lid) and cavity rise (interior clearance)
# are INDEPENDENT. Wall thickness in hump area = HUMP_H - CAVITY_RISE +
# LID_OUTER_WALL. With 5 - 7 + 4 = 2mm wall (vs 4mm elsewhere). Acceptable
# since the rest of the lid is overkill.
CYD_HUMP_H = 5.0                # outer hump height above normal lid top
CYD_HUMP_CAVITY_RISE = 7.0      # cavity ceiling rise inside the hump
CYD_HUMP_OUTER_W = 100.0        # outer hump width (X)
CYD_HUMP_OUTER_D = 62.0         # outer hump depth (Y)
CYD_HUMP_CAVITY_W = 96.0        # inner cavity-raise width (2mm wall on each side)
CYD_HUMP_CAVITY_D = 58.0        # inner cavity-raise depth (2mm wall on each side)
CYD_HUMP_TOP_FILLET = 2.0       # fillet on the hump's top edges

# CYD visible LCD aperture (2.8" 4:3 active area, with a hair of bezel).
CYD_SCREEN_W = 58.0
CYD_SCREEN_D = 44.0

# Faceplate (removable inner wall of the lid). Held on by 4 M2.5 screws into
# corner bosses that hang from the lid outer ceiling.
FACEPLATE_CLEAR = 0.2      # fit tolerance around faceplate XY
FACEPLATE_BOSS_OD = 6.0    # boss OD (in lid shell) for the tap hole
FACEPLATE_TAP_ID = 2.1     # M2.5 self-tap hole
FACEPLATE_CLEAR_ID = 3.0   # M2.5 clearance hole through faceplate
FACEPLATE_SCREW_X_INSET = 12.0   # from case side wall
FACEPLATE_SCREW_Y_INSET = 5.5    # from faceplate front/back edges (tuned so
                                 # screw Y stays put after LID_OUTER_WALL bump)
# Concave bezel dish around each faceplate corner screw hole, on the
# user-facing side -- M2.5 screw head sinks flush.
FACEPLATE_SCREW_BEZEL_DIA = 8.0
FACEPLATE_SCREW_BEZEL_DEPTH = 1.0

# PiSugar 3 (Pi Zero form factor: 65 long x 30 wide) goes UNDER the kb cradle
# in the cavity. LONG axis along case X (parallel to long edge of deck).
# Connector long edge (USB-C + 2 switches) faces the case FRONT wall.
PISUGAR_X_CENTER = -15.0     # centered under kb cradle area
PISUGAR_Y_CENTER = -22.5     # PCB front face at Y=-37.5 (touching cavity front)
PISUGAR_MOUNT_PITCH_X = 58.0       # long-axis pitch (case X) -- Pi Zero 2W standard
PISUGAR_MOUNT_PITCH_Y = 23.0       # short-axis pitch (case Y)
PISUGAR_STANDOFF_H = 4.0
PISUGAR_STANDOFF_OD = 5.0
PISUGAR_STANDOFF_ID = 2.5          # M2.5 self-tap

# Front-edge component positions on the PiSugar 3 PCB (PHOTO-ESTIMATED -- verify
# against your physical board with calipers). Measured from PCB LEFT edge:
#   USB-C: ~15 mm   BTN+ switch: ~28 mm   TP+ switch: ~52 mm
# PCB X span: -47.5 to +17.5 (long axis along X, centered at -15)
PISUGAR_USBC_X_OFFSET = 15.0 - 65.0 / 2     # -17.5 (offset from PCB center)
PISUGAR_BTN1_X_OFFSET = 28.0 - 65.0 / 2     # -4.5
PISUGAR_BTN2_X_OFFSET = 52.0 - 65.0 / 2     # +19.5

USBC_CUTOUT_W = 18.0               # X width (oversized for cable-boot ease)
USBC_CUTOUT_H = 10.0               # Z height
USBC_CUTOUT_Z_CENTER = 7.0         # PCB-top + connector mid-height
USBC_CUTOUT_X_CENTER = PISUGAR_X_CENTER + PISUGAR_USBC_X_OFFSET

# Slide-switch cutouts (BTN+ and TP+ on PiSugar front long edge).
SWITCH_CUTOUT_W = 6.0
SWITCH_CUTOUT_H = 6.0
SWITCH_CUTOUT_Z_CENTER = 7.0
BTN1_CUTOUT_X_CENTER = PISUGAR_X_CENTER + PISUGAR_BTN1_X_OFFSET
BTN2_CUTOUT_X_CENTER = PISUGAR_X_CENTER + PISUGAR_BTN2_X_OFFSET

# Unified "control panel" bezel: recessed zone framing all 3 front
# cutouts as one sunken cluster (looks intentional, not hacked-in).
PANEL_RECESS_DEPTH = 0.8       # how far INTO the front wall
PANEL_MARGIN_X = 3.5           # bezel border around cutouts (each side)
PANEL_MARGIN_Z = 3.5
PANEL_EDGE_FILLET = 1.2        # round the recess outer edges

# Keyboard storage cradle dimensions (positioning constants below).
KB_W = 107.0       # Rii mini long axis
KB_D = 58.0        # short axis
KB_H = 10.0        # thickness
KB_POCKET_CLEAR_X = 3.0     # tray is 2mm wider than min (was 1.0)
KB_POCKET_CLEAR_Y = 1.0
KB_CRADLE_WALL = 2.5
KB_CRADLE_RAISE = 1.5   # raised platform under the kb pocket (lowered from
                         # 3.0 to recess the kb deeper into the case)
KB_POCKET_W = KB_W + KB_POCKET_CLEAR_X  # 110 (was 108)
KB_POCKET_D = KB_D + KB_POCKET_CLEAR_Y  # 59
KB_CRADLE_H = KB_CRADLE_RAISE + KB_H    # 11.5 (raise + kb thickness)

# Cradle is a separate part, screwed to the bottom shell via 4 M2.5 bosses.
# The cradle's screw hole is a STEPPED countersink:
#   bottom of cradle: CRADLE_CLEAR_ID (2.7mm) - tight clearance for M2.5
#       shaft AND smaller than the 5mm boss so the boss CATCHES on the
#       shoulder instead of swallowing the cradle.
#   top of cradle: CRADLE_COUNTERSINK_OD (5.0mm) x DEPTH (0.7mm) - shallow
#       seat for the M2.5 screw head, leaving 0.8mm of dais material as
#       the shoulder above the boss.
CRADLE_BOSS_OD = 5.0
CRADLE_BOSS_TAP_ID = 2.1
CRADLE_CLEAR_ID = 2.7        # was 3.0 -- now tighter on the M2.5 shaft
CRADLE_COUNTERSINK_OD = 5.0  # was 5.5 -- now flush-ish with screw head
CRADLE_COUNTERSINK_DEPTH = 0.7  # was 1.5 -- leaves a real shoulder
CRADLE_SCREW_INSET = 5.0     # from kb pocket inside corners

# Back-wall pillars at the case back face form the piano hinge.
BACK_PILLAR_THICK = 7.0  # = KNUCKLE_OD; pillar Y extent

BOTTOM_SHELL_H = 22.5
TOP_SHELL_H = 13.0   # sunk from 17 -> 13mm; just enough to clear CYD back-side parts

# Lid outer wall thickness. Larger than the case WALL/SIDE_WALL (2.5) so we
# can fillet the lid edges to a clammy R~3 without the fillet tangent
# point landing inside the cavity. Cost: lid cavity narrows by ~1.5mm per
# side, faceplate shrinks correspondingly.
LID_OUTER_WALL = 4.0

# Edge rounding for a sleeker look. Small radius so it fits any geometry.
EDGE_FILLET = 0.5

LID_CLEARANCE = 0.5  # restored so lid closes flush against the rim. The
                      # screen bezel is now slim enough (0.45mm) to fit in
                      # this gap.

# Faceplate screen bezel (VAIO-style raised rim around the CYD aperture,
# on the user-facing side of the faceplate). RAISE kept <= LID_CLEARANCE
# so the bezel never collides with the case rim when closed.
BEZEL_RAISE = 0.45       # rim height below faceplate body in closed pose
BEZEL_FRAME_WIDTH = 3.0  # rim width around the screen aperture (per side)
BEZEL_CHAMFER = 0.4      # 45 chamfer on the user-facing inner edge of aperture

# Power push-button on the faceplate (7mm dia circular, sunken 4mm into a
# bezeled well on the user-facing side). The button body lives behind the
# faceplate in the lid cavity; the 4mm well lets the user reach in to the
# actuator. Position: right of the CYD aperture, mid-Y. Override if needed.
PWR_BTN_DIA = 7.0
PWR_BTN_RECESS_DEPTH = 4.0
PWR_BTN_X = 45.0          # right of CYD aperture (CYD right edge at X~17)
PWR_BTN_Y = -5.0          # mid-Y, aligned with CYD vertical center
PWR_BTN_BEZEL_FILLET = 1.0

# Sunken outer bezel ring around the button (recessed plaque on the
# faceplate user surface, with the button hole at its center).
PWR_BEZEL_OUTER_DIA = 14.0
PWR_BEZEL_SINK_DEPTH = 2.0

# Embossed "Power" label, raised text on the faceplate user surface, left
# of the button.
PWR_LABEL_TEXT = "Power"
PWR_LABEL_FONT = "Menlo"           # clean monospace, no serifs
PWR_LABEL_SIZE = 4.5
PWR_LABEL_RAISE = 0.4              # emboss height (below faceplate in -Z)
PWR_LABEL_X = PWR_BTN_X - PWR_BEZEL_OUTER_DIA / 2 - 11.0
PWR_LABEL_Y = PWR_BTN_Y

# Cable conduit through the lid back face (Y=33), in the middle B-knuckle
# gap (X=0). Raised bezel that frames the hole on the back-facing side.
# Sits above Z=33 so it never collides with the bottom B-knuckle below.
CABLE_HOLE_X = 0.0
CABLE_HOLE_Z = 42.5      # mid of lid back face Z range (36-49)
CABLE_HOLE_W = 10.0      # X
CABLE_HOLE_H = 6.0       # Z
CABLE_BEZEL_RAISE = 0.8       # extends OUTWARD in +Y from lid back face
CABLE_BEZEL_MARGIN = 2.5      # border around the hole
CABLE_HOLE_CORNER_R = 1.8     # round the hole's 4 corners

# Matching cable hole + bezel on the BOTTOM SHELL back wall (Y=40 outer
# face). Same dimensions as the lid hole so they line up across the
# hinge. Position above the existing cord holes, below the deck top.
CABLE_HOLE_BS_Z = 17.0   # midway between cord-hole row (Z=11) and deck (Z=22.5)

# Raised perimeter rim on the bottom shell. Matches kb cradle height so the
# lid sits flush with everything when closed.
RIM_RAISE = 13.0

# Outer envelope. 150 wide so the left strip beside the kb cradle fits a
# Pi Zero 2W flat (~30mm wide) with clearance.
OUTER_W = 150.0
OUTER_D = 80.0

# Cradle position: fits INSIDE the case interior with print clearance, with
# its outer LEFT wall touching the case interior left wall and its outer
# front wall touching the case interior front wall. Pi storage strip is the
# RIGHT side.
KB_CRADLE_FIT_CLEAR = 0.4   # gap between cradle and case interior walls
KB_CRADLE_X_CENTER = (
    -OUTER_W / 2 + SIDE_WALL + KB_CRADLE_FIT_CLEAR
    + (KB_POCKET_W / 2 + KB_CRADLE_WALL)
)
KB_CRADLE_Y_CENTER = (
    -OUTER_D / 2 + FRONT_WALL + KB_CRADLE_FIT_CLEAR
    + (KB_POCKET_D / 2 + KB_CRADLE_WALL)
)

# Knuckle hinge.
PIN_OD = 3.0
PIN_END_CLEAR = 2.0
KNUCKLE_OD = 7.0
KNUCKLE_ID = PIN_OD + 0.1
KNUCKLE_CAP_THICK = 1.5
KNUCKLE_GAP = 0.4
KNUCKLE_END_INSET = 0.5     # essentially end-to-end (small inset for pin retention)
N_BOTTOM_KNUCKLES = 3
N_LID_KNUCKLES = 4          # +2 (one at each end); total 7, pattern L-B-L-B-L-B-L

Y_HINGE = OUTER_D / 2 - BACK_PILLAR_THICK / 2
# Lid must clear the TALLEST thing on the deck: kb cradle (13mm) or rim (5mm).
LID_Z_BASE = BOTTOM_SHELL_H + max(RIM_RAISE, KB_CRADLE_H) + LID_CLEARANCE
Z_HINGE = (BOTTOM_SHELL_H + LID_Z_BASE) / 2

PILLAR_Y_FRONT = Y_HINGE - BACK_PILLAR_THICK / 2
PILLAR_Y_BACK = Y_HINGE + BACK_PILLAR_THICK / 2

LID_OPEN_DEG = float(os.environ.get("LID_OPEN_DEG", "110.0"))


# ---------------------------------------------------------------------------
# Helpers
# ---------------------------------------------------------------------------


def _knuckle_x_ranges():
    total_n = N_BOTTOM_KNUCKLES + N_LID_KNUCKLES
    avail = OUTER_W - 2 * KNUCKLE_END_INSET
    per = (avail - (total_n - 1) * KNUCKLE_GAP) / total_n
    x0 = -OUTER_W / 2 + KNUCKLE_END_INSET
    out = []
    for i in range(total_n):
        # L at even indices so the lid OWNS the two end knuckles (more lid
        # support at the ends, where the lid wants to sag without it).
        owner = 'L' if i % 2 == 0 else 'B'
        start = x0 + i * (per + KNUCKLE_GAP)
        out.append((start, start + per, owner))
    return out


def _cradle_screw_xys():
    """Return the 4 (X, Y) cradle mount screw centers (inset from the kb
    pocket inside corners)."""
    pocket_x_half = KB_POCKET_W / 2
    pocket_y_half = KB_POCKET_D / 2
    ix = pocket_x_half - CRADLE_SCREW_INSET
    iy = pocket_y_half - CRADLE_SCREW_INSET
    return [
        (KB_CRADLE_X_CENTER - ix, KB_CRADLE_Y_CENTER - iy),
        (KB_CRADLE_X_CENTER + ix, KB_CRADLE_Y_CENTER - iy),
        (KB_CRADLE_X_CENTER - ix, KB_CRADLE_Y_CENTER + iy),
        (KB_CRADLE_X_CENTER + ix, KB_CRADLE_Y_CENTER + iy),
    ]


def _back_pillar(x_start, x_end, owner, cap_outer=False):
    x_len = x_end - x_start
    x_center = (x_start + x_end) / 2

    # Cylindrical knuckle, perfectly concentric with the pin axis.
    knuckle = Cylinder(radius=KNUCKLE_OD / 2, height=x_len)
    knuckle = Rotation(0, 90, 0) * knuckle
    knuckle = Pos(x_center, Y_HINGE, Z_HINGE) * knuckle

    # Rectangular tab connecting the knuckle to the shell body.
    if owner == 'B':
        tab_z_bot, tab_z_top = 0.0, Z_HINGE
    else:
        tab_z_bot, tab_z_top = Z_HINGE, LID_Z_BASE + TOP_SHELL_H

    tab = Box(x_len, BACK_PILLAR_THICK, tab_z_top - tab_z_bot)
    tab = Pos(x_center, Y_HINGE, (tab_z_bot + tab_z_top) / 2) * tab

    # VAIO move: round the tab's 4 vertical (Z-axis) corners BEFORE union
    # with the cylindrical knuckle. Filleting post-union fails because the
    # tab verts then terminate against the cylinder tangent curve.
    tab_verts = [
        e for e in tab.edges()
        if abs(e.tangent_at(0.5).Z) > 0.99
    ]
    if tab_verts:
        for r in (3.0, 2.5, 2.0, 1.5, 1.0):
            try:
                tab = fillet(tab_verts, radius=r)
                break
            except Exception:
                continue

    pillar = tab + knuckle

    # Pin bore through both knuckle and tab, centered on the pin axis.
    if cap_outer:
        bore_len = x_len - KNUCKLE_CAP_THICK
        bore = Cylinder(radius=KNUCKLE_ID / 2, height=bore_len)
        bore = Rotation(0, 90, 0) * bore
        bore = Pos(x_center + KNUCKLE_CAP_THICK / 2, Y_HINGE, Z_HINGE) * bore
    else:
        bore = Cylinder(radius=KNUCKLE_ID / 2, height=x_len + 1)
        bore = Rotation(0, 90, 0) * bore
        bore = Pos(x_center, Y_HINGE, Z_HINGE) * bore
    pillar -= bore

    return pillar


# ---------------------------------------------------------------------------
# Bottom shell
# ---------------------------------------------------------------------------


def _bottom_shell():
    main = Box(OUTER_W, OUTER_D, BOTTOM_SHELL_H)
    main = Pos(0, 0, BOTTOM_SHELL_H / 2) * main
    shell = main

    # Open-topped cavity (ends at the back-pillar zone in Y).
    cav_w = OUTER_W - 2 * SIDE_WALL
    cav_d_front = -OUTER_D / 2 + FRONT_WALL
    cav_d_back = PILLAR_Y_FRONT
    cav_d = cav_d_back - cav_d_front
    cav_h = BOTTOM_SHELL_H - WALL + 0.1
    cav_y_center = (cav_d_front + cav_d_back) / 2
    cav_z_center = WALL + cav_h / 2 - 0.05
    cavity = Box(cav_w, cav_d, cav_h)
    cavity = Pos(0, cav_y_center, cav_z_center) * cavity
    shell -= cavity

    # Cut back-wall material at LID knuckle X-positions ONLY as deep as the
    # lid pillar tab actually swings into during 0->MAX_LID_OPEN_DEG travel.
    # Deepest point during sweep = back-top corner of tab.
    top_of_tab = LID_Z_BASE + TOP_SHELL_H
    y_back_rel = BACK_PILLAR_THICK / 2
    z_top_rel = top_of_tab - Z_HINGE
    corner_dist = math.hypot(y_back_rel, z_top_rel)
    init_angle = math.atan2(z_top_rel, y_back_rel)
    final_angle = init_angle - math.radians(MAX_LID_OPEN_DEG)
    deepest_z = Z_HINGE + math.sin(final_angle) * corner_dist
    L_PILLAR_CUT_Z_BOT = deepest_z - 1.0   # 1mm safety
    L_PILLAR_CUT_Z_TOP = BOTTOM_SHELL_H + 0.2
    cut_h = L_PILLAR_CUT_Z_TOP - L_PILLAR_CUT_Z_BOT
    cut_z_center = (L_PILLAR_CUT_Z_BOT + L_PILLAR_CUT_Z_TOP) / 2
    for (xs, xe, owner) in _knuckle_x_ranges():
        if owner == 'L':
            x_len = xe - xs
            x_c = (xs + xe) / 2
            cut = Box(x_len, PILLAR_Y_BACK - PILLAR_Y_FRONT, cut_h)
            cut = Pos(x_c, Y_HINGE, cut_z_center) * cut
            shell -= cut

    # Raised perimeter walls (front + 2 sides) above the deck rim.
    front_raise = Box(OUTER_W, FRONT_WALL, RIM_RAISE)
    front_raise = Pos(
        0,
        -OUTER_D / 2 + FRONT_WALL / 2,
        BOTTOM_SHELL_H + RIM_RAISE / 2,
    ) * front_raise
    shell += front_raise
    side_raise_y_len = PILLAR_Y_FRONT - (-OUTER_D / 2 + FRONT_WALL)
    side_raise_y_center = (-OUTER_D / 2 + FRONT_WALL + PILLAR_Y_FRONT) / 2
    for sx in (-1, 1):
        side_raise = Box(SIDE_WALL, side_raise_y_len, RIM_RAISE)
        side_raise = Pos(
            sx * (OUTER_W / 2 - SIDE_WALL / 2),
            side_raise_y_center,
            BOTTOM_SHELL_H + RIM_RAISE / 2,
        ) * side_raise
        shell += side_raise

    # Bottom back-pillars at B knuckle X-positions. (Pin cap is now on a
    # lid knuckle, since L owns the leftmost position.)
    ranges = _knuckle_x_ranges()
    for i, (xs, xe, owner) in enumerate(ranges):
        if owner == 'B':
            shell += _back_pillar(xs, xe, 'B', cap_outer=False)

    # Cord pass-through holes in the back wall (Y direction), at B knuckle
    # X positions where there's solid material. Two holes per B knuckle,
    # EXCEPT the middle B-pillar (index 3) -- that's the cable conduit
    # bezel zone and its holes would collide.
    CORD_HOLE_DIA = 4.0
    CORD_HOLE_Z = 11.0
    for i, (xs, xe, owner) in enumerate(ranges):
        if owner != 'B' or i == 3:
            continue
        mid = (xs + xe) / 2
        for offset in (-6.0, 6.0):
            hole = Cylinder(
                radius=CORD_HOLE_DIA / 2, height=BACK_PILLAR_THICK + 2.0
            )
            hole = Rotation(90, 0, 0) * hole       # axis -> Y
            hole = Pos(mid + offset, Y_HINGE, CORD_HOLE_Z) * hole
            shell -= hole

    # Matching cable conduit bezel + hole on the back wall (mirrors the one
    # on the lid back face so wires can cross the hinge cleanly). Bezel
    # extends OUTWARD in +Y from the back-wall outer face at Y=PILLAR_Y_BACK.
    bs_bezel_outer_w = CABLE_HOLE_W + 2 * CABLE_BEZEL_MARGIN
    bs_bezel_outer_h = CABLE_HOLE_H + 2 * CABLE_BEZEL_MARGIN
    bs_cable_bezel = Box(bs_bezel_outer_w, CABLE_BEZEL_RAISE, bs_bezel_outer_h)
    bs_cable_bezel = Pos(CABLE_HOLE_X,
                          PILLAR_Y_BACK + CABLE_BEZEL_RAISE / 2,
                          CABLE_HOLE_BS_Z) * bs_cable_bezel
    shell += bs_cable_bezel
    bs_bezel_face_y = PILLAR_Y_BACK + CABLE_BEZEL_RAISE
    bs_bezel_edges = [
        e for e in shell.edges()
        if abs(e.center().Y - bs_bezel_face_y) < 0.02
        and abs(e.center().X - CABLE_HOLE_X) < bs_bezel_outer_w / 2 + 0.5
        and abs(e.center().Z - CABLE_HOLE_BS_Z) < bs_bezel_outer_h / 2 + 0.5
    ]
    if bs_bezel_edges:
        for r in (0.6, 0.4, 0.2):
            try:
                shell = fillet(bs_bezel_edges, radius=r)
                break
            except Exception:
                continue

    # Cable hole through bezel + back wall into cavity.
    bs_cable_hole = Box(CABLE_HOLE_W,
                         CABLE_BEZEL_RAISE + BACK_PILLAR_THICK + 1.0,
                         CABLE_HOLE_H)
    bs_cable_hole = Pos(CABLE_HOLE_X,
                         Y_HINGE + CABLE_BEZEL_RAISE / 2,
                         CABLE_HOLE_BS_Z) * bs_cable_hole
    shell -= bs_cable_hole
    bs_corner_edges = [
        e for e in shell.edges()
        if abs(e.tangent_at(0.5).Y) > 0.99
        and abs(abs(e.center().X - CABLE_HOLE_X) - CABLE_HOLE_W / 2) < 0.05
        and abs(abs(e.center().Z - CABLE_HOLE_BS_Z) - CABLE_HOLE_H / 2) < 0.05
    ]
    if bs_corner_edges:
        for r in (CABLE_HOLE_CORNER_R, 1.2, 0.8, 0.4):
            try:
                shell = fillet(bs_corner_edges, radius=r)
                break
            except Exception:
                continue

    # PiSugar standoffs (4x M2.5 tap). Sits in the cavity UNDER the kb cradle.
    # Standoffs rise from case floor (Z=WALL) to PISUGAR_STANDOFF_H above it,
    # but the base anchors all the way through to Z=0 so the boolean never
    # leaves a floating cylinder (avoids the ShapeList silent-drop trap).
    for sx in (-1, 1):
        for sy in (-1, 1):
            x = PISUGAR_X_CENTER + sx * PISUGAR_MOUNT_PITCH_X / 2
            y = PISUGAR_Y_CENTER + sy * PISUGAR_MOUNT_PITCH_Y / 2
            standoff_top_z = WALL + PISUGAR_STANDOFF_H
            standoff = Cylinder(radius=PISUGAR_STANDOFF_OD / 2, height=standoff_top_z)
            standoff = Pos(x, y, standoff_top_z / 2) * standoff
            shell += standoff
            tap = Cylinder(radius=PISUGAR_STANDOFF_ID / 2, height=PISUGAR_STANDOFF_H + 0.2)
            tap = Pos(x, y, WALL + PISUGAR_STANDOFF_H / 2 + 0.1) * tap
            shell -= tap

    # FIRST: cut a unified recessed BEZEL ZONE into the outer front wall
    # that will frame all 3 cutouts (USB-C + 2 switches) as one sunken
    # control panel.
    cluster_x_min = min(USBC_CUTOUT_X_CENTER - USBC_CUTOUT_W / 2,
                        BTN1_CUTOUT_X_CENTER - SWITCH_CUTOUT_W / 2)
    cluster_x_max = max(USBC_CUTOUT_X_CENTER + USBC_CUTOUT_W / 2,
                        BTN2_CUTOUT_X_CENTER + SWITCH_CUTOUT_W / 2)
    cluster_z_min = USBC_CUTOUT_Z_CENTER - max(USBC_CUTOUT_H, SWITCH_CUTOUT_H) / 2
    cluster_z_max = USBC_CUTOUT_Z_CENTER + max(USBC_CUTOUT_H, SWITCH_CUTOUT_H) / 2
    panel_w = (cluster_x_max - cluster_x_min) + 2 * PANEL_MARGIN_X
    panel_h = (cluster_z_max - cluster_z_min) + 2 * PANEL_MARGIN_Z
    panel_x_center = (cluster_x_min + cluster_x_max) / 2
    panel_z_center = (cluster_z_min + cluster_z_max) / 2
    bezel = Box(panel_w, PANEL_RECESS_DEPTH + 0.05, panel_h)
    bezel = Pos(panel_x_center,
                -OUTER_D / 2 + PANEL_RECESS_DEPTH / 2,
                panel_z_center) * bezel
    shell -= bezel

    # Round the outer corners where the recess meets the main wall (soft
    # transition into the bezel zone).
    bezel_outer_z = -OUTER_D / 2     # outer front-wall plane (Y axis)
    bezel_edges = [
        e for e in shell.edges()
        if abs(e.center().Y - bezel_outer_z) < 0.02
        and abs(e.center().X - panel_x_center) < panel_w / 2 + 0.5
        and abs(e.center().Z - panel_z_center) < panel_h / 2 + 0.5
    ]
    if bezel_edges:
        for r in (PANEL_EDGE_FILLET, 0.8, 0.5, 0.3):
            try:
                shell = fillet(bezel_edges, radius=r)
                break
            except Exception:
                continue

    # Helper: subtract a rectangular cutout from the front wall, then
    # round its 4 vertical corners so the hole looks like a soft squircle
    # instead of a blocky rect.
    def _front_cutout(cx, cz, w, h, corner_r):
        cut = Box(w, FRONT_WALL + 2.0, h)
        cut = Pos(cx, -OUTER_D / 2 + FRONT_WALL / 2, cz) * cut
        nonlocal_shell = shell - cut
        # Find the 4 newly-created Y-axis edges at the cutout corners.
        corner_edges = [
            e for e in nonlocal_shell.edges()
            if abs(e.tangent_at(0.5).Y) > 0.99
            and abs(abs(e.center().X - cx) - w / 2) < 0.05
            and abs(abs(e.center().Z - cz) - h / 2) < 0.05
        ]
        if corner_edges:
            for r in (corner_r, corner_r * 0.75, corner_r * 0.5, 0.3):
                try:
                    nonlocal_shell = fillet(corner_edges, radius=r)
                    break
                except Exception:
                    continue
        return nonlocal_shell

    # USB-C cutout (soft rounded corners).
    shell = _front_cutout(USBC_CUTOUT_X_CENTER, USBC_CUTOUT_Z_CENTER,
                          USBC_CUTOUT_W, USBC_CUTOUT_H, corner_r=2.0)

    # Slide-switch cutouts.
    shell = _front_cutout(BTN1_CUTOUT_X_CENTER, SWITCH_CUTOUT_Z_CENTER,
                          SWITCH_CUTOUT_W, SWITCH_CUTOUT_H, corner_r=1.5)
    shell = _front_cutout(BTN2_CUTOUT_X_CENTER, SWITCH_CUTOUT_Z_CENTER,
                          SWITCH_CUTOUT_W, SWITCH_CUTOUT_H, corner_r=1.5)

    # Cradle mount tap bosses (4x). Each boss is a pillar from case floor
    # (Z=0) up to deck top (Z=BOTTOM_SHELL_H), with an M2.5 self-tap hole
    # at the top. The removable kb_cradle screws down onto these.
    for (sx, sy) in _cradle_screw_xys():
        boss = Cylinder(radius=CRADLE_BOSS_OD / 2, height=BOTTOM_SHELL_H)
        boss = Pos(sx, sy, BOTTOM_SHELL_H / 2) * boss
        shell += boss
        tap = Cylinder(radius=CRADLE_BOSS_TAP_ID / 2, height=7.5)
        tap = Pos(sx, sy, BOTTOM_SHELL_H - 3.75 + 0.25) * tap
        shell -= tap

    # --- Bottom edge: a generous fillet around the base perimeter.
    base_edges = [
        e for e in shell.edges() if abs(e.center().Z - 0.0) < 0.05
    ]
    if base_edges:
        for r in (3.0, 2.0, 1.0, 0.5):
            try:
                shell = fillet(base_edges, radius=r)
                break
            except Exception:
                continue

    # --- Front-2 vertical corners: rounded soap-bar look.
    def _is_vertical(edge):
        try:
            return abs(edge.tangent_at(0.5).Z) > 0.99
        except Exception:
            return False
    front_corner_verts = [
        e for e in shell.edges()
        if _is_vertical(e)
        and abs(e.center().Y - (-OUTER_D / 2)) < 1.0
        and abs(abs(e.center().X) - OUTER_W / 2) < 1.0
    ]
    if front_corner_verts:
        for r in (5.0, 3.0, 2.0, 1.0):
            try:
                shell = fillet(front_corner_verts, radius=r)
                break
            except Exception:
                continue

    # --- Top front edge of the rim: small fillet to soften the deck rim.
    rim_top_z = BOTTOM_SHELL_H + RIM_RAISE
    rim_front_edges = [
        e for e in shell.edges()
        if abs(e.center().Z - rim_top_z) < 0.05
        and e.center().Y < -OUTER_D / 2 + 5
    ]
    if rim_front_edges:
        for r in (2.0, 1.0, 0.5):
            try:
                shell = fillet(rim_front_edges, radius=r)
                break
            except Exception:
                continue

    return _as_part(shell, "bottom_shell", (0.28, 0.28, 0.30, 1.0))


# ---------------------------------------------------------------------------
# Top shell (lid)
# ---------------------------------------------------------------------------


def _faceplate_screw_xys():
    """Return the four (X, Y) screw centers, in case coordinates."""
    fp_y_center = (-OUTER_D / 2 + PILLAR_Y_FRONT) / 2
    fp_d = (PILLAR_Y_FRONT - (-OUTER_D / 2)) - 2 * LID_OUTER_WALL - 2 * FACEPLATE_CLEAR
    fp_d_half = fp_d / 2
    screw_y_front = fp_y_center - fp_d_half + FACEPLATE_SCREW_Y_INSET
    screw_y_back = fp_y_center + fp_d_half - FACEPLATE_SCREW_Y_INSET
    screw_x = OUTER_W / 2 - FACEPLATE_SCREW_X_INSET
    return [
        (-screw_x, screw_y_front),
        (+screw_x, screw_y_front),
        (-screw_x, screw_y_back),
        (+screw_x, screw_y_back),
    ]


def _top_shell_closed():
    """Lid SHELL only: hollow box + back pillars + 4 corner bosses for the
    removable faceplate. No inner wall; no CYD features (those live on the
    faceplate)."""
    lid_main_y_start = -OUTER_D / 2
    lid_main_y_end = PILLAR_Y_FRONT
    lid_main_len = lid_main_y_end - lid_main_y_start
    lid_main_y_center = (lid_main_y_start + lid_main_y_end) / 2

    lid = Box(OUTER_W, lid_main_len, TOP_SHELL_H)
    lid_z_center = LID_Z_BASE + TOP_SHELL_H / 2
    lid = Pos(0, lid_main_y_center, lid_z_center) * lid

    # Cavity opens DOWNWARD (the faceplate plugs the opening from below).
    # Inset uses LID_OUTER_WALL (thicker than the case WALL) so the lid
    # edges are filletable to R~3 without the tangent landing in the cavity.
    lid_cav_w = OUTER_W - 2 * LID_OUTER_WALL
    lid_cav_d = lid_main_len - 2 * LID_OUTER_WALL
    lid_cav_z_bot = LID_Z_BASE - 1.0                              # cut through bottom face cleanly
    lid_cav_z_top = LID_Z_BASE + TOP_SHELL_H - LID_OUTER_WALL     # leave outer ceiling
    lid_cav_h = lid_cav_z_top - lid_cav_z_bot
    lid_cav_z = (lid_cav_z_bot + lid_cav_z_top) / 2
    cavity = Box(lid_cav_w, lid_cav_d, lid_cav_h)
    cavity = Pos(0, lid_main_y_center, lid_cav_z) * cavity
    lid -= cavity

    # Faceplate screw bosses (hang from the outer ceiling DOWN to faceplate top).
    boss_z_bot = LID_Z_BASE + WALL                                # touches faceplate top
    boss_z_top = LID_Z_BASE + TOP_SHELL_H - LID_OUTER_WALL        # touches outer ceiling
    boss_z_center = (boss_z_bot + boss_z_top) / 2
    boss_h = boss_z_top - boss_z_bot
    for (sx, sy) in _faceplate_screw_xys():
        boss = Cylinder(radius=FACEPLATE_BOSS_OD / 2, height=boss_h)
        boss = Pos(sx, sy, boss_z_center) * boss
        lid += boss
        # Tap hole drilled from faceplate side UP (5mm deep).
        tap = Cylinder(radius=FACEPLATE_TAP_ID / 2, height=5.5)
        tap = Pos(sx, sy, boss_z_bot + 2.5) * tap
        lid -= tap

    # Lid back-pillars at L knuckle X-positions. Open bore on BOTH ends so
    # the pin can be slid in from either side (assembly-friendly).
    for (xs, xe, owner) in _knuckle_x_ranges():
        if owner == 'L':
            lid += _back_pillar(xs, xe, 'L', cap_outer=False)

    # Round the perimeter of the lid. Order: verts -> top -> bot ->
    # back-top LAST (this order lands all four cascades successfully).
    top_z = LID_Z_BASE + TOP_SHELL_H
    bot_z = LID_Z_BASE

    def _is_vertical(edge):
        try:
            return abs(edge.tangent_at(0.5).Z) > 0.99
        except Exception:
            return False

    # 1) Front-2 vertical corners.
    front_corner_verts = [
        e for e in lid.edges()
        if _is_vertical(e)
        and abs(e.center().Y - (-OUTER_D / 2)) < 0.5
        and abs(abs(e.center().X) - OUTER_W / 2) < 0.5
    ]
    if front_corner_verts:
        for r in (3.5, 3.0, 2.5, 2.0, 1.5, 1.0):
            try:
                lid = fillet(front_corner_verts, radius=r)
                break
            except Exception:
                continue

    # 2) Front + side TOP edges.
    front_side_top_edges = [
        e for e in lid.edges()
        if abs(e.center().Z - top_z) < 0.05 and e.center().Y < 20
    ]
    if front_side_top_edges:
        for r in (3.5, 3.0, 2.5, 2.0, 1.5, 1.0):
            try:
                lid = fillet(front_side_top_edges, radius=r)
                break
            except Exception:
                continue

    # 3) Front + side BOTTOM edges.
    front_side_bot_edges = [
        e for e in lid.edges()
        if abs(e.center().Z - bot_z) < 0.05
        and ((e.center().Y < -38) or (abs(e.center().X) > 73))
        and e.length > 10
    ]
    if front_side_bot_edges:
        for r in (3.5, 3.0, 2.5, 2.0, 1.5, 1.0, 0.5):
            try:
                lid = fillet(front_side_bot_edges, radius=r)
                break
            except Exception:
                continue

    # 4) BIG back-top fillet (2000's clamshell roll-over). Narrow filter:
    #    central back-top edge at Y=33 only, length > 15 (excludes L-pillar
    #    tab top remnants which are ~7mm at Y=40).
    back_top_edges = [
        e for e in lid.edges()
        if abs(e.center().Z - top_z) < 0.05
        and abs(e.center().Y - 33.0) < 0.5
        and e.length > 15
    ]
    if back_top_edges:
        for r in (8.0, 7.0, 6.0, 5.0, 4.0, 3.0, 2.0, 1.0, 0.5):
            try:
                lid = fillet(back_top_edges, radius=r)
                break
            except Exception:
                continue

    # 4b) CYD-shaped HUMP on the outer top + INDEPENDENT cavity-ceiling
    #     raise. Outer +5mm, cavity +7mm -> local wall = 2mm in the hump
    #     area (vs 4mm elsewhere). CYD back-side components get 7mm of
    #     extra clearance without the outside growing by the full 7mm.
    hump_outer = Box(CYD_HUMP_OUTER_W, CYD_HUMP_OUTER_D, CYD_HUMP_H)
    hump_outer = Pos(CYD_HUMP_X, CYD_HUMP_Y,
                     top_z + CYD_HUMP_H / 2) * hump_outer
    lid += hump_outer
    # Cavity rise extends from the normal cavity ceiling UP by
    # CYD_HUMP_CAVITY_RISE (deeper than the outer hump's bottom, eating
    # 2mm of original wall + extending into the hump).
    cav_top_z = LID_Z_BASE + TOP_SHELL_H - LID_OUTER_WALL
    hump_cavity = Box(CYD_HUMP_CAVITY_W, CYD_HUMP_CAVITY_D,
                      CYD_HUMP_CAVITY_RISE + 0.05)
    hump_cavity = Pos(CYD_HUMP_X, CYD_HUMP_Y,
                      cav_top_z + CYD_HUMP_CAVITY_RISE / 2 - 0.025) * hump_cavity
    lid -= hump_cavity
    # Round the hump's top edges so it doesn't look like a brick on top.
    hump_top_z = top_z + CYD_HUMP_H
    hump_top_edges = [
        e for e in lid.edges()
        if abs(e.center().Z - hump_top_z) < 0.05
        and abs(e.center().X - CYD_HUMP_X) < CYD_HUMP_OUTER_W / 2 + 0.5
        and abs(e.center().Y - CYD_HUMP_Y) < CYD_HUMP_OUTER_D / 2 + 0.5
    ]
    if hump_top_edges:
        for r in (CYD_HUMP_TOP_FILLET, 1.5, 1.0, 0.5):
            try:
                lid = fillet(hump_top_edges, radius=r)
                break
            except Exception:
                continue
    # Soften the bottom edges (where hump meets lid top) for a flowing
    # transition instead of a hard 90 corner.
    hump_bot_edges = [
        e for e in lid.edges()
        if abs(e.center().Z - top_z) < 0.05
        and abs(e.center().X - CYD_HUMP_X) < CYD_HUMP_OUTER_W / 2 + 0.5
        and abs(e.center().Y - CYD_HUMP_Y) < CYD_HUMP_OUTER_D / 2 + 0.5
        and e.length < CYD_HUMP_OUTER_W + 1
    ]
    if hump_bot_edges:
        for r in (1.5, 1.0, 0.5):
            try:
                lid = fillet(hump_bot_edges, radius=r)
                break
            except Exception:
                continue

    # 5) Cable conduit bezel + hole on lid back face. Done AFTER all the
    #    perimeter fillets so its new edges don't poison the back-top
    #    fillet cascade.
    bezel_outer_w = CABLE_HOLE_W + 2 * CABLE_BEZEL_MARGIN
    bezel_outer_h = CABLE_HOLE_H + 2 * CABLE_BEZEL_MARGIN
    cable_bezel = Box(bezel_outer_w, CABLE_BEZEL_RAISE, bezel_outer_h)
    cable_bezel = Pos(CABLE_HOLE_X,
                      PILLAR_Y_FRONT + CABLE_BEZEL_RAISE / 2,
                      CABLE_HOLE_Z) * cable_bezel
    lid += cable_bezel
    bezel_face_y = PILLAR_Y_FRONT + CABLE_BEZEL_RAISE
    cable_bezel_edges = [
        e for e in lid.edges()
        if abs(e.center().Y - bezel_face_y) < 0.02
        and abs(e.center().X - CABLE_HOLE_X) < bezel_outer_w / 2 + 0.5
        and abs(e.center().Z - CABLE_HOLE_Z) < bezel_outer_h / 2 + 0.5
    ]
    if cable_bezel_edges:
        for r in (0.6, 0.4, 0.2):
            try:
                lid = fillet(cable_bezel_edges, radius=r)
                break
            except Exception:
                continue

    # Hole through the bezel and the lid back wall into the cavity.
    cable_hole = Box(CABLE_HOLE_W,
                     CABLE_BEZEL_RAISE + LID_OUTER_WALL + 1.0,
                     CABLE_HOLE_H)
    cable_hole = Pos(CABLE_HOLE_X,
                     PILLAR_Y_FRONT + CABLE_BEZEL_RAISE / 2 - LID_OUTER_WALL / 2,
                     CABLE_HOLE_Z) * cable_hole
    lid -= cable_hole
    cable_corner_edges = [
        e for e in lid.edges()
        if abs(e.tangent_at(0.5).Y) > 0.99
        and abs(abs(e.center().X - CABLE_HOLE_X) - CABLE_HOLE_W / 2) < 0.05
        and abs(abs(e.center().Z - CABLE_HOLE_Z) - CABLE_HOLE_H / 2) < 0.05
    ]
    if cable_corner_edges:
        for r in (CABLE_HOLE_CORNER_R, 1.2, 0.8, 0.4):
            try:
                lid = fillet(cable_corner_edges, radius=r)
                break
            except Exception:
                continue

    return lid


def _faceplate_closed():
    """Removable faceplate: flat plate with CYD screen aperture, standoffs,
    and 4 corner clearance holes for the screws into the lid shell."""
    fp_y_center = (-OUTER_D / 2 + PILLAR_Y_FRONT) / 2
    fp_w = OUTER_W - 2 * LID_OUTER_WALL - 2 * FACEPLATE_CLEAR
    fp_d = (PILLAR_Y_FRONT - (-OUTER_D / 2)) - 2 * LID_OUTER_WALL - 2 * FACEPLATE_CLEAR

    fp = Box(fp_w, fp_d, WALL)
    fp = Pos(0, fp_y_center, LID_Z_BASE + WALL / 2) * fp

    # VAIO bezel rim: raised frame on the user-facing side of the faceplate
    # (extends BELOW the faceplate body by BEZEL_RAISE in closed pose).
    bezel_outer_w = CYD_SCREEN_W + 2 * BEZEL_FRAME_WIDTH
    bezel_outer_d = CYD_SCREEN_D + 2 * BEZEL_FRAME_WIDTH
    bezel = Box(bezel_outer_w, bezel_outer_d, BEZEL_RAISE)
    bezel = Pos(CYD_X_CENTER, CYD_Y_CENTER, LID_Z_BASE - BEZEL_RAISE / 2) * bezel
    fp += bezel

    # Screen aperture: cuts all the way through the faceplate AND through
    # the bezel rim, leaving the rim as a ring around the screen.
    aperture_h = WALL + BEZEL_RAISE + 0.4
    screen = Box(CYD_SCREEN_W, CYD_SCREEN_D, aperture_h)
    screen = Pos(CYD_X_CENTER, CYD_Y_CENTER,
                 LID_Z_BASE + WALL / 2 - BEZEL_RAISE / 2) * screen
    fp -= screen

    # Chamfer the user-facing inner edge of the aperture (sunken-frame
    # VAIO look). Edge is at Z = bezel-bottom = LID_Z_BASE - BEZEL_RAISE.
    bezel_bot_z = LID_Z_BASE - BEZEL_RAISE
    aperture_inner_edges = [
        e for e in fp.edges()
        if abs(e.center().Z - bezel_bot_z) < 0.05
        and abs(abs(e.center().X - CYD_X_CENTER) - CYD_SCREEN_W / 2) < 0.5
            or (abs(e.center().Z - bezel_bot_z) < 0.05
                and abs(abs(e.center().Y - CYD_Y_CENTER) - CYD_SCREEN_D / 2) < 0.5)
    ]
    if aperture_inner_edges:
        for r in (BEZEL_CHAMFER, 0.4, 0.2):
            try:
                fp = fillet(aperture_inner_edges, radius=r)
                break
            except Exception:
                continue

    # CYD mount standoffs (rising UP from faceplate top into the lid cavity).
    boss_z_bot = LID_Z_BASE + WALL
    boss_z_center = boss_z_bot + CYD_STANDOFF_H / 2
    for sx in (-1, 1):
        for sy in (-1, 1):
            x = CYD_X_CENTER + sx * CYD_MOUNT_PITCH_X / 2
            if sx == 1:
                x += CYD_RIGHT_STANDOFF_NUDGE_X
            else:
                x += CYD_LEFT_STANDOFF_NUDGE_X
            y = CYD_Y_CENTER + sy * CYD_MOUNT_PITCH_Y / 2
            boss = Cylinder(radius=CYD_STANDOFF_OD / 2, height=CYD_STANDOFF_H)
            boss = Pos(x, y, boss_z_center) * boss
            fp += boss
            tap = Cylinder(
                radius=CYD_STANDOFF_ID / 2, height=CYD_STANDOFF_H + 0.2
            )
            tap = Pos(x, y, boss_z_center) * tap
            fp -= tap

    # 4 corner clearance holes for the faceplate mount screws, each with a
    # concave spherical-cap bezel on the user-facing side so the M2.5 screw
    # head sits flush. Cap math: R = (a^2 + h^2) / (2h).
    a_fs = FACEPLATE_SCREW_BEZEL_DIA / 2
    h_fs = FACEPLATE_SCREW_BEZEL_DEPTH
    R_fs = (a_fs * a_fs + h_fs * h_fs) / (2 * h_fs)
    sphere_z_offset = h_fs - R_fs       # negative -- sphere center sits below user surface
    for (sx, sy) in _faceplate_screw_xys():
        clear = Cylinder(radius=FACEPLATE_CLEAR_ID / 2, height=WALL + 0.4)
        clear = Pos(sx, sy, LID_Z_BASE + WALL / 2) * clear
        fp -= clear
        bezel = Sphere(radius=R_fs)
        bezel = Pos(sx, sy, LID_Z_BASE + sphere_z_offset) * bezel
        fp -= bezel

    # Sunken CONCAVE bezel: subtract a sphere centered such that it
    # creates a 14mm dia x 2mm deep dish at the faceplate user surface.
    # Spherical-cap math: R = (a^2 + h^2) / (2h) where a = cap radius
    # (7mm) and h = cap depth (2mm) -> R = 13.25mm.
    a = PWR_BEZEL_OUTER_DIA / 2
    h = PWR_BEZEL_SINK_DEPTH
    bezel_R = (a * a + h * h) / (2 * h)
    bezel_sphere_z = LID_Z_BASE + h - bezel_R     # center sits in -Z space
    pwr_bezel = Sphere(radius=bezel_R)
    pwr_bezel = Pos(PWR_BTN_X, PWR_BTN_Y, bezel_sphere_z) * pwr_bezel
    fp -= pwr_bezel

    # Inner button well: 7mm dia, sunken 4mm INTO the faceplate from the
    # ORIGINAL user surface (so well bottom is at Z = LID_Z_BASE + 4).
    pwr_well = Cylinder(radius=PWR_BTN_DIA / 2, height=PWR_BTN_RECESS_DEPTH)
    pwr_well_z_center = LID_Z_BASE + PWR_BTN_RECESS_DEPTH / 2
    pwr_well = Pos(PWR_BTN_X, PWR_BTN_Y, pwr_well_z_center) * pwr_well
    fp -= pwr_well

    # Bezel the well's entry edge (where the well meets the sunken plaque).
    pwr_entry_z = LID_Z_BASE + PWR_BEZEL_SINK_DEPTH
    pwr_entry_edges = [
        e for e in fp.edges()
        if abs(e.center().Z - pwr_entry_z) < 0.05
        and abs((e.center().X - PWR_BTN_X) ** 2
                + (e.center().Y - PWR_BTN_Y) ** 2
                - (PWR_BTN_DIA / 2) ** 2) < 1.0
    ]
    if pwr_entry_edges:
        for r in (PWR_BTN_BEZEL_FILLET, 0.6, 0.4, 0.2):
            try:
                fp = fillet(pwr_entry_edges, radius=r)
                break
            except Exception:
                continue

    return fp


def _open_about_hinge(part):
    to_h = Pos(0, -Y_HINGE, -Z_HINGE)
    rot = Rotation(-LID_OPEN_DEG, 0, 0)
    from_h = Pos(0, Y_HINGE, Z_HINGE)
    return from_h * rot * to_h * part


def _top_shell_open():
    return _as_part(
        _open_about_hinge(_top_shell_closed()),
        "top_shell",
        (0.28, 0.28, 0.30, 1.0),
    )


def _faceplate_open():
    return _as_part(
        _open_about_hinge(_faceplate_closed()),
        "faceplate",
        (0.55, 0.40, 0.20, 1.0),   # bronze-ish, distinct from the shell
    )


# ---------------------------------------------------------------------------
# Hardware
# ---------------------------------------------------------------------------


def _kb_cradle():
    """Removable keyboard cradle: dais + 3 walls (back/left/right) + thumb
    notch. Screws into the bottom shell via 4 countersunk M2.5 holes."""
    border_outer_w = KB_POCKET_W + 2 * KB_CRADLE_WALL    # 113
    border_outer_d = KB_POCKET_D + 2 * KB_CRADLE_WALL    # 64

    # Tier 1: dais.
    cradle = Box(border_outer_w, border_outer_d, KB_CRADLE_RAISE)
    cradle = Pos(
        KB_CRADLE_X_CENTER,
        KB_CRADLE_Y_CENTER,
        BOTTOM_SHELL_H + KB_CRADLE_RAISE / 2,
    ) * cradle

    # Tier 2: back wall.
    back_wall = Box(border_outer_w, KB_CRADLE_WALL, KB_H)
    back_wall = Pos(
        KB_CRADLE_X_CENTER,
        KB_CRADLE_Y_CENTER + KB_POCKET_D / 2 + KB_CRADLE_WALL / 2,
        BOTTOM_SHELL_H + KB_CRADLE_RAISE + KB_H / 2,
    ) * back_wall
    cradle += back_wall

    # Tier 2: left + right walls.
    for sx in (-1, 1):
        side = Box(KB_CRADLE_WALL, border_outer_d, KB_H)
        side = Pos(
            KB_CRADLE_X_CENTER + sx * (KB_POCKET_W / 2 + KB_CRADLE_WALL / 2),
            KB_CRADLE_Y_CENTER,
            BOTTOM_SHELL_H + KB_CRADLE_RAISE + KB_H / 2,
        ) * side
        cradle += side

    # 4 countersunk clearance holes for the mount screws.
    for (sx, sy) in _cradle_screw_xys():
        clear = Cylinder(radius=CRADLE_CLEAR_ID / 2, height=KB_CRADLE_RAISE + 0.4)
        clear = Pos(sx, sy, BOTTOM_SHELL_H + KB_CRADLE_RAISE / 2) * clear
        cradle -= clear
        csink = Cylinder(
            radius=CRADLE_COUNTERSINK_OD / 2,
            height=CRADLE_COUNTERSINK_DEPTH + 0.1,
        )
        csink_z = BOTTOM_SHELL_H + KB_CRADLE_RAISE - CRADLE_COUNTERSINK_DEPTH / 2 + 0.05
        csink = Pos(sx, sy, csink_z) * csink
        cradle -= csink

    # Thumb notch in the FRONT border.
    THUMB_R = 8.0
    thumb_y_center = (
        KB_CRADLE_Y_CENTER - KB_POCKET_D / 2 - KB_CRADLE_WALL / 2
    )
    thumb_z_center = BOTTOM_SHELL_H + KB_CRADLE_H
    thumb = Cylinder(radius=THUMB_R, height=KB_CRADLE_WALL + 0.4)
    thumb = Rotation(90, 0, 0) * thumb
    thumb = Pos(KB_CRADLE_X_CENTER, thumb_y_center, thumb_z_center) * thumb
    cradle -= thumb

    return _as_part(cradle, "kb_cradle", (0.55, 0.40, 0.20, 1.0))


def _hinge_pins():
    """Two-piece pin: each half slides in from its own end and meets in the
    middle with a 1mm gap. Easier to assemble through 3D-printed knuckles."""
    knuckle_span = OUTER_W - 2 * KNUCKLE_END_INSET
    full_len = knuckle_span - 2 * PIN_END_CLEAR
    gap = 1.0
    half_len = (full_len - gap) / 2

    pins = []
    for sx, side in ((-1, "L"), (+1, "R")):
        x_center = sx * (gap / 2 + half_len / 2)
        pin = Cylinder(radius=PIN_OD / 2, height=half_len)
        pin = Rotation(0, 90, 0) * pin
        pin = Pos(x_center, Y_HINGE, Z_HINGE) * pin
        pins.append(_as_part(
            pin, f"hinge_pin_{side}_3mm_steel", (0.85, 0.85, 0.88, 1.0)
        ))
    return pins


# ---------------------------------------------------------------------------
# Entry
# ---------------------------------------------------------------------------


def gen_step():
    children = [
        _bottom_shell(),
        _top_shell_open(),
        _faceplate_open(),
        _kb_cradle(),
        *_hinge_pins(),
    ]
    return Compound(children=children, label="mini_deck_v0_bifold")


if __name__ == "__main__":
    from build123d import export_step

    out = gen_step()
    export_step(out, "mini_deck_v0_bifold.step")
    print("wrote mini_deck_v0_bifold.step")
