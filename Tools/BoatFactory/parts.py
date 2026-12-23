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
    if style == "racing":
        # racing bucket: one moulded shell - tall rounded back with a headrest bulge, deep side bolsters running the
        # full length of the seat, thigh bolsters at the front edge, contrasting centre panel
        parts.append(rounded_box(name + "_Shell", (0.14, width * 1.0, 0.62), mats["vinyl"], 0.065, 8, (-depth / 2 + 0.07, 0, height + 0.28)))
        parts.append(rounded_box(name + "_BackPanel", (0.03, width * 0.5, 0.36), mats["accent"], 0.012, 3, (-depth / 2 + 0.145, 0, height + 0.24)))
        for k in range(4):   # pleats across the centre panel
            parts.append(rounded_box(name + "_Pleat", (0.035, width * 0.5, 0.008), mats["stitch"], 0.002, 1, (-depth / 2 + 0.16, 0, height + 0.1 + k * 0.08)))
        parts.append(rounded_box(name + "_SeatPanel", (depth * 0.6, width * 0.5, 0.02), mats["accent"], 0.008, 2, (0.03, 0, height + 0.005)))
        for sy in (-1, 1):
            parts.append(rounded_box(name + "_SideBolster", (depth * 0.95, width * 0.2, 0.36), mats["vinyl"], 0.07, 8, (0.0, sy * width * 0.41, height + 0.12)))
            parts.append(rounded_box(name + "_BackBolster", (0.16, width * 0.2, 0.5), mats["vinyl"], 0.07, 8, (-depth / 2 + 0.12, sy * width * 0.41, height + 0.3)))
            parts.append(rounded_box(name + "_Thigh", (0.18, width * 0.24, 0.1), mats["vinyl"], 0.045, 6, (depth / 2 - 0.08, sy * width * 0.3, height + 0.04)))
        back = False
    if style == "lowbucket":
        # low, deeply rounded sport bucket: wraparound back that curves round the sides (classic Med sport boats)
        parts.append(rounded_box(name + "_Wrap", (0.32, width * 1.02, 0.5), mats["vinyl"], 0.14, 8, (-depth / 2 + 0.12, 0, height + 0.2)))
        for sy in (-1, 1):
            parts.append(rounded_box(name + "_Wing", (depth * 0.7, width * 0.16, 0.3), mats["vinyl"], 0.07, 6, (-0.04, sy * width * 0.43, height + 0.1)))
        back = False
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


# Per-boat helm look, set by the exporter before each boat is built (see helm_theme): its own wheel and dash.
HELM = {}

_RIM_COLOURS = {"black": (0.02, 0.02, 0.02), "tan": (0.42, 0.25, 0.12), "white": (0.85, 0.84, 0.8), "red": (0.45, 0.03, 0.03),
                "navy": (0.02, 0.04, 0.14), "grey": (0.18, 0.18, 0.19), "wood": (0.35, 0.16, 0.06), "teak": (0.5, 0.27, 0.1)}
_SPOKE_COLOURS = {"stainless": None, "black": (0.03, 0.03, 0.035), "gold": (0.75, 0.55, 0.2), "gunmetal": (0.12, 0.12, 0.13),
                  "carbon": (0.03, 0.03, 0.035)}


# Instrument sets, each in the general look of a real-world family of marine gauges (no names or logos):
# dial colour and bezel finish go together as a set.
GAUGE_FAMILIES = [
    dict(dial=(0.005, 0.005, 0.006), bezel="stainless"),   # black face, polished ring, (engine-maker digital-era sets)
    dict(dial=(0.01, 0.012, 0.02), bezel="black"),       # black face, black bezel (Japanese engine-maker sets)
    dict(dial=(0.85, 0.85, 0.82), bezel="stainless"),    # classic white face, chrome bezel
    dict(dial=(0.02, 0.05, 0.14), bezel="stainless"),    # navy face, chrome bezel (yacht sets)
    dict(dial=(0.12, 0.12, 0.13), bezel="black"),       # carbon-grey race set
    dict(dial=(0.3, 0.02, 0.02), bezel="gold"),         # Italian red face, gold bezel
]


