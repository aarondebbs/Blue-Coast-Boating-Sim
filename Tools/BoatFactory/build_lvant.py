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
import sculpt_hull as S
import cockpit as C  # noqa: E402
import helm as H  # noqa: E402


def args():
    a = sys.argv[sys.argv.index("--") + 1:]
    kv = dict(x.split("=", 1) for x in a if "=" in x)
    pos = [x for x in a if "=" not in x]
    dims = [float(x) for x in pos[2:5]] if len(pos) >= 5 else [6.5, 2.1, 1.0]
    return pos[0], pos[1], kv.get("motor"), kv.get("model", "21"), dims, int(kv.get("engines", "1"))


def dash_cowl(lines, mat):
    """Low moulded fairing ahead of the cockpit (generated model and grey-boat photo)."""
    e = lines.cockpit[1]
    x = lines.x(e) + 0.32
    t = (x + lines.L / 2) / lines.L
    w = lines.half_beam(e) * 2 * lines.cockpit_w * 0.95
    bpy.ops.mesh.primitive_uv_sphere_add(segments=32, ring_count=16, radius=1.0)
    c = bpy.context.active_object
    c.name = "DashCowl"
    c.scale = (0.75, w / 2, 0.065)
    c.location = (x, 0, lines.sheer_z(t) + lines.crown(t) - 0.035)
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
        wall = any(abs(q.co.y - cy) > 0.40 * (hi[1] - lo[1]) or q.co.x < lo[0] + 0.11 or q.co.x > hi[0] - 0.05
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


def quilt_png(path, rgb):
    """Diamond-quilted leather with cream double stitching and a fine grain."""
    from PIL import Image, ImageDraw, ImageFilter
    import random
    S, P = 1024, 128
    base = tuple(int(c * 255 ** 1 if c > 1 else (c ** (1 / 2.2)) * 255) for c in rgb)
    im = Image.new("RGB", (S, S), base)
    d = ImageDraw.Draw(im)
    shade = tuple(max(int(c * 0.78), 0) for c in base)
    for i in range(-S, 2 * S, P):                 # soft shading toward each seam: puffed panels
        for w, col in ((10, shade),):
            d.line([(i, 0), (i + S, S)], fill=col, width=w)
            d.line([(i, S), (i + S, 0)], fill=col, width=w)
    im = im.filter(ImageFilter.GaussianBlur(6))
    d = ImageDraw.Draw(im)
    thread = (232, 214, 178)
    for i in range(-S, 2 * S, P):
        for off in (-5, 5):
            for t in range(0, S, 14):             # dashed stitches either side of the seam
                d.line([(i + t + off, t), (i + t + 9 + off, t + 9)], fill=thread, width=2)
                d.line([(i + t + off, S - t), (i + t + 9 + off, S - t - 9)], fill=thread, width=2)
    px = im.load()
    rnd = random.Random(3)
    for _ in range(60000):
        x, y = rnd.randrange(S), rnd.randrange(S)
        r, g, b = px[x, y]
        k = rnd.uniform(0.9, 1.06)
        px[x, y] = (min(int(r * k), 255), min(int(g * k), 255), min(int(b * k), 255))
    im.save(path)
    return path


def leather_mat(name, rgb):
    """Leather: quilt texture box-projected on object coordinates (works on any seat shape), bump from its shading."""
    import os
    tmp = os.path.join(os.path.dirname(os.path.abspath(OUT)), "lv_tex")
    os.makedirs(tmp, exist_ok=True)
    path = quilt_png(os.path.join(tmp, "quilt.png"), rgb)
    m = A.mat(name, rgb, 0.5)
    nt = m.node_tree
    N, Lk = nt.nodes, nt.links
    bsdf = N["Principled BSDF"]
    tc = N.new("ShaderNodeTexCoord")
    mp = N.new("ShaderNodeMapping")
    mp.inputs["Scale"].default_value = (1.6, 1.6, 1.6)
    Lk.new(tc.outputs["Object"], mp.inputs[0])
    t = N.new("ShaderNodeTexImage")
    t.image = bpy.data.images.load(path)
    t.projection = "BOX"
    t.projection_blend = 0.3
    Lk.new(mp.outputs[0], t.inputs[0])
    Lk.new(t.outputs[0], bsdf.inputs["Base Color"])
    bump = N.new("ShaderNodeBump")
    bump.inputs["Strength"].default_value = 0.25
    Lk.new(t.outputs[0], bump.inputs["Height"])
    Lk.new(bump.outputs[0], bsdf.inputs["Normal"])
    return m


def dial_png(path, label, maxv, unit):
    """Gauge face: black dial, white ticks and numbers, orange needle, our maker's name."""
    from PIL import Image, ImageDraw, ImageFont
    import math
    S = 512
    im = Image.new("RGB", (S, S), (8, 8, 10))
    d = ImageDraw.Draw(im)
    c = S / 2
    f = ImageFont.truetype(A.FONT, 34)
    fs = ImageFont.truetype(A.FONT, 26)
    for k in range(41):
        a = math.radians(225 - k * 270 / 40)
        r0 = 0.40 * S if k % 5 else 0.36 * S
        d.line([(c + r0 * math.cos(a), c - r0 * math.sin(a)), (c + 0.45 * S * math.cos(a), c - 0.45 * S * math.sin(a))],
               fill=(235, 235, 235), width=5 if k % 5 == 0 else 2)
        if k % 5 == 0:
            v = int(maxv * k / 40)
            t = str(v // 1000 if maxv >= 1000 else v)
            tw = d.textlength(t, font=f)
            d.text((c + 0.29 * S * math.cos(a) - tw / 2, c - 0.29 * S * math.sin(a) - 18), t, font=f, fill=(240, 240, 240))
    a = math.radians(225 - 0.62 * 270)
    d.line([(c, c), (c + 0.4 * S * math.cos(a), c - 0.4 * S * math.sin(a))], fill=(255, 90, 20), width=8)
    d.ellipse([c - 18, c - 18, c + 18, c + 18], fill=(40, 40, 44))
    for t, y in ((label, 0.64), (unit, 0.72), ("LVANT", 0.32)):
        tw = d.textlength(t, font=fs)
        d.text((c - tw / 2, S * y), t, font=fs, fill=(200, 200, 200) if t != "LVANT" else (255, 90, 20))
    im.save(path)
    return path


def screen_png(path):
    """Multi-function display: chart on the left, engine data on the right."""
    from PIL import Image, ImageDraw, ImageFont
    W, H = 800, 480
    im = Image.new("RGB", (W, H), (10, 40, 80))
    d = ImageDraw.Draw(im)
    d.polygon([(0, 0), (260, 0), (330, 120), (300, 260), (380, 480), (0, 480)], fill=(215, 190, 120))   # land
    for k in range(6):
        d.line([(0, 80 * k), (480, 80 * k)], fill=(30, 70, 120), width=1)
    d.polygon([(420, 250), (440, 290), (400, 290)], fill=(255, 60, 30))                               # own boat
    d.rectangle([500, 0, W, H], fill=(12, 12, 16))
    f = ImageFont.truetype(A.FONT, 30)
    fb = ImageFont.truetype(A.FONT, 64)
    for i, (k, v) in enumerate((("RPM", "4850"), ("KN", "48.2"), ("TRIM", "36%"), ("FUEL", "71%"))):
        d.text((520, 20 + i * 115), k, font=f, fill=(160, 160, 170))
        d.text((520, 50 + i * 115), v, font=fb, fill=(255, 255, 255))
    im.save(path)
    return path


def image_mat(name, path, emit=0.0):
    m = bpy.data.materials.new(name)
    m.use_nodes = True
    nt = m.node_tree
    b = nt.nodes["Principled BSDF"]
    t = nt.nodes.new("ShaderNodeTexImage")
    t.image = bpy.data.images.load(path)
    nt.links.new(t.outputs[0], b.inputs["Base Color"])
    b.inputs["Roughness"].default_value = 0.08
    if emit:
        nt.links.new(t.outputs[0], b.inputs["Emission Color"])
        b.inputs["Emission Strength"].default_value = emit
    return m


def _obj(o, m, name):
    o.name = name
    o.data.materials.append(m)
    for p in o.data.polygons:
        p.use_smooth = True
    return o


OUT = "out.blend"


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
    import os
    tmp = os.path.join(os.path.dirname(os.path.abspath(OUT)), "lv_tex")
    os.makedirs(tmp, exist_ok=True)
    specs = (("SPEED", 80, "KNOTS"), ("TRIM", 100, "%"), ("RPM", 7000, "x1000"), ("FUEL", 100, "%"), ("VOLTS", 16, "V"))
    dials = [image_mat(f"M_Dial{k}", dial_png(os.path.join(tmp, f"dial{k}.png"), *sp), 0.3) for k, sp in enumerate(specs)]
    # dash panel with gauges and screen, across the front of the cockpit facing the helm
    x0, x1, wd = helm_box
    xp = lines.x(e) - 0.06
    zp = floor_z + 0.62
    bpy.ops.mesh.primitive_cube_add(size=1, location=(xp, -wd * 0.22, zp))
    pnl = bpy.context.active_object
    pnl.scale = (0.03, wd * 0.42, 0.24)
    pnl.rotation_euler = (0, 0.35, 0)
    _obj(pnl, dark, "DashPanel")
    for k in range(5):
        y = -wd * 0.4 + k * wd * 0.09
        zz = zp + (0.05 if k % 2 else -0.03)
        bpy.ops.mesh.primitive_torus_add(major_radius=0.04, minor_radius=0.007, location=(xp - 0.025, y, zz), rotation=(0, 1.5708 - 0.35, 0))
        _obj(bpy.context.active_object, chrome, "GaugeBezel")
        bpy.ops.mesh.primitive_circle_add(vertices=32, radius=0.037, fill_type="TRIFAN", location=(xp - 0.03, y, zz),
                                          rotation=(0, -1.5708 + 0.35, 0))
        g = bpy.context.active_object
        g.data.uv_layers.new()
        for poly in g.data.polygons:
            for li in poly.loop_indices:
                co = g.data.vertices[g.data.loops[li].vertex_index].co
                g.data.uv_layers.active.data[li].uv = (0.5 + co.x / 0.074, 0.5 + co.y / 0.074)
        _obj(g, dials[k], "GaugeFace")
    # switch panel: a row of rocker switches under the gauges, a key and start button
    for k in range(8):
        y = -wd * 0.42 + k * wd * 0.045
        bpy.ops.mesh.primitive_cube_add(size=1, location=(xp - 0.04, y, zp - 0.15))
        sw = bpy.context.active_object
        sw.scale = (0.012, 0.018, 0.03)
        sw.rotation_euler = (0, 0.35, 0)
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
    sc.rotation_euler = (0, 0.35, 0)
    _obj(sc, glass, "ScreenBezel")
    bpy.ops.mesh.primitive_plane_add(size=1, location=(xp - 0.032, wd * 0.05, zp), rotation=(0, -1.5708 + 0.35, 0))
    sp = bpy.context.active_object
    sp.scale = (0.24, 0.145, 1)
    _obj(sp, image_mat("M_Screen", screen_png(os.path.join(tmp, "screen.png")), 1.2), "Screen")


def hatch_lid(chrome):
    """Foredeck hatch: the flat grey square becomes a white moulded lid with a dark seal gap, a recessed stainless
    flush pull and two hinges."""
    old = bpy.data.objects["Hatch"]
    loc = old.location.copy()
    sx, sy = old.scale.x, old.scale.y
    bpy.data.objects.remove(old, do_unlink=True)
    seal = A.mat("M_HatchGap", (0.02, 0.02, 0.022), 0.6)
    lid = A.mat("M_HatchLid", (0.92, 0.92, 0.93), 0.15)
    for name, sc, m, dz in (("HatchGap", (sx + 0.02, sy + 0.02, 0.006), seal, 0.0), ("HatchLid", (sx, sy, 0.018), lid, 0.008)):
        bpy.ops.mesh.primitive_cube_add(size=1, location=(loc.x, loc.y, loc.z + dz))
        o = bpy.context.active_object
        o.name = name
        o.scale = sc
        b = o.modifiers.new("B", "BEVEL")
        b.width = 0.04
        b.segments = 5
        o.data.materials.append(m)
        for p in o.data.polygons:
            p.use_smooth = True
    bpy.ops.mesh.primitive_cube_add(size=1, location=(loc.x - sx / 2 + 0.07, loc.y, loc.z + 0.019))
    pull = bpy.context.active_object
    pull.name = "HatchPull"
    pull.scale = (0.05, 0.12, 0.006)
    b = pull.modifiers.new("B", "BEVEL")
    b.width = 0.02
    b.segments = 4
    pull.data.materials.append(chrome)
    for yy in (-sy * 0.3, sy * 0.3):
        bpy.ops.mesh.primitive_cylinder_add(vertices=16, radius=0.012, depth=0.08, location=(loc.x + sx / 2 - 0.02, yy, loc.z + 0.02),
                                            rotation=(1.5708, 0, 0))
        bpy.context.active_object.name = "HatchHinge"
        bpy.context.active_object.data.materials.append(chrome)


def main():
    global OUT
    interior, out, motor, model, (L, B, D), engines = args()
    # engines side by side as the game fits them (BoatPawn: spacing min(78 cm, 72 % of the beam / count))
    sp = min(0.78, B * 0.72 / engines)
    ys = [(e - (engines - 1) / 2) * sp for e in range(engines)]
    OUT = out
    bpy.ops.wm.read_factory_settings(use_empty=True)
    lines = S.Lines(L=L, B=B, D=D, cockpit=(0.05, 0.39), cockpit_w=0.82, cockpit_depth=0.66)
    hull = S.build(lines)
    bpy.context.view_layer.objects.active = hull
    hull.select_set(True)
    S.cut_cockpit(hull, lines)
    A.paint_hull(hull, L, D, out, lines, model)
    hull_mat = hull.data.materials[0]
    leather = leather_mat("M_Leather", (0.6, 0.22, 0.05))
    dark = A.mat("M_Helm", (0.03, 0.03, 0.035), 0.5)
    chrome = A.mat("M_Chrome", (0.9, 0.9, 0.9), 0.08, 1.0)
    if interior == "hand":                  # hand-modelled cockpit (layout from the user's model)
        trim = A.mat("M_LeatherTrim", (0.85, 0.8, 0.7), 0.45)
        floor_z = lines.sheer_z(lines.cockpit[1]) - lines.cockpit_depth
        helm_box = C.build(lines, floor_z, leather, trim, dark, chrome)
        seats = hull
    else:
        dash_cowl(lines, hull_mat)
        seats, floor_z, helm_box = seats_from(interior, lines, leather, dark)
    carpet(lines, floor_z, A.mat("M_Carpet", (0.1, 0.1, 0.11), 0.95))

    black = A.mat("M_Bottom", (0.015, 0.015, 0.017), 0.3)
    S.rub_rail(lines, A.mat("M_RubRail", (0.02, 0.02, 0.022), 0.55), insert=chrome)
    S.strakes(lines, black)
    deck_details(lines, chrome, dark, floor_z, helm_box)
    if interior == "hand":
        # the first-pass flat dash pieces give way to the modelled instrument cluster
        old = ("DashPanel", "GaugeBezel", "GaugeFace", "Switch", "StartButton", "ScreenBezel", "ThrottleBox",
               "ThrottleLever", "ThrottleKnob")
        for o in list(bpy.data.objects):
            if o.name.startswith(old) or o.name == "Screen" or o.name.startswith("Screen."):
                bpy.data.objects.remove(o, do_unlink=True)
        x0, x1, w = helm_box
        H.build(x1 - 0.02, -w * 0.26, floor_z + 0.64, os.path.join(os.path.dirname(os.path.abspath(out)), "lv_tex"))
        H.throttle(x1 - 0.62, -w / 2 - 0.02, floor_z + 0.62)
        hatch_lid(chrome)
        cp = bpy.data.objects["Carpet"]
        cp.data.materials.clear()
        cp.data.materials.append(H.nonslip_mat())
    A.add_transom(L, hull)
    A.add_jackplate(L, hull, ys)
    if motor:
        for y in ys:
            A.add_motor(motor, L, hull, os.path.abspath(out), y0=y)
    if interior == "hand":                   # for export_lvant.py: where the game puts its needles, wheel and lever
        import json
        t = bpy.data.texts.new("LV_HELM")
        t.write(json.dumps({"gauges": [[k, list(c), list(n), list(u), ln] for k, c, n, u, ln in H.MARKS],
                            "wheel": {k: list(v) for k, v in C.WHEEL.items()}, "throttle": H.THROTTLE}))
    bpy.ops.wm.save_as_mainfile(filepath=os.path.abspath(out))
    print("DONE", len(hull.data.polygons), len(seats.data.polygons))


if __name__ == "__main__":
    main()
