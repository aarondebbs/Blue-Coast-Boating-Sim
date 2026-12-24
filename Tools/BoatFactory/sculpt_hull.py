"""Smooth sculpted hull for the Lvant classic sport boats (subdivision surface over a control cage).

Instead of assembling the boat from boxes, the hull and deck are one closed surface:
  - a cage of cross-sections from the transom to the stem (keel, bottom, chine, topside, sheer, deck edge, deck crown)
  - the chine and the sheer (hull-to-deck edge) are creased so they stay crisp under subdivision, like a moulded hull
  - the cockpit is cut out of the solid hull with a rounded tub shape, so its walls and rim are part of the moulding

Units metres, X forward, Y port, Z up; keel at z=0 aft. Proportions from the reference photos (top view: widest about a
quarter of the way forward, then an ogive taper to a needle bow; profile: low flat sheer, raked stem, rising forefoot).
"""
import math

import bmesh
import bpy


class Lines:
    def __init__(self, L=6.5, B=2.1, D=0.95, deadrise=24.0, cockpit=(0.07, 0.36), cockpit_w=0.8, cockpit_depth=0.62):
        self.L, self.B, self.D = L, B, D
        self.deadrise = math.radians(deadrise)
        self.cockpit = cockpit
        self.cockpit_w = cockpit_w
        self.cockpit_depth = cockpit_depth

    def x(self, t):
        return -self.L / 2 + t * self.L

    def half_beam(self, t):
        b = self.B / 2
        if t < 0.27:
            return b * (0.9 + 0.1 * math.sin(t / 0.27 * math.pi / 2))
        u = (t - 0.27) / 0.73
        return max(b * (1.0 - u ** 1.55), 0.16 * (1.0 - u ** 8))   # rounded snub nose, ~0.3 m wide (front photo)

    def keel_z(self, t):
        u = max((t - 0.45) / 0.55, 0.0)
        return 0.78 * self.D * u ** 2.0           # long forefoot curve sweeping up to a raked stem (side photo)

    def sheer_z(self, t):
        return self.D * (1.0 + 0.2 * t ** 1.4)    # deck rises toward the bow (side photo: bow tip well above the stern)

    def crown(self, t):
        return 0.075 * self.half_beam(t) * 2 + 0.02   # foredeck camber

    def dr(self, t):
        """Variable deadrise: the set value at the transom, a sharper V forward for a clean entry (offshore style)."""
        f = max((t - 0.3) / 0.7, 0.0) ** 1.4
        return self.deadrise + (math.radians(48) - self.deadrise) * f

    def chine(self, t):
        b = self.half_beam(t)
        yc = (0.84 - 0.2 * max((t - 0.4) / 0.6, 0.0) ** 1.2) * b   # chine tucks in forward: flared bow (front photo)
        zk = self.keel_z(t)
        zc = zk + yc * math.tan(self.dr(t))
        # forward the chine rises toward the sheer and meets the stem about 40 % up
        lift = max((t - 0.5) / 0.5, 0.0) ** 1.4
        zc = zc + (zk + 0.4 * (self.sheer_z(t) - zk) - zc) * lift
        return yc, min(zc, self.sheer_z(t) - 0.12)

    def section(self, t):
        """Half section, from the keel round to the deck centreline (y >= 0). Returns [(y, z), ...], crease indices."""
        b = self.half_beam(t)
        zk, zs = self.keel_z(t), self.sheer_z(t)
        yc, zc = self.chine(t)
        pts = [
            (0.0, zk),                                         # 0 keel
            (0.45 * yc, zk + 0.45 * yc * math.tan(self.dr(t)) * 0.97),   # 1 bottom: panel very slightly convex
            (yc, zc),                                          # 2 chine (crease)
            (yc + 0.07 * b, zc - 0.012),                       # 3 reverse chine flat: a ledge angled slightly down
            ((0.995 - 0.1 * max((t - 0.4) / 0.6, 0.0)) * b, zc + 0.5 * (zs - zc)),   # 4 topside: straight aft, flared forward
            (b, zs),                                           # 5 sheer (crease)
            (0.96 * b, zs + 0.2 * self.crown(t)),              # 6 deck edge (tight radius: crisp shoulder)
            (0.45 * b, zs + 0.85 * self.crown(t)),             # 7 deck
            (0.0, zs + self.crown(t)),                         # 8 deck centreline
        ]
        return pts, (0, 2, 3, 5)                               # keel, chine, chine-flat edge and sheer stay crisp


