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
    "Bowrider":      dict(deadrise=19, cockpit=(0.05, 0.9), cockpit_depth=0.5, sheer_rise=0.12, rake=0.12, taper_start=0.45, flare=0.2),
    "Runabout":      dict(deadrise=17, cockpit=(0.1, 0.56), cockpit_depth=0.45, sheer_rise=0.05, rake=0.17, taper_start=0.4, flare=0.12, transom_rake_deg=18),
    "Offshore":      dict(deadrise=24, cockpit=(0.14, 0.44), cockpit_depth=0.5, sheer_rise=0.03, rake=0.28, taper_start=0.3, flare=0.08, strakes=3, transom_rake_deg=6),
    "CenterConsole": dict(deadrise=22, cockpit=(0.04, 0.88), cockpit_depth=0.42),
    "DayCruiser":    dict(deadrise=21, cockpit=(0.05, 0.55), cockpit_depth=0.45, sheer_rise=0.16, rake=0.14, taper_start=0.45, flare=0.25),
    "SportCruiser":  dict(deadrise=20, cockpit=(0.07, 0.5), cockpit_depth=0.4, sheer_rise=0.08, rake=0.16, taper_start=0.42, flare=0.2),
    "CabinCruiser":  dict(deadrise=16, cockpit=(0.04, 0.3), cockpit_depth=0.35, sheer_rise=0.18, rake=0.1, taper_start=0.5, flare=0.3),
    "RIB":           dict(deadrise=24, cockpit=(0.04, 0.93), cockpit_depth=0.55, sheer_rise=0.05, rake=0.12, taper_start=0.45),
    "JetBoat":       dict(deadrise=12, cockpit=(0.06, 0.82), cockpit_depth=0.5, sheer_rise=0.06, rake=0.1, taper_start=0.5, strakes=1),
}
INBOARD_TYPES = ("Runabout", "SportCruiser", "CabinCruiser", "JetBoat")


# ------------------------------------------------------------------ shared pieces

def _hull(cat, L, B, H, mats, deck_mat=None):
    spec = hull.HullSpec(L, B, H, **HULLS[cat])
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
    ob.modifiers.new("WN", "WEIGHTED_NORMAL")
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


def helm(spec, t, y, mats, style="sport3", dash_w=0.6, dash_h=0.75, seat_style="bucket", seat_w=0.62, name="Helm"):
    """Dash console with wheel and gauges at station t, offset y (starboard is negative); helm seat behind it."""
    floor = spec.sole_z(t)
    x = spec.x(t)
    dash = parts.rounded_box(name + "Dash", (0.5, dash_w, dash_h), mats["white"], 0.06, 4, (x, y, floor + dash_h / 2))
    face = parts.rounded_box(name + "Face", (0.03, dash_w * 0.85, 0.26), mats["dash"], 0.01, 2, (x - 0.26, y, floor + dash_h - 0.16))
    face.rotation_euler = (0, math.radians(-20), 0)
    for gy in (-0.16, 0.0, 0.16):
        if abs(gy) > dash_w * 0.4:
            continue
        bpy.ops.mesh.primitive_cylinder_add(radius=0.045, depth=0.02, vertices=32, location=(x - 0.27, y + gy, floor + dash_h - 0.12),
                                            rotation=(0, math.radians(70), 0))
        bpy.context.active_object.data.materials.append(mats["stainless"])
    wh = parts.steering_wheel("Wheel", style, mats)
    wh.location = (x - 0.36, y, floor + dash_h - 0.2)
    wh.rotation_euler = (0, math.radians(-62), 0)
    # throttle binnacle on the inboard side of the wheel
    parts.smooth_tube("Throttle", [Vector((x - 0.25, y + (0.25 if y <= 0 else -0.25), floor + dash_h - 0.05)),
                                   Vector((x - 0.36, y + (0.25 if y <= 0 else -0.25), floor + dash_h + 0.08))], 0.009, mats["stainless"])
    st = parts.seat(name + "Seat", seat_w, 0.55, 0.5, mats, style=seat_style)
    st.location = (x - 1.0, y, floor)
    return x, floor + dash_h


def bench(spec, t, mats, name="Bench", frac=1.7, depth=0.5, height=0.45, back=True, rot=0.0):
    b = parts.seat(name, spec.gunwale_y(t) * frac, depth, height, mats, style="bench", back=back)
    b.location = (spec.x(t), 0, spec.sole_z(t))
    b.rotation_euler = (0, 0, rot)
    return b


