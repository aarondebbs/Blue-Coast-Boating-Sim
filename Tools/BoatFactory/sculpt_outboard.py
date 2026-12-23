"""Sculpted outboard (modern big-block racing style, from the user's reference photos of 300/450 hp racing cowls).

Built as smooth moulded parts instead of boxes:
  cowl        tall, slab-sided, sharp-edged hood: sloping front, flat sides, a crease where the sides meet the top,
              slightly narrower at the top; vent slots at the back of the top
  lower cowl  wider skirt under the hood with a parting line between them
  midsection  slim, flat-sided leg with rounded front and back edges (the exhaust housing)
  AV plate    wide flat anti-ventilation plate above the prop, with a trim-tab fin under it
  gearcase    torpedo-shaped lower unit with a fin-shaped skeg, stainless prop
  bracket     clamp/swivel bracket on the front with the steering arm

Units metres; X forward (toward the boat), Z up, origin at the mounting bolts (transom top). Shaft length 25"."""
import math

import bmesh
import bpy


def _cage(name, verts, faces, mat, levels=2, creases=()):
    bm = bmesh.new()
    vs = [bm.verts.new(v) for v in verts]
    for f in faces:
        bm.faces.new([vs[i] for i in f])
    bmesh.ops.recalc_face_normals(bm, faces=bm.faces)
    cl = bm.edges.layers.float.new("crease_edge")
    for a, b, w in creases:
        e = bm.edges.get((vs[a], vs[b]))
        if e:
            e[cl] = w
    me = bpy.data.meshes.new(name)
    bm.to_mesh(me)
    bm.free()
    ob = bpy.data.objects.new(name, me)
    bpy.context.scene.collection.objects.link(ob)
    me.materials.append(mat)
    for p in me.polygons:
        p.use_smooth = True
    m = ob.modifiers.new("Smooth", "SUBSURF")
    m.levels = m.render_levels = levels
    return ob


def _box_cage(name, x0, x1, ybot, ytop, z0, z1, mat, front_slope=0.0, back_slope=0.0, crease=1.0, levels=2):
    """Box cage: bottom rectangle (x0..x1, +-ybot) at z0, top (x0+front.., +-ytop) at z1. Creased vertical and top edges."""
    v = [(x0, -ybot, z0), (x1, -ybot, z0), (x1, ybot, z0), (x0, ybot, z0),
         (x0 + back_slope, -ytop, z1), (x1 - front_slope, -ytop, z1), (x1 - front_slope, ytop, z1), (x0 + back_slope, ytop, z1)]
    f = [(0, 1, 2, 3), (4, 7, 6, 5), (0, 4, 5, 1), (1, 5, 6, 2), (2, 6, 7, 3), (3, 7, 4, 0)]
    cr = [(4, 5, crease), (5, 6, crease), (6, 7, crease), (7, 4, crease), (0, 4, crease * 0.8), (1, 5, crease * 0.8),
          (2, 6, crease * 0.8), (3, 7, crease * 0.8), (0, 1, 0.6), (1, 2, 0.6), (2, 3, 0.6), (3, 0, 0.6)]
    return _cage(name, v, f, mat, levels, cr)


