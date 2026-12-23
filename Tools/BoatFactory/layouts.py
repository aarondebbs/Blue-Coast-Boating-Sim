"""One builder per boat type, so each catalog boat gets its own hull lines, deck and layout.

Types (BoatCatalog.cpp categories):
  Bowrider      open bow with wrap-round seating, split walk-through windshield, twin dash consoles
  Runabout      classic low varnished-wood runabout: long foredeck, low screen, two bench rows, inboards
  Offshore      go-fast: long, narrow, deep-V, sharp raked bow, flat sheer, low canopy, bolsters
  CenterConsole fishing console with T-top (boats.center_console)
  DayCruiser    cuddy cabin forward, high bow, wrap-round screen, helm + bench (Falcon-style)
  SportCruiser  open sport cruiser: long sun-pad foredeck, low screen, radar arch, swim platform, inboards
  CabinCruiser  tall topsides, deckhouse with windows, flybridge above ~13 m, inboards
  RIB           grey inflatable tubes round a deep-V hull, jockey console, A-frame
  JetBoat       flat-ish shallow hull, two bench rows, roll bar, jet nozzle, no outboards

Units metres, Blender axes X forward, Y left (port), Z up. Starboard is -Y.
Every builder makes the hull object "Hull" and one steering wheel "Wheel" (the game's eye socket uses it).
Returns (spec, has_outboards).
"""
import math

import bmesh
import bpy
from mathutils import Vector

import boats
import hull
import materials as M
import parts

HULLS = {
    "Bowrider":      dict(deadrise=19, cockpit=(0.05, 0.9), cockpit_depth=0.5, sheer_rise=0.12, rake=0.12, taper_start=0.45, flare=0.2, sheer_round=0.1, deck_crown=0.04, bow_power=0.95, keel_lift_start=0.5, keel_lift=0.5),
    "Runabout":      dict(deadrise=17, cockpit=(0.1, 0.56), cockpit_depth=0.45, sheer_rise=0.05, rake=0.17, taper_start=0.4, flare=0.12, transom_rake_deg=18, sheer_round=0.09, deck_crown=0.05, bow_power=0.9, keel_lift_start=0.52, keel_lift=0.5),
    # go-fast: long fine entry, low flat sheer, sharply raked stem far forward of the forefoot, crowned deck
    "Offshore":      dict(deadrise=24, cockpit=(0.15, 0.48), cockpit_depth=0.6, sheer_rise=0.07, rake=0.16, taper_start=0.36, flare=0.1,
                          strakes=3, transom_rake_deg=6, sheer_round=0.14, deck_crown=0.06, bow_power=0.85, keel_lift_start=0.52,
                          keel_lift=0.5, waterline_rise=0.03),
    "CenterConsole": dict(deadrise=23, cockpit=(0.04, 0.9), cockpit_depth=0.5, sheer_rise=0.14, rake=0.15, taper_start=0.42, flare=0.28,
                          sheer_round=0.1, deck_crown=0.03, bow_power=0.9, keel_lift_start=0.5, keel_lift=0.55),
    "DayCruiser":    dict(deadrise=21, cockpit=(0.05, 0.55), cockpit_depth=0.45, sheer_rise=0.16, rake=0.14, taper_start=0.45, flare=0.25, sheer_round=0.12, deck_crown=0.04, bow_power=0.95, keel_lift_start=0.5, keel_lift=0.55),
    "SportCruiser":  dict(deadrise=20, cockpit=(0.07, 0.5), cockpit_depth=0.4, sheer_rise=0.08, rake=0.16, taper_start=0.42, flare=0.2, sheer_round=0.14, deck_crown=0.04, bow_power=1.0, keel_lift_start=0.5, keel_lift=0.5),
    "CabinCruiser":  dict(deadrise=16, cockpit=(0.04, 0.3), cockpit_depth=0.35, sheer_rise=0.18, rake=0.1, taper_start=0.5, flare=0.3, sheer_round=0.14, deck_crown=0.03, bow_power=0.9),
    "RIB":           dict(deadrise=24, cockpit=(0.04, 0.93), cockpit_depth=0.55, sheer_rise=0.05, rake=0.12, taper_start=0.45, sheer_round=0.05, bow_power=0.9),
    "JetBoat":       dict(deadrise=12, cockpit=(0.06, 0.82), cockpit_depth=0.5, sheer_rise=0.06, rake=0.1, taper_start=0.5, strakes=1, sheer_round=0.09, deck_crown=0.04, bow_power=0.85),
}
# classic Mediterranean single-outboard sport boat: very long fine pointed foredeck, low flat sheer with a crisp
# hull-to-deck edge, small sunken cockpit set well aft, deep-V with strakes, notched transom for the jack plate
HULLS["SportClassic"] = dict(deadrise=24, cockpit=(0.13, 0.41), cockpit_depth=0.58, sheer_rise=0.0, rake=0.22, taper_start=0.24,
                             flare=0.04, strakes=2, transom_rake_deg=10, sheer_round=0.03, deck_crown=0.1, bow_power=1.15,
                             keel_lift_start=0.6, keel_lift=0.5, waterline_rise=0.02)
INBOARD_TYPES = ("Runabout", "SportCruiser", "CabinCruiser", "JetBoat")


# ------------------------------------------------------------------ shared pieces

def srgb(hexstr):
    """'RRGGBB' (sRGB, as a designer picks it) -> linear RGB for the materials."""
    c = [int(hexstr[i:i + 2], 16) / 255.0 for i in (0, 2, 4)]
    return tuple(v / 12.92 if v <= 0.04045 else ((v + 0.055) / 1.055) ** 2.4 for v in c)


def upholstery(mats, hexstr, insert_hex=None):
    """Seat colour for this boat. The material name carries the colour (M_Vinyl_RRGGBB) so the game can rebuild it."""
    mats = dict(mats)
    mats["vinyl"] = M.vinyl("M_Vinyl_" + hexstr, srgb(hexstr))
    if insert_hex:
        mats["accent"] = M.vinyl("M_Vinyl_" + insert_hex, srgb(insert_hex))
    return mats


def teak():
    return M.painted_metal("M_Teak", srgb("8A5A32"), 0.45)


def _hull(cat, L, B, H, mats, deck_mat=None, **over):
    spec = hull.HullSpec(L, B, H, **dict(HULLS[cat], **over))
    hob = hull.build_hull(spec, "Hull")
    for k in ("paint", "bottom", "deck", "boot"):
        hob.data.materials.append(deck_mat if (k == "deck" and deck_mat) else mats[k])
    return spec


def deckhouse(name, spec, t0, t1, h, mat, inset=0.12, front_drop=0.45, top_taper=0.8, z_from=None, z_to=None, grow=0.0):
    """Lofted cabin / canopy sitting on the deck between hull stations t0 (aft) and t1 (fwd).
    The roof slopes down toward the bow by front_drop * h. z_from/z_to (fractions of the height) cut a band,
    used for the dark window strip; grow widens it slightly so it sits proud of the cabin side."""
    bm = bmesh.new()
    rings = []
    n = 10
    base_top = spec.sheer_z(t0) + h
    for i in range(n + 1):
        t = t0 + (t1 - t0) * i / n
        w = max(spec.gunwale_y(t) - inset, 0.06) + grow
        z0 = spec.sheer_z(t) - 0.04
        z1 = max(base_top - front_drop * h * (i / n) ** 1.5, z0 + 0.12)
        if z_from is not None:
            z0, z1 = z0 + (z1 - z0) * z_from, z0 + (z1 - z0) * z_to
        wt = w * (top_taper if z_from is None else 1.0)
        x = spec.x(t)
        sec = [(x, -w, z0), (x, w, z0), (x, w, z0 + (z1 - z0) * 0.7), (x, wt, z1), (x, -wt, z1), (x, -w, z0 + (z1 - z0) * 0.7)]
        rings.append([bm.verts.new(p) for p in sec])
    for a, b in zip(rings, rings[1:]):
        for k in range(6):
            bm.faces.new((a[k], a[(k + 1) % 6], b[(k + 1) % 6], b[k]))
    bm.faces.new(rings[0][::-1])
    bm.faces.new(rings[-1])
    bmesh.ops.recalc_face_normals(bm, faces=bm.faces)
    ob = parts._obj(name, bm, [mat])
    bv = ob.modifiers.new("Bevel", "BEVEL")
    bv.width = 0.03
    bv.segments = 3
    bv.limit_method = "ANGLE"
    sub = ob.modifiers.new("Sub", "SUBSURF")
    sub.levels = 2
    for f in ob.data.polygons:
        f.use_smooth = True
    return ob


def windows(name, spec, t0, t1, h, tint, **kw):
    return deckhouse(name, spec, t0 + 0.01, t1 - 0.02, h, tint, z_from=0.42, z_to=0.78, grow=0.012, top_taper=1.0, **kw)


def rail(spec, t_from, t_to, height, mat, name="BowRail", stanchions=4):
    for side in (1, -1):
        pts = []
        for k in range(8):
            t = t_from + (t_to - t_from) * k / 7
            pts.append(Vector((spec.x(t), side * (spec.gunwale_y(t) + 0.02), spec.sheer_z(t) + height)))
        tip = 0.995
        parts.smooth_tube(name, pts + [Vector((spec.x(tip) - 0.06, 0, spec.sheer_z(tip) + height))], 0.014, mat)
        for k in range(stanchions):
            t = t_from + (t_to - t_from) * k / max(stanchions - 1, 1) * 0.95
            y = side * (spec.gunwale_y(t) + 0.02)
            parts.tube_path("Stanchion", [(spec.x(t), y, spec.sheer_z(t)), (spec.x(t), y, spec.sheer_z(t) + height)], 0.011, mat)


def cleats(spec, mats, ts=(0.04, 0.5, 0.93)):
    for t in ts:
        for side in (1, -1):
            c = parts.cleat("Cleat", mats["stainless"])
            c.location = (spec.x(t), side * (spec.gunwale_y(t) + spec.half_beam(t)) / 2, spec.sheer_z(t) + 0.005)


