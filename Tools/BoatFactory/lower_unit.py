"""Hand-built outboard lower unit (midsection, anti-ventilation plate, cavitation plate trim tab, gearcase strut with
water intakes, torpedo, skeg, four-blade stainless propeller) replacing the rough lower half of a cleaned
generated motor. Works in world space on the placed motor object; the bracket faces +X (the boat)."""
import math

import bmesh
import bpy
import mathutils
import numpy as np


def _mat(name, rgb, rough, metal=0.0, coat=0.0):
    m = bpy.data.materials.get(name)
    if m:
        return m
    m = bpy.data.materials.new(name)
    m.use_nodes = True
    b = m.node_tree.nodes["Principled BSDF"]
    b.inputs["Base Color"].default_value = (*rgb, 1)
    b.inputs["Roughness"].default_value = rough
    b.inputs["Metallic"].default_value = metal
    b.inputs["Coat Weight"].default_value = coat
    return m


def _soft(name, ctr, size, mat, bevel=0.45, rot=(0, 0, 0)):
    bpy.ops.mesh.primitive_cube_add(size=1, location=ctr, rotation=rot)
    o = bpy.context.active_object
    o.name = name
    o.scale = size
    bpy.ops.object.transform_apply(location=False, rotation=False, scale=True)
    b = o.modifiers.new("B", "BEVEL")
    b.width = min(size) * bevel
    b.segments = 5
    o.modifiers.new("S", "SUBSURF").levels = 1
    o.data.materials.append(mat)
    for p in o.data.polygons:
        p.use_smooth = True
    return o


def _ellipsoid(name, ctr, radii, mat):
    bpy.ops.mesh.primitive_uv_sphere_add(segments=48, ring_count=24, radius=1.0, location=ctr)
    o = bpy.context.active_object
    o.name = name
    o.scale = radii
    o.data.materials.append(mat)
    for p in o.data.polygons:
        p.use_smooth = True
    return o


def blade(name, hub, r_in, r_out, ang, pitch, mat):
    """One cupped blade: a thin elliptical paddle swept round the hub axis (X), pitched about its own span."""
    bm = bmesh.new()
    nu, nv = 12, 10
    grid = []
    for i in range(nu + 1):
        s = i / nu                                    # span: root to tip
        r = r_in + (r_out - r_in) * s
        chord = 0.17 * math.sin(math.pi * (0.15 + 0.8 * s)) + 0.03
        row = []
        for j in range(nv + 1):
            c = (j / nv - 0.5) * chord
            th = 0.012 * (1 - s) + 0.003
            # chord lies along the helix: x along the shaft, tangential offset, with a little cup at the edge
            x = c * math.sin(pitch)
            t = c * math.cos(pitch) + 0.15 * r * s * s   # skew/rake toward the tip
            row.append((x, t, r, th))
        grid.append(row)
    verts = {}
    for side in (1, -1):
        for i, row in enumerate(grid):
            for j, (x, t, r, th) in enumerate(row):
                a = ang + t / max(r, 1e-3)
                p = mathutils.Vector((hub[0] + x + side * th * math.cos(pitch), hub[1] + r * math.cos(a),
                                      hub[2] + r * math.sin(a)))
                verts[(side, i, j)] = bm.verts.new(p)
    for side in (1, -1):
        for i in range(nu):
            for j in range(nv):
                q = [verts[(side, i, j)], verts[(side, i + 1, j)], verts[(side, i + 1, j + 1)], verts[(side, i, j + 1)]]
                bm.faces.new(q if side == 1 else q[::-1])
    for i in range(nu):                                # close the edges
        for j in (0, nv):
            q = [verts[(1, i, j)], verts[(1, i + 1, j)], verts[(-1, i + 1, j)], verts[(-1, i, j)]]
            bm.faces.new(q if j == 0 else q[::-1])
    for j in range(nv):
        q = [verts[(1, nu, j)], verts[(1, nu, j + 1)], verts[(-1, nu, j + 1)], verts[(-1, nu, j)]]
        bm.faces.new(q)
    me = bpy.data.meshes.new(name)
    bm.to_mesh(me)
    bm.free()
    o = bpy.data.objects.new(name, me)
    bpy.context.scene.collection.objects.link(o)
    o.data.materials.append(mat)
    for p in me.polygons:
        p.use_smooth = True
    o.modifiers.new("S", "SUBSURF").levels = 1
    return o


