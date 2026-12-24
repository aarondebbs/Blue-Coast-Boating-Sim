"""Build the Lvant sport boat: the clean sculpted hull (sculpt_hull.py), shaped after the user's generated boat model
and photos, with the seats, helm and wheel taken out of the user's generated cockpit model, our livery, strakes,
rub rail, jack plate and (for previews) one of the user's cleaned outboards.

  blender -b -P build_lvant.py -- <interior.glb> <out.blend> [motor=<cleaned outboard .blend>] [model=21] [L B D]

Proportions taken from the generated hull model: cockpit in the aft 5-39 % of the length, wide flat-sided topsides,
rounded snub nose, a low moulded fairing (dash cowl) rising out of the foredeck ahead of the cockpit.
"""
import os
import sys

import bpy  # noqa: I001 (bpy before bmesh)
import bmesh
import numpy as np

sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
import assemble_lvant as A  # noqa: E402
import sculpt_hull as S  # noqa: E402


def args():
    a = sys.argv[sys.argv.index("--") + 1:]
    kv = dict(x.split("=", 1) for x in a if "=" in x)
    pos = [x for x in a if "=" not in x]
    dims = [float(x) for x in pos[2:5]] if len(pos) >= 5 else [6.5, 2.1, 1.0]
    return pos[0], pos[1], kv.get("motor"), kv.get("model", "21"), dims


def dash_cowl(lines, mat):
    """Low moulded fairing ahead of the cockpit (generated model and grey-boat photo)."""
    e = lines.cockpit[1]
    x = lines.x(e) + 0.32
    t = (x + lines.L / 2) / lines.L
    w = lines.half_beam(e) * 2 * lines.cockpit_w * 0.95
    bpy.ops.mesh.primitive_uv_sphere_add(segments=32, ring_count=16, radius=1.0)
    c = bpy.context.active_object
    c.name = "DashCowl"
    c.scale = (0.5, w / 2, 0.1)
    c.location = (x, 0, lines.sheer_z(t) + lines.crown(t) - 0.05)
    c.data.materials.append(mat)
    for p in c.data.polygons:
        p.use_smooth = True
    return c


def seats_from(path, lines, leather, dark):
    """Seats, helm console and wheel out of the generated cockpit model: its outer walls, rim and floor are dropped
    (the hull's own moulded tub replaces them), the rest is scaled into the cockpit."""
    ob = A.load(path, "Interior")
    v = np.array([x.co[:] for x in ob.data.vertices])
    lo, hi = v.min(0), v.max(0)
    cy = (lo[1] + hi[1]) / 2
    bm = bmesh.new()
    bm.from_mesh(ob.data)
    kill = []
    for f in bm.faces:
        c = f.calc_center_median()
        # a face goes if ANY corner is in the wall/floor zone (big triangles spanning seat and wall left teeth)
        wall = any(abs(q.co.y - cy) > 0.40 * (hi[1] - lo[1]) or q.co.x < lo[0] + 0.06 or q.co.x > hi[0] - 0.05
                   for q in f.verts)
        floor = c.z < lo[2] + 0.03 and f.normal.z > 0.7
        if wall or floor:
            kill.append(f)
    bmesh.ops.delete(bm, geom=kill, context="FACES")
    bmesh.ops.delete(bm, geom=[x for x in bm.verts if not x.link_faces], context="VERTS")
    # drop tiny floating crumbs left by the generator
    islands = []
    seen = set()
    for vv in bm.verts:
        if vv.index in seen:
            continue
        stack, part = [vv], []
        seen.add(vv.index)
        while stack:
            q = stack.pop()
            part.append(q)
            for e in q.link_edges:
                o = e.other_vert(q)
                if o.index not in seen:
                    seen.add(o.index)
                    stack.append(o)
        islands.append(part)
    crumbs = [q for part in islands if len(part) < 30 for q in part]
    bmesh.ops.delete(bm, geom=crumbs, context="VERTS")
    bm.to_mesh(ob.data)
    bm.free()

    v = np.array([x.co[:] for x in ob.data.vertices])
    lo, hi = v.min(0), v.max(0)
    a, e = lines.cockpit
    x0, x1 = lines.x(a) + 0.18, lines.x(e) - 0.12
    w = lines.half_beam((a + e) / 2) * 2 * lines.cockpit_w - 0.22
    floor_z = lines.sheer_z(e) - lines.cockpit_depth
    sx, sy = (x1 - x0) / (hi[0] - lo[0]), w / (hi[1] - lo[1])
    sz = 0.95 / (hi[2] - lo[2])                  # seat backs ~0.95 m above the sole
    ob.scale = (sx, sy, sz)
    ob.location = (x0 - lo[0] * sx, -(lo[1] + hi[1]) / 2 * sy, floor_z + 0.02 - lo[2] * sz)
    for o in bpy.context.selected_objects:
        o.select_set(False)
    ob.select_set(True)
    bpy.context.view_layer.objects.active = ob
    bpy.ops.object.transform_apply(location=True, scale=True)
    ob.data.materials.clear()
    ob.data.materials.append(leather)
    ob.data.materials.append(dark)
    # the wheel and console are dark, seats leather: the wheel ring sits forward and high on the starboard side
    for p in ob.data.polygons:
        c = p.center
        helm = c.x > x1 - 0.55 and c.y < -0.05 and c.z > floor_z + 0.45 and abs(c.y) < w * 0.45
        dash = c.x > x1 - 0.3                     # the padded block across the front is the dash: dark
        p.material_index = 1 if (helm or dash) else 0
        p.use_smooth = True
    return ob, floor_z, (x0, x1, w)


