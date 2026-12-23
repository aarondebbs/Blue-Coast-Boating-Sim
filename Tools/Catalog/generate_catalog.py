"""Generates Data/catalog.json: every hull, engine, propeller and option in the game.

All brands and model names are fictional. Engine figures follow real-world ranges for each power class
(cylinders, displacement, weight, rated RPM, gear ratio), so physics and sound synthesis behave realistically.
Run: python Tools/Catalog/generate_catalog.py
"""
import json
import math
import os

OUT = os.path.join(os.path.dirname(__file__), "..", "..", "Data", "catalog.json")

# --------------------------------------------------------------------------------- engines
# class: hp -> (layout, cylinders, displacement L, dry weight kg, rated RPM band (min,max), gear ratio)
OUTBOARD_CLASSES = {
    2.5: ("I1", 1, 0.07, 13, (5250, 5750), 2.08),
    4:   ("I1", 1, 0.12, 25, (4500, 5500), 2.15),
    6:   ("I1", 1, 0.14, 26, (4500, 5500), 2.15),
    9.9: ("I2", 2, 0.21, 42, (5000, 6000), 2.08),
    15:  ("I2", 2, 0.33, 47, (5000, 6000), 2.08),
    20:  ("I2", 2, 0.33, 49, (5000, 6000), 2.08),
    25:  ("I3", 3, 0.53, 71, (5000, 6000), 2.08),
    30:  ("I3", 3, 0.53, 73, (5250, 6000), 2.08),
    40:  ("I3", 3, 0.75, 97, (5500, 6000), 2.00),
    50:  ("I3", 3, 0.75, 99, (5500, 6000), 1.85),
    60:  ("I4", 4, 1.00, 112, (5500, 6000), 2.33),
    75:  ("I4", 4, 1.60, 159, (5000, 6000), 2.33),
    90:  ("I4", 4, 1.60, 163, (5000, 6000), 2.15),
    115: ("I4", 4, 2.10, 172, (5000, 6000), 2.07),
    150: ("I4", 4, 3.00, 216, (5000, 6000), 1.92),
    175: ("V6", 6, 3.40, 230, (5000, 6000), 1.85),
    200: ("V6", 6, 3.40, 230, (5000, 6000), 1.85),
    225: ("V6", 6, 4.20, 254, (5000, 6000), 1.75),
    250: ("V8", 8, 4.60, 266, (5200, 6000), 1.75),
    300: ("V8", 8, 4.60, 289, (5200, 6000), 1.75),
    350: ("V8", 8, 5.60, 318, (5200, 6000), 1.75),
    400: ("V10", 10, 5.60, 333, (5800, 6400), 1.75),
    425: ("V8", 8, 5.60, 437, (5000, 6000), 1.75),
    450: ("V8", 8, 5.60, 330, (5800, 6400), 1.75),
    500: ("V8", 8, 7.30, 410, (5400, 6000), 1.75),
    550: ("V12", 12, 7.60, 500, (5400, 6000), 1.75),
    600: ("V12", 12, 7.60, 515, (5500, 6000), 1.75),
    650: ("V8", 8, 6.40, 480, (5600, 6200), 1.67),
}
ALL_HP = list(OUTBOARD_CLASSES)

# two-stroke engine classes (carbureted 'classic' and direct-injection): hp -> layout, cyl, disp, weight
TWO_STROKE_CLASSES = {
    2.5: ("I1", 1, 0.07, 10), 4: ("I1", 1, 0.10, 16), 6: ("I2", 2, 0.17, 25), 9.9: ("I2", 2, 0.25, 34),
    15: ("I2", 2, 0.25, 36), 20: ("I2", 2, 0.43, 50), 25: ("I2", 2, 0.43, 52), 30: ("I3", 3, 0.49, 60),
    40: ("I3", 3, 0.69, 82), 50: ("I3", 3, 0.69, 84), 60: ("I3", 3, 0.85, 95), 75: ("V4", 4, 1.30, 125),
    90: ("V4", 4, 1.30, 127), 115: ("V4", 4, 1.73, 143), 140: ("V4", 4, 2.60, 165), 150: ("V6", 6, 2.50, 175),
    175: ("V6", 6, 2.50, 182), 200: ("V6", 6, 3.00, 195), 225: ("V6", 6, 3.30, 200), 250: ("V6", 6, 3.40, 222),
    300: ("V6", 6, 3.40, 230),
}

# brand: (origin, line-up hp, weight factor, rpm offset, character, exhaust type, cowling shape, 2-stroke models)
BRANDS = {
    "Tidewell":      ("USA", [2.5, 4, 6, 9.9, 15, 20, 25, 30, 40, 50, 60, 75, 90, 115, 150, 175, 200, 225, 250, 300, 350, 400, 500, 600], 1.00, 0,
                      "Dependable all-rounder, smooth V8 burble at idle.", "through_hub", "classic", []),
    "Kaizen":        ("Japan", [2.5, 4, 6, 9.9, 15, 20, 25, 30, 40, 50, 60, 75, 90, 115, 150, 175, 200, 225, 250, 300, 350, 425, 450], 0.95, 100,
                      "Light and efficient, quiet and refined.", "through_hub", "rounded", []),
    "Velocita":      ("Italy", [60, 90, 115, 150, 200, 250, 300, 350, 400, 450, 500, 550], 1.05, 300,
                      "High-revving performance, aggressive exhaust note.", "through_hub", "sculpted", []),
    "Nordkraft":     ("Sweden", [9.9, 15, 20, 25, 40, 60, 75, 90, 115, 150, 200, 250, 300, 350], 1.10, -300,
                      "Torque-rich and heavy-duty, built for workboats.", "through_hub", "classic", []),
    "Apex":          ("USA", [200, 250, 300, 400, 450, 500, 650], 1.02, 400,
                      "Race-bred, supercharged V8s and direct-injection two-strokes.", "through_hub", "racing", []),
    "SouthernCross": ("Australia", [6, 9.9, 15, 20, 25, 30, 40, 50, 60, 75, 90, 115, 150, 175, 200, 225, 250, 300], 1.03, 0,
                      "Rugged offshore engines with big low-end torque.", "through_hub", "rounded", []),
}