def loft(name, sections, yc, mat, n=48):
    """Skin through horizontal superellipse sections (z, x_front, x_back, half-width, exponent), capped."""
    bm = bmesh.new()
    rings = []
    for z, xf, xb, hw, e in sections:
        cx, ax = (xf + xb) / 2, (xf - xb) / 2
        ring = []
        for k in range(n):
            a = 2 * math.pi * k / n
            c, si = math.cos(a), math.sin(a)
            x = cx + ax * math.copysign(abs(c) ** (2 / e), c)
            # leading edge round, trailing edge finer: squeeze the aft half a little
            y = yc + hw * math.copysign(abs(si) ** (2 / e), si) * (1.0 if c >= 0 else 0.85 + 0.15 * (1 + c))
            ring.append(bm.verts.new((x, y, z)))
        rings.append(ring)
    for r0, r1 in zip(rings[:-1], rings[1:]):
        for k in range(n):
            bm.faces.new((r0[k], r0[(k + 1) % n], r1[(k + 1) % n], r1[k]))
    bm.faces.new(rings[0])
    bm.faces.new(list(reversed(rings[-1])))
    bmesh.ops.recalc_face_normals(bm, faces=bm.faces)
    me = bpy.data.meshes.new(name)
    bm.to_mesh(me)
    bm.free()
    o = bpy.data.objects.new(name, me)
    bpy.context.scene.collection.objects.link(o)
    o.data.materials.append(mat)
    for p in me.polygons:
        p.use_smooth = True
    o.modifiers.new("S", "SUBSURF").levels = 2
    return o