def build(lines, name="Hull", stations=28):
    """Closed hull + deck surface: rings of the full (mirrored) section, transom cap aft, stem point forward."""
    bm = bmesh.new()
    rings = []
    creases = []
    ts = [i / stations for i in range(stations)]                       # stem added as a point below
    ts = [t ** 0.92 for t in ts]                                       # a little denser aft where the shape changes
    for t in ts:
        half, cidx = lines.section(t)
        # full ring: starboard half reversed (deck centre -> keel) then port half (keel -> deck centre), no duplicates
        stb = [(y * -1, z) for (y, z) in reversed(half)]                 # deck centre ... keel  (y <= 0)
        port = half[1:-1]                                               # bottom ... deck edge (y > 0), skip keel/centre dupes
        ring2d = stb + port
        x = lines.x(t)
        ring = [bm.verts.new((x, y, z)) for (y, z) in ring2d]
        rings.append(ring)
        n = len(half)
        creases.append([n - 1 - c for c in cidx] + [n + c - 1 for c in cidx])
    # stem: the bow tip
    stem = bm.verts.new((lines.x(1.0) + 0.05, 0.0, lines.sheer_z(1.0) - 0.08))   # nose tip, tucked under the deck edge
    m = len(rings[0])
    for a, b in zip(rings[:-1], rings[1:]):
        for k in range(m):
            k2 = (k + 1) % m
            bm.faces.new((a[k], a[k2], b[k2], b[k]))
    last = rings[-1]
    for k in range(m):
        bm.faces.new((last[k], last[(k + 1) % m], stem))
    # transom: a flat face that stays flat under subdivision - inner ring a little inside the edge, then a fan
    r0 = rings[0]
    cy = sum(v.co.y for v in r0) / m
    cz = sum(v.co.z for v in r0) / m
    inner = [bm.verts.new((v.co.x, cy + (v.co.y - cy) * 0.93, cz + (v.co.z - cz) * 0.93)) for v in r0]
    for k in range(m):
        k2 = (k + 1) % m
        bm.faces.new((r0[k2], r0[k], inner[k], inner[k2]))
    centre = bm.verts.new((r0[0].co.x, cy, cz))
    for k in range(m):
        bm.faces.new((inner[(k + 1) % m], inner[k], centre))
    bmesh.ops.recalc_face_normals(bm, faces=bm.faces)
    # crease the chine and sheer edges along the hull, and the transom edge
    cl = bm.edges.layers.float.get("crease_edge") or bm.edges.layers.float.new("crease_edge")
    for r, ci in zip(rings, creases):
        pass
    for i in range(len(rings) - 1):
        for c in creases[i]:
            e = bm.edges.get((rings[i][c], rings[i + 1][c]))
            if e:
                e[cl] = 1.0
    for k in range(m):
        e = bm.edges.get((rings[0][k], rings[0][(k + 1) % m]))
        if e:
            e[cl] = 1.0
    me = bpy.data.meshes.new(name)
    bm.to_mesh(me)
    bm.free()
    ob = bpy.data.objects.new(name, me)
    bpy.context.scene.collection.objects.link(ob)
    sub = ob.modifiers.new("Smooth", "SUBSURF")
    sub.levels = sub.render_levels = 2
    for p in me.polygons:
        p.use_smooth = True
    return ob


def cut_cockpit(hull_ob, lines):
    """Cut the cockpit tub out of the solid hull: a rounded box, slightly tapered, so the rim and walls are moulded."""
    a, e = lines.cockpit
    x0, x1 = lines.x(a), lines.x(e)
    w = lines.half_beam((a + e) / 2) * 2 * lines.cockpit_w
    bpy.ops.mesh.primitive_cube_add(size=1)
    cut = bpy.context.active_object
    cut.name = "CockpitCut"
    depth = lines.cockpit_depth
    cut.scale = (x1 - x0, w, depth + 0.6)
    cut.location = ((x0 + x1) / 2, 0, lines.sheer_z(e) - depth + (depth + 0.6) / 2)
    bv = cut.modifiers.new("Round", "BEVEL")
    bv.width = min(w * 0.3, 0.32)
    bv.segments = 8
    bv.limit_method = "NONE"
    bpy.context.view_layer.objects.active = cut
    bpy.ops.object.transform_apply(scale=True)
    bpy.ops.object.modifier_apply(modifier="Round")
    bpy.context.view_layer.objects.active = hull_ob
    bpy.ops.object.modifier_apply(modifier="Smooth")
    bo = hull_ob.modifiers.new("Cockpit", "BOOLEAN")
    bo.object = cut
    bo.operation = "DIFFERENCE"
    bo.solver = "EXACT"
    bpy.ops.object.modifier_apply(modifier="Cockpit")
    bpy.data.objects.remove(cut, do_unlink=True)
    for p in hull_ob.data.polygons:
        p.use_smooth = True
    # keep the creased look after the boolean: auto-smooth by angle
    for op in ("shade_smooth_by_angle", "shade_auto_smooth"):
        try:
            getattr(bpy.ops.object, op)(angle=math.radians(28))
            break
        except Exception:
            continue
    return hull_ob