def side_bench(spec, t0, t1, mats, name="SideBench"):
    """Upholstered seats along both cockpit sides between t0 and t1 (bow U-lounge, cockpit L-seats)."""
    for side in (1, -1):
        t = (t0 + t1) / 2
        length = abs(spec.x(t1) - spec.x(t0))
        s = parts.seat(name, length, 0.42, 0.42, mats, style="bench", back=False)
        s.location = (spec.x(t), side * (spec.gunwale_y(t) - 0.24), spec.sole_z(t))
        s.rotation_euler = (0, 0, math.pi / 2)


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

def bowrider(L, B, H, mats, **kw):
    spec = _hull("Bowrider", L, B, H, mats)
    tw = 0.56
    hw = spec.gunwale_y(tw)
    # split windshield: walk-through gap in the middle to the bow lounge
    for side in (1, -1):
        ws = parts.windshield("Windshield", hw * 0.42, 0.42, 38, 0.06, mats)
        ws.location = (spec.x(tw), side * hw * 0.5, spec.sheer_z(tw) - 0.02)
    helm(spec, tw - 0.03, -hw * 0.5, mats, style="sport3", dash_w=hw * 0.8, dash_h=0.72)
    co = parts.rounded_box("PassengerDash", (0.45, hw * 0.8, 0.68), mats["white"], 0.06, 4, (spec.x(tw - 0.03), hw * 0.5, spec.sole_z(tw - 0.03) + 0.34))
    ps = parts.seat("PassengerSeat", 0.6, 0.55, 0.5, mats, style="bucket")
    ps.location = (spec.x(tw - 0.03) - 1.0, hw * 0.5, spec.sole_z(tw - 0.03))
    side_bench(spec, 0.66, 0.86, mats, "BowLounge")          # wrap-round bow seating
    bench(spec, 0.12, mats, "RearBench", frac=1.75)
    side_bench(spec, 0.14, 0.24, mats, "CockpitSide")
    sunpad(spec, 0.0, 0.08, mats, z_lift=-0.12, name="AftSunPad")
    rail(spec, 0.74, 0.99, 0.32, mats["stainless"], stanchions=3)
    cleats(spec, mats)
    return spec


def runabout(L, B, H, mats, **kw):
    wood = M.painted_metal("M_Mahogany", (0.22, 0.06, 0.02), 0.12)
    spec = _hull("Runabout", L, B, H, mats, deck_mat=wood)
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
    return spec


def offshore(L, B, H, mats, **kw):
    spec = _hull("Offshore", L, B, H, mats)
    tint = tint_mat()
    # low bubble canopy over the cockpit front and the cuddy hatch on the long foredeck
    deckhouse("Canopy", spec, 0.4, 0.58, 0.42, tint, inset=0.18, front_drop=0.9, top_taper=0.55)
    parts.rounded_box("CuddyHatch", (0.6, 0.55, 0.05), tint, 0.03, 3, (spec.x(0.68), 0, spec.sheer_z(0.68) + 0.03))
    hw = spec.gunwale_y(0.36)
    helm(spec, 0.38, -hw * 0.45, mats, style="racing", dash_w=hw * 0.8, dash_h=0.7)
    ps = parts.seat("BolsterPort", hw * 0.8, 0.55, 0.62, mats, style="bucket")
    ps.location = (spec.x(0.38) - 1.0, hw * 0.45, spec.sole_z(0.38))
    bench(spec, 0.19, mats, "RearBench", frac=1.7)
    # engine-air scoops and a deck stripe of accent vinyl along the sheer
    for side in (1, -1):
        parts.rounded_box("Scoop", (0.5, 0.12, 0.08), mats["paint"], 0.03, 3, (spec.x(0.1), side * spec.gunwale_y(0.1) * 0.6, spec.sheer_z(0.1) + 0.05))
    cleats(spec, mats, ts=(0.05, 0.9))
    return spec


