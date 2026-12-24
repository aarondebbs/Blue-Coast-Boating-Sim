"""Assemble the Lvant sport boat from the user's generated models.

  blender -b -P assemble_lvant.py -- <hull.glb> <interior.glb> <out.blend> [L B D]

  hull      generated boat with the grey striped deck (it came with a motor on the transom, which is cut off:
            the game mounts its own outboards)
  interior  generated cockpit tub with two bucket seats, the helm and wheel and a three-seat rear row
  Sizes default to the Lvant 21: 6.5 x 2.1 m, 1.0 m keel to deck.

Both come normalised to 1 unit long; the hull runs stern -X to bow +X, the interior faces +X with the wheel on
starboard (-Y). The hull's own cockpit holds only a smeared lump of seats, so it is cut out and the interior tub is
set down into the opening.
"""
import os
import sys

import bpy  # noqa: I001 (bpy before bmesh)
import bmesh
import numpy as np

HULL_TRANSOM_X = -0.305     # aft end of the hull itself; the motor and bracket are behind it
COCKPIT_X = (-0.29, 0.005)  # opening cut in the hull
TUB_X = (-0.26, 0.0)      # where the tub sits (clear of the narrowing transom)  # the hull's cockpit opening, in its own units
COCKPIT_HALF_W = 0.118
CUT_HALF_W = 0.135          # inner walls of the old cockpit lump reach a little beyond the opening
HULL_FLOOR_Z = 0.06


def args():
    a = sys.argv[sys.argv.index("--") + 1:]
    nums = [x for x in a[3:] if "=" not in x]
    dims = [float(x) for x in nums[:3]] if len(nums) >= 3 else [6.5, 2.1, 1.0]
    return a[0], a[1], a[2], dims


def load(path, name):
    before = set(bpy.data.objects)
    bpy.ops.import_scene.gltf(filepath=path)
    new = [o for o in bpy.data.objects if o not in before]
    ob = [o for o in new if o.type == "MESH"][0]
    for o in new:
        if o is not ob:
            bpy.data.objects.remove(o)
    ob.parent = None
    ob.name = name
    bpy.context.view_layer.objects.active = ob
    for o in bpy.context.selected_objects:
        o.select_set(False)
    ob.select_set(True)
    bpy.ops.object.transform_apply(location=True, rotation=True, scale=True)
    return ob


def mat(name, rgb, rough, metal=0.0):
    m = bpy.data.materials.new(name)
    m.use_nodes = True
    b = m.node_tree.nodes["Principled BSDF"]
    b.inputs["Base Color"].default_value = (*rgb, 1)
    b.inputs["Roughness"].default_value = rough
    b.inputs["Metallic"].default_value = metal
    return m


FONT = "/usr/share/fonts/truetype/freefont/FreeSansBoldOblique.ttf"
FONT_I = FONT
FONT_UP = "/usr/share/fonts/truetype/freefont/FreeSansBold.ttf"


def side_graphic(path, L, D, model="21", mirror=False):
    """Side livery (reference photo): dark band with an orange pinstripe from the stern to about two thirds forward,
    big outlined italic model number over it, and the maker's name under the number. Our brand, not the real one.
    Image u runs stern (0) to bow (1), v keel (0) to deck (1). `mirror` lays it out for the port side, which is
    sampled at 1 - u so that text still reads left to right."""
    from PIL import Image, ImageDraw, ImageFont
    W, H = 4096, int(4096 * D / L)
    im = Image.new("RGBA", (W, H), (0, 0, 0, 0))
    d = ImageDraw.Draw(im)
    X = (lambda u: (1 - u) * W) if mirror else (lambda u: u * W)
    Y = lambda v: (1 - v) * H
    grey, orange, white = (40, 42, 46, 255), (235, 85, 20, 255), (255, 255, 255, 255)

    def band(u0, u1, v0, v1, col, taper=0.06):
        pts = [(X(u0), Y(v0)), (X(u1 - taper), Y(v0)), (X(u1), Y(v1)), (X(u0), Y(v1))]
        d.polygon(pts, fill=col)

    band(0.0, 0.66, 0.40, 0.47, grey)          # main dark band
    band(0.0, 0.62, 0.50, 0.515, orange)       # orange pinstripe above it
    band(0.0, 0.18, 0.50, 0.515, orange, 0.0)
    txt = "LV" + model
    size = int(H * 0.5)
    f = ImageFont.truetype(FONT, size)
    tw = d.textlength(txt, font=f)
    cx = X(0.36)
    x0 = cx - tw / 2
    y0 = Y(0.78)
    d.text((x0, y0), txt, font=f, fill=white, stroke_width=int(size * 0.045), stroke_fill=grey)
    f2 = ImageFont.truetype(FONT, int(H * 0.13))
    d.text((x0 + tw * 0.42, Y(0.385)), "LVANT", font=f2, fill=grey)
    im.save(path)
    return path


