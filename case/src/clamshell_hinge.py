"""Reusable clamshell piano-hinge module (build123d).

Extracted from `mini_deck/mini_deck_v0_bifold.py` after that project
proved out the design. Use this whenever you need a printed FDM piano
hinge between two halves of a clamshell case (laptop-style, bifold,
flip phone, etc.).

What you get:
    * Alternating L/B knuckle pattern computed for any case width
    * Cylindrical knuckles with M2.5/3mm steel pin bores
    * Two-piece pin (each half slides in from one end -- assembly-friendly)
    * VAIO-style vert-corner fillets pre-applied to each pillar tab
    * Helper for routing a cable through a bezeled hole between halves

What this module does NOT do:
    * Build the shells themselves (you build those, then add hinge features)
    * Apply fillets to the lid/bottom-shell perimeters (project-specific)
    * Render or export -- it's pure geometry

----
USAGE PATTERN
----

```python
from build123d import Box, Compound, Pos, export_step
import clamshell_hinge as hinge

OUTER_W = 150.0
OUTER_D = 80.0
BOTTOM_SHELL_H = 22.5
TOP_SHELL_H = 13.0
LID_Z_BASE = 36.0    # bottom face of the lid (sits LID_CLEARANCE above bottom)

# Hinge geometry along the back edge
Y_HINGE = OUTER_D / 2 - hinge.BACK_PILLAR_THICK / 2
Z_HINGE = (BOTTOM_SHELL_H + LID_Z_BASE) / 2

# 1. Build your shells (plain boxes/cavities; project-specific)
bottom = Box(OUTER_W, OUTER_D, BOTTOM_SHELL_H)
bottom = Pos(0, 0, BOTTOM_SHELL_H / 2) * bottom
# ... cavity, cradle, mount features ...

lid = Box(OUTER_W, OUTER_D, TOP_SHELL_H)
lid = Pos(0, 0, LID_Z_BASE + TOP_SHELL_H / 2) * lid
# ... cavity, faceplate bosses, etc. ...

# 2. Add hinge pillars to each shell
ranges = hinge.knuckle_x_ranges(OUTER_W)
for xs, xe, owner in ranges:
    pillar = hinge.back_pillar(
        x_start=xs, x_end=xe, owner=owner,
        y_hinge=Y_HINGE, z_hinge=Z_HINGE,
        bottom_z=0.0, lid_top_z=LID_Z_BASE + TOP_SHELL_H,
    )
    if owner == 'B':
        bottom += pillar
    else:
        lid += pillar

# 3. Optional: route a power/signal cable through the hinge area
# (one bezeled hole on the lid back face + one on the bottom-shell back wall;
# user threads wires across the gap externally)
lid_bezel, lid_hole = hinge.cable_conduit(
    face_y=33.0,          # outer face of the lid back wall
    z_center=42.0,
    wall_thick=4.0,
)
lid += lid_bezel
lid -= lid_hole

# 4. Hinge pins (two halves, each 3mm steel music wire)
pin_l, pin_r = hinge.hinge_pins(OUTER_W, Y_HINGE, Z_HINGE)

# 5. Assemble + export
out = Compound(children=[bottom, lid, pin_l, pin_r],
               label="my_clamshell")
export_step(out, "my_clamshell.step")
```

----
KNUCKLE PATTERN
----

knuckle_x_ranges() produces N total knuckles alternating L-B-L-B-...
along the back edge. With defaults (N_LID=4, N_BOT=3) you get 7
knuckles in the pattern L-B-L-B-L-B-L. The Lid OWNS the end knuckles
(more support at the corners). Each owner string is 'L' or 'B'.

The two-piece pin design assumes the middle knuckle is a B
(bottom-shell). Each pin half spans (length-1mm)/2 of the available
hinge length and meets in the middle with a 1mm gap. The middle B
knuckle is also where the optional cable conduit hole goes.

----
ESCAPE HATCHES
----

If your geometry conflicts with defaults:
    * `knuckle_x_ranges(n_lid=, n_bot=)` -- different counts/patterns
    * `back_pillar(vaio_fillet_r=)` -- shrink or disable the corner fillet
    * `cable_conduit(...)` -- skip entirely if you don't need wire routing
    * `hinge_pins(n_pieces=1)` -- single-pin variant
"""