# two-stroke makers: brand -> (origin, fuel system, line-up, cowling, character)
TWO_STROKE_BRANDS = {
    "Riptide": ("USA", "carb", [2.5, 4, 6, 9.9, 15, 20, 25, 30, 40, 50, 60, 75, 90, 115, 140, 150, 175, 200, 225, 250],
                  "classic", "Vintage carbureted two-strokes: smoky start, ring-ding idle, loud and light."),
    "Kaizen":    ("Japan", "carb", [2.5, 4, 6, 9.9, 15, 25, 30, 40, 50, 60, 90, 115, 150, 200, 225, 250],
                  "rounded", "Classic Kaizen two-strokes: tough, simple, still sold for remote coasts."),
    "Apex":      ("USA", "di", [25, 40, 60, 75, 90, 115, 150, 175, 200, 225, 250, 300],
                  "racing", "Direct-injection two-strokes: two-stroke punch, cleaner and quieter idle."),
}
# Apex classic carburetted V6 two-strokes (an American 1980s-90s loop-charged V6 family's feel: tall boxy black hood,
# raspy and loud), plus the later race-bred Pro carb V6s: id, hp, displacement, weight, rpm band, idle, ratio, cowling, name
APEX_CARB_V6 = [
    ("OB_Apex_150_2S", 150, 2.5, 175, (5000, 5600), 700, 1.87, "boxy", "Apex 150 Classic two-stroke"),
    ("OB_Apex_175_2S", 175, 2.5, 180, (5000, 5600), 700, 1.87, "boxy", "Apex 175 Classic two-stroke"),
    ("OB_Apex_200_2S", 200, 2.5, 184, (5250, 5750), 700, 1.87, "boxy", "Apex 200 Classic two-stroke"),
    ("OB_Apex_225_Pro", 225, 2.5, 190, (5300, 5800), 750, 1.75, "racing", "Apex 225 Pro two-stroke"),
    ("OB_Apex_300_Pro", 300, 2.5, 195, (5750, 6250), 750, 1.62, "racing", "Apex 300 Pro two-stroke"),
]


def apex_carb_v6():
    return [dict(id=i, brand="Apex", origin="USA", type="outboard", name=n, hp=hp, layout="V6", cylinders=6,
                 displacement_l=d, stroke=2, fuel_system="carb", carbureted=True, weight_kg=w, rpm_min=r[0], rpm_max=r[1],
                 idle_rpm=idle, gear_ratio=g, exhaust="through_hub", cowling=c, tiller=False, shafts_in=[20, 25, 30],
                 description="Carburetted loop-charged V6 two-strokes: raspy, loud, lumpy idle, hard-hitting.",
                 trim_range_deg=[-6, 16], tilt_max_deg=70, power_trim=True, power_trim_rate_dps=3.0, tilt_rate_dps=12.0)
            for i, hp, d, w, r, idle, g, c, n in APEX_CARB_V6]


# electric outboards: hp-equivalent -> weight kg, battery kWh typical
ELECTRIC = {"Voltara": ("Norway", {3: (18, 1.0), 6: (30, 2.0), 9.9: (55, 5.0), 25: (80, 10.0), 40: (120, 30.0), 80: (180, 60.0), 180: (300, 120.0)})}

STERNDRIVES = [  # name, hp, layout, cyl, disp, weight, (rpm), ratio, exhaust
    ("V6 200", 200, "V6", 6, 4.3, 400, (4400, 4800), 1.81),
    ("V8 250", 250, "V8", 8, 5.0, 440, (4400, 4800), 1.62),
    ("V8 300", 300, "V8", 8, 6.2, 450, (5000, 5400), 1.62),
    ("V8 350", 350, "V8", 8, 6.2, 460, (5000, 5400), 1.62),
    ("V8 430", 430, "V8", 8, 8.2, 520, (4600, 5000), 1.50),
    ("V8 520 Racing", 520, "V8", 8, 8.6, 560, (5000, 5600), 1.36),
    ("V8 600 Racing", 600, "V8", 8, 9.0, 580, (5000, 5600), 1.36),
    ("V8 860 Racing", 860, "V8", 8, 9.0, 640, (5500, 6000), 1.36),
    ("V8 1100 Twin-Turbo", 1100, "V8", 8, 9.0, 700, (6000, 6500), 1.36),
    ("V8 1350 Twin-Turbo", 1350, "V8", 8, 9.0, 720, (6000, 6500), 1.36),
    ("V8 1550 Twin-Turbo", 1550, "V8", 8, 9.0, 740, (6200, 6800), 1.36),
    ("Diesel 300", 300, "I6", 6, 3.0, 480, (3800, 4000), 1.78),
]
INBOARDS_GAS = [
    ("V8 355 V-Drive", 355, "V8", 8, 6.2, 395, (5000, 5600), 1.25),
    ("V8 450 V-Drive", 450, "V8", 8, 6.2, 410, (5200, 5800), 1.25),
    ("V8 Classic 370", 370, "V8", 8, 5.7, 430, (4600, 5000), 1.52),
]
DIESELS = [
    ("D4 220", 220, "I4", 4, 2.0, 280, (3800, 4000), 1.86),
    ("D6 320", 320, "I6", 6, 3.7, 560, (3500, 3600), 2.03),
    ("D6 440", 440, "I6", 6, 5.5, 650, (3400, 3500), 2.03),
    ("D6 600", 600, "I6", 6, 8.9, 950, (2400, 2500), 2.03),
    ("V8 800", 800, "V8", 8, 12.0, 1250, (2300, 2400), 2.5),
    ("V12 1200", 1200, "V12", 12, 24.0, 2300, (2300, 2350), 2.5),
]
JETS = [
    ("Jet 200", 200, "I4", 4, 1.8, 230, (7500, 8000), 1.0),
    ("Jet 320", 320, "V8", 8, 5.7, 420, (5200, 5800), 1.0),
    ("Jet 450", 450, "V8", 8, 6.2, 440, (5400, 6000), 1.0),
]
INBOARD_MAKERS = {
    "sterndrive": ("Tidewell", "Nordkraft", "Apex"),
    "inboard":    ("Tidewell",),
    "diesel":     ("Nordkraft", "Kaizen"),
    "jet":        ("SouthernCross",),
}