def paint_hull(hull, L, D, out, lines=None, model="21"):
    """White gelcoat, livery decals projected on both topsides (replaces the generator's own texture, which carried
    a garbled copy of the real maker's lettering)."""
    import os
    base = os.path.splitext(out)[0]
    sp = side_graphic(base + "_side_s.png", L, D, model)
    pp = side_graphic(base + "_side_p.png", L, D, model, mirror=True)
    m = bpy.data.materials.new("M_Hull_Lvant")
    m.use_nodes = True
    nt = m.node_tree
    N, Lk = nt.nodes, nt.links
    bsdf = N["Principled BSDF"]
    bsdf.inputs["Roughness"].default_value = 0.18
    geo = N.new("ShaderNodeNewGeometry")
    sep = N.new("ShaderNodeSeparateXYZ")
    Lk.new(geo.outputs["Position"], sep.inputs[0])

    def math(op, a, b=None, v=None):
        n = N.new("ShaderNodeMath")
        n.operation = op
        for i, x in enumerate((a, b)):
            if x is None:
                continue
            if isinstance(x, (int, float)):
                n.inputs[i].default_value = x
            else:
                Lk.new(x, n.inputs[i])
        return n.outputs[0]

    u = math("MULTIPLY", math("ADD", sep.outputs["X"], L / 2), 1.0 / L)
    v = math("MULTIPLY", sep.outputs["Z"], 1.0 / D)
    up = math("SUBTRACT", 1.0, u)

    def tex(path, uu):
        c = N.new("ShaderNodeCombineXYZ")
        Lk.new(uu, c.inputs[0])
        Lk.new(v, c.inputs[1])
        t = N.new("ShaderNodeTexImage")
        t.image = bpy.data.images.load(path)
        t.extension = "CLIP"
        Lk.new(c.outputs[0], t.inputs[0])
        return t

    ts, tp = tex(sp, u), tex(pp, up)
    port = math("GREATER_THAN", sep.outputs["Y"], 0.0)
    col = N.new("ShaderNodeMix")
    col.data_type = "RGBA"
    Lk.new(port, col.inputs["Factor"])
    Lk.new(ts.outputs["Color"], col.inputs[6])
    Lk.new(tp.outputs["Color"], col.inputs[7])
    alpha = N.new("ShaderNodeMix")
    Lk.new(port, alpha.inputs["Factor"])
    Lk.new(ts.outputs["Alpha"], alpha.inputs[2])
    Lk.new(tp.outputs["Alpha"], alpha.inputs[3])
    nsep = N.new("ShaderNodeSeparateXYZ")
    Lk.new(geo.outputs["True Normal"], nsep.inputs[0])
    # outer topsides only: the face looks outboard (normal Y has the same sign as the position) - keeps the livery
    # off the cockpit walls
    side = math("GREATER_THAN", math("MULTIPLY", nsep.outputs["Y"], math("SIGN", sep.outputs["Y"])), 0.45)
    fac = math("MULTIPLY", alpha.outputs[0], side)
    fin = N.new("ShaderNodeMix")
    fin.data_type = "RGBA"
    fin.inputs[6].default_value = (0.92, 0.92, 0.93, 1)
    Lk.new(fac, fin.inputs["Factor"])
    Lk.new(col.outputs[2], fin.inputs[7])
    # black running surface below the chine (reference photos): every face that looks downward
    # boot line: rises toward the bow with the keel (a flat z cut left the forefoot white), plus every face that
    # looks downward (the whole V and the chines)
    u = math("DIVIDE", math("ADD", sep.outputs["X"], L / 2), L)
    fwd = math("MAXIMUM", math("DIVIDE", math("SUBTRACT", u, 0.6), 0.4), 0.0)     # 0 aft of 60 % length
    boot = math("ADD", math("MULTIPLY", math("POWER", fwd, 2.0), 0.45 * D), 0.3 * D)
    geo = N.new("ShaderNodeNewGeometry")
    gn = N.new("ShaderNodeSeparateXYZ")
    Lk.new(geo.outputs["True Normal"], gn.inputs[0])
    if lines is not None:
        # black exactly to the chine, following the hull's own lines from transom to stem: a float curve u -> chine
        # height (scaled into 0..1), sampled at stations
        fc = N.new("ShaderNodeFloatCurve")
        cv = fc.mapping.curves[0]
        S = 1.4 * D
        pts = []
        for k in range(21):
            t = k / 20
            pts.append((t, min(max(lines.chine(t)[1] / S, 0.0), 1.0)))
        while len(cv.points) < len(pts):
            cv.points.new(0.5, 0.5)
        for p, (x, y) in zip(cv.points, pts):
            p.location = (x, y)
        fc.mapping.use_clip = False
        fc.mapping.update()
        Lk.new(u, fc.inputs["Value"])
        boot = math("ADD", math("MULTIPLY", fc.outputs[0], S), 0.004)
    bottom = math("LESS_THAN", sep.outputs["Z"], boot)   # the flared topsides also face down: z only, no normal test
    rmix = N.new("ShaderNodeMix")
    Lk.new(bottom, rmix.inputs["Factor"])
    rmix.inputs[2].default_value = 0.18
    rmix.inputs[3].default_value = 0.4          # satin black antifoul-style finish, not a mirror
    Lk.new(rmix.outputs[0], bsdf.inputs["Roughness"])
    blk = N.new("ShaderNodeMix")
    blk.data_type = "RGBA"
    Lk.new(bottom, blk.inputs["Factor"])
    Lk.new(fin.outputs[2], blk.inputs[6])
    blk.inputs[7].default_value = (0.015, 0.015, 0.017, 1)
    Lk.new(blk.outputs[2], bsdf.inputs["Base Color"])
    hull.data.materials.clear()
    hull.data.materials.append(m)


