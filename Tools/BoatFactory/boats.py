"""Assembles complete boats from the hull, deck parts and drives."""
import math

import bpy
from mathutils import Vector

import drives
import hull
import materials as M
import parts


def make_materials(antifouling=(0.32, 0.02, 0.015), boot=(0.01, 0.01, 0.012), paint=(0.02, 0.06, 0.2), vinyl=(0.8, 0.76, 0.66), accent=(0.03, 0.06, 0.16), stitch=(0.7, 0.7, 0.72), brand="Tidewell"):
    b = drives.BRANDS[brand]
    return dict(
        paint=M.gelcoat("M_Paint", paint),
        bottom=M.antifouling("M_Antifouling", antifouling),
        deck=M.nonskid("M_Deck", (0.86, 0.86, 0.84)),
        white=M.gelcoat("M_White", (0.88, 0.88, 0.87)),
        vinyl=M.vinyl("M_Vinyl", vinyl),
        accent=M.vinyl("M_VinylAccent", accent),
        stitch=M.stitch("M_Stitch", stitch),
        stainless=M.stainless(),
        glass=M.glass(),
        grip=M.rubber("M_Grip"),
        carbon=M.painted_metal("M_Carbon", (0.02, 0.02, 0.022), 0.25),
        wood=M.painted_metal("M_Wood", (0.25, 0.08, 0.02), 0.25),
        engine=M.painted_metal("M_Engine_" + brand, b["color"], 0.22),
        prop=M.stainless("M_Prop"),
        jackplate=M.painted_metal("M_JackPlate", (0.55, 0.56, 0.58), 0.35),
        dash=M.painted_metal("M_Dash", (0.015, 0.015, 0.017), 0.6),
        base=M.gelcoat("M_SeatBase", (0.88, 0.88, 0.87)),
        boot=M.gelcoat("M_BootStripe", boot),
    )


