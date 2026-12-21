"""Propellers (true helicoidal blades from pitch/diameter), outboard engines with brand-specific cowlings
and decals, sterndrive legs."""
import math
import os

import bmesh
import bpy
from mathutils import Matrix, Vector

from parts import _link, _obj, rounded_box

INCH = 0.0254


def propeller(name, diameter_in, pitch_in, blades, mat, rotation=1, cupped=False):
    """Prop along -X axis (pushes +X). Each blade is a helicoid surface: axial advance = pitch * angle / 2pi."""
    R = diameter_in * INCH / 2
    P = pitch_in * INCH
    hub_r = R * 0.22
    root = _link(bpy.data.objects.new(name, None))
    bm = bmesh.new()
    nr, nc = 10, 12
    for b in range(blades):
        phase = 2 * math.pi * b / blades
        grid = []
        for i in range(nr + 1):
            r = hub_r * 0.95 + (R - hub_r * 0.95) * (i / nr)
            s = i / nr
            # chord as an arc angle: wide blade, rounded tip, slight skew
            chord = (0.9 - 0.25 * s) * (1 - s ** 6) ** 0.5 * (2 * math.pi / blades) * 0.85 + 0.02
            skew = 0.35 * s ** 1.5
            row = []
            for j in range(nc + 1):
                c = j / nc - 0.5
                th = phase + skew + c * chord
                x = -rotation * P * (c * chord) / (2 * math.pi)
                if cupped and j == nc:
                    x -= 0.004
                row.append(bm.verts.new((x, r * math.cos(th), r * math.sin(th))))
            grid.append(row)
        for i in range(nr):
            for j in range(nc):
                bm.faces.new((grid[i][j], grid[i][j + 1], grid[i + 1][j + 1], grid[i + 1][j]))
    ob = _obj(name + "_Blades", bm, [mat])
    sol = ob.modifiers.new("Thick", "SOLIDIFY")
    sol.thickness = 0.006
    sol.offset = 0
    sub = ob.modifiers.new("Sub", "SUBSURF")
    sub.levels = 1
    sub.render_levels = 2
    ob.parent = root
    bpy.ops.mesh.primitive_cylinder_add(radius=hub_r, depth=R * 0.9, vertices=32, rotation=(0, math.pi / 2, 0))
    hub = bpy.context.active_object
    hub.data.materials.append(mat)
    bpy.ops.object.shade_smooth()
    bev = hub.modifiers.new("Bevel", "BEVEL")
    bev.width = hub_r * 0.3
    bev.segments = 4
    hub.parent = root
    return root


# --- engine brands (fictional) -------------------------------------------------------------
BRANDS = {
    "Tidewell":     dict(shape="classic",  color=(0.85, 0.86, 0.87), accent=(0.05, 0.2, 0.55), text=(0.05, 0.08, 0.15)),
    "Kaizen":       dict(shape="rounded",  color=(0.25, 0.26, 0.28), accent=(0.75, 0.1, 0.1),  text=(0.9, 0.9, 0.9)),
    "Velocita":     dict(shape="sculpted", color=(0.42, 0.01, 0.01), accent=(0.9, 0.75, 0.2),  text=(0.95, 0.95, 0.95)),
    "Nordkraft":    dict(shape="classic",  color=(0.04, 0.1, 0.22),  accent=(0.8, 0.8, 0.8),   text=(0.9, 0.9, 0.9)),
    "Apex":         dict(shape="racing",   color=(0.015, 0.015, 0.017), accent=(1.0, 0.35, 0.0), text=(1.0, 0.35, 0.0)),
    "SouthernCross": dict(shape="rounded", color=(0.02, 0.08, 0.04), accent=(0.95, 0.8, 0.1),  text=(0.95, 0.8, 0.1)),
}
BRAND_LABELS = {"Tidewell": "TIDEWELL", "Kaizen": "KAIZEN", "Velocita": "VELOCITA", "Nordkraft": "NORDKRAFT",
                "Apex": "APEX", "SouthernCross": "SOUTHERN CROSS"}


def decal_texture(brand, hp, out_dir):
    """Renders the brand decal (logo text, horsepower, stripe) to a PNG with alpha."""
    from PIL import Image, ImageDraw, ImageFont
    os.makedirs(out_dir, exist_ok=True)
    path = os.path.join(out_dir, f"T_Decal_{brand}_{hp}.png")
    if os.path.exists(path):
        return path
    W, H = 2048, 512
    img = Image.new("RGBA", (W, H), (0, 0, 0, 0))
    d = ImageDraw.Draw(img)
    cfg = BRANDS[brand]
    acc = tuple(int(c ** (1 / 2.2) * 255) for c in cfg["accent"]) + (255,)
    txt = tuple(int(c ** (1 / 2.2) * 255) for c in cfg["text"]) + (255,)
    font_paths = ["/usr/share/fonts/truetype/dejavu/DejaVuSans-BoldOblique.ttf", "/usr/share/fonts/truetype/dejavu/DejaVuSans-Bold.ttf"]
    fp = next((p for p in font_paths if os.path.exists(p)), None)
    big = ImageFont.truetype(fp, 190) if fp else ImageFont.load_default()
    small = ImageFont.truetype(fp, 120) if fp else ImageFont.load_default()
    # swoosh stripe
    d.polygon([(0, 330), (W, 250), (W, 300), (0, 390)], fill=acc)
    d.polygon([(0, 405), (W, 320), (W, 335), (0, 422)], fill=acc)
    d.text((60, 70), BRAND_LABELS[brand], font=big, fill=txt)
    d.text((W - 520, 60), f"{hp}", font=small, fill=acc)
    img.save(path)
    return path