DASH_GLB = None
MOTOR_BLEND = None


def add_dash(path, x_aft, cw, zs, mat_liner):
    """Helm console from interior model #1 (wheel, screen and dash panel), set across the front of the cockpit."""
    d = load(path, "Dash")
    bm = bmesh.new()
    bm.from_mesh(d.data)
    v = np.array([x.co[:] for x in d.data.vertices])
    lo, hi = v.min(0), v.max(0)
    span = hi[0] - lo[0]
    keep_lo, keep_hi = lo[0] + 0.48 * span, lo[0] + 0.7 * span     # the dash band: ahead of the seats, behind the bow
    kill = [f for f in bm.faces if not (keep_lo < f.calc_center_median().x < keep_hi)]
    bmesh.ops.delete(bm, geom=kill, context="FACES")
    bmesh.ops.delete(bm, geom=[x for x in bm.verts if not x.link_faces], context="VERTS")
    bm.to_mesh(d.data)
    bm.free()
    v = np.array([x.co[:] for x in d.data.vertices])
    lo, hi = v.min(0), v.max(0)
    s_y = cw / (hi[1] - lo[1])
    s_y *= 0.86
    s = min(s_y, 0.62 / (hi[2] - lo[2]))            # dash top just under the deck line
    d.scale = (s, s_y, s)
    d.location = (x_aft - lo[0] * s - 0.02, -(lo[1] + hi[1]) / 2 * s_y, zs - lo[2] * s)
    for o in bpy.context.selected_objects:
        o.select_set(False)
    d.select_set(True)
    bpy.context.view_layer.objects.active = d
    bpy.ops.object.transform_apply(location=True, scale=True)
    for vv in d.data.vertices:                      # fit the V of the hull, like the tub
        z = vv.co.z
        if z < 0.6:
            vv.co.y *= 0.3 + 0.7 * max(min((z - zs) / 0.45, 1.0), 0.0)
    dark = mat("M_Dash", (0.05, 0.05, 0.055), 0.6)
    d.data.materials.clear()
    d.data.materials.append(dark)
    for p in d.data.polygons:
        p.use_smooth = True
    return d


def stern_top(L, hull):
    v = np.array([x.co[:] for x in hull.data.vertices])
    aft = v[v[:, 0] < -L / 2 + 0.15]
    return aft[:, 2].max(), np.ptp(aft[:, 1])