def _shafts(hp):
    """Available shaft lengths (inches): 15 short, 20 long, 25 extra-long, 30/35 for big offshore engines."""
    if hp <= 9.9:
        return [15, 20, 25]
    if hp <= 60:
        return [15, 20, 25]
    if hp <= 150:
        return [20, 25]
    if hp < 300:
        return [20, 25, 30]
    return [25, 30, 35]


def engines():
    out = []
    for brand, (origin, lineup, wf, rpm_off, desc, exhaust, shape, two_strokes) in BRANDS.items():
        for hp in lineup:
            layout, cyl, disp, wt, (r0, r1), ratio = OUTBOARD_CLASSES[hp]
            two = hp in two_strokes
            out.append(dict(
                id=f"OB_{brand}_{hp}{'_DI' if two else ''}", brand=brand, origin=origin, type="outboard",
                name=f"{brand} {hp}{' DI two-stroke' if two else ''}", hp=hp, layout="V6" if two else layout,
                cylinders=6 if two else cyl, displacement_l=3.4 if two else disp, stroke=2 if two else 4,
                weight_kg=round(wt * wf * (0.85 if two else 1.0)), rpm_min=r0 + rpm_off, rpm_max=r1 + rpm_off,
                idle_rpm=650 if not two else 750, gear_ratio=ratio, exhaust=exhaust, cowling=shape,
                shafts_in=_shafts(hp), tiller=hp <= 50, power_trim=hp >= 40,
                supercharged=(brand == "Apex" and not two), description=desc,
                trim_range_deg=[-6, 16], tilt_max_deg=70, power_trim_rate_dps=3.0 if hp >= 40 else 0.0,
                tilt_rate_dps=12.0 if hp >= 40 else 0.0, stroke_type="four-stroke",
            ))
    for brand, (origin, fuel, lineup, shape, desc) in TWO_STROKE_BRANDS.items():
        for hp in lineup:
            layout, cyl, disp, wt = TWO_STROKE_CLASSES[hp]
            four = OUTBOARD_CLASSES.get(hp) or OUTBOARD_CLASSES[min(OUTBOARD_CLASSES, key=lambda k: abs(k - hp))]
            tag = "DI" if fuel == "di" else "2S"
            out.append(dict(
                id=f"OB_{brand}_{hp}_{tag}", brand=brand, origin=origin, type="outboard",
                name=f"{brand} {hp} {'DI two-stroke' if fuel == 'di' else 'two-stroke'}", hp=hp, layout=layout,
                cylinders=cyl, displacement_l=disp, stroke=2, fuel_system=fuel, carbureted=fuel == "carb",
                weight_kg=round(wt * (1.08 if fuel == "di" else 1.0)), rpm_min=4500 if hp < 150 else 5000,
                rpm_max=5500 if hp < 150 else 5800, idle_rpm=750 if fuel == "carb" else 650, gear_ratio=four[5],
                exhaust="through_hub" if hp >= 9.9 else "through_hub_small", cowling=shape,
                tiller=hp <= 50, shafts_in=_shafts(hp), description=desc,
                trim_range_deg=[-6, 16], tilt_max_deg=70, power_trim=hp >= 40,
                power_trim_rate_dps=3.0 if hp >= 40 else 0.0, tilt_rate_dps=12.0 if hp >= 40 else 0.0,
            ))
    out.extend(apex_carb_v6())
    for brand, (origin, table) in ELECTRIC.items():
        for hp, (wt, kwh) in table.items():
            out.append(dict(id=f"OB_{brand}_{hp}_EL", brand=brand, origin=origin, type="outboard", electric=True,
                            name=f"{brand} {hp} electric", hp=hp, layout="E", cylinders=0, displacement_l=0, stroke=0,
                            weight_kg=wt, battery_kwh=kwh, rpm_min=0, rpm_max=2000 if hp < 25 else 4000, idle_rpm=0,
                            gear_ratio=1.0 if hp < 25 else 2.0, exhaust="none", cowling="rounded", tiller=hp <= 25,
                            shafts_in=_shafts(hp), description="Silent electric outboard; range depends on battery.",
                            trim_range_deg=[-6, 16], tilt_max_deg=70, power_trim=hp >= 25,
                            power_trim_rate_dps=3.0 if hp >= 25 else 0.0, tilt_rate_dps=12.0 if hp >= 25 else 0.0))

    def inboard_set(kind, table, drive):
        for brand in INBOARD_MAKERS[kind]:
            for (name, hp, layout, cyl, disp, wt, (r0, r1), ratio) in table:
                out.append(dict(
                    id=f"{drive[:2].upper()}_{brand}_{name.replace(' ', '')}", brand=brand, origin=BRANDS[brand][0],
                    type=drive, name=f"{brand} {name}", hp=hp, layout=layout, cylinders=cyl, displacement_l=disp,
                    stroke=4, weight_kg=wt, rpm_min=r0, rpm_max=r1, idle_rpm=600 if kind != "diesel" else 700,
                    gear_ratio=ratio, diesel=(kind == "diesel" or "Diesel" in name),
                    exhaust={"sterndrive": "through_prop", "inboard": "through_transom", "diesel": "wet_underwater", "jet": "through_transom"}[kind],
                    trim_range_deg=[-5, 10] if drive == "sterndrive" else [0, 0], tilt_max_deg=50 if drive == "sterndrive" else 0,
                    description=f"{layout} {disp:.1f} L {'diesel' if kind == 'diesel' else 'petrol'} {drive}.",
                ))
    inboard_set("sterndrive", STERNDRIVES, "sterndrive")
    inboard_set("inboard", INBOARDS_GAS, "inboard")
    inboard_set("diesel", DIESELS, "inboard")
    inboard_set("jet", JETS, "jet")
    for e in out:
        add_power_curve(e)
    return out


# brand character -> (rpm band shift, peak-torque position 0..1 of band, curve 'peakiness', throttle response s, limiter type)
BRAND_CHARACTER = {
    "Tidewell":      (0,    0.55, 0.35, 0.35, "soft"),     # broad, forgiving
    "Kaizen":        (100,  0.60, 0.30, 0.30, "soft"),     # smooth, efficient, revs freely
    "Velocita":      (400,  0.78, 0.60, 0.22, "hard"),     # high-revving, peaky top end
    "Nordkraft":     (-400, 0.35, 0.25, 0.45, "soft"),     # low-down torque, heavy flywheel
    "Apex":          (300,  0.70, 0.55, 0.20, "hard"),     # race-bred, hard cut limiter
    "SouthernCross": (-150, 0.45, 0.30, 0.40, "soft"),     # grunt for big seas
    "Riptide":       (0,    0.75, 0.65, 0.18, "hard"),     # classic two-stroke: comes 'on the pipe' late
    "Voltara":       (0,    0.00, 0.00, 0.05, "electronic"),  # electric: full torque from zero
}