def helm_extras(name, x, y, floor, dash_h, dash_w, mats):
    """Small helm detail: rocker-switch bank with indicator LEDs, ignition key with kill-cord lanyard, compass on the
    dash top, horn button and two cup holders."""
    blk = parts._plain("M_SwitchBody", (0.015, 0.015, 0.017), 0.5)
    led = parts._plain("M_SwitchLED", (0.1, 0.6, 1.0), 0.3, emit=4.0)
    side = 1 if y <= 0 else -1                      # toward the boat's centre line
    zt = floor + dash_h                             # flat top of the console
    # switch panel on the console top, inboard of the compass, tilted up toward the driver
    px, py = x - 0.16, y + side * min(0.2, dash_w * 0.5 - 0.12)
    panel = parts.rounded_box(name + "SwitchPanel", (0.09, 0.22, 0.02), parts._plain("M_SwitchPanel", (0.04, 0.04, 0.045), 0.35), 0.005, 2, (px, py, zt + 0.01))
    for k in range(6):
        yy = py + (k - 2.5) * 0.034
        sw = parts.rounded_box(name + "Rocker", (0.034, 0.022, 0.014), blk, 0.004, 2, (px, yy, zt + 0.024))
        sw.rotation_euler = (0, math.radians(8 if k % 2 else -8), 0)
        parts.rounded_box(name + "RockerLED", (0.006, 0.008, 0.004), led, 0.001, 1, (px + 0.025, yy, zt + 0.022))
    # ignition on the other side: chrome bezel, key and the coiled red kill cord hanging from it
    ix, iy, iz = x - 0.16, y - side * min(0.2, dash_w * 0.5 - 0.12), zt + 0.006
    bpy.ops.mesh.primitive_cylinder_add(radius=0.02, depth=0.012, vertices=24, location=(ix, iy, iz))
    bpy.context.active_object.data.materials.append(mats["stainless"])
    parts.rounded_box(name + "Key", (0.012, 0.006, 0.04), parts._plain("M_KeyFob", (0.02, 0.02, 0.02), 0.6), 0.003, 1, (ix, iy, iz + 0.025))
    red = parts._plain("M_Lanyard", (0.6, 0.02, 0.02), 0.5)
    pts = [Vector((ix, iy, iz + 0.02))]
    for k in range(1, 26):
        a = k * 0.9
        pts.append(Vector((ix - 0.012 - k * 0.006, iy + math.cos(a) * 0.012, iz + 0.01 - k * 0.012 + math.sin(a) * 0.012)))
    parts.smooth_tube(name + "KillCord", pts, 0.0025, red)
    # horn button
    bpy.ops.mesh.primitive_cylinder_add(radius=0.012, depth=0.01, vertices=20, location=(ix + 0.05, iy, zt + 0.005))
    bpy.context.active_object.data.materials.append(parts._plain("M_Horn", (0.5, 0.02, 0.02), 0.3))
    # compass in a binnacle on the dash top
    bpy.ops.mesh.primitive_cylinder_add(radius=0.05, depth=0.03, vertices=32, location=(x - 0.12, y, floor + dash_h + 0.015))
    bpy.context.active_object.data.materials.append(parts._plain("M_Binnacle", (0.01, 0.01, 0.012), 0.4))
    bpy.ops.mesh.primitive_uv_sphere_add(radius=0.045, segments=24, ring_count=12, location=(x - 0.12, y, floor + dash_h + 0.03))
    dome = bpy.context.active_object
    dome.scale = (1, 1, 0.55)
    dome.data.materials.append(mats.get("glass") or parts._plain("M_CompassGlass", (0.6, 0.65, 0.7), 0.05))
    # cup holders
    for k in range(2):
        bpy.ops.mesh.primitive_cylinder_add(radius=0.042, depth=0.006, vertices=28,
                                            location=(x + 0.12, y + (k - 0.5) * 0.12, floor + dash_h + 0.002))
        bpy.context.active_object.data.materials.append(mats["stainless"])


def helm(spec, t, y, mats, style="sport3", dash_w=0.6, dash_h=0.75, seat_style="bucket", seat_w=0.62, name="Helm", dash_mat=None):
    """Dash console with wheel and gauges at station t, offset y (starboard is negative); helm seat behind it."""
    floor = spec.sole_z(t)
    x = spec.x(t)
    # keep the console inside the hull (narrow forward cockpits, e.g. classic runabouts)
    room = min(spec.inner_half_width(t, floor + 0.02), spec.inner_half_width(t, floor + dash_h))
    if abs(y) + dash_w / 2 > room:
        dash_w = max(min(dash_w, 2 * room), 0.3)
        y = math.copysign(max(room - dash_w / 2, 0.0), y) if y else 0.0
    dash = parts.rounded_box(name + "Dash", (0.5, dash_w, dash_h), dash_mat or mats["white"], 0.12, 6, (x, y, floor + dash_h / 2))
    face_m = parts._plain("M_DashFace_%s" % parts.HELM["wheel"], parts.HELM["face"], 0.45) if parts.HELM else mats["dash"]
    face = parts.rounded_box(name + "Face", (0.03, dash_w * 0.85, 0.26), face_m, 0.01, 2, (x - 0.29, y, floor + dash_h - 0.16))
    if parts.HELM:   # the boat's own accent pin-stripe along the top of the console
        stripe = parts.rounded_box(name + "Stripe", (0.51, dash_w + 0.004, 0.025), parts._plain("M_DashAccent_%s" % parts.HELM["wheel"], parts.HELM["accent"], 0.3),
                                   0.01, 2, (x, y, floor + dash_h - 0.06))
    face.rotation_euler = (0, math.radians(20), 0)      # leans back, facing up toward the driver
    if not parts.GAUGE_MARKS:      # the first helm built is the one the game animates
        parts.gauge_row(name + "Gauge", x - 0.29 - 0.94 * 0.019, y, floor + dash_h - 0.16 + 0.342 * 0.019, 20, dash_w * 0.8, 0.05, mats,
                        count=4 if dash_w >= 0.55 else (3 if dash_w >= 0.4 else 2))
    helm_extras(name, x, y, floor, dash_h, dash_w, mats)
    wh = parts.steering_wheel("Wheel", style, mats)
    wh.location = (x - 0.36, y, floor + dash_h - 0.2)
    wh.rotation_euler = (0, math.radians(-62), 0)
    # throttle binnacle on the inboard side of the wheel
    parts.smooth_tube("Throttle", [Vector((x - 0.25, y + (0.25 if y <= 0 else -0.25), floor + dash_h - 0.05)),
                                   Vector((x - 0.36, y + (0.25 if y <= 0 else -0.25), floor + dash_h + 0.08))], 0.009, mats["stainless"])
    ts = t - 1.0 / spec.L
    seat_room = min(spec.inner_half_width(ts, spec.sole_z(ts) + 0.02), spec.inner_half_width(ts, spec.sole_z(ts) + 0.5))
    sy = y
    if abs(y) + seat_w / 2 > seat_room:
        seat_w = max(min(seat_w, 2 * seat_room), 0.4)
        sy = math.copysign(max(seat_room - seat_w / 2, 0.0), y) if y else 0.0
    st = parts.seat(name + "Seat", seat_w, 0.55, 0.5, mats, style=seat_style)
    st.location = (x - 1.0, sy, floor)
    return x, floor + dash_h


def bench(spec, t, mats, name="Bench", frac=1.7, depth=0.5, height=0.45, back=True, rot=0.0):
    z = spec.sole_z(t) + 0.02
    width = min(spec.gunwale_y(t) * frac, 2 * min(spec.inner_half_width(t - depth / 2 / spec.L, z), spec.inner_half_width(t + depth / 2 / spec.L, z)))
    b = parts.seat(name, width, depth, height, mats, style="bench", back=back)
    b.location = (spec.x(t), 0, spec.sole_z(t))
    b.rotation_euler = (0, 0, rot)
    return b


def side_bench(spec, t0, t1, mats, name="SideBench"):
    """Upholstered seats along both cockpit sides between t0 and t1 (bow U-lounge, cockpit L-seats).
    Each bench follows the hull side (angled in toward the bow) so its ends never poke through the topsides."""
    for side in (1, -1):
        x0, x1 = spec.x(t0), spec.x(t1)
        # outer face of the seat base must stay inside the hull at the sole (flared topsides narrow down there)
        def fit(t):
            z = spec.sole_z(t) + 0.02
            return min(spec.gunwale_y(t) - 0.26, spec.inner_half_width(t, z) - 0.23, spec.inner_half_width(t, z + 0.42) - 0.23)
        while fit(t1) < 0.3 and t1 > t0 + 0.06:   # bow too narrow for the forward end: stop where there is room
            t1 -= 0.005
        x1 = spec.x(t1)
        y0, y1 = fit(t0), fit(t1)
        # straight bench: its line must clear the hull all along (curved hull side bulges in between the ends)
        for k in range(1, 8):
            u = k / 8
            slack = fit(t0 + (t1 - t0) * u) - (y0 + (y1 - y0) * u)
            if slack < 0:
                y0 += slack
                y1 += slack
        length = math.hypot(x1 - x0, y1 - y0) * 0.94
        s = parts.seat(name, length, 0.42, 0.42, mats, style="bench", back=False)
        s.location = ((x0 + x1) / 2, side * (y0 + y1) / 2, max(spec.sole_z(t0), spec.sole_z(t1)))
        s.rotation_euler = (0, 0, math.pi / 2 + side * math.atan2(y1 - y0, x1 - x0))


def sunpad(spec, t0, t1, mats, z_lift=0.02, name="SunPad"):
    t = (t0 + t1) / 2
    w = 2 * min(spec.gunwale_y(t0), spec.gunwale_y(t1)) * 0.85
    l = abs(spec.x(t1) - spec.x(t0))
    z = max(spec.sheer_z(t0), spec.sheer_z(t1)) + z_lift
    parts.rounded_box(name, (l, w, 0.1), mats["vinyl"], 0.045, 5, (spec.x(t), 0, z + 0.05))
    parts.rounded_box(name + "Insert", (l * 0.85, w * 0.6, 0.02), mats["accent"], 0.008, 2, (spec.x(t), 0, z + 0.1))


def swim_platform(spec, mats, length=0.7, name="SwimPlatform"):
    x0 = spec.x(0)
    w = spec.gunwale_y(0.02) * 2
    z = spec.waterline_z(0) + 0.18
    parts.rounded_box(name, (length, w, 0.07), mats["deck"], 0.02, 3, (x0 - length / 2 + 0.05, 0, z))
    parts.tube_path("Ladder", [(x0 - length + 0.1, -w * 0.3, z), (x0 - length + 0.05, -w * 0.3, z - 0.6)], 0.012, mats["stainless"])


def inboard_running_gear(spec, engines, mats):
    """Shafts, struts and rudders for inboard boats; leaves Outboard{i}_Prop empties for the prop sockets."""
    spacing = min(0.9, spec.B * 0.36) if engines > 1 else 0.0
    x = spec.x(0.07)
    zk = spec.keel_z(0.07)
    for e in range(engines):
        y = (e - (engines - 1) / 2) * spacing
        zb = zk + abs(y) * math.tan(math.radians(spec.deadrise))
        hub = (x, y, zb - 0.2)
        parts.tube_path("Shaft", [(x + 1.2, y, zb + 0.02), hub], 0.022, mats["stainless"])
        parts.rounded_box("Strut", (0.06, 0.02, 0.22), mats["stainless"], 0.006, 2, (x + 0.18, y, zb - 0.09))
        parts.rounded_box("Rudder", (0.3, 0.02, 0.36), mats["stainless"], 0.01, 2, (x - 0.32, y, zb - 0.16))
        e_ = bpy.data.objects.new(f"Outboard{e}_Prop", None)
        bpy.context.scene.collection.objects.link(e_)
        e_.location = hub