def add_transom(L, hull):
    """Motor mounting plate (photo without the motor): dark plate in the middle of the transom."""
    zt, w = stern_top(L, hull)
    bpy.ops.mesh.primitive_cube_add(size=1, location=(-L / 2 - 0.02, 0, zt - 0.32))
    p = bpy.context.active_object
    p.name = "TransomPlate"
    p.scale = (0.03, 0.32, 0.34)
    b = p.modifiers.new("B", "BEVEL")
    b.width = 0.01
    b.segments = 2
    p.data.materials.append(mat("M_Plate", (0.03, 0.03, 0.035), 0.45, 0.6))


def add_strakes(hull, L, count=3):
    """Spray strakes on the running surface (bottom photo): slim ridges found by casting up onto the hull bottom."""
    import mathutils
    v = np.array([x.co[:] for x in hull.data.vertices])
    blk = mat("M_Strake", (0.015, 0.015, 0.017), 0.3)
    for side in (1, -1):
        for k in range(count):
            pts = []
            for j in range(48):
                x = -L / 2 + 0.15 + (L * (0.8 - 0.06 * k)) * j / 47
                sl = v[np.abs(v[:, 0] - x) < 0.08]
                if not len(sl):
                    continue
                half = np.abs(sl[:, 1]).max()
                y = side * half * (0.25 + 0.2 * k)
                hit, loc, nor, _ = hull.ray_cast(mathutils.Vector((x, y, -2.0)), mathutils.Vector((0, 0, 1)))
                if hit and loc.z < 0.45:
                    pts.append((loc.x, loc.y, loc.z - 0.006))
            if len(pts) < 4:
                continue
            cu = bpy.data.curves.new("Strake", "CURVE")
            cu.dimensions = "3D"
            cu.bevel_depth = 0.014
            cu.bevel_resolution = 1
            sp = cu.splines.new("POLY")
            sp.points.add(len(pts) - 1)
            for p, q in zip(sp.points, pts):
                p.co = (*q, 1.0)
            ob = bpy.data.objects.new("Strake", cu)
            ob.data.materials.append(blk)
            bpy.context.scene.collection.objects.link(ob)


def add_jackplate(L, hull, ys=(0.0,)):
    """Hydraulic jack plate (stern photos): mounting plate on the transom, two side rails running aft to the motor's
    mounting plate, and the ram between them."""
    zt, _ = stern_top(L, hull)
    alu = mat("M_JackPlate", (0.55, 0.56, 0.58), 0.35, 1.0)
    blk = mat("M_JackRam", (0.03, 0.03, 0.035), 0.4)

    def box(name, loc, size, m):
        bpy.ops.mesh.primitive_cube_add(size=1, location=loc)
        o = bpy.context.active_object
        o.name = name
        o.scale = size
        b = o.modifiers.new("B", "BEVEL")
        b.width = 0.006
        b.segments = 2
        o.data.materials.append(m)

    x0 = -L / 2 - 0.04
    zc = MOTOR_Z - 0.12
    for y in ys:                                 # one plate per engine (twins: the game's engine spacing)
        for sy in (-0.15, 0.15):
            box("JackRail", (x0 - 0.1, y + sy, zc), (0.2, 0.025, 0.5), alu)
        box("JackMotorPlate", (x0 - 0.2, y, zc), (0.03, 0.34, 0.55), alu)
        box("JackTransomPlate", (x0 + 0.005, y, zc), (0.02, 0.4, 0.6), alu)
        box("JackRam", (x0 - 0.1, y, zc - 0.15), (0.16, 0.07, 0.07), blk)


def cowl_graphic(path, hp="450", mirror=False, style=None):
    """Our own cowl livery (inspired by the user's racing-cowl photos, no real maker's marks): orange diagonal
    swoosh, big outlined horsepower number, the APEX name and a small RACING tag. u runs aft (0) to front (1)."""
    from PIL import Image, ImageDraw, ImageFont
    W = H = 1024
    im = Image.new("RGBA", (W, H), (0, 0, 0, 0))
    d = ImageDraw.Draw(im)
    X = (lambda u: (1 - u) * W) if mirror else (lambda u: u * W)
    Y = lambda v: (1 - v) * H
    st = style or {}
    orange = st.get("accent", (235, 85, 20, 255))
    dark = st.get("text", (30, 32, 36, 255))
    fill = st.get("fill", (255, 255, 255, 255))
    d.polygon([(X(0.0), Y(0.93)), (X(0.0), Y(0.83)), (X(1.0), Y(0.98)), (X(1.0), Y(1.0)), (X(0.55), Y(1.0))], fill=orange)
    d.polygon([(X(0.0), Y(0.80)), (X(0.0), Y(0.77)), (X(1.0), Y(0.93)), (X(1.0), Y(0.96))], fill=dark)
    f = ImageFont.truetype(FONT, 250)
    tw = d.textlength(hp, font=f)
    # kept a little aft of centre on both sides so the curved front never clips it (the port image is sampled at 1-u)
    x0 = (W - tw) / 2 + 0.03 * W          # u=0 is aft on both images: keep clear of the curved aft and front edges
    d.text((x0, Y(0.62)), hp, font=f, fill=fill, stroke_width=10, stroke_fill=dark)
    f2 = ImageFont.truetype(FONT if st.get("italic", True) else FONT_UP, 120)
    d.text((x0, Y(0.72)), st.get("name", "APEX"), font=f2, fill=dark)
    f3 = ImageFont.truetype(FONT, 60)
    d.text((x0 + tw * 0.55, Y(0.22)), st.get("tag", "RACING"), font=f3, fill=dark)
    im.save(path)
    return path