def day_cruiser(L, B, H, mats, **kw):
    spec = _hull("DayCruiser", L, B, H, mats)
    tint = tint_mat()
    deckhouse("Cuddy", spec, 0.55, 0.86, 0.38, mats["white"], inset=0.1, front_drop=0.8)
    windows("CuddyWindows", spec, 0.55, 0.86, 0.38, tint, inset=0.1, front_drop=0.8)
    parts.rounded_box("ForeHatch", (0.45, 0.45, 0.04), tint, 0.02, 3, (spec.x(0.74), 0, spec.sheer_z(0.55) + 0.3))
    tw = 0.55
    hw = spec.gunwale_y(tw)
    ws = parts.windshield("Windshield", hw * 0.95, 0.5, 35, 0.25, mats)
    ws.location = (spec.x(tw), 0, spec.sheer_z(tw) + 0.05)
    helm(spec, tw - 0.04, -hw * 0.45, mats, style="stainless5", dash_w=hw * 0.85, dash_h=0.78)
    ps = parts.seat("PassengerSeat", 0.6, 0.55, 0.5, mats, style="bucket")
    ps.location = (spec.x(tw - 0.04) - 1.0, hw * 0.45, spec.sole_z(tw - 0.04))
    bench(spec, 0.1, mats, "RearBench", frac=1.75)
    side_bench(spec, 0.12, 0.22, mats, "CockpitSide")
    rail(spec, 0.7, 0.99, 0.55, mats["stainless"])
    cleats(spec, mats)
    return spec


def sport_cruiser(L, B, H, mats, **kw):
    spec = _hull("SportCruiser", L, B, H, mats)
    tint = tint_mat()
    # long low superstructure forward of the cockpit with a big sun pad, hull side window stripe
    deckhouse("Foredeck", spec, 0.5, 0.92, 0.3, mats["white"], inset=0.06, front_drop=0.9, top_taper=0.9)
    sunpad(spec, 0.6, 0.8, mats, z_lift=0.24, name="ForeSunPad")
    for side in (1, -1):
        bm = bmesh.new()
        pts = []
        for k in range(9):
            t = 0.5 + 0.3 * k / 8
            y = side * (spec.half_beam(t) + 0.006)
            z = spec.sheer_z(t) - 0.22
            pts.append((spec.x(t), y, z, z - 0.12 * (1 - abs(k - 4) / 5)))
        top = [bm.verts.new((x, y, z)) for x, y, z, _ in pts]
        bot = [bm.verts.new((x, y, zb)) for x, y, _, zb in pts]
        for k in range(len(pts) - 1):
            bm.faces.new((bot[k], bot[k + 1], top[k + 1], top[k]))
        parts._obj("HullWindow", bm, [tint])
    tw = 0.5
    hw = spec.gunwale_y(tw)
    ws = parts.windshield("Windshield", hw * 0.95, 0.38, 45, 0.3, mats)
    ws.location = (spec.x(tw), 0, spec.sheer_z(tw) + 0.25)
    helm(spec, tw - 0.04, -hw * 0.5, mats, style="sport3", dash_w=hw * 0.8, dash_h=0.85)
    side_bench(spec, 0.14, 0.34, mats, "CockpitLounge")
    bench(spec, 0.12, mats, "AftBench", frac=1.6)
    # radar arch over the cockpit
    xa = spec.x(0.25)
    for side in (1, -1):
        y = side * spec.gunwale_y(0.25) * 0.92
        parts.smooth_tube("Arch", [Vector((xa, y, spec.sheer_z(0.25))), Vector((xa - 0.15, y * 0.95, spec.sheer_z(0.25) + 0.9)),
                                   Vector((xa - 0.4, y * 0.75, spec.sheer_z(0.25) + 1.35))], 0.06, mats["white"])
    parts.rounded_box("ArchTop", (0.5, spec.gunwale_y(0.25) * 1.5, 0.1), mats["white"], 0.04, 4, (xa - 0.45, 0, spec.sheer_z(0.25) + 1.38))
    swim_platform(spec, mats)
    rail(spec, 0.72, 0.99, 0.5, mats["stainless"])
    cleats(spec, mats)
    return spec