def tint_mat():
    return M.painted_metal("M_WindowTint", (0.01, 0.012, 0.016), 0.05)


# ------------------------------------------------------------------ boat types

# Every bowrider gets its own character (they share the hull family, not the look).
BOWRIDERS = {
    #             windscreen   upholstery  insert     hull height  freeboard notes
    "Coastline23": dict(ws="split", vinyl="EDE6D6", insert="23324A", h=0.8, sole=None, rear="bench", stripe=True),
    "Ipanema25":  dict(ws="wrap", vinyl="1E2B45", insert="EDE6D6", h=0.8, sole="teak", rear="sunpad", stripe=False, closed=True),
    "Setouchi24": dict(ws="wrap", vinyl="5B6068", insert="2A2D31", h=0.8, sole=None, rear="bench", stripe=True, closed=True),
    "Corsa21":    dict(ws="wrap", vinyl="8E1B1B", insert="EDE6D6", h=0.76, sole="teak", rear="sunpad", stripe=True, closed=True),
    # Mediterranean / Maltese 18 ft speedboat: closed foredeck, tall flared bow for short steep chop, low wrap screen
    "Lampuka18":  dict(ws="wrap_low", vinyl="EDE6D6", insert="1E3A6B", h=0.86, sole=None, rear="bench", stripe=True, closed=True,
                       hull=dict(sheer_rise=0.24, flare=0.38, deadrise=21, bow_power=0.85)),
    "Thames18":   dict(ws="split_small", vinyl="D9D3C5", insert="5B6068", h=0.8, sole=None, rear="bench", stripe=False),
}


def bowrider(L, B, H, mats, variant=None, **kw):
    v = BOWRIDERS.get(variant, BOWRIDERS["Coastline23"])
    mats = upholstery(mats, v["vinyl"], v["insert"])
    deck = teak() if v["sole"] == "teak" else None
    closed = v.get("closed", False)   # closed-bow sport boat: foredeck over the bow, cockpit behind the screen
    over = dict(cockpit=(0.05, 0.6), sheer_rise=0.16) if closed else {}
    over.update(v.get("hull", {}))
    if closed:
        deck = None    # moulded white foredeck (teak stays on the cockpit sole only on open boats)
    spec = _hull("Bowrider", L, B, H * v["h"], mats, deck_mat=deck, cockpit_depth=0.55, **over)
    tw = 0.56
    hw = spec.gunwale_y(tw)
    zs = spec.sheer_z(tw) - 0.02
    if v["ws"] in ("split", "split_small"):
        # split windshield: walk-through gap in the middle to the bow lounge
        hgt = 0.42 if v["ws"] == "split" else 0.32
        for side in (1, -1):
            ws = parts.windshield("Windshield", hw * 0.42, hgt, 38, 0.06, mats)
            ws.location = (spec.x(tw), side * hw * 0.5, zs)
    else:
        # one-piece wrap-round screen with a centre walk-through door
        hgt = 0.36 if v["ws"] == "wrap" else 0.26
        ws = parts.windshield("Windshield", hw * 0.95, hgt, 50 if v["ws"] == "wrap_low" else 42, 0.32, mats)
        ws.location = (spec.x(tw), 0, zs)
    helm(spec, tw - 0.03, -hw * 0.5, mats, style="racing" if variant in ("Corsa21", "Setouchi24") else "sport3",
         dash_w=hw * 0.8, dash_h=0.7, dash_mat=mats["carbon"] if variant == "Corsa21" else None)
    parts.rounded_box("PassengerDash", (0.45, hw * 0.8, 0.66), mats["white"], 0.1, 5, (spec.x(tw - 0.03), hw * 0.5, spec.sole_z(tw - 0.03) + 0.33))
    ps = parts.seat("PassengerSeat", 0.6, 0.55, 0.5, mats, style="bucket")
    ps.location = (spec.x(tw - 0.03) - 1.0, hw * 0.5, spec.sole_z(tw - 0.03))
    if closed:
        # clean foredeck: smoked hatch over the bow locker, stainless grab rails
        t = 0.74
        hatch = parts.rounded_box("ForeHatch", (0.55, 0.5, 0.03), tint_mat(), 0.02, 3, (spec.x(t), 0, spec.sheer_z(t) + spec.B * spec.deck_crown + 0.01))
        hatch.rotation_euler = (0, math.radians(-4), 0)
    else:
        side_bench(spec, 0.66, 0.86, mats, "BowLounge")          # wrap-round bow seating
    side_bench(spec, 0.14, 0.24, mats, "CockpitSide")
    if v["rear"] == "sunpad":
        bench(spec, 0.13, mats, "RearBench", frac=1.75, back=False)
        sunpad(spec, 0.0, 0.11, mats, z_lift=-0.06, name="AftSunPad")
    else:
        bench(spec, 0.12, mats, "RearBench", frac=1.75)
        sunpad(spec, 0.0, 0.07, mats, z_lift=-0.12, name="AftSunPad")
    if v["stripe"]:
        hull_stripe(spec, "Stripe", mats["accent"], t0=0.05, t1=0.8, z_off=0.1, height=0.07, sweep=0.15)
    if L >= 6.0:
        rail(spec, 0.74, 0.99, 0.32, mats["stainless"], stanchions=3)
    cleats(spec, mats)
    spec.mats = mats
    return spec


def runabout(L, B, H, mats, variant=None, **kw):
    """Classic varnished-mahogany runabout: wooden topsides and decks, tan leather, chrome stem band and fittings."""
    wood = M.painted_metal("M_Mahogany", (0.22, 0.06, 0.02), 0.12)
    mats = upholstery(mats, "C9A57A", "8A5A32")
    mats = dict(mats, paint=wood)
    spec = _hull("Runabout", L, B, H * 0.9, mats, deck_mat=wood)
    # chrome stem band down the bow
    zs, zk = spec.sheer_z(0.998), spec.keel_z(0.998)
    rk = spec.L * spec.rake
    parts.tube_path("StemBand", [(spec.x(0.998) - rk * f, 0.0, zs - (zs - spec.waterline_z(1.0)) * f) for f in (0.0, 0.33, 0.66, 1.0)], 0.018, mats["stainless"])
    # varnished foredeck planking with pale caulking lines
    for t0, t1 in ((0.56, 0.99),):
        n = 7
        for k in range(n):
            y = (k - (n - 1) / 2) * spec.gunwale_y(0.6) * 2 / n
            pts = []
            for j in range(9):
                t = t0 + (t1 - t0) * j / 8
                if abs(y) > spec.gunwale_y(t):
                    break
                pts.append((spec.x(t), y, spec.sheer_z(t) + 0.012 + 0.04 * (1 - (y / max(spec.gunwale_y(t), 0.01)) ** 2)))
            if len(pts) > 1:
                parts.tube_path("Caulk", pts, 0.004, mats["white"])
    tw = 0.58
    hw = spec.gunwale_y(tw)
    ws = parts.windshield("Windshield", hw * 0.92, 0.3, 30, 0.18, mats)
    ws.location = (spec.x(tw), 0, spec.sheer_z(tw) + 0.06)
    helm(spec, tw - 0.03, -hw * 0.45, mats, style="classic_wood", dash_w=hw * 1.8, dash_h=0.6, seat_style="bench", seat_w=hw * 1.7)
    bench(spec, 0.3, mats, "RearBench", frac=1.75)
    # engine hatch: raised wooden sun deck over the inboards, with a chrome flagpole
    parts.rounded_box("EngineHatch", (abs(spec.x(0.2) - spec.x(0.02)), spec.gunwale_y(0.1) * 1.9, 0.12), wood, 0.04, 4,
                      (spec.x(0.11), 0, spec.sheer_z(0.1) + 0.04))
    sunpad(spec, 0.03, 0.18, mats, z_lift=0.1, name="HatchPad")
    parts.tube_path("Flagpole", [(spec.x(0.0) + 0.1, 0, spec.sheer_z(0.0) + 0.1), (spec.x(0.0) - 0.05, 0, spec.sheer_z(0.0) + 0.9)], 0.01, mats["stainless"])
    for t in (0.7, 0.85):  # chrome deck vents
        parts.rounded_box("Vent", (0.16, 0.06, 0.05), mats["stainless"], 0.02, 3, (spec.x(t), 0, spec.sheer_z(t) + 0.06))
    cleats(spec, mats, ts=(0.03, 0.95))
    spec.mats = mats
    return spec


def canopy(name, x0, x1, width, base_z, height, mat, peak=0.35, n=16, m=24):
    """Smooth bubble canopy (go-fast cockpit cover): superellipse sections lofted from x0 (aft) to x1 (fwd)."""
    bm = bmesh.new()
    rings = []
    for i in range(n + 1):
        u = i / n
        # height peaks at 'peak' and tapers to a point forward, a short round-off aft
        hu = (u / peak) ** 0.5 if u < peak else (1 - (u - peak) / (1 - peak)) ** 0.7
        hu = max(hu, 0.04)
        wu = max(math.sin(math.pi * min(u * 0.5 + 0.5 * u ** 0.6, 1.0)) ** 0.35, 0.05) if u > 0 else 0.6
        x = x0 + (x1 - x0) * u
        ring = []
        for k in range(m):
            a = 2 * math.pi * k / m
            c, si = math.cos(a), math.sin(a)
            y = width / 2 * wu * math.copysign(abs(c) ** 0.6, c)
            z = base_z + height * hu * max(si, 0.0) ** 0.8
            ring.append(bm.verts.new((x, y, z)))
        rings.append(ring)
    for r0, r1 in zip(rings, rings[1:]):
        for k in range(m):
            bm.faces.new((r0[k], r0[(k + 1) % m], r1[(k + 1) % m], r1[k]))
    for ring in (rings[0], rings[-1]):
        c = bm.verts.new((sum(v.co.x for v in ring) / m, 0, base_z + 0.01))
        for k in range(m):
            try:
                bm.faces.new((ring[k], ring[(k + 1) % m], c))
            except ValueError:
                pass
    bmesh.ops.recalc_face_normals(bm, faces=bm.faces)
    ob = parts._obj(name, bm, [mat])
    for f in ob.data.polygons:
        f.use_smooth = True
    sub = ob.modifiers.new("Sub", "SUBSURF")
    sub.levels = 2
    return ob


