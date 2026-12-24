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
COCKPIT_X = (-0.29, -0.03)  # the hull's cockpit opening, in its own units
COCKPIT_HALF_W = 0.118
HULL_FLOOR_Z = 0.06


def args():
    a = sys.argv[sys.argv.index("--") + 1:]
    dims = [float(x) for x in a[3:6]] if len(a) >= 6 else [6.5, 2.1, 1.0]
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


def main():
    hull_p, int_p, out, (L, B, D) = args()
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

    # --- cockpit tub into the opening
    tv = np.array([x.co[:] for x in tub.data.vertices])
    tlo, thi = tv.min(0), tv.max(0)
    cx0, cx1 = hx(COCKPIT_X[0]), hx(COCKPIT_X[1])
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
            f = 0.42 + 0.58 * max(min((z - 0.14) / 0.41, 1.0), 0.0)
            vv.co.y *= f
    # interior materials: leather seats, grey liner/carpet, dark wheel
    leather = mat("M_Leather", (0.42, 0.2, 0.09), 0.55)
    liner = mat("M_Liner", (0.55, 0.56, 0.58), 0.45)
    carpet = mat("M_Carpet", (0.12, 0.12, 0.13), 0.95)
    tub.data.materials.clear()
    for m in (liner, leather, carpet):
        tub.data.materials.append(m)
    zs = 0.14
    for p in tub.data.polygons:
        c = p.center
        inner = abs(c.y) < cw / 2 * 0.78 and cx0 + 0.08 < c.x < cx1 - 0.05
        if c.z < zs + 0.06 and p.normal.z > 0.8:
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

    bpy.ops.wm.save_as_mainfile(filepath=out)
    print("DONE hull", len(hull.data.polygons), "tub", len(tub.data.polygons), "transom x", round(-L / 2, 3))


main()