from __future__ import annotations

import math

from build123d import (
    Box,
    Cylinder,
    Part,
    Pos,
    Rotation,
    fillet,
)


# ---------------------------------------------------------------------------
# Defaults -- override at call time as needed
# ---------------------------------------------------------------------------

PIN_OD = 3.0                    # 3mm steel music wire is the reference pin
PIN_END_CLEAR = 2.0             # gap between pin tip and outer knuckle end
KNUCKLE_OD = 7.0                # cylindrical knuckle outer dia
KNUCKLE_ID = PIN_OD + 0.1       # 0.1mm slip clearance (FDM-friendly)
KNUCKLE_GAP = 0.4               # gap between adjacent knuckles
KNUCKLE_END_INSET = 0.5         # inset from outer ends of the hinge
KNUCKLE_CAP_THICK = 1.5         # only used if cap_outer=True (single-pin)

BACK_PILLAR_THICK = 7.0         # = KNUCKLE_OD; Y extent of the pillar tab
VAIO_FILLET_R = 3.0             # vert-corner fillet on each tab (set to 0 to skip)

# Default knuckle counts (alternating L/B, must sum to odd so middle is B)
N_LID_KNUCKLES_DEFAULT = 4
N_BOT_KNUCKLES_DEFAULT = 3

# Cable conduit defaults
CABLE_HOLE_W = 10.0
CABLE_HOLE_H = 6.0
CABLE_BEZEL_RAISE = 0.8
CABLE_BEZEL_MARGIN = 2.5
CABLE_HOLE_CORNER_R = 1.8


# ---------------------------------------------------------------------------
# Knuckle layout
# ---------------------------------------------------------------------------


def knuckle_x_ranges(
    outer_w: float,
    n_lid: int = N_LID_KNUCKLES_DEFAULT,
    n_bot: int = N_BOT_KNUCKLES_DEFAULT,
    end_inset: float = KNUCKLE_END_INSET,
    gap: float = KNUCKLE_GAP,
):
    """Compute (x_start, x_end, owner) tuples for each knuckle along the
    hinge. Pattern: L at even indices, B at odd indices. With defaults
    (n_lid=4, n_bot=3) -> L-B-L-B-L-B-L (lid owns the ends)."""
    total_n = n_lid + n_bot
    if total_n < 2:
        raise ValueError("need at least 2 knuckles")
    avail = outer_w - 2 * end_inset
    per = (avail - (total_n - 1) * gap) / total_n
    if per <= 0:
        raise ValueError(
            f"not enough room for {total_n} knuckles in {outer_w}mm "
            f"(reduce knuckle count, end_inset, or gap)"
        )
    x0 = -outer_w / 2 + end_inset
    out = []
    for i in range(total_n):
        owner = 'L' if i % 2 == 0 else 'B'
        start = x0 + i * (per + gap)
        out.append((start, start + per, owner))
    return out


# ---------------------------------------------------------------------------
# Single back-pillar (tab + cylindrical knuckle + pin bore)
# ---------------------------------------------------------------------------