def add_power_curve(e):
    """Torque curve (normalised, 9 points across 0..rev limit), rated band, limiter and response per engine.
    Same horsepower differs between brands, and bigger/smaller engines of a brand differ (displacement, two-stroke)."""
    shift, peak_pos, peaky, resp, lim = BRAND_CHARACTER.get(e["brand"], (0, 0.55, 0.35, 0.35, "soft"))
    if e.get("electric"):
        rmax = e["rpm_max"]
        pts = [[round(rmax * i / 8), round(1.0 if i < 5 else 1.0 - (i - 4) * 0.12, 3)] for i in range(9)]
        e.update(torque_curve=pts, rev_limit=rmax, limiter="electronic", throttle_response_s=0.05, peak_torque_rpm=0,
                 powerband_rpm=[0, rmax])
        return
    two = e.get("stroke") == 2
    lo, hi = e["rpm_min"], e["rpm_max"]
    if e["type"] == "outboard":
        lo, hi = lo + shift, hi + shift
    # displacement per hp: big displacement / low specific output -> flatter, earlier torque
    spec = e["hp"] / max(e.get("displacement_l") or 1, 0.05)
    peak_pos = min(0.95, max(0.15, peak_pos + (spec - 70) / 400))
    if two and e.get("carbureted"):
        peaky = max(peaky, 0.6)
    if e.get("diesel"):
        peak_pos, peaky = 0.3, 0.2
    if e.get("supercharged") or "Turbo" in e.get("name", ""):
        peaky = max(0.2, peaky - 0.15)
    rpk = round(lo * 0.45 + (hi - lo * 0.45) * peak_pos)
    rlim = round(hi + (150 if lim == "hard" else 300))
    pts = []
    for i in range(9):
        r = rlim * i / 8
        x = (r - rpk) / max(rpk, 1)
        tq = math.exp(-(x / (0.9 - 0.5 * peaky)) ** 2)
        tq = max(0.35 if i else 0.25, tq) if r <= rpk else tq
        pts.append([round(r), round(min(1.0, tq), 3)])
    e.update(torque_curve=pts, peak_torque_rpm=rpk, powerband_rpm=[lo, hi], rev_limit=rlim, limiter=lim,
             throttle_response_s=round(resp * (1.3 if e.get("displacement_l", 1) > 5 else 1.0), 2),
             idle_rpm=e.get("idle_rpm", 650) + (100 if lim == "hard" and not two else 0))


# --------------------------------------------------------------------------------- hulls
# style, drive types allowed, engines (min,max), max total hp
def hull(id, name, style, origin, L, B, D, mass, deadrise, drives, eng, max_hp, fuel_l, seats, desc, **extra):
    h = dict(id=id, name=name, style=style, origin=origin, length_m=L, beam_m=B, depth_m=D, dry_mass_kg=mass,
             deadrise_deg=deadrise, drives=drives, engine_count=eng, max_hp=max_hp, fuel_l=fuel_l, seats=seats,
             description=desc)
    h.update(extra)
    return h