def paint_motor(o, out, hp="450", paint=(0.9, 0.9, 0.92), style=None, zc=None):
    """Cowl: white paint with our decals on both sides (the cleaned model's cowl was repainted plain)."""
    import os
    base = os.path.splitext(out)[0]
    v = np.array([x.co[:] for x in o.data.vertices])
    lo, hi = v.min(0), v.max(0)
    if zc is None:
        zc = 0.0 - 0.06 * (hi[2] - lo[2])      # cowl starts a little below the mounting height
    m = o.data.materials[0]
    nt = m.node_tree
    N, Lk = nt.nodes, nt.links
    bsdf = next(n for n in N if n.type == "BSDF_PRINCIPLED")
    old = bsdf.inputs["Base Color"].links[0].from_socket
    tc = N.new("ShaderNodeTexCoord")
    sep = N.new("ShaderNodeSeparateXYZ")
    Lk.new(tc.outputs["Object"], sep.inputs[0])

    def math(op, a, b=None):
        n = N.new("ShaderNodeMath")
        n.operation = op
        for i, x in enumerate((a, b)):
            if x is None:
                continue
            if isinstance(x, (int, float)):
                n.inputs[i].default_value = x
            else:
                Lk.new(x, n.inputs[i])
        return n.outputs[0]

    cl, ch = lo[0], hi[0] - 0.12                 # cowl fore-aft extent (bracket excluded)
    u = math("MULTIPLY", math("SUBTRACT", sep.outputs["X"], cl), 1.0 / (ch - cl))
    vv = math("MULTIPLY", math("SUBTRACT", sep.outputs["Z"], zc), 1.0 / (hi[2] - zc))
    up = math("SUBTRACT", 1.0, u)

    def tex(path, uu):
        c = N.new("ShaderNodeCombineXYZ")
        Lk.new(uu, c.inputs[0])
        Lk.new(vv, c.inputs[1])
        t = N.new("ShaderNodeTexImage")
        t.image = bpy.data.images.load(path)
        t.extension = "CLIP"
        Lk.new(c.outputs[0], t.inputs[0])
        return t

    ts = tex(cowl_graphic(base + "_cowl_s.png", hp, False, style), u)
    tp = tex(cowl_graphic(base + "_cowl_p.png", hp, True, style), up)
    # split at the cowl's own centreline: the mesh is not centred on its origin, and splitting at y=0 let the
    # starboard decal show mirrored through on the port side
    port = math("GREATER_THAN", sep.outputs["Y"], float((lo[1] + hi[1]) / 2))
    geo = N.new("ShaderNodeNewGeometry")
    nsep = N.new("ShaderNodeSeparateXYZ")
    Lk.new(geo.outputs["True Normal"], nsep.inputs[0])
    side = math("GREATER_THAN", math("ABSOLUTE", nsep.outputs["Y"]), 0.78)   # flat sides only: no wrap round the back
    cowl = math("GREATER_THAN", sep.outputs["Z"], zc)
    mixc = N.new("ShaderNodeMix"); mixc.data_type = "RGBA"
    Lk.new(port, mixc.inputs["Factor"]); Lk.new(ts.outputs["Color"], mixc.inputs[6]); Lk.new(tp.outputs["Color"], mixc.inputs[7])
    mixa = N.new("ShaderNodeMix")
    Lk.new(port, mixa.inputs["Factor"]); Lk.new(ts.outputs["Alpha"], mixa.inputs[2]); Lk.new(tp.outputs["Alpha"], mixa.inputs[3])
    white = N.new("ShaderNodeMix"); white.data_type = "RGBA"
    Lk.new(cowl, white.inputs["Factor"]); Lk.new(old, white.inputs[6]); white.inputs[7].default_value = (*paint, 1)
    dec = N.new("ShaderNodeMix"); dec.data_type = "RGBA"
    Lk.new(math("MULTIPLY", math("MULTIPLY", mixa.outputs[0], side), cowl), dec.inputs["Factor"])
    Lk.new(white.outputs[2], dec.inputs[6]); Lk.new(mixc.outputs[2], dec.inputs[7])
    # propeller: everything aft of the gearcase at prop height is polished stainless, not black paint
    h = hi[2] - lo[2]
    lowv = v[v[:, 2] < lo[2] + 0.35 * h]
    xprop = lowv[:, 0].min() + 0.14 * h
    prop = math("MULTIPLY", math("LESS_THAN", sep.outputs["X"], xprop), math("LESS_THAN", sep.outputs["Z"], lo[2] + 0.24 * h))
    pm = N.new("ShaderNodeMix"); pm.data_type = "RGBA"
    Lk.new(prop, pm.inputs["Factor"]); Lk.new(dec.outputs[2], pm.inputs[6]); pm.inputs[7].default_value = (0.82, 0.83, 0.85, 1)
    Lk.new(pm.outputs[2], bsdf.inputs["Base Color"])
    rough = bsdf.inputs["Roughness"]
    if rough.links:
        rmix = N.new("ShaderNodeMix")
        Lk.new(cowl, rmix.inputs["Factor"]); Lk.new(rough.links[0].from_socket, rmix.inputs[2]); rmix.inputs[3].default_value = 0.2
        Lk.new(rmix.outputs[0], rough)
    met = bsdf.inputs["Metallic"]
    if met.links:
        mm = N.new("ShaderNodeMix")
        Lk.new(cowl, mm.inputs["Factor"]); Lk.new(met.links[0].from_socket, mm.inputs[2]); mm.inputs[3].default_value = 0.0
        Lk.new(mm.outputs[0], met)
        mp = N.new("ShaderNodeMix")
        Lk.new(prop, mp.inputs["Factor"]); Lk.new(mm.outputs[0], mp.inputs[2]); mp.inputs[3].default_value = 1.0
        Lk.new(mp.outputs[0], met)