def paint_two_tone(hull_ob, lines, top_mat, bottom_mat):
    """Coloured topsides and deck, white running surface below the chine (side photo: crisp line at the chine)."""
    me = hull_ob.data
    me.materials.clear()
    me.materials.append(top_mat)
    me.materials.append(bottom_mat)
    for p in me.polygons:
        c = hull_ob.matrix_world @ p.center
        t = (c.x + lines.L / 2) / lines.L
        t = min(max(t, 0.0), 1.0)
        yc, zc = lines.chine(t)
        transom = p.normal.x < -0.7          # the transom stays in the hull colour (stern photos)
        p.material_index = 1 if (c.z < zc + 0.015 and p.normal.z < 0.85 and not transom) else 0


def rub_rail(lines, mat, name="RubRail", insert=None, out=0.012, depth=0.018):
    """Rub rail along the deck edge, round the nose and across the transom (bow and stern photos). With insert=: the
    rail is the given (rubber) material with a thin polished stainless insert strip along its outer face."""
    if insert is not None:
        rub_rail(lines, insert, name + "Insert", None, out + depth * 0.9, 0.0055)
    pts = []
    n = 60
    for k in range(n + 1):                       # starboard, stern -> bow
        t = 0.004 + 0.992 * k / n
        pts.append((lines.x(t), -(lines.half_beam(t) + out), lines.sheer_z(t) - 0.02))
    for k in range(n, -1, -1):                   # port, bow -> stern
        t = 0.004 + 0.992 * k / n
        pts.append((lines.x(t), lines.half_beam(t) + out, lines.sheer_z(t) - 0.02))
    pts.append(pts[0])                           # across the transom
    cu = bpy.data.curves.new(name, "CURVE")
    cu.dimensions = "3D"
    cu.bevel_depth = depth
    cu.bevel_resolution = 3
    sp = cu.splines.new("POLY")
    sp.points.add(len(pts) - 1)
    for p, q in zip(sp.points, pts):
        p.co = (q[0], q[1], q[2], 1.0)
    ob = bpy.data.objects.new(name, cu)
    ob.data.materials.append(mat)
    bpy.context.scene.collection.objects.link(ob)
    return ob


def transom_details(lines, chrome, dark, name="Transom"):
    """Transom (photo without the motor): chrome-edged slot across the top, central mounting plate for the jack plate."""
    x = lines.x(0.0) - 0.01
    zs = lines.sheer_z(0.0)
    w = lines.half_beam(0.0) * 2
    bpy.ops.mesh.primitive_cube_add(size=1, location=(x, 0, zs - 0.2))
    slot = bpy.context.active_object
    slot.name = name + "Slot"
    slot.scale = (0.03, w * 0.75, 0.05)
    slot.data.materials.append(chrome)
    bpy.ops.mesh.primitive_cube_add(size=1, location=(x - 0.01, 0, zs - 0.55))
    plate = bpy.context.active_object
    plate.name = name + "Plate"
    plate.scale = (0.03, 0.36, 0.3)
    plate.data.materials.append(dark)
    for ob in (slot, plate):
        bv = ob.modifiers.new("B", "BEVEL")
        bv.width = 0.008
        bv.segments = 2
    return slot, plate


def strakes(lines, mat, count=3, name="Strake"):
    """Spray strakes on the running surface (photo of the bottom: three each side, running from the bow aft and
    fading out toward the transom), as slim moulded ridges following the V of the bottom."""
    obs = []
    for side in (1, -1):
        for k in range(count):
            f = (k + 1) / (count + 1)
            pts = []
            for j in range(41):
                t = 0.12 + (0.93 - 0.12) * j / 40 * (1.0 - 0.12 * k)
                yc, zc = lines.chine(t)
                zk = lines.keel_z(t)
                y = f * yc
                z = zk + (zc - zk) * f - 0.004
                pts.append((lines.x(t), side * y, z))
            cu = bpy.data.curves.new(name, "CURVE")
            cu.dimensions = "3D"
            cu.bevel_depth = 0.014
            cu.bevel_resolution = 2
            sp = cu.splines.new("POLY")
            sp.points.add(len(pts) - 1)
            for p, q in zip(sp.points, pts):
                p.co = (q[0], q[1], q[2], 1.0)
            ob = bpy.data.objects.new(name, cu)
            ob.data.materials.append(mat)
            bpy.context.scene.collection.objects.link(ob)
            obs.append(ob)
    return obs