def hulls():
    H = []
    OB, SD, IB, JET = "outboard", "sterndrive", "inboard", "jet"
    # Bowriders / runabouts
    H += [
        hull("Coastline19", "Coastline 19 Bowrider", "bowrider", "USA", 5.8, 2.3, 1.15, 1150, 19, [SD, OB], [1, 1], 250, 110, 8, "Entry-level family bowrider."),
        hull("Coastline21", "Coastline 21 Bowrider", "bowrider", "USA", 6.4, 2.5, 1.2, 1450, 20, [SD, OB], [1, 1], 300, 140, 10, "Sporty 21-footer."),
        hull("Coastline23", "Coastline 23 Bowrider", "bowrider", "USA", 7.0, 2.55, 1.3, 2100, 20, [SD, OB], [1, 1], 350, 190, 12, "Family sport bowrider."),
        hull("Coastline27", "Coastline 27 Surf Sport", "bowrider", "USA", 8.2, 2.6, 1.4, 3000, 21, [SD, OB], [1, 2], 700, 300, 14, "Big-water bowrider."),
        hull("Ipanema25", "Ipanema 25 Lancha", "bowrider", "Brazil", 7.6, 2.5, 1.3, 2300, 20, [SD, OB], [1, 1], 400, 200, 12, "Beach-club speedboat."),
        hull("Setouchi24", "Setouchi 24 Speedboat", "bowrider", "Japan", 7.3, 2.4, 1.3, 1900, 18, [SD, OB], [1, 1], 300, 170, 10, "Light inland-sea runabout."),
    ]
    H.pop()  # placeholder removed (no real brand names)
    H += [
        hull("LagoClassico22", "Lago Classico 22 Runabout", "runabout", "Italy", 6.7, 2.2, 1.1, 1700, 16, [IB], [1, 1], 450, 160, 6, "Varnished-wood style single-inboard runabout.", wood=True),
        hull("LagoClassico27", "Lago Classico 27 Runabout", "runabout", "Italy", 8.3, 2.5, 1.2, 2900, 16, [IB], [2, 2], 900, 300, 8, "Twin-inboard classic runabout.", wood=True),
        hull("Wakehaus22", "Wakehaus 22 Ski/Wake", "wake", "USA", 6.8, 2.6, 1.3, 2200, 14, [IB], [1, 1], 450, 170, 14, "Tournament ski and wake boat with ballast.", ballast_kg=1400),
        hull("Wakehaus25", "Wakehaus 25 Surf", "wake", "USA", 7.6, 2.6, 1.4, 2700, 14, [IB], [1, 1], 450, 220, 16, "Big-wake surf boat.", ballast_kg=2000),
        hull("Deckline24", "Deckline 24 Deck Boat", "deck", "USA", 7.3, 2.6, 1.15, 1800, 14, [OB, SD], [1, 1], 300, 180, 14, "Wide-bow deck boat for crowds."),
    ]
    # Centre consoles / bay / flats
    H += [
        hull("Flatline17", "Flatline 17 Skiff", "skiff", "USA", 5.2, 2.0, 0.8, 450, 8, [OB], [1, 1], 90, 70, 4, "Shallow-draft flats skiff with poling platform.", poling_platform=True),
        hull("Baywater22", "Baywater 22 Bay Boat", "bay", "USA", 6.7, 2.5, 1.0, 1100, 14, [OB], [1, 1], 250, 190, 8, "Shallow bay boat with trolling motor."),
        hull("Reefrunner21", "Reefrunner 21 CC", "center_console", "Australia", 6.4, 2.5, 1.3, 1300, 20, [OB], [1, 1], 200, 250, 7, "Compact offshore console."),
        hull("Reefrunner26", "Reefrunner 26 CC", "center_console", "Australia", 7.9, 2.7, 1.45, 2300, 22, [OB], [1, 2], 600, 500, 10, "Twin-capable offshore console."),
        hull("Reefrunner30", "Reefrunner 30 CC", "center_console", "Australia", 9.2, 2.9, 1.6, 3600, 22, [OB], [2, 2], 800, 800, 12, "Twin-outboard offshore fishing console."),
        hull("Gulf34", "Gulf 34 Tri Console", "center_console", "UAE", 10.4, 3.1, 1.75, 5200, 23, [OB], [2, 3], 1350, 1100, 14, "Triple-capable tournament console."),
        hull("Gulf42", "Gulf 42 Quad Console", "center_console", "UAE", 12.8, 3.7, 2.0, 8600, 24, [OB], [3, 4], 2400, 2200, 18, "Quad-outboard big-water console."),
        hull("Gulf53", "Gulf 53 Penta Console", "center_console", "UAE", 16.1, 4.3, 2.3, 14500, 24, [OB], [4, 5], 3000, 3400, 22, "Flagship five-outboard superconsole."),
        hull("Kaikoura29", "Kaikoura 29 Catamaran CC", "cat_console", "New Zealand", 8.8, 2.9, 1.5, 3000, 18, [OB], [2, 2], 600, 700, 10, "Power-cat console, soft ride.", catamaran=True),
    ]
    # Dual consoles / walkaround / cuddy
    H += [
        hull("Harbour23", "Harbour 23 Dual Console", "dual_console", "Canada", 7.0, 2.6, 1.3, 1900, 19, [OB, SD], [1, 1], 350, 250, 10, "Fish-and-ski dual console."),
        hull("Harbour28", "Harbour 28 Dual Console", "dual_console", "Canada", 8.5, 2.7, 1.45, 2900, 20, [OB], [2, 2], 600, 450, 12, "Twin outboard dual console."),
        hull("Nordfjord24", "Nordfjord 24 Walkaround", "walkaround", "Norway", 7.3, 2.6, 1.6, 2400, 21, [OB], [1, 1], 350, 300, 8, "Fjord walkaround with cuddy cabin."),
        hull("Nordfjord28", "Nordfjord 28 Day Cruiser", "day_cruiser", "Norway", 8.6, 2.9, 1.8, 3800, 23, [OB, SD], [1, 2], 700, 400, 10, "Deep-V day cruiser for rough water."),
        hull("Pilothaus26", "Pilothaus 26 Pilothouse", "pilothouse", "Finland", 7.9, 2.6, 2.4, 3200, 21, [OB], [1, 1], 350, 350, 6, "Enclosed pilothouse for all weathers."),
    ]
    # Offshore performance
    H += [
        hull("Stormline32", "Stormline 32 Offshore", "offshore", "USA", 9.8, 2.4, 1.3, 3300, 24, [SD], [2, 2], 1100, 450, 4, "Stepped-hull V-bottom offshore boat.", steps=2),
        hull("Stormline39", "Stormline 39 Offshore", "offshore", "USA", 11.9, 2.6, 1.4, 4700, 24, [SD], [2, 2], 2100, 680, 5, "Stepped-hull offshore performance boat.", steps=2),
        hull("Stormline44Cat", "Stormline 44 Cat", "offshore_cat", "USA", 13.4, 3.4, 1.5, 7000, 0, [SD], [2, 2], 2700, 1000, 5, "Offshore tunnel catamaran.", catamaran=True),
        hull("Velocita36", "Velocita 36 Corsa", "offshore", "Italy", 11.0, 2.7, 1.4, 4900, 24, [SD, OB], [2, 3], 1200, 600, 6, "Italian open performance boat."),
    ]
    # Cruisers
    H += [
        hull("Cote30", "Cote 30 Sport Coupe", "sport_cruiser", "France", 9.2, 3.0, 2.1, 5000, 19, [SD], [2, 2], 700, 520, 8, "Hardtop sport coupe."),
        hull("Cote33", "Cote 33 Sport Coupe", "sport_cruiser", "France", 10.1, 3.3, 2.2, 6200, 19, [SD], [2, 2], 860, 650, 10, "Hardtop Riviera-coast sport coupe."),
        hull("Marmara31", "Marmara 31 Sport Cruiser", "sport_cruiser", "Turkey", 9.6, 3.0, 2.1, 5200, 19, [SD], [2, 2], 640, 500, 8, "Overnight sport cruiser."),
        hull("Marmara40", "Marmara 40 Open", "sport_cruiser", "Turkey", 12.2, 3.8, 2.4, 10500, 18, [IB], [2, 2], 1200, 1100, 12, "Large open express cruiser."),
        hull("Solent36", "Solent 36 Cabin Cruiser", "cabin_cruiser", "UK", 11.0, 3.6, 2.6, 9500, 17, [IB], [2, 2], 900, 1000, 8, "Twin-diesel semi-planing cruiser."),
        hull("Baltic46", "Baltic 46 Flybridge", "flybridge", "Finland", 14.2, 4.4, 3.4, 17500, 16, [IB], [2, 2], 1400, 2000, 12, "Heavy flybridge motor yacht."),
        hull("Baltic58", "Baltic 58 Flybridge", "flybridge", "Finland", 17.8, 4.9, 3.8, 32000, 15, [IB], [2, 2], 2400, 4000, 16, "Flagship flybridge yacht."),
        hull("Adriatic72", "Adriatic 72 Sport Yacht", "sport_yacht", "Croatia", 22.0, 5.3, 3.6, 48000, 17, [IB], [2, 2], 3000, 6000, 18, "Hardtop sport yacht."),
        hull("Trawlhaven42", "Trawlhaven 42 Trawler", "trawler", "Netherlands", 12.8, 4.3, 3.2, 16000, 8, [IB], [1, 2], 600, 2400, 8, "Displacement long-range trawler.", displacement=True),
    ]
    # RIBs and jets
    H += [
        hull("Waitemata29", "Waitemata 2.9 Tender RIB", "rib", "New Zealand", 2.9, 1.5, 0.55, 75, 10, [OB], [1, 1], 15, 12, 3, "Inflatable tender, tiller outboard."),
        hull("Waitemata42", "Waitemata 4.2 RIB", "rib", "New Zealand", 4.2, 1.9, 0.75, 220, 16, [OB], [1, 1], 50, 40, 5, "Compact RIB for tiller or console."),
        hull("Prairie14", "Prairie 14 Jon Boat", "jon", "USA", 4.3, 1.5, 0.5, 110, 0, [OB], [1, 1], 25, 25, 3, "Flat-bottom aluminium jon boat.", aluminium=True),
        hull("Fjord16", "Fjord 16 Aluminium Open", "skiff", "Norway", 4.9, 1.95, 0.75, 380, 14, [OB], [1, 1], 70, 60, 5, "Welded aluminium tiller/console boat.", aluminium=True),
        hull("Waitemata55", "Waitemata 5.5 RIB", "rib", "New Zealand", 5.5, 2.3, 1.0, 650, 21, [OB], [1, 1], 115, 80, 6, "Tender-size RIB."),
        hull("Waitemata65", "Waitemata 6.5 RIB", "rib", "New Zealand", 6.5, 2.5, 1.1, 1100, 22, [OB], [1, 1], 250, 150, 8, "Soft-riding fast RIB."),
        hull("Waitemata9", "Waitemata 9 Patrol RIB", "rib", "New Zealand", 9.0, 3.0, 1.3, 2600, 24, [OB], [2, 2], 700, 400, 10, "Twin-engine patrol RIB."),
        hull("CanterburyJet21", "Canterbury Jet 21", "jet", "New Zealand", 6.4, 2.2, 1.0, 1150, 12, [JET], [1, 1], 450, 150, 8, "Shallow-water jet boat."),
        hull("CanterburyJet6", "Canterbury Jet 6.0 Sprint", "jet", "New Zealand", 6.0, 2.1, 0.95, 950, 10, [JET], [1, 1], 450, 100, 4, "Sprint jet boat, extreme turns."),
        # ---- go-fast performance V-bottoms (American offshore style), stepped hulls, multiple outboards/sterndrives
        hull("Thunderline29", "Thunderline 29 Ember", "gofast", "USA", 8.8, 2.4, 1.25, 2400, 24, [OB, SD], [1, 2], 800, 380, 6, "Stepped-hull go-fast with long nose and racing bolsters.", stepped=True, steps=2),
        hull("Thunderline35", "Thunderline 35 Squall", "gofast", "USA", 10.7, 2.5, 1.35, 3800, 24, [OB, SD], [2, 3], 1500, 680, 6, "Classic tunnel-free offshore V with a big rocker; twin sterndrives or triple outboards.", stepped=True, steps=2),
        hull("Thunderline42", "Thunderline 42 Tempest", "gofast", "USA", 12.8, 2.6, 1.4, 5200, 24, [OB, SD], [2, 4], 2800, 1000, 8, "Long, narrow offshore racer: quad outboards or twin 1,350 hp sterndrives.", stepped=True, steps=2),
        hull("Thunderline47", "Thunderline 47 Tempest GT", "gofast", "USA", 14.3, 2.7, 1.5, 7000, 24, [OB, SD], [3, 4], 2800, 1300, 8, "Flagship go-fast with cuddy, open bow and four outboards.", stepped=True, steps=2),
        hull("Stiletto38", "Stiletto 38 Arrow", "gofast", "USA", 11.6, 2.4, 1.3, 4300, 25, [OB, SD], [2, 3], 1800, 760, 6, "Ultra-narrow cigarette-style offshore boat, cockpit set far aft.", stepped=True, steps=1, long_deck=True),
        hull("Stiletto50", "Stiletto 50 Lancer", "gofast", "USA", 15.2, 2.9, 1.55, 8200, 24, [OB], [4, 5], 3200, 1500, 10, "Five-engine luxury go-fast with wrap-around windscreen.", stepped=True, steps=2),
        hull("Hurricane24", "Hurricane 24 Spark", "gofast", "USA", 7.3, 2.3, 1.15, 1600, 22, [SD, OB], [1, 1], 450, 220, 4, "Small high-performance V with big-block sterndrive.", stepped=False),
        hull("Hurricane33", "Hurricane 33 Rogue Wave", "gofast", "USA", 10.1, 2.6, 1.35, 3600, 22, [SD, OB], [2, 2], 1100, 570, 6, "Mid-cabin performance boat, twin sterndrives.", stepped=True, steps=1),
        hull("Dart18", "Dart 18 Classic", "gofast", "USA", 5.5, 2.1, 1.0, 950, 24, [SD, OB], [1, 1], 350, 110, 4, "Classic 1960s-style little deep-V sports boat.", vintage=True),
        hull("Dart22", "Dart 22 Classic", "gofast", "USA", 6.7, 2.3, 1.1, 1450, 24, [SD, OB], [1, 1], 450, 160, 5, "Iconic classic deep-V sports boat, big-block sterndrive.", vintage=True),
        # ---- catamaran / tunnel performance
        hull("Skimmer32", "Skimmer 32 Cat", "performance_cat", "USA", 9.8, 2.6, 1.1, 2700, 0, [OB, SD], [2, 2], 1400, 450, 4, "Canopied tunnel catamaran, flies on a cushion of air.", tunnel=True),
        hull("Skimmer40", "Skimmer 40 Cat", "performance_cat", "USA", 12.2, 3.0, 1.2, 4300, 0, [OB, SD], [2, 4], 2700, 760, 6, "Big offshore tunnel cat, 140 mph class.", tunnel=True),
        hull("Hydra20", "Hydra 20 Pad-V", "performance_v", "USA", 6.1, 2.2, 0.9, 820, 18, [OB], [1, 1], 300, 150, 3, "Pad-V hot rod that rides on the pad at 80+ mph.", pad_hull=True, metalflake=True),
        # ---- European sport boats and sport yachts
        hull("Formia27", "Formia 27 Sport", "sport_boat", "Italy", 8.2, 2.6, 1.4, 3000, 21, [SD], [1, 2], 860, 380, 10, "Italian design sport boat with walk-through windscreen."),
        hull("Formia33", "Formia 33 GT", "sport_boat", "Italy", 10.1, 3.1, 1.6, 5200, 21, [SD, IB], [2, 2], 1100, 650, 10, "Fast Mediterranean day boat with sunpads and teak."),
        hull("Solent45", "Solent 45 Corvette", "sport_yacht", "UK", 13.7, 3.9, 2.4, 13500, 21, [IB], [2, 2], 1600, 1500, 8, "British performance sport yacht, deep-V, 40 kn."),
        hull("Solent55", "Solent 55 Osprey Line", "sport_yacht", "UK", 16.8, 4.4, 2.8, 21000, 20, [IB], [2, 2], 2400, 2400, 10, "Sleek coupe sport yacht with stepped hull.", stepped=True, steps=1),
        hull("Coupe30", "Bonifacio 30 Open", "sport_boat", "France", 9.1, 2.9, 1.5, 3600, 20, [OB], [2, 2], 600, 500, 10, "French walkaround sport boat with twin outboards."),
        # ---- American bowriders / sport boats (family speedboats)
        hull("Sunchase21", "Sunchase 21 SX", "bowrider", "USA", 6.4, 2.5, 1.2, 1650, 21, [SD, OB], [1, 1], 300, 170, 10, "Wide-beam family bowrider with extended platform."),
        hull("Sunchase25", "Sunchase 25 SX", "bowrider", "USA", 7.6, 2.6, 1.35, 2500, 21, [SD, OB], [1, 1], 450, 240, 13, "Premium bowrider with windscreen arch."),
        hull("Sunchase29", "Sunchase 29 Surf", "bowrider", "USA", 8.8, 2.7, 1.45, 3700, 21, [OB, SD], [1, 2], 800, 380, 15, "Big bowrider with surf gate wake system."),
        hull("Lakewood19", "Lakewood 19 Deck", "deck", "USA", 5.8, 2.5, 1.1, 1300, 18, [SD, OB], [1, 1], 250, 120, 10, "Deck boat with roomy bow."),
        hull("Bayou20", "Bayou 20 Bass Boat", "bass", "USA", 6.1, 2.4, 0.85, 900, 12, [OB], [1, 1], 250, 190, 3, "Pad-hull bass boat with metalflake gelcoat.", pad_hull=True, metalflake=True),
    ]
    return H