def hull_stripe(spec, name, mat, t0=0.06, t1=0.74, z_off=0.18, height=0.09, sweep=0.22):
    """Vinyl graphic along both topsides: a band that sweeps up toward the bow (racing graphics)."""
    for side in (1, -1):
        bm = bmesh.new()
        top, bot = [], []
        for k in range(17):
            t = t0 + (t1 - t0) * k / 16
            y = side * (spec.half_beam(t) + 0.005)
            if abs(y) < 0.05:
                continue
            zc = spec.sheer_z(t) - spec.sheer_round - z_off + sweep * (k / 16) ** 2
            hh = height * (1 - 0.7 * (k / 16) ** 3)
            top.append(bm.verts.new((spec.x(t), y, zc + hh / 2)))
            bot.append(bm.verts.new((spec.x(t), y, zc - hh / 2)))
        for k in range(len(top) - 1):
            f = bm.faces.new((bot[k], bot[k + 1], top[k + 1], top[k]) if side > 0 else (top[k], top[k + 1], bot[k + 1], bot[k]))
        parts._obj(name, bm, [mat])


GOFASTS = {
    #                rows of bolsters  upholstery  insert     stripe colour   hardtop
    "Stormline39":   dict(rows=2, vinyl="ECE7DC", insert="1F1F22", hardtop=False),
    "Lightning26":   dict(rows=1, vinyl="1F1F22", insert="C9372C", hardtop=False),
    "Vortex32":      dict(rows=2, vinyl="DDDDDD", insert="2B4E8C", hardtop=False),
    "Interceptor44": dict(rows=3, vinyl="2A2D31", insert="D9B44A", hardtop=True),
    # Xlokk Marine: Maltese offshore race boats
    "Xlokk26":       dict(rows=1, vinyl="ECE7DC", insert="1E3A6B", hardtop=False),
    "Xlokk30":       dict(rows=2, vinyl="1F1F22", insert="C9372C", hardtop=False),
    "Xlokk35":       dict(rows=2, vinyl="ECE7DC", insert="1E3A6B", hardtop=False),
    "Xlokk40":       dict(rows=3, vinyl="2A2D31", insert="D9B44A", hardtop=False),
    "Xlokk45":       dict(rows=3, vinyl="1F1F22", insert="C9372C", hardtop=False),
}


def offshore(L, B, H, mats, variant=None, **kw):
    """Offshore go-fast: deep-V hull with real freeboard, long foredeck over a cuddy, low wrap-round tinted screen,
    rows of stand-up bolsters behind a carbon dash, sun pad over the engine hatch with deck vents."""
    v = GOFASTS.get(variant, GOFASTS["Stormline39"])
    mats = upholstery(mats, v["vinyl"], v["insert"])
    spec = _hull("Offshore", L, B, H, mats)
    tint = M.glass("M_CanopyTint", (0.02, 0.03, 0.05))
    tc = 0.46                       # front of the cockpit
    hw = spec.gunwale_y(tc)
    floor = spec.sole_z(tc - 0.03)
    xd = spec.x(tc - 0.03)
    zs = spec.sheer_z(tc)
    # foredeck: cuddy hatch, flush deck light, grab rails, pop-up cleats
    parts.rounded_box("DeckHatch", (0.62, 0.55, 0.04), tint, 0.05, 4, (spec.x(0.7), 0, spec.sheer_z(0.7) + spec.B * spec.deck_crown + 0.01))
    for side in (1, -1):
        y = side * spec.gunwale_y(0.62) * 0.7
        parts.tube_path("GrabRail", [(spec.x(0.6), y, spec.sheer_z(0.6) + 0.06), (spec.x(0.62), y, spec.sheer_z(0.62) + 0.14),
                                     (spec.x(0.74), y * 0.85, spec.sheer_z(0.74) + 0.14), (spec.x(0.76), y * 0.85, spec.sheer_z(0.76) + 0.06)], 0.013, mats["stainless"])
    # low wrap-round tinted screen on a moulded coaming
    parts.rounded_box("ScreenCoaming", (0.5, hw * 2.0, 0.12), mats["paint"], 0.06, 5, (spec.x(tc) + 0.1, 0, zs + 0.06))
    ws = parts.windshield("Windshield", hw * 1.0, 0.3, 58, 0.45, dict(mats, glass=tint))
    ws.location = (spec.x(tc) + 0.15, 0, zs + 0.1)
    # carbon dash: gauges, two screens, throttles, wheel to starboard
    parts.rounded_box("Dash", (0.5, hw * 1.85, 0.8), mats["carbon"], 0.1, 6, (xd, 0, floor + 0.4))
    pod = parts.rounded_box("GaugePod", (0.06, hw * 1.6, 0.3), mats["dash"], 0.03, 3, (xd - 0.27, 0, floor + 0.66))
    pod.rotation_euler = (0, math.radians(25), 0)
    parts.gauge_row("PodGauge", xd - 0.305, 0.0, floor + 0.68, 25, hw * 1.4, 0.045, mats, count=6)
    for side in (1, -1):
        sc = parts.rounded_box("Screen", (0.02, 0.32, 0.2), tint, 0.01, 2, (xd - 0.29, side * hw * 0.55, floor + 0.54))
        sc.rotation_euler = (0, math.radians(25), 0)
    parts.tube_path("DashGrab", [(xd - 0.3, -hw * 0.8, floor + 0.84), (xd - 0.36, -hw * 0.8, floor + 0.92), (xd - 0.36, hw * 0.8, floor + 0.92),
                                 (xd - 0.3, hw * 0.8, floor + 0.84)], 0.014, mats["stainless"])
    wh = parts.steering_wheel("Wheel", "racing", mats)
    wh.location = (xd - 0.43, -hw * 0.45, floor + 0.66)
    wh.rotation_euler = (0, math.radians(-62), 0)
    for side in (1, -1):
        parts.smooth_tube("Throttle", [Vector((xd - 0.3, side * 0.05 - hw * 0.05, floor + 0.82)), Vector((xd - 0.43, side * 0.05 - hw * 0.05, floor + 0.94))], 0.012, mats["stainless"])
    # rows of stand-up bolsters
    for row in range(v["rows"]):
        dx = 0.95 + row * 0.85
        for side in (1, -1):
            st = parts.seat(f"Bolster{row}", hw * 0.78, 0.6, 0.68, mats, style="bucket")
            st.location = (xd - dx, side * hw * 0.46, floor)
    t_aft = (spec.x(0) + 0.0)
    x_lounge = xd - 0.95 - v["rows"] * 0.85 - 0.3
    tl = max((x_lounge + spec.L / 2) / spec.L, 0.12)
    bench(spec, tl, mats, "RearLounge", frac=1.85, depth=0.6, height=0.42)
    # engine hatch sun pad with deck vents either side
    tsp0, tsp1 = 0.015, max(tl - 0.06, 0.05)
    sunpad(spec, tsp0, tsp1, mats, z_lift=0.0, name="EngineHatchPad")
    for side in (1, -1):
        for k in range(3):
            parts.rounded_box("DeckVent", (0.22, 0.05, 0.03), mats["dash"], 0.01, 2,
                              (spec.x((tsp0 + tsp1) / 2) - 0.3 + k * 0.3, side * spec.gunwale_y(0.05) * 0.86, spec.sheer_z(0.05) + 0.02))
    if v["hardtop"]:
        # carbon hardtop over the bolsters on two raked struts each side
        xa, xf = xd - 0.95 - (v["rows"] - 1) * 0.85 - 0.3, xd - 0.25
        ztop = floor + 1.95
        parts.rounded_box("Hardtop", (xa - xf if xa > xf else xf - xa + 0.4, hw * 1.95, 0.06), mats["carbon"], 0.03, 4, ((xa + xf) / 2, 0, ztop))
        for side in (1, -1):
            for xx in (xa + 0.1, xf - 0.1):
                parts.tube_path("HardtopStrut", [(xx, side * hw * 0.92, zs), (xx + 0.12, side * hw * 0.9, ztop)], 0.03, mats["carbon"])
    hull_stripe(spec, "Stripe", mats["accent"], t0=0.05, t1=0.8, z_off=0.16, height=0.1, sweep=0.18)
    hull_stripe(spec, "StripeThin", mats["white"], t0=0.05, t1=0.8, z_off=0.3, height=0.03, sweep=0.17)
    cleats(spec, mats, ts=(0.05, 0.92))
    spec.mats = mats
    return spec


SPORTCLASSICS = {
    # upholstery, insert, windscreen, rows of seats (bench behind the buckets), screen tint
    "Lvant17": dict(vinyl="1F1F22", insert="C9372C", screen=False, wheel_side=-1),
    "Lvant19": dict(vinyl="C9372C", insert="8A8D91", screen=False, wheel_side=-1),
    "Lvant21": dict(vinyl="C9372C", insert="1F1F22", screen=False, wheel_side=-1),
    "Lvant23": dict(vinyl="ECE7DC", insert="ECE7DC", screen=False, wheel_side=-1),
    "Lvant33": dict(vinyl="ECE7DC", insert="1E3A6B", screen=False, wheel_side=-1),
}


