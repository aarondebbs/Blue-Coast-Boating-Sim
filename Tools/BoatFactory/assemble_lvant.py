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


def paint_hull(hull, L, D, out):
    """White gelcoat, livery decals projected on both topsides (replaces the generator's own texture, which carried
    a garbled copy of the real maker's lettering)."""
    import os
    base = os.path.splitext(out)[0]
    sp = side_graphic(base + "_side_s.png", L, D)
    pp = side_graphic(base + "_side_p.png", L, D, mirror=True)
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
    bottom = math("LESS_THAN", sep.outputs["Z"], 0.3 * D)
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


def add_jackplate(L, hull):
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
    for sy in (-0.15, 0.15):
        box("JackRail", (x0 - 0.1, sy, zt - 0.05), (0.2, 0.025, 0.55), alu)
    box("JackMotorPlate", (x0 - 0.2, 0, zt - 0.05), (0.03, 0.34, 0.6), alu)
    box("JackRam", (x0 - 0.1, 0, zt - 0.2), (0.16, 0.07, 0.07), blk)


def add_motor(path, L, hull):
    """Preview only: the cleaned outboard on a jack plate set back 0.2 m from the transom."""
    zt, _ = stern_top(L, hull)
    with bpy.data.libraries.load(path) as (src, dst):
        dst.objects = [n for n in src.objects if n.endswith("_LOD0")]
    for o in dst.objects:
        bpy.context.scene.collection.objects.link(o)
        o.location = (-L / 2 - 0.26, 0, zt + 0.22)
        o.name = "Motor"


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


main()