MOTOR_SCALE = 1.25
MOTOR_Z = 0.78   # mounting height: puts the anti-ventilation plate just above the keel line, as on a jack plate


def add_motor(path, L, hull, out="/tmp/x.blend", hp="450", y0=0.0):
    """Preview only: the cleaned outboard bolted to the jack plate's motor plate, set back from the transom."""
    with bpy.data.libraries.load(path) as (src, dst):
        dst.objects = [n for n in src.objects if n.endswith("_LOD0")]
    for o in dst.objects:
        bpy.context.scene.collection.objects.link(o)
        o.name = "Motor"
        fix_motor_facing(o)
        drop_crumbs(o)
        patch_skirt(o)
        v = np.array([x.co[:] for x in o.data.vertices])
        band = v[np.abs(v[:, 2]) < 0.12]          # around the mounting height: the bracket is the forward-most part
        xf = band[:, 0].max()
        yc = (v[:, 1].min() + v[:, 1].max()) / 2
        # racing 450s stand tall (30-35" legs): scale to ~2.1 m and hang the skeg tip ~0.45 m below the keel,
        # which puts the anti-ventilation plate a little above the bottom, as on the user's photos with a jack plate
        k = MOTOR_SCALE
        o.scale = (k, k, k)
        o.location = (-L / 2 - 0.255 - xf * k, y0 - yc * k, -0.45 - v[:, 2].min() * k)
        paint_motor(o, out, hp)
        if os.environ.get("LV_HAND_LOWER"):          # optional generic lower unit; default keeps the model's own
            import lower_unit
            v0 = np.array([x.co[:] for x in o.data.vertices])
            lower_unit.replace(o, -0.06 * np.ptp(v0[:, 2]) - 0.01)