def cabin_cruiser(L, B, H, mats, **kw):
    spec = _hull("CabinCruiser", L, B, H, mats)
    tint = tint_mat()
    deckhouse("Saloon", spec, 0.24, 0.7, 1.05, mats["white"], inset=0.2, front_drop=0.35, top_taper=0.85)
    windows("SaloonWindows", spec, 0.24, 0.7, 1.05, tint, inset=0.2, front_drop=0.35)
    # inside helm (under the saloon roof) for the game's eye point
    helm(spec, 0.5, -spec.gunwale_y(0.5) * 0.4, mats, style="stainless5", dash_w=0.7, dash_h=0.85)
    bench(spec, 0.08, mats, "CockpitBench", frac=1.6)
    if L >= 13.0:
        # flybridge on the saloon roof: second helm, seating, rails
        zr = spec.sheer_z(0.24) + 1.05
        fx = spec.x(0.44)
        fw = spec.gunwale_y(0.44) * 1.6
        parts.rounded_box("FlybridgeDeck", (abs(spec.x(0.6) - spec.x(0.26)), fw, 0.08), mats["white"], 0.03, 3, (fx, 0, zr + 0.04))
        parts.rounded_box("FlyConsole", (0.5, 0.9, 0.75), mats["white"], 0.06, 4, (spec.x(0.55), -fw * 0.2, zr + 0.45))
        s = parts.seat("FlySeats", fw * 0.8, 0.55, 0.45, mats, style="bench")
        s.location = (spec.x(0.32), 0, zr + 0.08)
        for side in (1, -1):
            parts.tube_path("FlyRail", [(spec.x(0.27), side * fw / 2, zr + 0.9), (spec.x(0.6), side * fw / 2, zr + 0.9)], 0.015, mats["stainless"])
            parts.tube_path("FlyRailPost", [(spec.x(0.27), side * fw / 2, zr), (spec.x(0.27), side * fw / 2, zr + 0.9)], 0.015, mats["stainless"])
        parts.tube_path("Mast", [(spec.x(0.33), 0, zr), (spec.x(0.31), 0, zr + 1.6)], 0.03, mats["stainless"])
    swim_platform(spec, mats, length=0.9)
    rail(spec, 0.6, 0.99, 0.7, mats["stainless"], stanchions=6)
    for side in (1, -1):  # side-deck rails along the saloon
        parts.tube_path("SideRail", [(spec.x(0.24), side * (spec.gunwale_y(0.24) + 0.02), spec.sheer_z(0.24) + 0.7),
                                     (spec.x(0.6), side * (spec.gunwale_y(0.6) + 0.02), spec.sheer_z(0.6) + 0.7)], 0.014, mats["stainless"])
    cleats(spec, mats, ts=(0.04, 0.3, 0.6, 0.93))
    return spec


def rib(L, B, H, mats, **kw):
    # rigid hull narrower than the overall beam: the tubes make up the rest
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
    return spec


def jet_boat(L, B, H, mats, **kw):
    spec = _hull("JetBoat", L, B, H, mats)
    tw = 0.6
    hw = spec.gunwale_y(tw)
    ws = parts.windshield("Windshield", hw * 0.9, 0.3, 40, 0.15, mats)
    ws.location = (spec.x(tw), 0, spec.sheer_z(tw) + 0.02)
    helm(spec, tw - 0.03, -hw * 0.4, mats, style="sport3", dash_w=hw * 1.7, dash_h=0.65, seat_style="bench", seat_w=hw * 1.6)
    bench(spec, 0.3, mats, "RearBench", frac=1.7)
    bench(spec, 0.13, mats, "BackBench", frac=1.7)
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
    return spec


BUILDERS = {"Bowrider": bowrider, "Runabout": runabout, "Offshore": offshore, "DayCruiser": day_cruiser,
            "SportCruiser": sport_cruiser, "CabinCruiser": cabin_cruiser, "RIB": rib, "JetBoat": jet_boat}


def build(cat, L, B, H, engines, hp, brand, decal_dir, paint, mount):
    """Build a whole boat of type cat. Returns (spec, has_outboards)."""
    if cat == "CenterConsole" or cat not in BUILDERS:
        spec = boats.center_console(L=L, B=B, H=H, engines=engines, hp=hp, brand=brand, decal_dir=decal_dir, paint=paint, mount=mount)
        return spec, True
    mats = boats.make_materials(paint=paint, brand=brand)
    spec = BUILDERS[cat](L, B, H, mats)
    if cat in INBOARD_TYPES:
        if cat != "JetBoat":
            inboard_running_gear(spec, engines, mats)
        return spec, False
    boats.mount_outboards(spec, engines, hp, brand, (15.25, 19, 3), mats, decal_dir,
                          shaft=0.762 if hp >= 200 else 0.635, mount=mount)
    return spec, True