def sport_classic(L, B, H, mats, variant=None, **kw):
    """Classic Med sport boat (the user's reference photos): long plain foredeck with a single deck light, a moulded
    hump with a low smoked screen in front of the cockpit, two bucket seats and a padded rear bench, a short sun deck
    over the transom notch where the outboard sits on a jack plate."""
    v = SPORTCLASSICS.get(variant, SPORTCLASSICS["Lvant19"])
    mats = upholstery(mats, v["vinyl"], v["insert"])
    spec = _hull("SportClassic", L, B, H, mats)
    tint = M.glass("M_ScreenTint", (0.02, 0.03, 0.05))
    a, e = spec.cockpit
    tc = e                                  # front of the cockpit
    hw = spec.gunwale_y(tc)
    floor = spec.sole_z(tc - 0.03)
    zs = spec.sheer_z(tc)
    # foredeck: one round deck light / vent and a bow cleat (the decks in the photos are bare and clean)
    parts.rounded_box("DeckLight", (0.12, 0.12, 0.025), mats["stainless"], 0.05, 4, (spec.x(0.62), 0, spec.sheer_z(0.62) + spec.B * spec.deck_crown + 0.005))
    # moulded hump (dash shroud) rising from the deck in front of the cockpit, low smoked screen on top
    hump_l = max(0.7, spec.L * 0.09)
    parts.rounded_box("Shroud", (hump_l, hw * 1.9, 0.1), mats["white"], 0.05, 5, (spec.x(tc) + hump_l * 0.3, 0, zs + 0.01))
    if v["screen"]:
        ws = parts.windshield("Windshield", hw * 0.8, 0.22, 62, 0.35, dict(mats, glass=tint))
        ws.location = (spec.x(tc) + 0.1, 0, zs + 0.12)
    # dash under the shroud: gauges, wheel on the starboard side
    xd = spec.x(tc - 0.02)
    parts.rounded_box("Dash", (0.4, hw * 1.7, 0.42), mats["vinyl"], 0.08, 5, (xd, 0, floor + 0.21))   # padded dash face in the interior colour
    pod = parts.rounded_box("GaugePod", (0.05, hw * 1.2, 0.2), mats["dash"], 0.02, 3, (xd - 0.21, v["wheel_side"] * hw * 0.3, floor + 0.47))
    pod.rotation_euler = (0, math.radians(25), 0)
    parts.gauge_row("PodGauge", xd - 0.235, v["wheel_side"] * hw * 0.3, floor + 0.48, 25, hw * 1.0, 0.04, mats, count=4 if hw > 0.6 else 3)
    wh = parts.steering_wheel("Wheel", "sport3", mats)
    wh.location = (xd - 0.36, v["wheel_side"] * hw * 0.45, floor + 0.5)
    wh.rotation_euler = (0, math.radians(-62), 0)
    parts.smooth_tube("Throttle", [Vector((xd - 0.22, -v["wheel_side"] * hw * 0.05 + v["wheel_side"] * hw * 0.8, floor + 0.55)),
                                   Vector((xd - 0.32, -v["wheel_side"] * hw * 0.05 + v["wheel_side"] * hw * 0.8, floor + 0.66))], 0.01, mats["stainless"])
    # two low bucket seats side by side
    for side in (1, -1):
        st = parts.seat("Bucket", hw * 0.74, 0.55, 0.24, mats, style="racing")
        st.location = (xd - 0.85, side * hw * 0.45, floor)
    # rear bench across the back of the cockpit (rolled, pleated cushions)
    tb = a + 0.6 / spec.L
    # rear row: three matching racing buckets side by side where the cockpit is wide enough, else a padded bench
    rw = 2 * min(spec.inner_half_width(tb, spec.sole_z(tb) + 0.05), spec.inner_half_width(tb, spec.sole_z(tb) + 0.5))
    if rw / 3 >= 0.42:
        for k in (-1, 0, 1):
            st = parts.seat("RearBucket", rw / 3 * 0.97, 0.52, 0.24, mats, style="racing")
            st.location = (spec.x(tb), k * rw / 3, spec.sole_z(tb))
    else:
        bench(spec, tb, mats, "RearBench", frac=1.8, depth=0.55, height=0.32)
    # sun deck over the transom with a padded backrest roll facing the cockpit
    sunpad(spec, 0.015, a - 0.01, mats, z_lift=0.0, name="SunDeck")
    if spec.L > 8.0:   # the big one: twin bench rows and grab handles
        bench(spec, tb + 1.1 / spec.L, mats, "MidBench", frac=1.75, depth=0.5, height=0.32)
    for side in (1, -1):
        y = side * spec.gunwale_y(a + 0.05) * 0.9
        parts.tube_path("GrabHandle", [(spec.x(a + 0.04), y, spec.sheer_z(a) + 0.01), (spec.x(a + 0.05), y, spec.sheer_z(a) + 0.09),
                                        (spec.x(a + 0.1), y, spec.sheer_z(a) + 0.09), (spec.x(a + 0.11), y, spec.sheer_z(a) + 0.01)], 0.011, mats["stainless"])
    cleats(spec, mats, ts=(0.03, 0.95))
    spec.mats = mats
    return spec


CONSOLES = {
    "Reefrunner30": dict(vinyl="E6E1D3", insert="3B5568", top="canvas", tower=False),
    "Gulf42":       dict(vinyl="D9D4C7", insert="1E2B45", top="hard", tower=True),
}


def center_console(L, B, H, mats, variant=None, **kw):
    """Offshore fishing center console: sculpted console with wrap screen and grab rail, cooler seat ahead of it,
    leaning post with backrest behind, powder-coated T-top (canvas or hardtop with electronics box), gunwale rod
    holders, livewell and fold-down bench at the transom, forward lounge seating."""
    v = CONSOLES.get(variant, CONSOLES["Reefrunner30"])
    mats = upholstery(mats, v["vinyl"], v["insert"])
    spec = _hull("CenterConsole", L, B, H, mats)
    tint = tint_mat()
    tc = 0.5
    floor = spec.sole_z(tc)
    xc = spec.x(tc)
    cw = min(spec.gunwale_y(tc) * 0.95, 1.15)          # console width
    cl = min(L * 0.12, 1.5)                            # console length
    ch = spec.sheer_z(tc) - floor + 0.45               # console height (top above the gunwale)
    parts.rounded_box("Console", (cl, cw, ch), mats["white"], 0.14, 6, (xc, 0, floor + ch / 2))
    # sloped dash panel on the aft face of the console
    dash = parts.rounded_box("ConsoleDash", (0.05, cw * 0.86, 0.42), mats["dash"], 0.015, 3, (xc - cl / 2 - 0.02, 0, floor + ch - 0.24))
    dash.rotation_euler = (0, math.radians(18), 0)
    parts.gauge_row("ConsoleGauge", xc - cl / 2 - 0.05, 0.0, floor + ch - 0.13, 18, cw * 0.75, 0.05, mats, count=4)
    for side in (1, -1):    # two chart-plotter screens
        sc = parts.rounded_box("Plotter", (0.03, cw * 0.36, 0.24), tint, 0.01, 2, (xc - cl / 2 - 0.05, side * cw * 0.22, floor + ch - 0.33))
        sc.rotation_euler = (0, math.radians(18), 0)
    wh = parts.steering_wheel("Wheel", "stainless5", mats)
    wh.location = (xc - cl / 2 - 0.2, 0, floor + ch - 0.42)
    wh.rotation_euler = (0, math.radians(-60), 0)
    for k in range(2):
        y = cw * 0.38 + k * 0.05
        parts.smooth_tube("Throttle", [Vector((xc - cl / 2 - 0.05, -y, floor + ch - 0.5)), Vector((xc - cl / 2 - 0.15, -y, floor + ch - 0.36))], 0.01, mats["stainless"])
    ws = parts.windshield("ConsoleWS", cw * 0.5, 0.5, 30, 0.18, mats)
    ws.location = (xc + cl * 0.2, 0, floor + ch)
    # grab rail round the console top
    gz = floor + ch - 0.1
    parts.tube_path("ConsoleRail", [(xc - cl / 2 + 0.05, -cw / 2 - 0.05, gz), (xc + cl / 2 - 0.1, -cw / 2 - 0.05, gz), (xc + cl / 2 + 0.05, 0, gz),
                                    (xc + cl / 2 - 0.1, cw / 2 + 0.05, gz), (xc - cl / 2 + 0.05, cw / 2 + 0.05, gz)], 0.015, mats["stainless"])
    # cooler seat with a backrest against the console front
    fs = parts.seat("ConsoleSeat", cw * 0.9, 0.55, 0.48, mats, style="bench", back=True)
    fs.location = (xc + cl / 2 + 0.32, 0, floor)
    fs.rotation_euler = (0, 0, math.pi)
    # leaning post: twin bolster seats with backrest, tackle drawers and a rocket launcher rod rack behind
    lp_x = xc - cl / 2 - 1.05
    parts.rounded_box("LeaningPostBase", (0.55, cw * 0.95, 0.62), mats["white"], 0.08, 5, (lp_x, 0, floor + 0.31))
    for k in range(3):
        parts.rounded_box("Drawer", (0.02, cw * 0.7, 0.12), mats["dash"], 0.01, 2, (lp_x - 0.28, 0, floor + 0.12 + k * 0.16))
    for side in (1, -1):
        st = parts.seat("LeaningPost", cw * 0.46, 0.5, 0.75, mats, style="bucket")
        st.location = (lp_x + 0.05, side * cw * 0.24, floor + 0.0)
    for k in range(5):
        y = (k - 2) * cw * 0.2
        parts.tube_path("RocketLauncher", [(lp_x - 0.3, y, floor + 1.1), (lp_x - 0.42, y, floor + 1.55)], 0.02, mats["stainless"])
    # T-top: white powder-coated aluminium frame from the leaning post to the console
    top_z = floor + 2.15
    px0, px1 = lp_x + 0.1, xc + cl * 0.3
    py = cw * 0.5
    frame = M.painted_metal("M_White", (0.88, 0.88, 0.87), 0.3)
    for side in (1, -1):
        parts.smooth_tube("TTopLeg", [Vector((px1, side * py, floor + ch)), Vector((px1 - 0.1, side * py, floor + ch + 0.6)), Vector((px1 - 0.25, side * py * 1.1, top_z))], 0.035, frame)
        parts.smooth_tube("TTopLeg", [Vector((px0, side * py, floor + 0.62)), Vector((px0 + 0.04, side * py, floor + 1.4)), Vector((px0 + 0.12, side * py * 1.1, top_z))], 0.035, frame)
        parts.tube_path("TTopRail", [(px0 + 0.12, side * py * 1.1, top_z), (px1 - 0.25, side * py * 1.1, top_z)], 0.03, frame)
    tlen = px1 - px0 + 0.9
    if v["top"] == "hard":
        parts.rounded_box("Hardtop", (tlen, py * 2.6, 0.1), mats["white"], 0.05, 5, ((px0 + px1) / 2, 0, top_z + 0.06))
        parts.rounded_box("ElectronicsBox", (0.6, py * 1.4, 0.22), mats["white"], 0.04, 4, ((px0 + px1) / 2 + 0.2, 0, top_z - 0.14))
        parts.rounded_box("RadarDome", (0.55, 0.55, 0.22), mats["white"], 0.1, 6, ((px0 + px1) / 2, 0, top_z + 0.22))
    else:
        parts.rounded_box("TTopCanvas", (tlen, py * 2.5, 0.05), mats["accent"], 0.04, 4, ((px0 + px1) / 2, 0, top_z + 0.04))
    for r in range(6):
        y = -py * 1.1 + r * py * 2.2 / 5
        parts.tube_path("RodHolder", [(px0 - 0.25, y, top_z + 0.02), (px0 - 0.42, y, top_z + 0.3)], 0.022, mats["stainless"])
    if v["tower"]:
        # outriggers folded along the hardtop
        for side in (1, -1):
            parts.tube_path("Outrigger", [(px0, side * py * 1.2, top_z + 0.1), (px1 + 1.5, side * py * 1.6, top_z + 0.9)], 0.018, mats["stainless"])
    # gunwale rod holders (flush black rings) aft
    for t in (0.1, 0.17, 0.24):
        for side in (1, -1):
            y = side * (spec.gunwale_y(t) + spec.half_beam(t)) / 2
            bpy.ops.mesh.primitive_cylinder_add(radius=0.035, depth=0.03, vertices=16, location=(spec.x(t), y, spec.sheer_z(t) + 0.01))
            bpy.context.active_object.data.materials.append(mats["grip"])
    # transom: livewell, fold-down rear bench, forward lounge seats
    parts.rounded_box("Livewell", (0.55, 0.6, 0.55), mats["white"], 0.06, 4, (spec.x(0.05), spec.gunwale_y(0.05) * 0.55, spec.sole_z(0.05) + 0.28))
    parts.rounded_box("LivewellLid", (0.5, 0.55, 0.03), tint, 0.02, 2, (spec.x(0.05), spec.gunwale_y(0.05) * 0.55, spec.sole_z(0.05) + 0.57))
    bench(spec, 0.06, mats, "RearBench", frac=0.9, depth=0.45, height=0.45)
    side_bench(spec, 0.7, 0.86, mats, "BowLounge")
    bs = parts.seat("BowSeat", spec.gunwale_y(0.88) * 1.4, 0.5, 0.42, mats, style="bench", back=False)
    bs.location = (spec.x(0.88), 0, spec.sole_z(0.88))
    rail(spec, 0.72, 0.99, 0.6, mats["stainless"])
    cleats(spec, mats)
    spec.mats = mats
    return spec