# --------------------------------------------------------------------------------- options
PROP_FAMILIES = [
    # name, blades, cupped, rake deg, accel x, top x, ventilation resistance, slip base, surfacing?, rotation options, use
    ("Utility 3-blade", 3, False, 15, 1.00, 1.00, 0.05, 0.14, False, "RH", "all-round, aluminium starter prop"),
    ("Cruising 3-blade", 3, True, 15, 1.02, 1.02, 0.10, 0.12, False, "RH/LH", "cruisers and family boats"),
    ("Performance 3-blade high-rake", 3, True, 25, 1.00, 1.06, 0.25, 0.10, False, "RH/LH", "bow lift, high engine height"),
    ("4-blade holeshot", 4, True, 18, 1.12, 0.97, 0.20, 0.11, False, "RH/LH", "heavy boats, hole shot, grip in turns"),
    ("4-blade bass/bay", 4, True, 22, 1.08, 1.02, 0.28, 0.09, False, "RH/LH", "high-mounted engines, pad hulls"),
    ("5-blade cleaver", 5, True, 20, 0.95, 1.05, 0.30, 0.07, True, "RH/LH", "offshore racing, surface-piercing"),
    ("5-blade offshore", 5, True, 18, 1.08, 1.00, 0.30, 0.08, False, "RH/LH", "quad/quint outboards, smooth"),
    ("Racing lab-finished 4-blade", 4, True, 25, 1.04, 1.08, 0.32, 0.07, False, "RH/LH", "go-fast, hand-finished edges"),
    ("Chopper (2-blade cleaver)", 2, True, 30, 0.80, 1.12, 0.20, 0.06, True, "RH", "drag racing / tunnel hulls, all top end"),
    ("Surface drive 6-blade", 6, True, 15, 0.92, 1.10, 0.40, 0.05, True, "RH/LH", "surface drives on racing cats"),
    ("Duoprop (counter-rotating pair)", 6, True, 12, 1.18, 1.00, 0.35, 0.08, False, "pair", "sterndrive duoprop legs"),
    ("Bravo-style twin-prop", 6, True, 15, 1.16, 1.03, 0.35, 0.08, False, "pair", "high-power sterndrive twin props"),
    ("Kicker/small 3-blade", 3, False, 10, 1.00, 1.00, 0.05, 0.16, False, "RH", "2.5-30 hp tiller motors"),
    ("Thrust (high-thrust 4-blade)", 4, False, 5, 1.20, 0.90, 0.15, 0.14, False, "RH", "pontoons, workboats, sailboats"),
    ("Weedless (swept)", 3, False, 10, 0.95, 0.95, 0.05, 0.16, False, "RH", "shallow weedy water"),
]
PROP_MATERIALS = {  # accel x, top x, durability, flex
    "composite": (0.98, 0.98, 0.5, 0.20), "aluminium": (1.00, 1.00, 0.7, 0.12), "stainless": (1.03, 1.03, 1.0, 0.03),
    "nibral": (1.02, 1.02, 0.95, 0.04), "titanium (racing)": (1.04, 1.04, 1.0, 0.02),
}