def helm_theme(boat_id):
    """A stable, different wheel and dash for every boat, picked from its id (same boat -> same look every export)."""
    import hashlib
    h = int(hashlib.md5(boat_id.encode()).hexdigest(), 16)
    pick = lambda seq, k: seq[(h >> (k * 4)) % len(seq)]
    rim = pick(list(_RIM_COLOURS), 0)
    spokes = pick([2, 3, 3, 4, 5, 6], 1)
    return {
        "wheel": boat_id.lower(),
        "radius": 0.15 + ((h >> 8) % 6) * 0.01,
        "thick": 0.012 + ((h >> 12) % 5) * 0.0025,
        "spokes": spokes,
        "rim": rim,
        "spoke": pick(list(_SPOKE_COLOURS), 4),
        "dish": ((h >> 20) % 4) * 0.012,          # how far the hub sits behind the rim
        "flat": (h >> 24) % 5 == 0,               # flat-bottomed (D-shaped) race rim
        "grips": (h >> 28) % 3 == 0,              # finger grips moulded round the rim
        **pick(GAUGE_FAMILIES, 8),
        "face": pick([(0.02, 0.02, 0.025), (0.06, 0.06, 0.065), (0.12, 0.08, 0.05), (0.02, 0.03, 0.07), (0.85, 0.85, 0.84)], 10),
        "accent": pick([(0.8, 0.05, 0.03), (0.05, 0.3, 0.8), (0.85, 0.6, 0.1), (0.1, 0.6, 0.3), (0.75, 0.75, 0.78)], 11),
    }


def steering_wheel(name, style, mats):
    """Built facing +Z (wheel plane XY), hub at origin. With a per-boat theme (HELM) the boat gets its own wheel;
    otherwise the named style: stainless5, sport3, classic_wood, racing."""
    root = _link(bpy.data.objects.new(name, None))
    flat = grips = False
    dish = 0.0
    if HELM:
        style = HELM["wheel"]
        rc = _RIM_COLOURS[HELM["rim"]]
        rim_m = mats["wood"] if HELM["rim"] in ("wood", "teak") and "wood" in mats else _plain("M_WheelRim_" + HELM["rim"], rc, 0.35 if HELM["rim"] in ("wood", "teak") else 0.55)
        sc = _SPOKE_COLOURS[HELM["spoke"]]
        spoke_m = mats["stainless"] if sc is None else _plain("M_WheelSpoke_" + HELM["spoke"], sc, 0.3)
        if sc is not None and HELM["spoke"] in ("gold", "gunmetal"):
            spoke_m.node_tree.nodes["Principled BSDF"].inputs["Metallic"].default_value = 1.0
        r, rr, spokes = HELM["radius"], HELM["thick"], HELM["spokes"]
        flat, grips, dish = HELM["flat"], HELM["grips"], HELM["dish"]
    else:
        cfg = {
            "stainless5": (0.19, 0.012, 5, mats["stainless"], mats["stainless"]),
            "sport3": (0.175, 0.02, 3, mats["grip"], mats["stainless"]),
            "classic_wood": (0.2, 0.017, 6, mats["wood"], mats["stainless"]),
            "racing": (0.15, 0.022, 3, mats["grip"], mats["carbon"]),
        }[style]
        r, rr, spokes, rim_m, spoke_m = cfg
    root["wheel_style"] = style     # the game exports the wheel separately and turns it with the steering
    bpy.ops.mesh.primitive_torus_add(major_radius=r, minor_radius=rr, major_segments=64, minor_segments=16)
    rim = bpy.context.active_object
    rim.name = name + "_Rim"
    rim.data.materials.append(rim_m)
    if flat:   # flatten the bottom of the rim (spokes start at 12 o'clock = +Y... the bottom is -Y)
        cut = -r * 0.82
        for v in rim.data.vertices:
            if v.co.y < cut:
                v.co.y = cut + (v.co.y - cut) * 0.12
    bpy.ops.object.shade_smooth()
    rim.parent = root
    if grips:  # moulded finger grips: small bumps round the inside of the rim
        for k in range(24):
            a = 2 * math.pi * k / 24
            bpy.ops.mesh.primitive_uv_sphere_add(radius=rr * 0.55, segments=10, ring_count=6,
                                                 location=(math.cos(a) * (r - rr * 0.75), math.sin(a) * (r - rr * 0.75), 0))
            g = bpy.context.active_object
            g.name = name + "_Grip"
            g.data.materials.append(rim_m)
            if flat and g.location.y < -r * 0.82:
                bpy.data.objects.remove(g, do_unlink=True)
                continue
            g.parent = root
    for k in range(spokes):
        a = 2 * math.pi * k / spokes + math.pi / 2 if spokes != 2 else math.pi * k   # 2-spoke: 3 and 9 o'clock
        end = Vector((math.cos(a) * (r - rr), math.sin(a) * (r - rr), 0.0))
        sp = smooth_tube(name + "_Spoke", [Vector((0, 0, -0.025 - dish)), end * 0.5 + Vector((0, 0, -0.01 - dish * 0.6)), end], rr * 0.45, spoke_m)
        sp.parent = root
    bpy.ops.mesh.primitive_cylinder_add(radius=0.045, depth=0.05, vertices=32, location=(0, 0, -0.03 - dish))
    hub = bpy.context.active_object
    hub.name = name + "_Hub"
    hub.data.materials.append(spoke_m)
    bpy.ops.object.shade_smooth()
    mod = hub.modifiers.new("Bevel", "BEVEL")
    mod.width = 0.008
    mod.segments = 3
    hub.parent = root
    # centre cap: navy enamel badge with the maker's mark (fictional Blue Coast emblem)
    bpy.ops.mesh.primitive_cylinder_add(radius=0.036, depth=0.004, vertices=48, location=(0, 0, -0.004 - dish))
    cap = bpy.context.active_object
    cap.name = name + "_Badge"
    cap.data.materials.append(_plain("M_WheelBadge", (0.01, 0.04, 0.16), 0.25))
    bpy.ops.object.shade_smooth()
    cap.parent = root
    bpy.ops.mesh.primitive_torus_add(major_radius=0.036, minor_radius=0.003, major_segments=48, minor_segments=8, location=(0, 0, -0.002 - dish))
    ring = bpy.context.active_object
    ring.name = name + "_BadgeRing"
    ring.data.materials.append(spoke_m)
    ring.parent = root
    for txt, yoff, sz in (("BC", 0.004, 0.026), ("BLUE COAST", -0.019, 0.0075)):
        lg = dial_text(name + "_Logo", txt, Vector((yoff, 0, -dish)), (0, 0, -math.pi / 2), sz, _plain("M_WheelLogo", (0.85, 0.7, 0.35), 0.3))
        lg.parent = root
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