def patch_skirt(o, box=(0.0, 0.33, 0.315, 0.535)):
    """The generator left the midsection skirt torn where it meets the bracket (just under the cowl). A tight convex
    shell over that corner closes it without changing the skirt's lines elsewhere. box: x from/to (object units,
    bracket toward +X) and height from/to as a fraction of the motor height."""
    v = np.array([x.co[:] for x in o.data.vertices])
    lo, hi = v.min(0), v.max(0)
    h = hi[2] - lo[2]
    x0, x1, f0, f1 = box
    sel = v[(v[:, 0] > x0) & (v[:, 0] < x1) & (v[:, 2] > lo[2] + f0 * h) & (v[:, 2] < lo[2] + f1 * h)]
    if len(sel) < 20:
        return
    bm = bmesh.new()
    for p in sel:
        bm.verts.new(p)
    res = bmesh.ops.convex_hull(bm, input=list(bm.verts))
    bmesh.ops.delete(bm, geom=list({g for g in res["geom_interior"] + res["geom_unused"] if isinstance(g, bmesh.types.BMVert)}), context="VERTS")
    bmesh.ops.recalc_face_normals(bm, faces=bm.faces)
    bm2 = bmesh.new()
    bm2.from_mesh(o.data)
    off = len(bm2.verts)
    bm.to_mesh(tmp := bpy.data.meshes.new("patch"))
    bm.free()
    bm2.from_mesh(tmp)          # appends the shell to the motor mesh
    bm2.to_mesh(o.data)
    bm2.free()
    bpy.data.meshes.remove(tmp)
    print("skirt patch", len(sel), "verts, shell from vertex", off, flush=True)


def drop_crumbs(o, frac=0.01):
    """Remove small loose pieces the generator left floating round the bracket (islands under 1 % of the mesh)."""
    bm = bmesh.new()
    bm.from_mesh(o.data)
    bm.verts.ensure_lookup_table()
    seen, kill = set(), []
    n = len(bm.verts)
    for v in bm.verts:
        if v.index in seen:
            continue
        stack, part = [v], []
        seen.add(v.index)
        while stack:
            q = stack.pop()
            part.append(q)
            for e in q.link_edges:
                w = e.other_vert(q)
                if w.index not in seen:
                    seen.add(w.index)
                    stack.append(w)
        if len(part) < frac * n:
            kill += part
    bmesh.ops.delete(bm, geom=kill, context="VERTS")
    bm.to_mesh(o.data)
    bm.free()


def fix_motor_facing(o):
    """Turn the mesh so its bracket faces +X (the boat). Side on, an outboard is long fore-aft (cowl, AV plate,
    gearcase and prop line up front to back); from the front it is narrow. The bracket is the part that sticks out
    furthest at mounting height on the side opposite the prop."""
    me = o.data
    v = np.array([x.co[:] for x in me.vertices])
    lo, hi = v.min(0), v.max(0)
    h = hi[2] - lo[2]
    cowl = v[v[:, 2] > lo[2] + 0.75 * h]
    rot = 0.0
    if np.ptp(cowl[:, 1]) > np.ptp(cowl[:, 0]) * 1.05:      # cowl longer along Y: fore-aft is Y
        mid = v[np.abs(v[:, 2] - (lo[2] + 0.58 * h)) < 0.06 * h]
        cy = (cowl[:, 1].min() + cowl[:, 1].max()) / 2
        rot = np.pi / 2 if (mid[:, 1].min() - cy) < -(mid[:, 1].max() - cy) else -np.pi / 2
    if rot:
        import mathutils
        me.transform(mathutils.Matrix.Rotation(rot, 4, "Z"))