def props():
    out = []
    for name, nb, cupped, rake, acc, top, vent, slip, surf, rot, use in PROP_FAMILIES:
        for mname, (ma, mt, dur, flex) in PROP_MATERIALS.items():
            if mname == "composite" and nb >= 5:
                continue
            if mname in ("titanium (racing)",) and not (surf or "Racing" in name or "cleaver" in name):
                continue
            if name.startswith(("Kicker", "Weedless")) and mname not in ("composite", "aluminium", "stainless"):
                continue
            small = name.startswith(("Kicker", "Weedless"))
            pitches = list(range(7, 15)) if small else list(range(13, 34)) if not surf else list(range(24, 41))
            dia = [7.8, 8.5, 9.25, 9.9, 10.5] if small else [13.0, 13.25, 14.0, 14.6, 15.25, 15.6, 16.0, 16.5]
            if "Surface" in name or "Chopper" in name:
                dia = [12.5, 13.0, 14.0, 15.5, 17.0, 19.0, 21.0]
            pid = f"{name}_{mname}".replace(" ", "_").replace("(", "").replace(")", "").replace("/", "_").replace("-", "")
            out.append(dict(id=pid, name=f"{mname.title()} {name}", family=name, material=mname, blades=nb, cupped=cupped,
                            rake_deg=rake, surfacing=surf, rotation=rot, use=use, accel_mult=round(acc * ma, 3),
                            top_mult=round(top * mt, 3), ventilation_resist=round(vent + (0.05 if cupped else 0), 2),
                            slip=round(slip + flex * 0.3, 3), durability=dur, pitches_in=pitches, diameters_in=dia,
                            duoprop=rot == "pair"))
    return dict(designs=out, note="Prop speed = engine rpm / gear ratio x pitch x (1 - slip). Higher pitch: more top "
                "speed but lower rpm (can lug below the power band); lower pitch: better hole shot, may hit the limiter.")