def replace(motor, z_cut_obj=None, cut_frac=0.42):
    """Cut the motor mesh below cut_frac of its height (measured from the skeg tip) and build the lower unit."""
    bpy.context.view_layer.update()                   # location/scale were just set: refresh matrix_world
    mw = motor.matrix_world.copy()
    v = np.array([(mw @ x.co)[:] for x in motor.data.vertices])
    lo, hi = v.min(0), v.max(0)
    h = hi[2] - lo[2]
    z_cut = lo[2] + cut_frac * h
    if z_cut_obj is not None:                         # cut right at the cowl paint line: no ragged dark skirt left
        z_cut = (mw @ mathutils.Vector((0, 0, z_cut_obj))).z
    # the leg's fore-aft centre: middle of the mesh just above the cut
    band = v[(v[:, 2] > z_cut) & (v[:, 2] < z_cut + 0.08 * h)]
    xc = (band[:, 0].min() + band[:, 0].max()) / 2
    yc = (band[:, 1].min() + band[:, 1].max()) / 2
    # delete everything below the cut
    inv = mw.inverted()
    bm = bmesh.new()
    bm.from_mesh(motor.data)
    kill = [f for f in bm.faces if (mw @ f.calc_center_median()).z < z_cut]
    bmesh.ops.delete(bm, geom=kill, context="FACES")
    bmesh.ops.delete(bm, geom=[x for x in bm.verts if not x.link_faces], context="VERTS")
    bm.to_mesh(motor.data)
    bm.free()

    paint = _mat("M_LowerUnit", (0.012, 0.012, 0.014), 0.2, 0.0, 1.0)
    steel = _mat("M_PropSteel", (0.85, 0.86, 0.88), 0.1, 1.0)
    zinc = _mat("M_Anode", (0.55, 0.56, 0.58), 0.5, 0.8)
    bot = lo[2]
    s = h / 2.1                                       # dimensions below are for a 2.1 m motor
    z_plate = bot + 0.47 * s
    z_torp = bot + 0.2 * s
    top = z_cut + 0.05 * s                            # overlap the cut so no gap shows
    # midsection (exhaust housing): from the lower cowl down to the anti-ventilation plate, slightly tapered
    _soft("MidSection", (xc, yc, (top + z_plate) / 2), (0.5 * s, 0.2 * s, top - z_plate), paint, 0.42)
    # midsection lofted from the cowl's own bottom outline down to the plate: it carries the cowl's shape on, then
    # narrows into the leg (no step, no separate seal plate). The top section sits slightly outside the cut edge.
    x0b, x1b = band[:, 0].min(), band[:, 0].max()
    y0b, y1b = band[:, 1].min(), band[:, 1].max()
    loft(
        "MidSection",
        [
            # (z, x_fwd, x_aft, half_width, squareness)
            (z_cut + 0.06 * s, x1b + 0.014 * s, x0b - 0.014 * s, (y1b - y0b) / 2 + 0.014 * s, 3.2),
            (z_cut - 0.08 * s, x1b - 0.005 * s, x0b + 0.01 * s, (y1b - y0b) / 2 - 0.004 * s, 3.1),
            (z_cut - 0.2 * s, x1b - 0.05 * s, x0b + 0.06 * s, (y1b - y0b) / 2 - 0.035 * s, 2.9),
            (z_cut - 0.34 * s, xc + 0.3 * s, xc - 0.25 * s, 0.13 * s, 2.6),
            (z_plate + 0.06 * s, xc + 0.26 * s, xc - 0.22 * s, 0.105 * s, 2.4),
            (z_plate, xc + 0.25 * s, xc - 0.22 * s, 0.1 * s, 2.4),
        ],
        yc, paint)
    # anti-ventilation plate, extending aft over the prop, and the cavitation plate under it
    _soft("AVPlate", (xc - 0.07 * s, yc, z_plate), (0.66 * s, 0.38 * s, 0.024 * s), paint, 0.4)
    _soft("CavPlate", (xc - 0.04 * s, yc, z_plate - 0.06 * s), (0.42 * s, 0.24 * s, 0.016 * s), paint, 0.4)
    _soft("TrimTab", (xc - 0.27 * s, yc, z_plate - 0.03 * s), (0.1 * s, 0.035 * s, 0.03 * s), zinc, 0.4)
    # strut down to the torpedo: a narrow foil
    _soft("Strut", (xc + 0.01 * s, yc, (z_plate + z_torp) / 2), (0.44 * s, 0.11 * s, z_plate - z_torp), paint, 0.48)
    for k in range(4):                                # water intake slots on both faces
        for side in (-1, 1):
            bpy.ops.mesh.primitive_cube_add(size=1, location=(xc + (0.06 + 0.03 * k) * s, yc + side * 0.047 * s, z_torp + 0.09 * s))
            o = bpy.context.active_object
            o.name = "Intake"
            o.scale = (0.012 * s, 0.006 * s, 0.07 * s)
            o.data.materials.append(_mat("M_IntakeDark", (0.0, 0.0, 0.0), 0.8))
    # torpedo (gearcase nose forward, toward the boat), bullet nose
    _ellipsoid("Torpedo", (xc + 0.04 * s, yc, z_torp), (0.34 * s, 0.09 * s, 0.09 * s), paint)
    _ellipsoid("TorpedoNose", (xc + 0.24 * s, yc, z_torp), (0.14 * s, 0.075 * s, 0.075 * s), paint)
    # skeg below, raked aft, with a sacrificial anode
    _soft("Skeg", (xc - 0.04 * s, yc, bot + 0.08 * s), (0.2 * s, 0.025 * s, 0.17 * s), paint, 0.45, (0, 0.25, 0))
    _soft("Anode", (xc - 0.08 * s, yc, z_plate - 0.09 * s), (0.08 * s, 0.1 * s, 0.025 * s), zinc, 0.4)
    # propeller: hub, cone, four blades
    hx = xc - 0.27 * s
    bpy.ops.mesh.primitive_cylinder_add(vertices=32, radius=0.06 * s, depth=0.16 * s, location=(hx, yc, z_torp),
                                        rotation=(0, math.pi / 2, 0))
    hub = bpy.context.active_object
    hub.name = "PropHub"
    hub.data.materials.append(steel)
    for p in hub.data.polygons:
        p.use_smooth = True
    bpy.ops.mesh.primitive_cone_add(vertices=32, radius1=0.055 * s, radius2=0.012 * s, depth=0.09 * s,
                                    location=(hx - 0.12 * s, yc, z_torp), rotation=(0, -math.pi / 2, 0))
    cone = bpy.context.active_object
    cone.name = "PropCone"
    cone.data.materials.append(steel)
    for p in cone.data.polygons:
        p.use_smooth = True
    for k in range(4):
        blade("PropBlade", (hx, yc, z_torp), 0.055 * s, 0.2 * s, k * math.pi / 2 + 0.3, math.radians(55), steel)