def main():
    global DASH_GLB, MOTOR_BLEND
    hull_p, int_p, out, (L, B, D) = args()
    extra = sys.argv[sys.argv.index("--") + 1:]
    for e in extra:
        if e.startswith("dash="):
            DASH_GLB = e[5:]
        if e.startswith("motor="):
            MOTOR_BLEND = e[6:]
    bpy.ops.wm.read_factory_settings(use_empty=True)
    hull = load(hull_p, "Hull")
    tub = load(int_p, "Cockpit")

    # --- hull: cut off the motor, cut out the smeared cockpit lump, close the transom
    bm = bmesh.new()
    bm.from_mesh(hull.data)
    kill = []
    for f in bm.faces:
        c = f.calc_center_median()
        if c.x < HULL_TRANSOM_X:
            kill.append(f)
        elif COCKPIT_X[0] < c.x < COCKPIT_X[1] and abs(c.y) < COCKPIT_HALF_W and c.z > HULL_FLOOR_Z:
            kill.append(f)
    bmesh.ops.delete(bm, geom=kill, context="FACES")
    loose = [v for v in bm.verts if not v.link_faces]
    bmesh.ops.delete(bm, geom=loose, context="VERTS")
    # close the open transom (boundary edges at the aft end), leave the cockpit opening open
    aft = [e for e in bm.edges if e.is_boundary and all(v.co.x < HULL_TRANSOM_X + 0.02 for v in e.verts)]
    if aft:
        bmesh.ops.holes_fill(bm, edges=aft, sides=0)
    bm.to_mesh(hull.data)
    bm.free()

    v = np.array([x.co[:] for x in hull.data.vertices])
    lo, hi = v.min(0), v.max(0)
    sx, sy, sz = L / (hi[0] - lo[0]), B / (hi[1] - lo[1]), D / (hi[2] - lo[2])
    hull.location = (-lo[0] * sx - L / 2, 0, 0)   # stern at -L/2, keel at z 0
    hull.scale = (sx, sy, sz)
    for o in bpy.context.selected_objects:
        o.select_set(False)
    hull.select_set(True)
    bpy.context.view_layer.objects.active = hull
    bpy.ops.object.transform_apply(location=True, scale=True)

    def hx(x):
        return (x - lo[0]) * sx - L / 2

    paint_hull(hull, L, D, out)

    # --- cockpit tub into the opening
    tv = np.array([x.co[:] for x in tub.data.vertices])
    tlo, thi = tv.min(0), tv.max(0)
    cx0, cx1 = hx(TUB_X[0]), hx(TUB_X[1])
    cw = 2 * COCKPIT_HALF_W * sy
    tsx = (cx1 - cx0) / (thi[0] - tlo[0])
    tsy = cw / (thi[1] - tlo[1])
    tsz = 0.85 / (thi[2] - tlo[2])                 # tub rim level with the deck, seat backs just above it
    tub.scale = (tsx, tsy, tsz)
    tub.location = (cx0 - tlo[0] * tsx, -(tlo[1] + thi[1]) / 2 * tsy, 0.14 - tlo[2] * tsz)
    for o in bpy.context.selected_objects:
        o.select_set(False)
    tub.select_set(True)
    bpy.context.view_layer.objects.active = tub
    bpy.ops.object.transform_apply(location=True, scale=True)

    # the tub's square bottom would poke out through the V of the hull: draw its lower part in to fit the hull
    # sections (narrower toward the keel)
    for vv in tub.data.vertices:
        z = vv.co.z
        if z < 0.55:
            f = 0.3 + 0.7 * max(min((z - 0.14) / 0.45, 1.0), 0.0)
            vv.co.y *= f
    # interior materials: leather seats, grey liner/carpet, dark wheel
    leather = mat("M_Leather", (0.6, 0.22, 0.05), 0.5)       # orange-tan, like the reference photo
    liner = mat("M_Liner", (0.55, 0.56, 0.58), 0.45)
    carpet = mat("M_Carpet", (0.12, 0.12, 0.13), 0.95)
    tub.data.materials.clear()
    for m in (liner, leather, carpet):
        tub.data.materials.append(m)
    zs = 0.14
    for p in tub.data.polygons:
        c = p.center
        inner = abs(c.y) < cw / 2 * 0.78 and cx0 + 0.08 < c.x < cx1 - 0.05
        if c.z > zs + 0.6 and p.normal.z > 0.4:        # tub rim/coaming: liner, not seat leather
            p.material_index = 0
        elif c.z < zs + 0.06 and p.normal.z > 0.8:
            p.material_index = 2
        elif inner and c.z > zs + 0.15:
            p.material_index = 1
        else:
            p.material_index = 0
    for p in tub.data.polygons:
        p.use_smooth = True
    for p in hull.data.polygons:
        p.use_smooth = True
    for o in (hull, tub):
        o.data.shade_smooth() if hasattr(o.data, "shade_smooth") else None

    if DASH_GLB:
        add_dash(DASH_GLB, cx1, cw, zs, liner)
    add_transom(L, hull)
    add_strakes(hull, L)
    add_jackplate(L, hull)
    if MOTOR_BLEND:
        add_motor(MOTOR_BLEND, L, hull)
    bpy.ops.wm.save_as_mainfile(filepath=out)
    print("DONE hull", len(hull.data.polygons), "tub", len(tub.data.polygons), "transom x", round(-L / 2, 3))


if __name__ == "__main__":
    main()