GAUGE_KINDS = ("SPEED", "RPM", "TRIM", "TEMP", "FUEL", "VOLT")


def gauge(name, centre, tilt_deg, radius, kind, mats):
    """Analogue gauge on a dash face tilted back by tilt_deg: stainless bezel, black dial, white tick marks and
    numerals band, red zone, domed glass. The needle is a separate part the game moves (SOCKET_Gauge_* marks the
    pivot, _N the face normal, _U the dial's 12 o'clock)."""
    a = math.radians(tilt_deg)
    n = Vector((-math.cos(a), 0.0, math.sin(a)))     # out of the dash, toward the driver
    u = Vector((math.sin(a), 0.0, math.cos(a)))      # dial 12 o'clock
    r_ = u.cross(n)                                  # dial 3 o'clock (driver's right)
    c = Vector(centre)
    rot = Matrix((r_, u, n)).transposed().to_quaternion().to_euler()
    dial_c = HELM.get("dial", (0.008, 0.008, 0.01))
    light_dial = sum(dial_c) > 1.5
    blk = mats.get("gauge_face") or _plain("M_GaugeFace_%d" % int(sum(dial_c) * 100), dial_c, 0.4)
    ink_c = (0.02, 0.02, 0.025) if light_dial else (0.9, 0.9, 0.88)
    wht = mats.get("gauge_ink") or _plain("M_GaugeInk_%d" % light_dial, ink_c, 0.5, emit=0.0 if light_dial else 0.6)
    red = mats.get("gauge_red") or _plain("M_GaugeRed", (0.8, 0.03, 0.02), 0.5, emit=0.6)
    glass = mats.get("glass")
    # bezel and dial
    bpy.ops.mesh.primitive_torus_add(major_radius=radius, minor_radius=radius * 0.1, major_segments=48, minor_segments=10, location=c + n * 0.004)
    bz = bpy.context.active_object
    bz.name = name + "_Bezel"
    bz.rotation_euler = rot
    bez = HELM.get("bezel", "stainless")
    bz.data.materials.append(mats["stainless"] if bez == "stainless" else _plain("M_Bezel_" + bez, (0.75, 0.55, 0.2) if bez == "gold" else (0.02, 0.02, 0.02), 0.25))
    if bez == "gold":
        bz.data.materials[0].node_tree.nodes["Principled BSDF"].inputs["Metallic"].default_value = 1.0
    bpy.ops.object.shade_smooth()
    bpy.ops.mesh.primitive_cylinder_add(radius=radius * 0.97, depth=0.014, vertices=48, location=c - n * 0.004)
    face = bpy.context.active_object
    face.name = name + "_Dial"
    face.rotation_euler = rot
    face.data.materials.append(blk)
    # dial scale (the game's needle uses the same ranges): numbers at every major tick
    labels = GAUGE_LABELS[kind]
    nt = (len(labels) - 1) * 5 + 1
    for k in range(nt):
        ang = math.radians(-135 + 270 * k / (nt - 1))
        d = u * math.cos(ang) + r_ * math.sin(ang)
        major = k % 5 == 0
        ln = radius * (0.2 if major else 0.1)
        zone = (kind in ("RPM", "TEMP") and k >= nt - 5) or (kind in ("FUEL", "VOLT") and k <= 3)
        bpy.ops.mesh.primitive_cube_add(size=1, location=c + n * 0.0034 + d * (radius * 0.86 - ln / 2))
        tk = bpy.context.active_object
        tk.name = name + "_Tick"
        tk.scale = (radius * (0.035 if major else 0.018), ln, 0.0012)
        tk.rotation_euler = Matrix((d.cross(n), d, n)).transposed().to_quaternion().to_euler()
        tk.data.materials.append(red if zone else wht)
    # printed numbers inside the ticks, and the gauge title / units under the pivot
    for k, txt in enumerate(labels):
        if not txt:
            continue
        ang = math.radians(-135 + 270 * k / (len(labels) - 1))
        d = u * math.cos(ang) + r_ * math.sin(ang)
        dial_text(name + "_Num", txt, c + n * 0.0038 + d * radius * 0.56, rot, radius * 0.2, wht)
    dial_text(name + "_Title", GAUGE_TITLES[kind], c + n * 0.0038 - u * radius * 0.42, rot, radius * 0.13, wht)
    # domed glass lens
    if glass is not None:
        bpy.ops.mesh.primitive_uv_sphere_add(radius=radius * 2.0, segments=48, ring_count=24, location=c - n * radius * 1.76 + n * 0.004)   # lens sits 4 mm proud so it never touches the printing
        g = bpy.context.active_object
        g.name = name + "_Glass"
        g.scale = (1, 1, 1)
        g.rotation_euler = rot
        bpy.ops.object.mode_set(mode="EDIT")
        bm = bmesh.from_edit_mesh(g.data)
        bmesh.ops.delete(bm, geom=[v for v in bm.verts if v.co.z < radius * 1.76], context="VERTS")
        bmesh.update_edit_mesh(g.data)
        bpy.ops.object.mode_set(mode="OBJECT")
        g.data.materials.append(glass)
        bpy.ops.object.shade_smooth()
    GAUGE_MARKS.append((kind, c + n * 0.006, n, u, radius))
    return face