CUDDIES = {
    "Nordfjord28": dict(vinyl="D9D4C7", insert="2E3B4E", hardtop=True),
    "Calypso24":   dict(vinyl="EDE6D6", insert="1F6E78", hardtop=False),
}


def day_cruiser(L, B, H, mats, variant=None, **kw):
    """Cuddy day cruiser: raised foredeck over a cuddy with a smooth faired cabin top, hull ports, a framed
    wrap-round screen with a centre opening to the foredeck, helm and companion seats, aft bench, optional hardtop."""
    v = CUDDIES.get(variant, CUDDIES["Calypso24"])
    mats = upholstery(mats, v["vinyl"], v["insert"])
    spec = _hull("DayCruiser", L, B, H * 0.82, mats)
    tint = tint_mat()
    tw = 0.55
    # faired cuddy top: low, wide, blends into the foredeck (no box), with a tinted skylight and a hatch
    deckhouse("Cuddy", spec, tw, 0.86, 0.42, mats["white"], inset=0.06, front_drop=0.75, top_taper=0.85)
    parts.rounded_box("Skylight", (0.7, 0.5, 0.03), tint, 0.03, 3, (spec.x(0.6), 0, spec.sheer_z(tw) + 0.42))
    parts.rounded_box("ForeHatch", (0.45, 0.45, 0.03), tint, 0.03, 3, (spec.x(0.75), 0, spec.sheer_z(0.75) + 0.14))
    # elongated hull ports either side of the cuddy
    for side in (1, -1):
        for k, t in enumerate((0.64, 0.72)):
            y = side * (spec.half_beam(t) + 0.006)
            port = parts.rounded_box("HullPort", (0.38 - k * 0.06, 0.012, 0.09), tint, 0.02, 3, (spec.x(t), y, spec.sheer_z(t) - 0.2))
            port.rotation_euler = (math.radians(-side * 6), 0, side * math.radians(8 + k * 6))
    hw = spec.gunwale_y(tw)
    ws = parts.windshield("Windshield", hw * 0.98, 0.5, 36, 0.3, mats)
    ws.location = (spec.x(tw), 0, spec.sheer_z(tw) + 0.04)
    helm(spec, tw - 0.04, -hw * 0.45, mats, style="stainless5", dash_w=hw * 0.85, dash_h=0.78)
    ps = parts.seat("PassengerSeat", 0.6, 0.55, 0.5, mats, style="bucket")
    ps.location = (spec.x(tw - 0.04) - 1.0, hw * 0.45, spec.sole_z(tw - 0.04))
    bench(spec, 0.1, mats, "RearBench", frac=1.75)
    side_bench(spec, 0.12, 0.22, mats, "CockpitSide")
    sunpad(spec, 0.0, 0.06, mats, z_lift=-0.12, name="AftSunPad")
    if v["hardtop"]:
        xa, xf = spec.x(tw - 0.2), spec.x(tw) - 0.1
        ztop = spec.sole_z(tw) + 2.0
        parts.rounded_box("Hardtop", (xf - xa + 0.5, hw * 2.0, 0.08), mats["white"], 0.04, 5, ((xa + xf) / 2, 0, ztop))
        for side in (1, -1):
            parts.smooth_tube("HardtopPost", [Vector((xf, side * hw * 0.95, spec.sheer_z(tw) + 0.5)), Vector((xf - 0.15, side * hw * 0.95, ztop))], 0.04, mats["white"])
            parts.smooth_tube("HardtopPost", [Vector((xa, side * hw * 0.95, spec.sheer_z(tw - 0.2))), Vector((xa + 0.05, side * hw * 0.95, ztop))], 0.04, mats["white"])
    hull_stripe(spec, "Stripe", mats["accent"], t0=0.04, t1=0.8, z_off=0.14, height=0.08, sweep=0.12)
    rail(spec, 0.7, 0.99, 0.5, mats["stainless"])
    cleats(spec, mats)
    spec.mats = mats
    return spec


SPORTS = {
    "Cote33":    dict(vinyl="E9E2D3", insert="3A3A3C", coupe=True, arch=False),
    "Marmara31": dict(vinyl="EDE6D6", insert="1E2B45", coupe=False, arch=True),
    "Monaco29":  dict(vinyl="F2EEE6", insert="8C6B3E", coupe=False, arch=False),
}


def sport_cruiser(L, B, H, mats, variant=None, **kw):
    """Sport cruiser: tall raised foredeck over the cabin (about half the boat) with a sun pad, hull windows,
    a big raked wrap-round screen on the cabin front, cockpit lounge with wet bar, swim platform.
    Cote = hardtop coupe with side glass, Marmara = radar arch, Monaco = open with a sun awning frame."""
    v = SPORTS.get(variant, SPORTS["Marmara31"])
    mats = upholstery(mats, v["vinyl"], v["insert"])
    spec = _hull("SportCruiser", L, B, H * 0.8, mats, deck_mat=teak())
    tint = tint_mat()
    tw = 0.5
    cab_h = 0.5
    deckhouse("Foredeck", spec, tw, 0.95, cab_h, mats["white"], inset=0.04, front_drop=0.95, top_taper=0.92)
    sunpad(spec, 0.62, 0.82, mats, z_lift=cab_h * 0.72, name="ForeSunPad")
    parts.rounded_box("ForeHatch", (0.5, 0.5, 0.03), tint, 0.03, 3, (spec.x(0.86), 0, spec.sheer_z(0.86) + cab_h * 0.28))
    for side in (1, -1):    # long tapered hull windows
        bm = bmesh.new()
        pts = []
        for k in range(9):
            t = 0.52 + 0.3 * k / 8
            y = side * (spec.half_beam(t) + 0.006)
            z = spec.sheer_z(t) - 0.2
            pts.append((spec.x(t), y, z, z - 0.14 * (1 - abs(k - 4) / 5)))
        top = [bm.verts.new((x, y, z)) for x, y, z, _ in pts]
        bot = [bm.verts.new((x, y, zb)) for x, y, _, zb in pts]
        for k in range(len(pts) - 1):
            bm.faces.new((bot[k], bot[k + 1], top[k + 1], top[k]) if side > 0 else (top[k], top[k + 1], bot[k + 1], bot[k]))
        parts._obj("HullWindow", bm, [tint])
    hw = spec.gunwale_y(tw)
    zc = spec.sheer_z(tw) + cab_h * 0.95
    ws = parts.windshield("Windshield", hw * 0.98, 0.42, 55, 0.4, dict(mats, glass=M.glass("M_CanopyTint", (0.02, 0.03, 0.05))))
    ws.location = (spec.x(tw) + 0.25, 0, zc - 0.05)
    helm(spec, tw - 0.04, -hw * 0.5, mats, style="sport3", dash_w=hw * 0.8, dash_h=0.9)
    ps = parts.seat("CompanionSeat", 0.6, 0.55, 0.5, mats, style="bucket")
    ps.location = (spec.x(tw - 0.04) - 1.0, hw * 0.5, spec.sole_z(tw - 0.04))
    # cockpit: U-lounge to port, wet bar to starboard, aft bench, table
    side_bench(spec, 0.14, 0.32, mats, "CockpitLounge")
    bench(spec, 0.11, mats, "AftBench", frac=1.6)
    tb = 0.24
    parts.rounded_box("WetBar", (0.9, 0.45, 0.9), mats["white"], 0.06, 4, (spec.x(tb), -spec.gunwale_y(tb) * 0.62, spec.sole_z(tb) + 0.45))
    parts.rounded_box("WetBarTop", (0.92, 0.47, 0.03), mats["carbon"], 0.01, 2, (spec.x(tb), -spec.gunwale_y(tb) * 0.62, spec.sole_z(tb) + 0.91))
    parts.rounded_box("CockpitTable", (0.8, 0.5, 0.04), teak(), 0.02, 3, (spec.x(0.22), spec.gunwale_y(0.22) * 0.3, spec.sole_z(0.22) + 0.7))
    parts.tube_path("TableLeg", [(spec.x(0.22), spec.gunwale_y(0.22) * 0.3, spec.sole_z(0.22)), (spec.x(0.22), spec.gunwale_y(0.22) * 0.3, spec.sole_z(0.22) + 0.7)], 0.03, mats["stainless"])
    if v["coupe"]:
        # hardtop coupe: roof from the screen header back over the helm, tinted side glass, sunroof
        xa, xf = spec.x(0.3), spec.x(tw) + 0.2
        ztop = spec.sole_z(tw) + 1.95
        parts.rounded_box("CoupeRoof", (xf - xa, hw * 2.02, 0.09), mats["white"], 0.045, 5, ((xa + xf) / 2, 0, ztop))
        parts.rounded_box("Sunroof", ((xf - xa) * 0.5, hw * 1.1, 0.02), tint, 0.02, 2, ((xa + xf) / 2, 0, ztop + 0.05))
        for side in (1, -1):
            y = side * hw * 0.99
            parts.smooth_tube("CoupePillar", [Vector((xf - 0.05, y, zc)), Vector((xf - 0.35, y, ztop - 0.05))], 0.045, mats["white"])
            parts.smooth_tube("CoupePillar", [Vector((xa + 0.05, y, spec.sheer_z(0.3))), Vector((xa + 0.1, y, ztop - 0.05))], 0.06, mats["white"])
            bm = bmesh.new()
            # side window band (opening lower part stays open like a real coupe)
            q = [bm.verts.new(c) for c in ((xa + 0.15, y, ztop - 0.55), (xf - 0.25, y, ztop - 0.45), (xf - 0.38, y, ztop - 0.1), (xa + 0.15, y, ztop - 0.1))]
            bm.faces.new(q if side > 0 else q[::-1])
            parts._obj("CoupeSideGlass", bm, [tint])
    elif v["arch"]:
        xa = spec.x(0.25)
        for side in (1, -1):
            y = side * spec.gunwale_y(0.25) * 0.92
            parts.smooth_tube("Arch", [Vector((xa, y, spec.sheer_z(0.25))), Vector((xa - 0.15, y * 0.95, spec.sheer_z(0.25) + 0.9)),
                                       Vector((xa - 0.4, y * 0.75, spec.sheer_z(0.25) + 1.35))], 0.07, mats["white"])
        parts.rounded_box("ArchTop", (0.55, spec.gunwale_y(0.25) * 1.5, 0.12), mats["white"], 0.06, 6, (xa - 0.45, 0, spec.sheer_z(0.25) + 1.38))
        parts.rounded_box("Radar", (0.5, 0.5, 0.18), mats["white"], 0.09, 6, (xa - 0.45, 0, spec.sheer_z(0.25) + 1.54))
    else:
        # folded sun awning on two stainless poles at the transom
        for side in (1, -1):
            parts.tube_path("AwningPole", [(spec.x(0.03), side * spec.gunwale_y(0.03) * 0.8, spec.sheer_z(0.03)), (spec.x(0.03), side * spec.gunwale_y(0.03) * 0.8, spec.sheer_z(0.03) + 0.35)], 0.015, mats["stainless"])
        parts.rounded_box("AwningBag", (0.25, spec.gunwale_y(0.03) * 1.7, 0.14), mats["accent"], 0.06, 4, (spec.x(0.03), 0, spec.sheer_z(0.03) + 0.42))
    swim_platform(spec, mats)
    rail(spec, 0.72, 0.99, 0.5, mats["stainless"])
    cleats(spec, mats)
    spec.mats = mats
    return spec