def center_console(L=9.2, B=2.9, H=1.6, engines=2, hp=350, brand="Tidewell", prop=(15.25, 19, 3), mats=None, decal_dir="/tmp", paint=(0.0, 0.09, 0.35), mount="bracket", jack_plate=0.0):
    mats = mats or make_materials(paint=paint, brand=brand)
    spec = hull.HullSpec(L, B, H, deadrise=22, cockpit=(0.04, 0.88), cockpit_depth=0.42)
    hob = hull.build_hull(spec, "Hull")
    for k in ("paint", "bottom", "deck", "boot"):
        hob.data.materials.append(mats[k])

    t_c = 0.5
    floor = spec.sole_z(t_c)
    xc = spec.x(t_c)
    # console
    con_h = spec.sheer_z(t_c) - floor + 0.55
    con = parts.rounded_box("Console", (L * 0.11, min(spec.gunwale_y(t_c) * 0.8, 1.1), con_h), mats["white"], 0.08, 5, (xc, 0, floor + con_h / 2))
    dash = parts.rounded_box("Dash", (0.04, min(spec.gunwale_y(t_c) * 0.7, 0.95), 0.3), mats["dash"], 0.01, 3, (xc - L * 0.055 - 0.005, 0, floor + con_h - 0.25))
    dash.rotation_euler = (0, math.radians(-15), 0)
    ws = parts.windshield("ConsoleWS", min(spec.gunwale_y(t_c) * 0.42, 0.58), 0.42, 30, 0.08, mats)
    ws.location = (xc + L * 0.04, 0, floor + con_h)
    wheel = parts.steering_wheel("Wheel", "stainless5", mats)
    wheel.location = (xc - L * 0.055 - 0.12, 0, floor + con_h - 0.32)
    wheel.rotation_euler = (0, math.radians(-60), 0)
    # gauges
    for gy in (-0.25, -0.09, 0.09, 0.25):
        bpy.ops.mesh.primitive_cylinder_add(radius=0.055, depth=0.02, vertices=32, location=(xc - L * 0.055 - 0.035, gy, floor + con_h - 0.2), rotation=(0, math.radians(75), 0))
        g = bpy.context.active_object
        g.data.materials.append(mats["stainless"])
    # binnacle throttles
    for k in range(engines):
        y = -0.35 + k * 0.05
        parts.smooth_tube("Throttle", [Vector((xc - L * 0.055 - 0.02, y, floor + con_h - 0.38)), Vector((xc - L * 0.055 - 0.09, y, floor + con_h - 0.25))], 0.008, mats["stainless"])
    # T-top frame + hardtop
    top_z = floor + 2.15
    px0, px1 = xc - L * 0.1, xc + L * 0.045
    py = min(spec.gunwale_y(t_c) * 0.55, 0.75)
    for side in (1, -1):
        parts.smooth_tube("TTopLeg", [Vector((px1, side * py, floor)), Vector((px1 - 0.05, side * py, floor + 1.3)), Vector((px1 - 0.15, side * py, top_z))], 0.03, mats["stainless"])
        parts.smooth_tube("TTopLeg", [Vector((px0, side * py, floor)), Vector((px0 + 0.02, side * py, floor + 1.3)), Vector((px0 + 0.08, side * py, top_z))], 0.03, mats["stainless"])
    parts.rounded_box("Hardtop", (px1 - px0 + 0.6, py * 2 + 0.5, 0.08), mats["white"], 0.035, 4, ((px0 + px1) / 2, 0, top_z + 0.04))
    for r in range(6):
        y = -py * 1.2 + r * py * 2.4 / 5
        parts.tube_path("RodHolder", [(px0 - 0.25, y, top_z + 0.02), (px0 - 0.42, y, top_z + 0.3)], 0.022, mats["stainless"])
    # leaning post with bolster seats
    lp = parts.seat("LeaningPost", min(spec.gunwale_y(t_c) * 0.9, 1.1), 0.5, 0.75, mats, style="bucket")
    lp.location = (xc - L * 0.11, 0, floor)
    # console front seat
    fs = parts.seat("ConsoleSeat", min(spec.gunwale_y(t_c) * 0.7, 0.9), 0.55, 0.45, mats, style="bench", back=True)
    fs.location = (xc + L * 0.12, 0, floor)
    fs.rotation_euler = (0, 0, math.pi)
    # bow seating
    tb = 0.8
    bs = parts.seat("BowSeat", spec.gunwale_y(tb) * 1.5, 0.6, 0.42, mats, style="bench", back=False)
    bs.location = (spec.x(tb), 0, spec.sole_z(tb))
    # rear bench
    tr = 0.09
    rb = parts.seat("RearBench", spec.gunwale_y(tr) * 1.7, 0.5, 0.45, mats, style="bench")
    rb.location = (spec.x(tr), 0, spec.sole_z(tr))
    # bow rail
    for side in (1, -1):
        pts = []
        for k in range(7):
            t = 0.7 + 0.29 * k / 6
            pts.append(Vector((spec.x(t), side * (spec.gunwale_y(t) + 0.02), spec.sheer_z(t) + 0.6)))
        parts.smooth_tube("BowRail", pts + [Vector((spec.x(0.997) - 0.05, 0, spec.sheer_z(0.997) + 0.6))], 0.016, mats["stainless"])
        for k in range(0, 7, 2):
            t = 0.7 + 0.29 * k / 6
            parts.tube_path("Stanchion", [(spec.x(t), side * (spec.gunwale_y(t) + 0.02), spec.sheer_z(t)), (spec.x(t), side * (spec.gunwale_y(t) + 0.02), spec.sheer_z(t) + 0.6)], 0.013, mats["stainless"])
    # cleats
    for t in (0.04, 0.5, 0.93):
        for side in (1, -1):
            c = parts.cleat("Cleat", mats["stainless"])
            c.location = (spec.x(t), side * (spec.gunwale_y(t) + spec.half_beam(t)) / 2, spec.sheer_z(t) + 0.005)
    # outboards
    spacing = min(0.8, B * 0.7 / engines)
    brand_mats = dict(paint=mats["engine"], stainless=mats["stainless"], prop=mats["prop"])
    mount_outboards(spec, engines, hp, brand, prop, mats, decal_dir, jack_plate=jack_plate, shaft=0.762 if hp >= 200 else 0.635, mount=mount)
    return spec


MOUNTS = ("transom", "jack_plate", "bracket")