OPTIONS = dict(
    antifouling=[
        dict(id="none", name="Bare gelcoat (freshwater)", color=None, drag_mult=1.0, fouling_rate_per_day=1.0),
        dict(id="ablative_black", name="Ablative antifouling - Black", color=[0.01, 0.01, 0.012], drag_mult=1.012, fouling_rate_per_day=0.04),
        dict(id="ablative_blue", name="Ablative antifouling - Navy", color=[0.01, 0.02, 0.08], drag_mult=1.012, fouling_rate_per_day=0.04),
        dict(id="ablative_red", name="Ablative antifouling - Red", color=[0.25, 0.02, 0.015], drag_mult=1.012, fouling_rate_per_day=0.04),
        dict(id="hard_racing", name="Hard racing (burnished)", color=[0.03, 0.05, 0.12], drag_mult=0.985, fouling_rate_per_day=0.08),
        dict(id="copper_epoxy", name="Copper-epoxy (long life)", color=[0.35, 0.12, 0.05], drag_mult=1.0, fouling_rate_per_day=0.02),
        dict(id="silicone_foul_release", name="Silicone foul-release", color=[0.02, 0.02, 0.025], drag_mult=0.98, fouling_rate_per_day=0.03),
    ],
    fouling=dict(note="Growth level 0..1 builds up per day in salt water and raises drag up to +35%; clean at a port.",
                 max_drag_increase=0.35),
    paints=[
        ["Arctic White", [0.85, 0.86, 0.86]], ["Navy", [0.005, 0.02, 0.12]], ["Racing Red", [0.55, 0.01, 0.01]],
        ["Gloss Black", [0.008, 0.008, 0.009]], ["Ocean Teal", [0.0, 0.25, 0.28]], ["Sunburst Yellow", [0.85, 0.55, 0.0]],
        ["Metallic Silver", [0.45, 0.47, 0.5]], ["Forest Green", [0.01, 0.15, 0.04]], ["Electric Blue", [0.0, 0.12, 0.7]],
        ["Sea Foam", [0.45, 0.7, 0.62]], ["Sand", [0.6, 0.5, 0.33]], ["Orange", [0.9, 0.22, 0.0]],
        ["Varnished Mahogany", [0.18, 0.05, 0.015]], ["Metalflake Purple", [0.18, 0.0, 0.35]], ["Metalflake Red", [0.6, 0.0, 0.02]],
    ],
    stripes=["None", "Single", "Double", "Sweep", "Boot stripe", "Full wrap"],
    deck=["Arctic White nonskid", "Grey nonskid", "Teak", "Synthetic teak", "EVA foam - Grey", "EVA foam - Tan"],
    upholstery=["Bone White", "Sand", "Charcoal", "Navy", "Cognac Leather", "Red", "Two-tone White/Navy", "Two-tone White/Red"],
    stitching=["Matching", "White", "Navy", "Red", "Orange", "Yellow", "Contrast Black"],
    seat_styles=["Bench", "Bucket", "Flip-up bolster", "Captain's chair", "Leaning post"],
    steering_wheels=["Stainless 5-spoke", "Sport 3-spoke", "Classic wood", "Racing carbon", "Destroyer"],
    glass_tint=["Clear", "Light smoke", "Dark smoke", "Blue"],
    tops=["None", "Bimini", "T-top", "Hardtop", "Radar arch"],
    electronics=["Basic gauges", "Single 9in chartplotter", "Dual 16in glass helm", "Triple 24in glass helm"],
    accessories=["Trim tabs", "Jack plate (hydraulic)", "Power-assist steering", "Joystick docking (multi-engine)",
                 "Bow thruster", "Trolling motor", "Shallow-water anchor", "Underwater LEDs", "Spotlight", "Radar",
                 "Outriggers", "Livewell", "Swim platform extension", "Tower speakers", "Wake shaper", "Ballast tanks"],
    jack_plate_in=[0, 10],
    trim_tabs=True,
)


def main():
    import rules
    hs = hulls()
    for h in hs:
        h["length_options_m"] = rules.length_options(h)
        p = rules.capacity(h)
        h["plate"] = dict(max_hp=p["max_hp"], max_engine_weight_kg=p["max_engine_weight_kg"], max_engines=p["max_engines"])
    cat = dict(version=2, engines=engines(), hulls=hs, propellers=props(), options=OPTIONS, rules=rules.rules_json())
    os.makedirs(os.path.dirname(OUT), exist_ok=True)
    with open(OUT, "w") as f:
        json.dump(cat, f, indent=1)
    print(f"{len(cat['hulls'])} hulls, {len(cat['engines'])} engines, {len(cat['propellers']['designs'])} propeller designs -> {os.path.normpath(OUT)}")


if __name__ == "__main__":
    main()