CABINS = {
    "Solent32": dict(vinyl="E6E1D3", insert="2E3B4E"),
    "Solent36": dict(vinyl="E6E1D3", insert="2E3B4E"),
    "Solent42": dict(vinyl="E9E2D3", insert="1E2B45"),
    "Baltic46": dict(vinyl="D9D4C7", insert="1E2B45"),
}


def cabin_cruiser(L, B, H, mats, variant=None, **kw):
    """Motor cruiser: proper superstructure (saloon) with a raked front screen, continuous window band and a roof
    that runs aft over the cockpit on moulded posts; walk-round side decks with rails; flybridge on the 46."""
    v = CABINS.get(variant, CABINS["Solent36"])
    mats = upholstery(mats, v["vinyl"], v["insert"])
    spec = _hull("CabinCruiser", L, B, H * 0.8, mats, deck_mat=teak())
    tint = tint_mat()
    t0, t1 = 0.22, 0.72
    sh = 0.95                                   # low sleek saloon (modern sport-cruiser look)
    deckhouse("Saloon", spec, t0, t1, sh, mats["white"], inset=0.24, front_drop=0.85, top_taper=0.8)
    windows("SaloonWindows", spec, t0, t1, sh, tint, inset=0.24, front_drop=0.85)
    # swept front screen: dark glass across the steeply raked saloon front
    deckhouse("SaloonScreen", spec, t1 - 0.09, t1 - 0.005, sh, tint, inset=0.22, front_drop=0.85, z_from=0.35, z_to=0.95, grow=0.015, top_taper=1.0)
    # roof extension over the cockpit (one smooth moulding with the saloon roof) and its posts
    zr = spec.sheer_z(t0) + sh - 0.02
    xa = spec.x(0.07)
    rw = (spec.gunwale_y(t0) - 0.24) * 2 * 0.86
    parts.rounded_box("RoofExtension", (spec.x(t0) - xa + 0.3, rw, 0.12), mats["white"], 0.06, 6, ((spec.x(t0) + xa) / 2 + 0.15, 0, zr))
    for side in (1, -1):
        parts.smooth_tube("RoofPost", [Vector((xa + 0.15, side * rw * 0.46, spec.sole_z(0.08))), Vector((xa + 0.1, side * rw * 0.46, zr - 0.05))], 0.05, mats["white"])
    # aft saloon doors (glass) and cockpit
    parts.rounded_box("SaloonDoor", (0.04, rw * 0.7, sh * 0.85), tint, 0.02, 2, (spec.x(t0) - 0.01, 0, spec.sheer_z(t0) + sh * 0.42))
    helm(spec, t1 - 0.1, -spec.gunwale_y(t1 - 0.1) * 0.35, mats, style="stainless5", dash_w=0.7, dash_h=0.85)
    bench(spec, 0.08, mats, "CockpitBench", frac=1.6)
    parts.rounded_box("CockpitTable", (0.8, 0.5, 0.04), teak(), 0.02, 3, (spec.x(0.14), 0, spec.sole_z(0.14) + 0.7))
    if L >= 13.0:
        # flybridge: moulded coaming on the roof, helm console with screen, U-seating, bimini frame, mast
        zf = zr + 0.06
        fx0, fx1 = spec.x(t0 + 0.02), spec.x(0.6)
        fw = rw * 0.95
        parts.rounded_box("FlyCoamingL", (fx1 - fx0, 0.1, 0.55), mats["white"], 0.04, 4, ((fx0 + fx1) / 2, fw / 2, zf + 0.27))
        parts.rounded_box("FlyCoamingR", (fx1 - fx0, 0.1, 0.55), mats["white"], 0.04, 4, ((fx0 + fx1) / 2, -fw / 2, zf + 0.27))
        parts.rounded_box("FlyCoamingF", (0.3, fw, 0.6), mats["white"], 0.12, 5, (fx1, 0, zf + 0.3))
        parts.rounded_box("FlyConsole", (0.55, 0.9, 0.75), mats["white"], 0.15, 6, (fx1 - 0.6, -fw * 0.2, zf + 0.38))
        fws = parts.windshield("FlyScreen", fw * 0.45, 0.3, 40, 0.2, mats)
        fws.location = (fx1 + 0.05, 0, zf + 0.6)
        s = parts.seat("FlySeats", fw * 0.8, 0.55, 0.45, mats, style="bench")
        s.location = (fx0 + 0.6, 0, zf)
        for side in (1, -1):
            parts.smooth_tube("BiminiBow", [Vector((fx0 + 0.3, side * fw * 0.48, zf + 0.5)), Vector((fx0 + 0.6, side * fw * 0.4, zf + 1.7)),
                                            Vector((fx0 + 1.6, side * fw * 0.4, zf + 1.75))], 0.02, mats["stainless"])
        parts.rounded_box("Bimini", (1.5, fw * 0.85, 0.04), mats["accent"], 0.03, 3, (fx0 + 1.0, 0, zf + 1.78))
        parts.tube_path("Mast", [(fx0 + 0.2, 0, zf + 0.5), (fx0 + 0.1, 0, zf + 2.4)], 0.035, mats["white"])
        parts.rounded_box("Radar", (0.6, 0.6, 0.2), mats["white"], 0.1, 6, (fx0 + 0.15, 0, zf + 2.0))
    swim_platform(spec, mats, length=0.9)
    rail(spec, 0.62, 0.99, 0.7, mats["stainless"], stanchions=6)
    for side in (1, -1):  # side-deck rails along the saloon
        parts.tube_path("SideRail", [(spec.x(0.12), side * (spec.gunwale_y(0.12) + 0.02), spec.sheer_z(0.12) + 0.7),
                                     (spec.x(0.64), side * (spec.gunwale_y(0.64) + 0.02), spec.sheer_z(0.64) + 0.7)], 0.014, mats["stainless"])
    cleats(spec, mats, ts=(0.04, 0.3, 0.6, 0.93))
    spec.mats = mats
    return spec


def rib(L, B, H, mats, variant=None, **kw):
    # rigid hull narrower than the overall beam: the tubes make up the rest
    mats = upholstery(mats, "2A2D31", "C9372C")
    tube_r = min(0.25, B * 0.095)
    spec = _hull("RIB", L, B - 2 * tube_r * 0.9, H, mats)
    hyp = M.rubber("M_Hypalon")
    pts = []
    for k in range(15):  # starboard stern -> bow -> port stern
        t = 0.04 + 0.95 * (1 - abs(k - 7) / 7)
        side = -1 if k < 7 else (1 if k > 7 else 0)
        y = side * (spec.half_beam(t) + tube_r * 0.55)
        pts.append(Vector((spec.x(t) + (0.15 if k == 7 else 0), y, spec.sheer_z(t) - tube_r * 0.3)))
    parts.smooth_tube("Tube", pts, tube_r, hyp)
    for side in (1, -1):  # tube cones past the transom
        parts.smooth_tube("TubeCone", [pts[0 if side < 0 else -1], pts[0 if side < 0 else -1] + Vector((-0.4, 0, 0.03))], tube_r * 0.85, hyp)
        parts.tube_path("RubStrake", [(spec.x(t), side * (spec.half_beam(t) + tube_r * 0.55 + tube_r * 0.95), spec.sheer_z(t) - tube_r * 0.3)
                                      for t in (0.05, 0.3, 0.55, 0.75)], 0.025, mats["grip"])
    helm(spec, 0.5, 0.0, mats, style="sport3", dash_w=0.6, dash_h=0.95, seat_style="bucket")
    jockey = parts.rounded_box("JockeySeat", (0.7, 0.4, 0.75), mats["vinyl"], 0.08, 4, (spec.x(0.36), 0, spec.sole_z(0.36) + 0.38))
    bench(spec, 0.85, mats, "BowCushion", frac=1.4, back=False)
    # stainless A-frame at the stern
    xa = spec.x(0.06)
    for side in (1, -1):
        y = side * spec.gunwale_y(0.06) * 0.85
        parts.smooth_tube("AFrame", [Vector((xa, y, spec.sole_z(0.06))), Vector((xa - 0.2, y * 0.6, spec.sole_z(0.06) + 1.6)),
                                     Vector((xa - 0.2, 0, spec.sole_z(0.06) + 1.9))], 0.025, mats["stainless"])
    # lifeline rope along the top of the tubes on small patches
    for side in (1, -1):
        line = [Vector((spec.x(t), side * (spec.half_beam(t) + tube_r * 0.55), spec.sheer_z(t) - tube_r * 0.3 + tube_r * 0.97)) for t in (0.12, 0.3, 0.5, 0.68, 0.82)]
        parts.smooth_tube("Lifeline", line, 0.008, mats["white"])
        for p_ in line:
            parts.rounded_box("TubePatch", (0.1, 0.06, 0.02), mats["grip"], 0.01, 2, (p_.x, p_.y, p_.z - 0.01))
    spec.mats = mats
    return spec