def back_pillar(
    x_start: float,
    x_end: float,
    owner: str,                # 'L' or 'B'
    y_hinge: float,
    z_hinge: float,
    bottom_z: float,           # Z=0 surface of the bottom shell (usually 0.0)
    lid_top_z: float,          # Z=top surface of the lid (LID_Z_BASE + TOP_SHELL_H)
    cap_outer: bool = False,
    vaio_fillet_r: float = VAIO_FILLET_R,
    pin_od: float = PIN_OD,
    knuckle_od: float = KNUCKLE_OD,
    knuckle_id: float = KNUCKLE_ID,
    knuckle_cap_thick: float = KNUCKLE_CAP_THICK,
    pillar_thick: float = BACK_PILLAR_THICK,
):
    """Build one piano-hinge pillar: tab + concentric cylindrical knuckle
    + pin bore. For owner='B', tab extends DOWN from the hinge to the
    bottom-shell floor. For owner='L', tab extends UP to the lid top.

    VAIO fillet pre-applied to the tab's 4 vertical corners BEFORE the
    cylinder is unioned in -- this is critical because filleting those
    corners post-union fails (they would terminate against the cylinder's
    tangent curve and OCC chokes).
    """
    x_len = x_end - x_start
    x_center = (x_start + x_end) / 2

    knuckle = Cylinder(radius=knuckle_od / 2, height=x_len)
    knuckle = Rotation(0, 90, 0) * knuckle
    knuckle = Pos(x_center, y_hinge, z_hinge) * knuckle

    if owner == 'B':
        tab_z_bot, tab_z_top = bottom_z, z_hinge
    elif owner == 'L':
        tab_z_bot, tab_z_top = z_hinge, lid_top_z
    else:
        raise ValueError(f"owner must be 'L' or 'B', got {owner!r}")

    tab = Box(x_len, pillar_thick, tab_z_top - tab_z_bot)
    tab = Pos(x_center, y_hinge, (tab_z_bot + tab_z_top) / 2) * tab

    # VAIO vert-corner fillet (skip if vaio_fillet_r <= 0)
    if vaio_fillet_r > 0:
        tab_verts = [
            e for e in tab.edges()
            if abs(e.tangent_at(0.5).Z) > 0.99
        ]
        if tab_verts:
            for r in (vaio_fillet_r, vaio_fillet_r * 0.75, vaio_fillet_r * 0.5, 1.0):
                try:
                    tab = fillet(tab_verts, radius=r)
                    break
                except Exception:
                    continue

    pillar = tab + knuckle

    if cap_outer:
        bore_len = x_len - knuckle_cap_thick
        bore = Cylinder(radius=knuckle_id / 2, height=bore_len)
        bore = Rotation(0, 90, 0) * bore
        bore = Pos(x_center + knuckle_cap_thick / 2, y_hinge, z_hinge) * bore
    else:
        bore = Cylinder(radius=knuckle_id / 2, height=x_len + 1)
        bore = Rotation(0, 90, 0) * bore
        bore = Pos(x_center, y_hinge, z_hinge) * bore
    pillar -= bore

    return pillar


# ---------------------------------------------------------------------------
# Cable conduit (bezeled hole through the back face for routing wires
# between the lid and bottom shell)
# ---------------------------------------------------------------------------


def cable_conduit(
    face_y: float,              # outer face Y of the wall (e.g. PILLAR_Y_FRONT for lid back)
    z_center: float,            # Z position of the hole on the back face
    wall_thick: float,          # thickness of the wall the hole passes through
    x_center: float = 0.0,
    w: float = CABLE_HOLE_W,
    h: float = CABLE_HOLE_H,
    bezel_raise: float = CABLE_BEZEL_RAISE,
    bezel_margin: float = CABLE_BEZEL_MARGIN,
):
    """Return (bezel_solid, hole_cut_solid) tuple.

    Caller does:
        shell += bezel_solid
        shell -= hole_cut_solid

    The bezel extends OUTWARD in +Y from face_y. The hole cut goes through
    bezel and wall both.
    """
    bezel_outer_w = w + 2 * bezel_margin
    bezel_outer_h = h + 2 * bezel_margin
    bezel = Box(bezel_outer_w, bezel_raise, bezel_outer_h)
    bezel = Pos(x_center, face_y + bezel_raise / 2, z_center) * bezel

    hole = Box(w, bezel_raise + wall_thick + 1.0, h)
    hole = Pos(x_center,
               face_y + bezel_raise / 2 - wall_thick / 2,
               z_center) * hole

    return bezel, hole


