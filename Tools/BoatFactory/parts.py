"""Deck hardware and furniture: seats with stitching, helm console, steering wheels, windshield, rails,
cleats, swim platform. All parts are built at the origin and placed by the caller."""
import math

import bmesh
import bpy
from mathutils import Matrix, Vector


def _link(ob):
    bpy.context.scene.collection.objects.link(ob)
    return ob


def _obj(name, bm, mats):
    me = bpy.data.meshes.new(name)
    bm.to_mesh(me)
    bm.free()
    ob = _link(bpy.data.objects.new(name, me))
    for m in mats:
        ob.data.materials.append(m)
    for p in ob.data.polygons:
        p.use_smooth = True
    return ob


def rounded_box(name, size, mat, bevel=0.03, segments=4, location=(0, 0, 0)):
    """Box with real rounded edges (cushions, consoles)."""
    bm = bmesh.new()
    bmesh.ops.create_cube(bm, size=1.0)
    bmesh.ops.scale(bm, vec=Vector(size), verts=bm.verts)
    ob = _obj(name, bm, [mat])
    mod = ob.modifiers.new("Bevel", "BEVEL")
    mod.width = bevel
    mod.segments = segments
    mod.limit_method = "NONE"
    ob.modifiers.new("WN", "WEIGHTED_NORMAL")
    ob.location = location
    return ob


def tube_path(name, points, radius, mat, closed=False):
    """Stainless tubing along a polyline (rails, T-top frames)."""
    cu = bpy.data.curves.new(name, "CURVE")
    cu.dimensions = "3D"
    cu.bevel_depth = radius
    cu.bevel_resolution = 4
    cu.use_fill_caps = True
    sp = cu.splines.new("POLY")
    sp.points.add(len(points) - 1)
    for i, p in enumerate(points):
        sp.points[i].co = (*p, 1)
    sp.use_cyclic_u = closed
    ob = _link(bpy.data.objects.new(name, cu))
    ob.data.materials.append(mat)
    return ob


def smooth_tube(name, points, radius, mat):
    """Rounded bends: bezier through the points."""
    cu = bpy.data.curves.new(name, "CURVE")
    cu.dimensions = "3D"
    cu.bevel_depth = radius
    cu.bevel_resolution = 4
    cu.use_fill_caps = True
    sp = cu.splines.new("BEZIER")
    sp.bezier_points.add(len(points) - 1)
    for i, p in enumerate(points):
        bp = sp.bezier_points[i]
        bp.co = p
        bp.handle_left_type = bp.handle_right_type = "AUTO"
    ob = _link(bpy.data.objects.new(name, cu))
    ob.data.materials.append(mat)
    return ob


def seat(name, width, depth, height, mats, style="bucket", back=True):
    """Upholstered seat. mats = dict(vinyl, accent, stitch, base). Returns list of objects (parented to an empty)."""
    root = _link(bpy.data.objects.new(name, None))
    parts = []
    cush_t = 0.11
    base_h = max(height - cush_t, 0.05)
    parts.append(rounded_box(name + "_Base", (depth * 0.85, width * 0.8, base_h), mats["base"], 0.02, 3, (0, 0, base_h / 2)))
    # cushion with two-tone panels
    parts.append(rounded_box(name + "_Cushion", (depth, width, cush_t), mats["vinyl"], 0.045, 5, (0, 0, height - cush_t / 2)))
    parts.append(rounded_box(name + "_CushionInsert", (depth * 0.8, width * 0.55, 0.02), mats["accent"], 0.008, 2, (0.01, 0, height + 0.002)))
    # stitch seams round the insert
    stitch = mats["stitch"]
    for sy in (-1, 1):
        parts.append(rounded_box(name + "_StitchS", (depth * 0.8, 0.004, 0.004), stitch, 0.001, 1, (0.01, sy * width * 0.285, height + 0.013)))
    for sx in (-1, 1):
        parts.append(rounded_box(name + "_StitchF", (0.004, width * 0.57, 0.004), stitch, 0.001, 1, (0.01 + sx * depth * 0.405, 0, height + 0.013)))
    if style == "bucket":
        for sy in (-1, 1):
            parts.append(rounded_box(name + "_Bolster", (depth * 0.95, width * 0.18, 0.13), mats["vinyl"], 0.05, 5, (0, sy * width * 0.42, height + 0.04)))
    if back:
        bh = 0.62 if style == "bucket" else 0.5
        bk = rounded_box(name + "_Back", (0.12, width, bh), mats["vinyl"], 0.05, 5, (-depth / 2 + 0.06, 0, height + bh / 2))
        bk.rotation_euler = (0, math.radians(-12), 0)
        parts.append(bk)
        ins = rounded_box(name + "_BackInsert", (0.02, width * 0.55, bh * 0.75), mats["accent"], 0.008, 2, (-depth / 2 + 0.125, 0, height + bh / 2))
        ins.rotation_euler = (0, math.radians(-12), 0)
        parts.append(ins)
        if style == "bucket":
            # horizontal pleat stitches
            for k in range(1, 5):
                z = height + bh * (0.15 + 0.15 * k)
                st = rounded_box(name + "_Pleat", (0.004, width * 0.56, 0.004), stitch, 0.001, 1, (-depth / 2 + 0.137 - (z - height) * math.tan(math.radians(12)), 0, z))
                parts.append(st)
    for p in parts:
        p.parent = root
    return root