GAUGE_MARKS = []

# Dial scales: the game's needles (BoatPawn::UpdateHelmDetail) use the same full-scale values.
GAUGE_LABELS = {
    "SPEED": ["0", "15", "30", "45", "60", "75", "90"],            # knots, 0-90
    "RPM": ["0", "1", "2", "3", "4", "5", "6", "7", "8"],          # x1000 rpm, 0-8000
    "TRIM": ["DN", "", "", "", "UP"],
    "TEMP": ["C", "", "", "", "H"],
    "FUEL": ["E", "", "1/2", "", "F"],
    "VOLT": ["8", "", "12", "", "16"],
}
GAUGE_TITLES = {"SPEED": "KNOTS", "RPM": "RPM x1000", "TRIM": "TRIM", "TEMP": "TEMP", "FUEL": "FUEL", "VOLT": "VOLTS"}


def dial_text(name, txt, loc, rot, size, mat):
    """Flat printed text on a dial face, centred, reading toward the driver; converted to a mesh for export."""
    bpy.ops.object.text_add(location=loc)
    t = bpy.context.active_object
    t.name = name
    t.data.body = txt
    t.data.size = size
    t.data.align_x = "CENTER"
    t.data.align_y = "CENTER"
    t.data.extrude = 0.0002
    t.rotation_euler = rot
    t.data.materials.append(mat)
    bpy.ops.object.convert(target="MESH")
    return bpy.context.active_object


def _plain(name, rgb, rough, emit=0.0):
    if name in bpy.data.materials:
        return bpy.data.materials[name]
    m = bpy.data.materials.new(name)
    m.use_nodes = True
    b = m.node_tree.nodes["Principled BSDF"]
    b.inputs["Base Color"].default_value = (*rgb, 1)
    b.inputs["Roughness"].default_value = rough
    if emit:
        b.inputs["Emission Color"].default_value = (*rgb, 1)
        b.inputs["Emission Strength"].default_value = emit
    return m


def gauge_row(name, x, y_centre, z, tilt_deg, width, radius, mats, count=4):
    """A row of gauges centred on the dash: speedo and tacho in the middle (larger), trim / temp / fuel / volts outside."""
    order = {2: ["SPEED", "RPM"], 3: ["TRIM", "SPEED", "RPM"], 4: ["TRIM", "SPEED", "RPM", "TEMP"],
             5: ["TRIM", "SPEED", "RPM", "TEMP", "FUEL"], 6: ["VOLT", "TRIM", "SPEED", "RPM", "TEMP", "FUEL"]}
    count = max(2, min(count, 6))
    kinds = order[count]
    step = width / count
    for k, kind in enumerate(kinds):
        gy = y_centre + (k - (count - 1) / 2) * step
        big = kind in ("SPEED", "RPM")
        rr = min(radius * (1.0 if big else 0.75), step * 0.46)
        gauge(f"{name}_{kind}", (x, gy, z + (0.0 if big else -radius * 0.25)), tilt_deg, rr, kind, mats)