def _decal_material(path, name):
    m = bpy.data.materials.new(name)
    m.use_nodes = True
    nt = m.node_tree
    b = nt.nodes["Principled BSDF"]
    tex = nt.nodes.new("ShaderNodeTexImage")
    tex.image = bpy.data.images.load(path)
    nt.links.new(tex.outputs["Color"], b.inputs["Base Color"])
    nt.links.new(tex.outputs["Alpha"], b.inputs["Alpha"])
    b.inputs["Roughness"].default_value = 0.2
    b.inputs["Coat Weight"].default_value = 1.0
    try:
        m.blend_method = "HASHED"
    except AttributeError:
        pass
    return m


def _superellipse_ring(bm, cx, hl, hw, z, n=28, e=3.2):
    ring = []
    for k in range(n):
        a = 2 * math.pi * k / n
        c, si = math.cos(a), math.sin(a)
        x = hl * math.copysign(abs(c) ** (2 / e), c)
        y = hw * math.copysign(abs(si) ** (2 / e), si)
        ring.append(bm.verts.new((cx + x, y, z)))
    return ring


# Cowling profiles per shape: lists of (height fraction, length fraction, width fraction, x shift fraction)
COWL_PROFILES = {
    "classic":  [(0.0, 1.0, 1.0, 0.0), (0.25, 1.02, 1.03, 0.0), (0.6, 1.0, 1.0, -0.02), (0.85, 0.95, 0.94, -0.04), (0.96, 0.84, 0.82, -0.06), (1.0, 0.6, 0.55, -0.08)],
    "rounded":  [(0.0, 1.0, 1.0, 0.0), (0.3, 1.03, 1.04, -0.01), (0.62, 0.98, 0.97, -0.04), (0.84, 0.86, 0.84, -0.08), (0.95, 0.66, 0.62, -0.11), (1.0, 0.35, 0.3, -0.13)],
    "sculpted": [(0.0, 1.0, 1.0, 0.0), (0.2, 1.04, 1.05, 0.0), (0.5, 1.0, 0.98, -0.04), (0.75, 0.94, 0.9, -0.09), (0.92, 0.82, 0.76, -0.14), (1.0, 0.55, 0.45, -0.18)],
    "racing":   [(0.0, 1.0, 1.0, 0.0), (0.35, 0.98, 0.98, -0.04), (0.7, 0.88, 0.84, -0.12), (0.9, 0.72, 0.66, -0.2), (1.0, 0.45, 0.38, -0.26)],
    # older two-stroke look: squared-off box with a flat lid and a sharp shoulder
    "boxy":     [(0.0, 1.0, 1.0, 0.0), (0.15, 1.03, 1.04, 0.0), (0.8, 1.02, 1.02, -0.01), (0.94, 0.97, 0.96, -0.02), (1.0, 0.88, 0.86, -0.03)],
    # modern big-block four-stroke: tall, narrow-waisted hood that leans aft
    "tall":     [(0.0, 1.0, 1.0, 0.0), (0.18, 1.05, 1.06, 0.01), (0.45, 1.02, 1.0, -0.03), (0.7, 0.96, 0.9, -0.08), (0.88, 0.84, 0.74, -0.13), (1.0, 0.58, 0.46, -0.17)],
}
COWL_SIZE = {"classic": (0.66, 0.46, 0.66), "rounded": (0.68, 0.47, 0.62), "sculpted": (0.64, 0.45, 0.78), "racing": (0.74, 0.42, 0.52),
             "boxy": (0.62, 0.44, 0.58), "tall": (0.7, 0.44, 0.92)}


