"""
Parametric 3D-Printable Automotive Enclosure Generator for 2018 Kia Niro PHEV SMDPS
Uses Manifold3D (exact watertight CSG) + Trimesh to export ready-to-slice binary STLs
and renders a 3D verification preview image.

Measured assembly (from Milwaukee tape-measure photos):
  Width  (X): ~3.9" (99 mm)  -> Internal X = 105.0 mm
  Length (Y): ~4.6" (117 mm) -> Internal Y = 122.0 mm
  Height (Z): ~2.0" (51 mm)  -> Internal Z =  54.0 mm
"""

from pathlib import Path
import numpy as np
import manifold3d as m3d
import trimesh
import matplotlib
matplotlib.use("Agg")
import matplotlib.pyplot as plt
from mpl_toolkits.mplot3d.art3d import Poly3DCollection

# =============================================================================
# Parametric Dimensions (all in mm)
# =============================================================================
INNER_X = 105.0
INNER_Y = 122.0
INNER_Z = 54.0

WALL = 2.8
FLOOR = 2.8
LID_THICK = 2.8
CORNER_R = 4.0

OUTER_X = INNER_X + 2.0 * WALL   # 110.6 mm
OUTER_Y = INNER_Y + 2.0 * WALL   # 127.6 mm
BASE_H  = FLOOR + INNER_Z        #  56.8 mm

# 4 Corner M3 screw bosses (tucked cleanly into inner corners)
BOSS_DIA = 8.8
BOSS_R = BOSS_DIA / 2.0
SCREW_PILOT_DIA = 2.8            # M3 self-tap in ASA/ABS/PETG (or press M3 heat-set)
SCREW_CLEAR_DIA = 3.4            # M3 clearance in lid
SCREW_CBORE_DIA = 6.4            # M3 socket cap counterbore
SCREW_CBORE_DEPTH = 1.6
SCREW_HOLE_DEPTH = 16.0

BOSS_OFF_X = (INNER_X / 2.0) - BOSS_R + 0.6
BOSS_OFF_Y = (INNER_Y / 2.0) - BOSS_R + 0.6

# Open-top U-shaped wire exit cutout on the -X long wall (centered at Y = 0)
CUTOUT_W = 30.0                  # Wide enough for Black 4-pin trunk + White 4-pin power
CUTOUT_DEPTH = 24.0              # Drops 24 mm down from base top rim
CUTOUT_R = 5.0                   # Rounded bottom corners (no sharp edges to chafe wires)
LID_TONGUE_DROP = 10.0           # Lid tongue closes top 10 mm -> leaves 30 x 14 mm wire tunnel

# Lid alignment lip (fits inside base opening with 0.35 mm clearance per side)
LIP_CLEAR = 0.35
LIP_W = 1.6
LIP_H = 2.6

# 4 Exterior zip-tie / M4 mounting ears (2 on -X wall, 2 on +X wall)
EAR_PROTRUSION = 12.0
EAR_W = 18.0
EAR_H = 4.5
EAR_Y_OFF = 38.0                 # Clear of centered 30 mm wire cutout
EAR_SLOT_X = 5.5
EAR_SLOT_Y = 8.0

SEGMENTS = 48