def mount_outboards(spec, engines, hp, brand, prop, mats, decal_dir, jack_plate=0.0, shaft=0.635, mount="bracket"):
    """Outboards physically joined to the hull.
    transom:    bolted straight to a notched transom (anti-ventilation plate level with the keel).
    jack_plate: hydraulic jack plate between transom and engine (setback 0.15-0.3 m, lift = jack_plate m).
    bracket:    moulded fibreglass bracket extending the running surface aft, with a boarding platform."""
    spacing = min(0.78, spec.B * 0.72 / engines)
    brand_mats = dict(paint=mats["engine"], stainless=mats["stainless"], prop=mats["prop"])
    keel = spec.keel_z(0)
    x0 = spec.x(0)
    width = (engines - 1) * spacing + 0.62
    mount_z = keel + shaft + 0.05
    # transom is raked: its face at mounting height sits further forward than at the keel
    xt = x0 + (mount_z - keel) * spec.transom_rake
    engine_x = xt
    if mount == "bracket":
        blen = 0.7
        # running surface continues under the bracket (V bottom), painted with antifouling below the waterline
        wl = spec.waterline_z(0)
        # extends 0.35 m into the hull so it meets the raked transom with no gap
        inset = 0.35
        L2 = blen + inset
        cx = x0 - blen + L2 / 2
        parts.rounded_box("Bracket_Bottom", (L2, width, wl - keel - 0.12), mats["bottom"], 0.04, 3, (cx, 0, (wl + keel + 0.12) / 2))
        parts.rounded_box("Bracket_Boot", (L2, width + 0.004, spec.boot_stripe), mats["boot"], 0.01, 2, (cx, 0, wl + spec.boot_stripe / 2))
        parts.rounded_box("Bracket_Body", (L2, width, mount_z - wl - spec.boot_stripe), mats["paint"], 0.05, 4,
                          (cx, 0, (mount_z + wl + spec.boot_stripe) / 2))
        parts.rounded_box("Bracket_Platform", (blen - 0.04, width - 0.04, 0.02), mats["deck"], 0.01, 2, (x0 - blen / 2, 0, mount_z + 0.01))
        for side in (1, -1):
            parts.tube_path("Ladder", [(x0 - blen + 0.06, side * (width / 2 - 0.08), mount_z + 0.02), (x0 - blen - 0.02, side * (width / 2 - 0.08), keel - 0.1)], 0.012, mats["stainless"])
        engine_x = x0 - blen
    elif mount == "transom":
        # motor well / notch: engines clamp directly onto the transom at the notch height
        parts.rounded_box("TransomNotch", (0.05, width, 0.06), mats["stainless"], 0.01, 2, (xt - 0.025, 0, mount_z - 0.03))
    for e in range(engines):
        y = (e - (engines - 1) / 2) * spacing
        ex, ez = engine_x, mount_z
        if mount == "jack_plate":
            setback = 0.2
            # aluminium jack plate: transom plate + engine plate joined by side rails and a hydraulic ram
            parts.rounded_box(f"JP_Transom{e}", (0.03, 0.34, 0.42), mats["jackplate"], 0.005, 2, (xt - 0.015, y, mount_z - 0.2))
            parts.rounded_box(f"JP_Engine{e}", (0.03, 0.34, 0.42), mats["jackplate"], 0.005, 2, (xt - setback, y, mount_z - 0.2 + jack_plate))
            for side in (1, -1):
                parts.rounded_box(f"JP_Rail{e}", (setback, 0.025, 0.06), mats["jackplate"], 0.004, 2, (xt - setback / 2, y + side * 0.16, mount_z - 0.05 + jack_plate / 2))
                parts.rounded_box(f"JP_Rail{e}", (setback, 0.025, 0.06), mats["jackplate"], 0.004, 2, (xt - setback / 2, y + side * 0.16, mount_z - 0.36 + jack_plate / 2))
            parts.tube_path(f"JP_Ram{e}", [(xt - 0.04, y, mount_z - 0.35), (xt - setback + 0.04, y, mount_z - 0.05 + jack_plate)], 0.022, mats["stainless"])
            ex, ez = xt - setback, mount_z + jack_plate
        ob = drives.outboard(f"Outboard{e}", brand, hp, brand_mats, (prop[0], prop[1], prop[2], 1 if e >= engines / 2 else -1), decal_dir, shaft_len=shaft)
        ob.location = (ex, y, ez)