def _cowling_mesh(name, shape, scale, mat):
    """Cowling as lofted rounded-rectangle (superellipse) rings: crisp, realistic engine hood."""
    l, w, h = [c * scale for c in COWL_SIZE[shape]]
    bm = bmesh.new()
    prof = COWL_PROFILES[shape]
    rings = []
    # resample the profile for smoothness
    steps = 20
    for i in range(steps + 1):
        f = i / steps
        for k in range(len(prof) - 1):
            if prof[k][0] <= f <= prof[k + 1][0]:
                u = (f - prof[k][0]) / max(prof[k + 1][0] - prof[k][0], 1e-6)
                u = u * u * (3 - 2 * u)
                lf, wf, xs = [prof[k][j] + (prof[k + 1][j] - prof[k][j]) * u for j in (1, 2, 3)]
                break
        rings.append(_superellipse_ring(bm, xs * l, l / 2 * lf, w / 2 * wf, f * h))
    for a, b2 in zip(rings, rings[1:]):
        n = len(a)
        for k in range(n):
            bm.faces.new((a[k], a[(k + 1) % n], b2[(k + 1) % n], b2[k]))
    top = bm.verts.new((rings[-1][0].co.x * 0 + sum(v.co.x for v in rings[-1]) / len(rings[-1]), 0, h + 0.012 * scale))
    n = len(rings[-1])
    for k in range(n):
        bm.faces.new((rings[-1][k], rings[-1][(k + 1) % n], top))
    bm.faces.new(rings[0][::-1])
    bmesh.ops.recalc_face_normals(bm, faces=bm.faces)
    ob = _obj(name, bm, [mat])
    return ob, (l, w, h)


def outboard(name, brand, hp, brand_mats, prop_cfg, out_dir, shaft_len=0.635, shape=None):
    """Outboard engine; origin at the transom mounting bolt line (top of bracket, the trim/tilt pivot). Faces +X (bow)."""
    cfg = dict(BRANDS[brand])
    if shape:
        cfg["shape"] = shape
    s = max(0.8, min((hp / 300) ** 0.33, 1.35))
    root = _link(bpy.data.objects.new(name, None))
    paint = brand_mats["paint"]
    # transom bracket (stainless)
    rounded_box(name + "_Bracket", (0.14, 0.3 * s, 0.32), brand_mats["stainless"], 0.015, 3, (-0.07, 0, -0.1)).parent = root
    # cowling: lower chaps + upper cowl
    cx = -0.4 * s
    rounded_box(name + "_Chaps", (0.6 * s, 0.42 * s, 0.22 * s), paint, 0.06 * s, 4, (cx, 0, 0.05)).parent = root
    cowl, (cl, cw, ch) = _cowling_mesh(name + "_Cowl", cfg["shape"], s, paint)
    cowl.location = (cx, 0, 0.16)
    cowl.parent = root
    # decals both sides
    path = decal_texture(brand, hp, out_dir)
    dm = _decal_material(path, f"M_Decal_{brand}_{hp}")
    for side in (1, -1):
        bpy.ops.mesh.primitive_plane_add(size=1)
        pl = bpy.context.active_object
        pl.scale = (cl * 0.8 * (-1 if side > 0 else 1), ch * 0.22, 1)
        pl.rotation_euler = (math.radians(90) * side, 0, 0)
        pl.location = (cx - 0.02 * s, side * (cw / 2 * 0.97 + 0.004), 0.16 + ch * 0.42)
        pl.data.materials.append(dm)
        pl.parent = root
    # midsection / driveshaft housing
    mid_top, plate_z = -0.06, -(shaft_len + 0.05)
    rounded_box(name + "_Mid", (0.26 * s, 0.2 * s, mid_top - plate_z), paint, 0.05 * s, 4, (cx + 0.05, 0, (mid_top + plate_z) / 2)).parent = root
    # anti-ventilation plate
    rounded_box(name + "_Plate", (0.46 * s, 0.3 * s, 0.012), paint, 0.005, 2, (cx - 0.03, 0, plate_z)).parent = root
    # gearcase torpedo with nose cone, skeg
    tz = plate_z - 0.15 * s
    bpy.ops.mesh.primitive_uv_sphere_add(radius=0.075 * s, segments=32, ring_count=16, location=(cx + 0.06, 0, tz))
    torp = bpy.context.active_object
    torp.scale = (3.4, 1, 1)
    torp.data.materials.append(paint)
    bpy.ops.object.shade_smooth()
    torp.parent = root
    rounded_box(name + "_Strut", (0.2 * s, 0.07 * s, plate_z - tz), paint, 0.03 * s, 3, (cx + 0.06, 0, (plate_z + tz) / 2)).parent = root
    rounded_box(name + "_Skeg", (0.18 * s, 0.025, 0.16 * s), paint, 0.01, 2, (cx - 0.05, 0, tz - 0.12 * s)).parent = root
    # propeller
    d_in, p_in, nb, rot = prop_cfg
    pr = propeller(name + "_Prop", d_in, p_in, nb, brand_mats["prop"], rotation=rot)
    pr.location = (cx - 0.22 * s, 0, tz)
    pr.parent = root
    # steering arm & trim rams
    for side in (1, -1):
        bpy.ops.mesh.primitive_cylinder_add(radius=0.025, depth=0.28, vertices=16, location=(-0.03, side * 0.11 * s, -0.25), rotation=(0, math.radians(15), 0))
        ram = bpy.context.active_object
        ram.data.materials.append(brand_mats["stainless"])
        bpy.ops.object.shade_smooth()
        ram.parent = root
    return root