def rounded_rect_cs(w: float, h: float, r: float, segs: int = SEGMENTS) -> m3d.CrossSection:
    r = min(r, w / 2.0 - 0.01, h / 2.0 - 0.01)
    hw, hh = w / 2.0 - r, h / 2.0 - r
    pts = []
    for cx, cy, a0, a1 in [
        ( hw,  hh, 0.0,           np.pi / 2.0),
        (-hw,  hh, np.pi / 2.0,   np.pi),
        (-hw, -hh, np.pi,         3.0 * np.pi / 2.0),
        ( hw, -hh, 3.0 * np.pi / 2.0, 2.0 * np.pi),
    ]:
        angles = np.linspace(a0, a1, max(6, segs // 4), endpoint=False)
        for a in angles:
            pts.append((cx + r * np.cos(a), cy + r * np.sin(a)))
    return m3d.CrossSection([pts])


def rounded_box(w: float, d: float, h: float, r: float) -> m3d.Manifold:
    return m3d.Manifold.extrude(rounded_rect_cs(w, d, r), h)


def cyl(dia: float, h: float, segs: int = SEGMENTS) -> m3d.Manifold:
    return m3d.Manifold.cylinder(h, dia / 2.0, dia / 2.0, segs)


def stadium_slot(length_x: float, width_y: float, h: float) -> m3d.Manifold:
    return rounded_box(length_x, width_y, h, width_y / 2.0 - 0.01)


def build_base() -> m3d.Manifold:
    # 1. Outer shell minus inner cavity
    outer = rounded_box(OUTER_X, OUTER_Y, BASE_H, CORNER_R)
    inner_r = max(1.2, CORNER_R - WALL)
    cavity = rounded_box(INNER_X, INNER_Y, INNER_Z + 2.0, inner_r).translate([0.0, 0.0, FLOOR])
    base = outer - cavity

    # 2. Add 4 interior corner screw bosses (full height from floor to rim)
    for sx in (-1.0, 1.0):
        for sy in (-1.0, 1.0):
            bx = sx * BOSS_OFF_X
            by = sy * BOSS_OFF_Y
            # Boss column + gusset tie into walls
            boss = cyl(BOSS_DIA, INNER_Z).translate([bx, by, FLOOR])
            # Tie boss into both adjacent walls so it prints as a single rock-solid corner
            tie_x = m3d.Manifold.cube([BOSS_R + WALL, BOSS_DIA, INNER_Z], center=True).translate(
                [bx + sx * (BOSS_R / 2.0), by, FLOOR + INNER_Z / 2.0]
            )
            tie_y = m3d.Manifold.cube([BOSS_DIA, BOSS_R + WALL, INNER_Z], center=True).translate(
                [bx, by + sy * (BOSS_R / 2.0), FLOOR + INNER_Z / 2.0]
            )
            corner_solid = (boss + tie_x + tie_y) ^ outer
            base = base + corner_solid

    # 3. Drill 4 M3 pilot holes from top rim downward
    for sx in (-1.0, 1.0):
        for sy in (-1.0, 1.0):
            bx = sx * BOSS_OFF_X
            by = sy * BOSS_OFF_Y
            hole = cyl(SCREW_PILOT_DIA, SCREW_HOLE_DEPTH + 1.0).translate(
                [bx, by, BASE_H - SCREW_HOLE_DEPTH]
            )
            base = base - hole

    # 4. Add 4 exterior zip-tie / M4 mounting ears on -X and +X walls
    for sx in (-1.0, 1.0):
        for sy in (-1.0, 1.0):
            ear_len = EAR_PROTRUSION + 4.0  # overlaps wall cleanly
            ear_cx = sx * (OUTER_X / 2.0 + EAR_PROTRUSION / 2.0 - 2.0)
            ear_cy = sy * EAR_Y_OFF
            ear = rounded_box(ear_len, EAR_W, EAR_H, 3.0).translate([ear_cx, ear_cy, 0.0])
            slot_cx = sx * (OUTER_X / 2.0 + EAR_PROTRUSION / 2.0 + 0.5)
            slot = rounded_box(EAR_SLOT_X, EAR_SLOT_Y, EAR_H + 2.0, 1.5).translate(
                [slot_cx, ear_cy, -1.0]
            )
            base = base + (ear - slot)

    # 5. Cut open-top U-shaped wire exit slot on -X wall (centered at Y = 0)
    #    Extrude in Y-Z plane by building in X-Y and rotating onto -X wall
    cut_rect_h = CUTOUT_DEPTH - CUTOUT_R + 4.0
    cut_box = m3d.Manifold.cube([WALL + 6.0, CUTOUT_W, cut_rect_h], center=True).translate(
        [-OUTER_X / 2.0, 0.0, BASE_H - CUTOUT_DEPTH + CUTOUT_R + cut_rect_h / 2.0]
    )
    cut_bottom = m3d.Manifold.cube([WALL + 6.0, CUTOUT_W - 2.0 * CUTOUT_R, CUTOUT_R * 2.0], center=True).translate(
        [-OUTER_X / 2.0, 0.0, BASE_H - CUTOUT_DEPTH + CUTOUT_R]
    )
    cut_c1 = cyl(CUTOUT_R * 2.0, WALL + 6.0).rotate([0.0, 90.0, 0.0]).translate(
        [-OUTER_X / 2.0 - (WALL + 6.0) / 2.0, -(CUTOUT_W / 2.0 - CUTOUT_R), BASE_H - CUTOUT_DEPTH + CUTOUT_R]
    )
    cut_c2 = cyl(CUTOUT_R * 2.0, WALL + 6.0).rotate([0.0, 90.0, 0.0]).translate(
        [-OUTER_X / 2.0 - (WALL + 6.0) / 2.0, +(CUTOUT_W / 2.0 - CUTOUT_R), BASE_H - CUTOUT_DEPTH + CUTOUT_R]
    )
    base = base - (cut_box + cut_bottom + cut_c1 + cut_c2)

    # 6. Add two internal floor zip-tie strain-relief slots right inside the wire cutout
    for sy in (-1.0, 1.0):
        zt = rounded_box(6.0, 3.2, FLOOR + 2.0, 1.0).translate(
            [-INNER_X / 2.0 + 10.0, sy * 11.0, -1.0]
        )
        base = base - zt

    return base


def build_lid() -> m3d.Manifold:
    """
    Build lid oriented UPSIDE DOWN (top exterior face flat on Z = 0 build plate)
    so it prints with ZERO supports!
    """
    # 1. Main flat lid plate
    lid = rounded_box(OUTER_X, OUTER_Y, LID_THICK, CORNER_R)

    # 2. Inner perimeter alignment lip (sits on Z = LID_THICK, pointing UP in print orientation)
    lip_outer_x = INNER_X - 2.0 * LIP_CLEAR
    lip_outer_y = INNER_Y - 2.0 * LIP_CLEAR
    lip_inner_x = lip_outer_x - 2.0 * LIP_W
    lip_inner_y = lip_outer_y - 2.0 * LIP_W
    lip_r = max(1.0, CORNER_R - WALL - LIP_CLEAR)

    lip = (
        rounded_box(lip_outer_x, lip_outer_y, LIP_H, lip_r)
        - rounded_box(lip_inner_x, lip_inner_y, LIP_H + 2.0, max(0.8, lip_r - LIP_W)).translate([0.0, 0.0, -1.0])
    ).translate([0.0, 0.0, LID_THICK])

    # Clear the lip around the 4 corner screw bosses so it doesn't collide
    for sx in (-1.0, 1.0):
        for sy in (-1.0, 1.0):
            clr = cyl(BOSS_DIA + 1.8, LIP_H + 2.0).translate(
                [sx * BOSS_OFF_X, sy * BOSS_OFF_Y, LID_THICK - 0.5]
            )
            lip = lip - clr

    # Clear the lip at the wire cutout so the clamping tongue sits cleanly in the wall plane
    lip_cut = m3d.Manifold.cube([WALL + 10.0, CUTOUT_W + 2.0, LIP_H + 2.0], center=True).translate(
        [-OUTER_X / 2.0, 0.0, LID_THICK + LIP_H / 2.0]
    )
    lip = lip - lip_cut
    lid = lid + lip

    # 3. Downward clamping tongue in the -X wire cutout (leaves 30 x 14 mm smooth wire tunnel)
    #    Note: when lid is flipped onto base, -X on upside-down lid matches +X if rotated 180 around Y,
    #    OR matches -X if rotated 180 around X! Since cutout is centered at Y = 0, rotating around X
    #    maps (-X, 0) -> (-X, 0) cleanly!
    tongue_w = CUTOUT_W - 0.8  # 0.4 mm side clearance in the U-slot
    tongue = rounded_box(WALL, tongue_w, LID_TONGUE_DROP, 1.0).translate(
        [-OUTER_X / 2.0 + WALL / 2.0, 0.0, LID_THICK]
    )
    lid = lid + tongue

    # 4. Drill 4 M3 clearance holes + counterbores (counterbore on Z = 0 exterior face!)
    for sx in (-1.0, 1.0):
        for sy in (-1.0, 1.0):
            bx = sx * BOSS_OFF_X
            by = sy * BOSS_OFF_Y
            thru = cyl(SCREW_CLEAR_DIA, LID_THICK + LIP_H + 4.0).translate([bx, by, -1.0])
            cbore = cyl(SCREW_CBORE_DIA, SCREW_CBORE_DEPTH + 0.5).translate([bx, by, -0.5])
            lid = lid - thru - cbore

    # 5. Add 5 neat cooling / Cyan status LED viewing slots across the center of the lid
    for i in range(-2, 3):
        slot = stadium_slot(26.0, 2.8, LID_THICK + 2.0).translate([0.0, i * 11.0, -1.0])
        lid = lid - slot

    return lid


def manifold_to_trimesh(man: m3d.Manifold) -> trimesh.Trimesh:
    mesh = man.to_mesh()
    verts = np.asarray(mesh.vert_properties[:, :3], dtype=np.float64)
    faces = np.asarray(mesh.tri_verts, dtype=np.int64)
    tm = trimesh.Trimesh(vertices=verts, faces=faces, process=False)
    trimesh.repair.fix_normals(tm)
    return tm


def render_preview(base_tm: trimesh.Trimesh, lid_tm: trimesh.Trimesh, out_png: Path) -> None:
    fig = plt.figure(figsize=(12, 5.5), dpi=150)
    fig.patch.set_facecolor("#18181b")

    # Assemble lid flipped right-side-up floating 18 mm above base for exploded view
    lid_exp = lid_tm.copy()
    rot_x_180 = trimesh.transformations.rotation_matrix(np.pi, [1, 0, 0])
    lid_exp.apply_transform(rot_x_180)
    lid_exp.apply_translation([0.0, 0.0, BASE_H + LID_THICK + 22.0])

    views = [
        ("Exploded Isometric (Wire Cutout Side)", 26, -145, [
            (base_tm, "#3f3f46", "#27272a"),
            (lid_exp, "#52525b", "#27272a"),
        ]),
        ("Base Print Orientation (Flat, 0 Supports)", 32, -55, [
            (base_tm, "#3b82f6", "#1e3a8a"),
        ]),
        ("Lid Print Orientation (Face-Down, 0 Supports)", 30, -135, [
            (lid_tm, "#22c55e", "#14532d"),
        ]),
    ]

    for idx, (title, elev, azim, items) in enumerate(views, start=1):
        ax = fig.add_subplot(1, 3, idx, projection="3d")
        ax.set_facecolor("#18181b")
        all_pts = []
        for tm, fc, ec in items:
            tris = tm.vertices[tm.faces]
            # Subsample edges cleanly with thin alpha so features pop
            poly = Poly3DCollection(tris, facecolor=fc, edgecolor=ec, linewidth=0.12, alpha=0.95)
            ax.add_collection3d(poly)
            all_pts.append(tm.vertices)

        pts = np.vstack(all_pts)
        lo = pts.min(axis=0)
        hi = pts.max(axis=0)
        center = (lo + hi) / 2.0
        span = (hi - lo).max() * 0.56
        ax.set_xlim(center[0] - span, center[0] + span)
        ax.set_ylim(center[1] - span, center[1] + span)
        ax.set_zlim(center[2] - span, center[2] + span)
        ax.view_init(elev=elev, azim=azim)
        ax.set_title(title, color="#f4f4f5", fontsize=9.5, pad=8, fontweight="bold")
        ax.tick_params(colors="#a1a1aa", labelsize=7)
        ax.xaxis.pane.fill = False
        ax.yaxis.pane.fill = False
        ax.zaxis.pane.fill = False
        ax.grid(color="#27272a", linewidth=0.4)

    fig.suptitle(
        f"2018 Kia Niro SMDPS Enclosure  |  Inner: {INNER_X:.0f} x {INNER_Y:.0f} x {INNER_Z:.0f} mm  |  Outer: {OUTER_X:.1f} x {OUTER_Y:.1f} x {BASE_H + LID_THICK:.1f} mm",
        color="#f4f4f5", fontsize=11, fontweight="bold", y=0.97
    )
    plt.tight_layout(rect=[0, 0, 1, 0.93])
    plt.savefig(out_png, facecolor=fig.get_facecolor())
    plt.close(fig)


def main() -> None:
    out_dir = Path(__file__).resolve().parent
    base_m = build_base()
    lid_m = build_lid()

    base_tm = manifold_to_trimesh(base_m)
    lid_tm = manifold_to_trimesh(lid_m)

    assert base_tm.is_watertight, "Base mesh is NOT watertight!"
    assert lid_tm.is_watertight, "Lid mesh is NOT watertight!"

    base_stl = out_dir / "smdps_box_base.stl"
    lid_stl = out_dir / "smdps_box_lid.stl"
    base_tm.export(base_stl)
    lid_tm.export(lid_stl)

    preview_png = out_dir / "enclosure_preview.png"
    render_preview(base_tm, lid_tm, preview_png)

    print(f"BASE STL: {base_stl} | watertight={base_tm.is_watertight} | faces={len(base_tm.faces)} | extents={np.round(base_tm.extents, 2)} mm")
    print(f"LID  STL: {lid_stl} | watertight={lid_tm.is_watertight} | faces={len(lid_tm.faces)} | extents={np.round(lid_tm.extents, 2)} mm")
    print(f"PREVIEW : {preview_png}")


if __name__ == "__main__":
    main()