def carpet(lines, floor_z, mat):
    a, e = lines.cockpit
    x0, x1 = lines.x(a), lines.x(e)
    w = lines.half_beam((a + e) / 2) * 2 * lines.cockpit_w
    bpy.ops.mesh.primitive_plane_add(size=1, location=((x0 + x1) / 2, 0, floor_z + 0.008))
    c = bpy.context.active_object
    c.name = "Carpet"
    c.scale = ((x1 - x0) - 0.2, w - 0.2, 1)
    c.data.materials.append(mat)


def _obj(o, m, name):
    o.name = name
    o.data.materials.append(m)
    for p in o.data.polygons:
        p.use_smooth = True
    return o


def deck_details(lines, chrome, dark, floor_z, helm_box):
    """Fittings from the reference photos: bow eye, nav lights, pop-up cleats, cockpit grab rails, stern deck vents,
    foredeck hatch, dash panel with five gauges and a screen."""
    L = lines.L
    deck = lambda t, y=0.0: lines.sheer_z(t) + lines.crown(t) * (1 - (y / max(lines.half_beam(t), 1e-3)) ** 2)
    green = A.mat("M_NavGreen", (0.0, 0.9, 0.2), 0.2)
    red = A.mat("M_NavRed", (0.9, 0.02, 0.02), 0.2)
    glass = A.mat("M_Glass", (0.01, 0.015, 0.02), 0.05)
    # bow eye on the stem
    t = 0.985
    bpy.ops.mesh.primitive_torus_add(major_radius=0.035, minor_radius=0.008, location=(lines.x(t) + 0.03, 0, lines.keel_z(t) + 0.1),
                                     rotation=(1.5708, 0, 0))
    _obj(bpy.context.active_object, chrome, "BowEye")
    # nav lights each side of the bow
    t = 0.9
    for side, m in ((-1, green), (1, red)):
        y = side * lines.half_beam(t) * 0.97
        bpy.ops.mesh.primitive_uv_sphere_add(radius=0.025, location=(lines.x(t), y, lines.sheer_z(t) - 0.08))
        _obj(bpy.context.active_object, m, "NavLight")
    # cleats: bow pair, stern pair
    for t, yf in ((0.8, 0.45), (0.025, 0.8)):
        for side in (-1, 1):
            y = side * lines.half_beam(t) * yf
            bpy.ops.mesh.primitive_cube_add(size=1, location=(lines.x(t), y, deck(t, y) + 0.012))
            c = bpy.context.active_object
            c.scale = (0.16, 0.03, 0.02)
            b = c.modifiers.new("B", "BEVEL"); b.width = 0.008; b.segments = 3
            _obj(c, chrome, "Cleat")
    # grab rails along both cockpit rims
    a, e = lines.cockpit
    w = lines.half_beam((a + e) / 2) * lines.cockpit_w
    for side in (-1, 1):
        x0, x1 = lines.x(a + 0.06), lines.x(e - 0.08)
        tm = (a + e) / 2
        z = deck(tm, w) + 0.06
        bpy.ops.mesh.primitive_cylinder_add(vertices=12, radius=0.013, depth=x1 - x0, location=((x0 + x1) / 2, side * (w + 0.08), z),
                                            rotation=(0, 1.5708, 0))
        _obj(bpy.context.active_object, chrome, "GrabRail")
        for xx in (x0, x1):
            bpy.ops.mesh.primitive_cylinder_add(vertices=10, radius=0.011, depth=0.06, location=(xx, side * (w + 0.08), z - 0.03))
            _obj(bpy.context.active_object, chrome, "GrabPost")
    # stern deck vents (behind the cockpit)
    t = 0.025
    for side in (-1, 1):
        for k in range(5):
            y = side * (0.25 + k * 0.05)
            bpy.ops.mesh.primitive_cube_add(size=1, location=(lines.x(t), y, deck(t, y) + 0.003))
            v = bpy.context.active_object
            v.scale = (0.18, 0.022, 0.01)
            _obj(v, dark, "Vent")
    # foredeck hatch outline
    t = 0.62
    bpy.ops.mesh.primitive_cube_add(size=1, location=(lines.x(t), 0, deck(t) + 0.002))
    h = bpy.context.active_object
    h.scale = (0.55, 0.5, 0.008)
    b = h.modifiers.new("B", "BEVEL"); b.width = 0.05; b.segments = 4
    _obj(h, A.mat("M_HatchSeal", (0.6, 0.6, 0.62), 0.4), "Hatch")
    # dash panel with gauges and screen, across the front of the cockpit facing the helm
    x0, x1, wd = helm_box
    xp = lines.x(e) - 0.06
    zp = floor_z + 0.62
    bpy.ops.mesh.primitive_cube_add(size=1, location=(xp, -wd * 0.22, zp))
    pnl = bpy.context.active_object
    pnl.scale = (0.03, wd * 0.42, 0.24)
    pnl.rotation_euler = (0, -0.35, 0)
    _obj(pnl, dark, "DashPanel")
    for k in range(5):
        y = -wd * 0.4 + k * wd * 0.09
        zz = zp + (0.05 if k % 2 else -0.03)
        bpy.ops.mesh.primitive_torus_add(major_radius=0.04, minor_radius=0.007, location=(xp - 0.025, y, zz), rotation=(0, 1.5708 - 0.35, 0))
        _obj(bpy.context.active_object, chrome, "GaugeBezel")
        bpy.ops.mesh.primitive_cylinder_add(vertices=20, radius=0.038, depth=0.006, location=(xp - 0.022, y, zz), rotation=(0, 1.5708 - 0.35, 0))
        _obj(bpy.context.active_object, glass, "GaugeFace")
    # switch panel: a row of rocker switches under the gauges, a key and start button
    for k in range(8):
        y = -wd * 0.42 + k * wd * 0.045
        bpy.ops.mesh.primitive_cube_add(size=1, location=(xp - 0.04, y, zp - 0.15))
        sw = bpy.context.active_object
        sw.scale = (0.012, 0.018, 0.03)
        sw.rotation_euler = (0, -0.35, 0)
        _obj(sw, A.mat("M_Switch", (0.02, 0.02, 0.02), 0.5) if k % 3 else green, "Switch")
    bpy.ops.mesh.primitive_cylinder_add(vertices=16, radius=0.018, depth=0.012, location=(xp - 0.04, wd * 0.0, zp - 0.15),
                                        rotation=(0, 1.5708 - 0.35, 0))
    _obj(bpy.context.active_object, red, "StartButton")
    # throttle: binnacle on the starboard side wall with the lever
    yb = -wd * 0.5 + 0.02
    bpy.ops.mesh.primitive_cube_add(size=1, location=(xp - 0.45, yb, floor_z + 0.55))
    bn = bpy.context.active_object
    bn.scale = (0.16, 0.07, 0.1)
    b2 = bn.modifiers.new("B", "BEVEL"); b2.width = 0.02; b2.segments = 3
    _obj(bn, dark, "ThrottleBox")
    bpy.ops.mesh.primitive_cylinder_add(vertices=10, radius=0.01, depth=0.2, location=(xp - 0.45, yb + 0.02, floor_z + 0.68),
                                        rotation=(0, 0.4, 0))
    _obj(bpy.context.active_object, chrome, "ThrottleLever")
    bpy.ops.mesh.primitive_uv_sphere_add(radius=0.028, location=(xp - 0.41, yb + 0.02, floor_z + 0.77))
    _obj(bpy.context.active_object, dark, "ThrottleKnob")
    bpy.ops.mesh.primitive_cube_add(size=1, location=(xp - 0.025, wd * 0.05, zp))
    sc = bpy.context.active_object
    sc.scale = (0.01, 0.26, 0.16)
    sc.rotation_euler = (0, -0.35, 0)
    _obj(sc, glass, "Screen")