def cable_conduit_apply(
    shell,
    face_y: float,
    z_center: float,
    wall_thick: float,
    x_center: float = 0.0,
    w: float = CABLE_HOLE_W,
    h: float = CABLE_HOLE_H,
    bezel_raise: float = CABLE_BEZEL_RAISE,
    bezel_margin: float = CABLE_BEZEL_MARGIN,
    corner_r: float = CABLE_HOLE_CORNER_R,
):
    """Convenience: apply cable_conduit to a shell, including bezel
    edge fillets and hole corner rounding. Returns the modified shell."""
    bezel, hole = cable_conduit(
        face_y=face_y, z_center=z_center, wall_thick=wall_thick,
        x_center=x_center, w=w, h=h,
        bezel_raise=bezel_raise, bezel_margin=bezel_margin,
    )
    shell += bezel

    # Round the bezel's outer edges where it meets the back face.
    bezel_face_y = face_y + bezel_raise
    bezel_outer_w = w + 2 * bezel_margin
    bezel_outer_h = h + 2 * bezel_margin
    bezel_edges = [
        e for e in shell.edges()
        if abs(e.center().Y - bezel_face_y) < 0.02
        and abs(e.center().X - x_center) < bezel_outer_w / 2 + 0.5
        and abs(e.center().Z - z_center) < bezel_outer_h / 2 + 0.5
    ]
    if bezel_edges:
        for r in (0.6, 0.4, 0.2):
            try:
                shell = fillet(bezel_edges, radius=r)
                break
            except Exception:
                continue

    shell -= hole

    # Round the hole's 4 corners.
    corner_edges = [
        e for e in shell.edges()
        if abs(e.tangent_at(0.5).Y) > 0.99
        and abs(abs(e.center().X - x_center) - w / 2) < 0.05
        and abs(abs(e.center().Z - z_center) - h / 2) < 0.05
    ]
    if corner_edges:
        for r in (corner_r, corner_r * 0.7, corner_r * 0.4, 0.3):
            try:
                shell = fillet(corner_edges, radius=r)
                break
            except Exception:
                continue
    return shell


# ---------------------------------------------------------------------------
# Hinge pins (steel music wire or printed plastic)
# ---------------------------------------------------------------------------


def hinge_pins(
    outer_w: float,
    y_hinge: float,
    z_hinge: float,
    n_pieces: int = 2,
    pin_od: float = PIN_OD,
    end_inset: float = KNUCKLE_END_INSET,
    end_clear: float = PIN_END_CLEAR,
    gap: float = 1.0,           # gap between pin halves (2-piece only)
    label_prefix: str = "hinge_pin",
):
    """Return list of pin Parts. With n_pieces=2 (default), two halves
    that meet in the middle with a 1mm gap (assembly-friendly through
    printed knuckles)."""
    knuckle_span = outer_w - 2 * end_inset
    full_len = knuckle_span - 2 * end_clear

    pins = []
    if n_pieces == 1:
        pin = Cylinder(radius=pin_od / 2, height=full_len)
        pin = Rotation(0, 90, 0) * pin
        pin = Pos(0, y_hinge, z_hinge) * pin
        p = Part(pin.wrapped if hasattr(pin, "wrapped") else pin)
        p.label = f"{label_prefix}_{pin_od:.0f}mm_steel"
        p.color = (0.85, 0.85, 0.88, 1.0)
        pins.append(p)
    elif n_pieces == 2:
        half_len = (full_len - gap) / 2
        for sx, side in ((-1, "L"), (+1, "R")):
            x_center = sx * (gap / 2 + half_len / 2)
            pin = Cylinder(radius=pin_od / 2, height=half_len)
            pin = Rotation(0, 90, 0) * pin
            pin = Pos(x_center, y_hinge, z_hinge) * pin
            p = Part(pin.wrapped if hasattr(pin, "wrapped") else pin)
            p.label = f"{label_prefix}_{side}_{pin_od:.0f}mm_steel"
            p.color = (0.85, 0.85, 0.88, 1.0)
            pins.append(p)
    else:
        raise ValueError(f"n_pieces must be 1 or 2, got {n_pieces}")
    return pins


# ---------------------------------------------------------------------------
# Sweep math for back-wall cut depth (lid clearance for opening)
# ---------------------------------------------------------------------------


def back_wall_cut_depth(
    z_hinge: float,
    lid_top_z: float,
    max_open_deg: float,
    pillar_thick: float = BACK_PILLAR_THICK,
    safety: float = 1.0,
):
    """Compute how deep the back-wall cut (at L-knuckle X positions) must
    go to clear the lid pillar tab during 0..max_open_deg rotation. The
    deepest point during the sweep is the tab's back-top corner.

    Returns Z_BOTTOM of the cut (the cut should span this Z up to the
    top of the bottom-shell back wall).
    """
    y_back_rel = pillar_thick / 2
    z_top_rel = lid_top_z - z_hinge
    corner_dist = math.hypot(y_back_rel, z_top_rel)
    init_angle = math.atan2(z_top_rel, y_back_rel)
    final_angle = init_angle - math.radians(max_open_deg)
    deepest_z = z_hinge + math.sin(final_angle) * corner_dist
    return deepest_z - safety