def jet_boat(L, B, H, mats, variant=None, **kw):
    mats = upholstery(mats, "1F1F22", "D9B44A")
    spec = _hull("JetBoat", L, B, H * 0.95, mats)
    tw = 0.6
    hw = spec.gunwale_y(tw)
    ws = parts.windshield("Windshield", hw * 0.9, 0.3, 40, 0.15, mats)
    ws.location = (spec.x(tw), 0, spec.sheer_z(tw) + 0.02)
    helm(spec, tw - 0.03, -hw * 0.4, mats, style="sport3", dash_w=hw * 0.8, dash_h=0.55, seat_style="bench", seat_w=hw * 1.6, dash_mat=mats["carbon"])
    parts.rounded_box("PassengerDash", (0.45, hw * 0.8, 0.5), mats["carbon"], 0.12, 6, (spec.x(tw - 0.03), hw * 0.4, spec.sole_z(tw - 0.03) + 0.25))
    bench(spec, 0.3, mats, "RearBench", frac=1.7)
    bench(spec, 0.13, mats, "BackBench", frac=1.7)
    hull_stripe(spec, "Stripe", mats["accent"], t0=0.04, t1=0.78, z_off=0.08, height=0.06, sweep=0.12)
    xr = spec.x(0.38)
    for side in (1, -1):  # roll bar
        y = side * spec.gunwale_y(0.38) * 0.95
        parts.smooth_tube("RollBar", [Vector((xr, y, spec.sheer_z(0.38))), Vector((xr - 0.1, y * 0.95, spec.sheer_z(0.38) + 0.9)),
                                      Vector((xr - 0.12, 0, spec.sheer_z(0.38) + 1.0))], 0.035, mats["stainless"])
    # jet unit: steering nozzle and reverse bucket on the transom
    x0 = spec.x(0)
    zk = spec.keel_z(0)
    bpy.ops.mesh.primitive_cylinder_add(radius=0.13, depth=0.35, vertices=24, location=(x0 - 0.17, 0, zk + 0.18), rotation=(0, math.radians(90), 0))
    bpy.context.active_object.data.materials.append(mats["stainless"])
    parts.rounded_box("ReverseBucket", (0.12, 0.36, 0.3), mats["stainless"], 0.02, 3, (x0 - 0.38, 0, zk + 0.3))
    # padded roll bar
    parts.smooth_tube("RollBarPad", [Vector((xr - 0.11, -spec.gunwale_y(0.38) * 0.5, spec.sheer_z(0.38) + 0.98)),
                                     Vector((xr - 0.12, spec.gunwale_y(0.38) * 0.5, spec.sheer_z(0.38) + 0.98))], 0.05, mats["vinyl"])
    spec.mats = mats
    return spec


def rub_rail(spec, mats, t_end=0.995):
    """Black rubber rub rail with a stainless insert, round the sheer from transom to bow to transom."""
    pts, ins = [], []
    n = 40
    ts = [0.045 + (t_end - 0.045) * (k / n) ** 0.85 for k in range(n + 1)]
    for side in (-1, 1):
        seq = ts if side < 0 else ts[::-1]
        for t in seq:
            b = spec.half_beam(t)
            if side > 0 and t == t_end:
                continue  # the bow point is shared
            z = spec.sheer_z(t) - spec.sheer_round * 0.7
            pts.append((spec.x(t) + (0.02 if t == t_end else 0.0), side * (b + 0.022), z))
            ins.append((spec.x(t) + (0.035 if t == t_end else 0.0), side * (b + 0.046), z))
    parts.smooth_tube("RubRail", pts, 0.032, mats["grip"])
    parts.smooth_tube("RubRailInsert", ins, 0.011, mats["stainless"])


def nav_lights(spec, mats, stern_pole=True):
    """Bow sidelights (red port, green starboard) and the white all-round stern light."""
    red = M.painted_metal("M_NavRed", (0.6, 0.02, 0.02), 0.1)
    green = M.painted_metal("M_NavGreen", (0.02, 0.45, 0.08), 0.1)
    t = 0.9
    for side, m in ((1, red), (-1, green)):
        y = side * max(spec.gunwale_y(t) * 0.55, 0.06)
        parts.rounded_box("NavLight", (0.09, 0.05, 0.035), m, 0.012, 2, (spec.x(t), y, spec.sheer_z(t) + 0.03))
    if stern_pole:
        x = spec.x(0.03)
        y = -spec.gunwale_y(0.03) * 0.75
        z0 = spec.sheer_z(0.03)
        parts.tube_path("SternLightPole", [(x, y, z0), (x, y, z0 + 0.75)], 0.012, mats["stainless"])
        parts.rounded_box("SternLight", (0.05, 0.05, 0.07), mats["white"], 0.02, 3, (x, y, z0 + 0.79))


def trim_tabs(spec, mats):
    """Hydraulic trim tabs on the transom bottom, port and starboard."""
    zk = spec.keel_z(0.0)
    tan_d = math.tan(math.radians(spec.deadrise_at(0.0)))
    for side in (1, -1):
        y = side * spec.half_beam(0.0) * 0.62
        z = zk + abs(y) * tan_d
        parts.rounded_box("TrimTab", (0.24, 0.3, 0.012), mats["stainless"], 0.004, 1, (spec.x(0.0) - 0.12, y, z + 0.01))
        parts.rounded_box("TrimTabRam", (0.18, 0.05, 0.05), mats["jackplate"], 0.015, 2, (spec.x(0.0) - 0.07, y, z + 0.14))


def bow_eye(spec, mats):
    """Towing eye on the stem, at the height where the raked stem really is."""
    t = 0.997
    zs, zk = spec.sheer_z(t), spec.keel_z(t)
    z = spec.waterline_z(t) + 0.36
    rake = spec.L * spec.rake * hull.smoothstep(0.6, 1.0, t) ** 1.4
    x = spec.x(t) - rake * min(max((zs - z) / max(zs - zk, 0.01), 0.0), 1.0)
    parts.smooth_tube("BowEye", [(x - 0.02, 0.0, z - 0.04), (x + 0.04, 0.0, z), (x - 0.02, 0.0, z + 0.04)], 0.012, mats["stainless"])


def coaming_pads(spec, mats, t0, t1):
    """Padded vinyl bolsters along the inside of the cockpit sides (thigh pads), with a stainless grab rail above,
    and a pair of marine speakers set into the side walls."""
    for side in (1, -1):
        pts, grab = [], []
        for k in range(13):
            t = t0 + (t1 - t0) * k / 12
            y = side * (spec.gunwale_y(t) - 0.045)
            pts.append((spec.x(t), y, spec.sheer_z(t) - 0.17))
            grab.append((spec.x(t), side * (spec.gunwale_y(t) + 0.03), spec.sheer_z(t) + 0.06))
        bol = parts.smooth_tube("CoamingPad", pts, 0.055, mats["vinyl"])
        bol.scale = (1.0, 1.0, 1.0)
        # stern-most third of the cockpit: speaker in each side wall
        ts = t0 + (t1 - t0) * 0.3
        floor = spec.sole_z(ts)
        y = side * (spec.gunwale_y(ts) - 0.012)
        z = floor + (spec.sheer_z(ts) - floor) * 0.45
        bpy.ops.mesh.primitive_cylinder_add(vertices=24, radius=0.08, depth=0.02, location=(spec.x(ts), y, z), rotation=(math.pi / 2, 0, 0))
        spk = bpy.context.active_object
        spk.name = "Speaker"
        spk.data.materials.append(mats["grip"])
        bpy.ops.mesh.primitive_cylinder_add(vertices=24, radius=0.088, depth=0.012, location=(spec.x(ts), y + side * 0.004, z), rotation=(math.pi / 2, 0, 0))
        ring = bpy.context.active_object
        ring.name = "SpeakerRing"
        ring.data.materials.append(mats["stainless"])
        # short grab rail on the gunwale near the stern
        tg0, tg1 = t0 + (t1 - t0) * 0.05, t0 + (t1 - t0) * 0.25
        gx0, gx1 = spec.x(tg0), spec.x(tg1)
        gy = side * (spec.gunwale_y((tg0 + tg1) / 2) + 0.05)
        gz = spec.sheer_z((tg0 + tg1) / 2) + 0.01
        parts.tube_path("GrabRail", [(gx0, gy, gz), (gx0 + 0.05, gy, gz + 0.12), (gx1 - 0.05, gy, gz + 0.12), (gx1, gy, gz)], 0.013, mats["stainless"])


OPEN_COCKPIT = ("SportClassic", "Bowrider", "Offshore", "DayCruiser", "SportCruiser", "JetBoat", "CenterConsole", "Runabout")


def finish(cat, spec, mats):
    """Details every real boat has: rub rail, navigation lights, bow eye, trim tabs (no outboards)."""
    mats = getattr(spec, "mats", mats)   # the boat's own upholstery colours
    if cat != "RIB":
        rub_rail(spec, mats)
        bow_eye(spec, mats)
    nav_lights(spec, mats, stern_pole=cat not in ("CabinCruiser", "Offshore", "SportClassic"))
    if cat in OPEN_COCKPIT:
        a, e = spec.cockpit
        coaming_pads(spec, mats, a + 0.05, min(e - 0.04, a + 0.5))
    if cat in ("SportCruiser", "CabinCruiser"):
        trim_tabs(spec, mats)


BUILDERS = {"SportClassic": sport_classic, "CenterConsole": center_console, "Bowrider": bowrider, "Runabout": runabout, "Offshore": offshore, "DayCruiser": day_cruiser,
            "SportCruiser": sport_cruiser, "CabinCruiser": cabin_cruiser, "RIB": rib, "JetBoat": jet_boat}


def build(cat, L, B, H, engines, hp, brand, decal_dir, paint, mount, variant=None):
    """Build a whole boat of type cat. Returns (spec, has_outboards)."""
    if cat not in BUILDERS:
        spec = boats.center_console(L=L, B=B, H=H, engines=engines, hp=hp, brand=brand, decal_dir=decal_dir, paint=paint, mount=mount)
        finish(cat, spec, boats.make_materials(paint=paint, brand=brand))
        return spec, True
    mats = boats.make_materials(paint=paint, brand=brand)
    spec = BUILDERS[cat](L, B, H, mats, variant=variant)
    finish(cat, spec, mats)
    if cat in INBOARD_TYPES:
        if cat != "JetBoat":
            inboard_running_gear(spec, engines, mats)
        return spec, False
    boats.mount_outboards(spec, engines, hp, brand, (15.25, 19, 3), mats, decal_dir,
                          shaft=0.762 if hp >= 200 else 0.635, mount=mount)
    return spec, True