def build(paint, dark, steel, prop_mat, scale=1.0):
    """Returns the list of parts. paint = cowl colour, dark = midsection/lower unit, steel = bracket, prop_mat = prop."""
    s = scale
    parts = []
    # hood: 0.9 m long, 0.62 wide, 0.72 tall, front slopes back, top a little narrower
    parts.append(_box_cage("Cowl", -0.62 * s, 0.26 * s, 0.31 * s, 0.27 * s, 0.32 * s, 1.04 * s, paint, front_slope=0.2 * s, back_slope=0.04 * s))
    # parting line between hood and lower cowl
    parts.append(_box_cage("CowlSeam", -0.6 * s, 0.24 * s, 0.318 * s, 0.318 * s, 0.305 * s, 0.33 * s, dark, crease=0.5, levels=1))
    # lower cowl: a little wider at the top, tucks in toward the leg
    parts.append(_box_cage("LowerCowl", -0.55 * s, 0.2 * s, 0.22 * s, 0.3 * s, -0.05 * s, 0.31 * s, paint, front_slope=0.0, back_slope=-0.04 * s))
    # midsection (exhaust housing): slim, rounded front/back
    parts.append(_box_cage("Midsection", -0.42 * s, 0.02 * s, 0.1 * s, 0.17 * s, -0.62 * s, -0.04 * s, dark, crease=0.3))
    # anti-ventilation plate: wide flat plate
    parts.append(_box_cage("AVPlate", -0.62 * s, 0.06 * s, 0.24 * s, 0.24 * s, -0.66 * s, -0.62 * s, dark, crease=0.9, levels=1))
    # gearcase strut down to the torpedo
    parts.append(_box_cage("Strut", -0.3 * s, 0.0 * s, 0.05 * s, 0.09 * s, -0.86 * s, -0.66 * s, dark, crease=0.2))
    # torpedo: smooth tapered bullet along X
    bpy.ops.mesh.primitive_uv_sphere_add(segments=24, ring_count=12, radius=1.0)
    tor = bpy.context.active_object
    tor.name = "Torpedo"
    tor.scale = (0.36 * s, 0.085 * s, 0.085 * s)
    tor.location = (-0.16 * s, 0, -0.92 * s)
    tor.data.materials.append(dark)
    parts.append(tor)
    # skeg: swept fin under the torpedo
    parts.append(_cage("Skeg", [(-0.3 * s, -0.012 * s, -0.93 * s), (-0.02 * s, -0.012 * s, -0.93 * s), (-0.26 * s, -0.008 * s, -1.2 * s), (-0.4 * s, -0.008 * s, -1.18 * s),
                                (-0.3 * s, 0.012 * s, -0.93 * s), (-0.02 * s, 0.012 * s, -0.93 * s), (-0.26 * s, 0.008 * s, -1.2 * s), (-0.4 * s, 0.008 * s, -1.18 * s)],
                       [(0, 1, 2, 3), (7, 6, 5, 4), (0, 4, 5, 1), (1, 5, 6, 2), (2, 6, 7, 3), (3, 7, 4, 0)], dark, 1))
    # prop: hub + 3 blades
    bpy.ops.mesh.primitive_cylinder_add(vertices=16, radius=0.05 * s, depth=0.16 * s, location=(-0.58 * s, 0, -0.92 * s), rotation=(0, math.pi / 2, 0))
    hub = bpy.context.active_object
    hub.name = "PropHub"
    hub.data.materials.append(prop_mat)
    parts.append(hub)
    for k in range(3):
        a = k * 2 * math.pi / 3
        bpy.ops.mesh.primitive_cube_add(size=1)
        bl = bpy.context.active_object
        bl.name = "PropBlade"
        bl.scale = (0.07 * s, 0.13 * s, 0.006 * s)
        bl.location = (-0.6 * s, math.cos(a) * 0.14 * s, -0.92 * s + math.sin(a) * 0.14 * s)
        bl.rotation_euler = (a + math.pi / 2, math.radians(25), 0)
        b = bl.modifiers.new("B", "BEVEL")
        b.width = 0.02 * s
        b.segments = 3
        bl.data.materials.append(prop_mat)
        parts.append(bl)
    # clamp / swivel bracket on the front with the steering tube
    parts.append(_box_cage("Bracket", 0.04 * s, 0.2 * s, 0.13 * s, 0.13 * s, -0.4 * s, 0.12 * s, steel, crease=0.7, levels=1))
    bpy.ops.mesh.primitive_cylinder_add(vertices=16, radius=0.035 * s, depth=0.5 * s, location=(0.22 * s, 0, 0.05 * s), rotation=(math.pi / 2, 0, 0))
    tube = bpy.context.active_object
    tube.name = "TiltTube"
    tube.data.materials.append(steel)
    parts.append(tube)
    # vent slots at the back of the hood top
    for k in range(4):
        bpy.ops.mesh.primitive_cube_add(size=1, location=(-0.5 * s + k * 0.055 * s, 0, 1.045 * s))
        v = bpy.context.active_object
        v.name = "Vent"
        v.scale = (0.025 * s, 0.3 * s, 0.01 * s)
        v.data.materials.append(dark)
        parts.append(v)
    return parts