def steering_wheel(name, style, mats):
    """Styles: stainless5, sport3, classic_wood, racing. Built facing +Z (wheel plane XY), hub at origin."""
    root = _link(bpy.data.objects.new(name, None))
    cfg = {
        "stainless5": (0.19, 0.012, 5, mats["stainless"], mats["stainless"]),
        "sport3": (0.175, 0.02, 3, mats["grip"], mats["stainless"]),
        "classic_wood": (0.2, 0.017, 6, mats["wood"], mats["stainless"]),
        "racing": (0.15, 0.022, 3, mats["grip"], mats["carbon"]),
    }[style]
    r, rr, spokes, rim_m, spoke_m = cfg
    bpy.ops.mesh.primitive_torus_add(major_radius=r, minor_radius=rr, major_segments=64, minor_segments=16)
    rim = bpy.context.active_object
    rim.name = name + "_Rim"
    rim.data.materials.append(rim_m)
    bpy.ops.object.shade_smooth()
    rim.parent = root
    for k in range(spokes):
        a = 2 * math.pi * k / spokes + math.pi / 2
        end = Vector((math.cos(a) * (r - rr), math.sin(a) * (r - rr), 0.0))
        sp = smooth_tube(name + "_Spoke", [Vector((0, 0, -0.025)), end * 0.5 + Vector((0, 0, -0.01)), end], rr * 0.45, spoke_m)
        sp.parent = root
    bpy.ops.mesh.primitive_cylinder_add(radius=0.045, depth=0.05, vertices=32, location=(0, 0, -0.03))
    hub = bpy.context.active_object
    hub.name = name + "_Hub"
    hub.data.materials.append(spoke_m)
    bpy.ops.object.shade_smooth()
    mod = hub.modifiers.new("Bevel", "BEVEL")
    mod.width = 0.008
    mod.segments = 3
    hub.parent = root
    if style == "stainless5":
        bpy.ops.mesh.primitive_cylinder_add(radius=0.014, depth=0.07, vertices=16, location=(r, 0, 0.035))
        knob = bpy.context.active_object
        knob.data.materials.append(mats["grip"])
        knob.parent = root
    return root


def windshield(name, half_width, height, rake_deg, curve, mats):
    """Wrap-around windshield: curved glass with a stainless top rail and side frames."""
    root = _link(bpy.data.objects.new(name, None))
    bm = bmesh.new()
    nu, nv = 24, 6
    rows = []
    for j in range(nv + 1):
        v = j / nv
        row = []
        for i in range(nu + 1):
            u = i / nu * 2 - 1  # -1..1 across
            y = u * half_width * (1 - 0.12 * v)
            x = -curve * (u * u) - v * height * math.tan(math.radians(rake_deg))
            z = v * height
            row.append(bm.verts.new((x, y, z)))
        rows.append(row)
    for j in range(nv):
        for i in range(nu):
            bm.faces.new((rows[j][i], rows[j][i + 1], rows[j + 1][i + 1], rows[j + 1][i]))
    top = [tuple(rows[nv][i].co) for i in range(0, nu + 1, 2)]
    posts = [(tuple(rows[0][i].co), tuple(rows[nv][i].co)) for i in (0, nu)]
    ob = _obj(name + "_Glass", bm, [mats["glass"]])
    sol = ob.modifiers.new("Thick", "SOLIDIFY")
    sol.thickness = 0.008
    ob.parent = root
    tube_path(name + "_TopRail", top, 0.014, mats["stainless"]).parent = root
    for a, b in posts:
        tube_path(name + "_Post", [a, b], 0.012, mats["stainless"]).parent = root
    return root


def cleat(name, mat):
    bm = bmesh.new()
    bmesh.ops.create_cube(bm, size=1.0)
    bmesh.ops.scale(bm, vec=Vector((0.2, 0.035, 0.03)), verts=bm.verts)
    bmesh.ops.translate(bm, vec=Vector((0, 0, 0.04)), verts=bm.verts)
    bmesh.ops.create_cone(bm, cap_ends=True, segments=12, radius1=0.022, radius2=0.016, depth=0.04,
                          matrix=Matrix.Translation((0, 0, 0.02)))
    ob = _obj(name, bm, [mat])
    b = ob.modifiers.new("Bevel", "BEVEL")
    b.width = 0.01
    b.segments = 3
    return ob