def main():
    interior, out, motor, model, (L, B, D) = args()
    bpy.ops.wm.read_factory_settings(use_empty=True)
    lines = S.Lines(L=L, B=B, D=D, cockpit=(0.05, 0.39), cockpit_w=0.82, cockpit_depth=0.6)
    hull = S.build(lines)
    bpy.context.view_layer.objects.active = hull
    hull.select_set(True)
    S.cut_cockpit(hull, lines)
    A.paint_hull(hull, L, D, out)
    hull_mat = hull.data.materials[0]
    dash_cowl(lines, hull_mat)

    leather = A.mat("M_Leather", (0.6, 0.22, 0.05), 0.5)
    dark = A.mat("M_Helm", (0.03, 0.03, 0.035), 0.5)
    seats, floor_z, helm_box = seats_from(interior, lines, leather, dark)
    carpet(lines, floor_z, A.mat("M_Carpet", (0.1, 0.1, 0.11), 0.95))

    chrome = A.mat("M_Chrome", (0.9, 0.9, 0.9), 0.08, 1.0)
    black = A.mat("M_Bottom", (0.015, 0.015, 0.017), 0.3)
    S.rub_rail(lines, chrome)
    S.strakes(lines, black)
    deck_details(lines, chrome, dark, floor_z, helm_box)
    A.add_transom(L, hull)
    A.add_jackplate(L, hull)
    if motor:
        A.add_motor(motor, L, hull, os.path.abspath(out))
    bpy.ops.wm.save_as_mainfile(filepath=os.path.abspath(out))
    print("DONE", len(hull.data.polygons), len(seats.data.polygons))


if __name__ == "__main__":
    main()
