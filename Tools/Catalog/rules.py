"""Engine/hull compatibility rules: horsepower rating, length options, physical limits and the ways around them.

The game reads the same numbers from catalog.json ("rules"); this module is the reference implementation
and is used to sanity-test every hull/engine combination.

Philosophy (as in real life):
  * every hull has a capacity plate (max HP, max engine weight, max engines) that scales with the length you build it at
  * the player can raise those limits with real-world modifications (reinforced transom, bracket, offshore re-lamination)
  * "Unrestricted" sandbox mode lets you fit anything; going over the plate is allowed but the physics punish it
    (stern squat, porpoising, chine-walk, swamping at rest, structural stress)
  * some limits are pure physics and never go away: engines must physically fit across the transom
"""
import math

FT = 3.28084
LB = 2.20462

# modifications that raise the capacity plate: id -> (name, hp multiplier, weight capacity multiplier, extra hull mass kg per m, extra engine slots, description)
MODS = {
    "transom_reinforced": ("Reinforced transom (carbon/aluminium knees)", 1.20, 1.25, 4.0, 0,
                           "Stiffer transom and knees; carries more power and engine weight."),
    "bracket":            ("Outboard bracket", 1.15, 1.35, 12.0, 0,
                           "Moves the engines aft off the transom; adds buoyancy so heavier engines float the stern."),
    "offshore_laminate":  ("Offshore re-lamination + stringer upgrade", 1.50, 1.40, 18.0, 0,
                           "Race-grade structure. Heavier hull, but rated for far more power."),
    "wide_transom":       ("Transom extension (wider engine pad)", 1.00, 1.10, 10.0, 1,
                           "Widens the engine pad so one more engine fits."),
}

ENGINE_SPACING_M = 0.66   # 26 in centre-to-centre, industry minimum for outboards
MIN_HP_PER_TONNE_PLANING = 25.0


def length_options(hull):
    """Lengths (m) a hull mould can be built at: ~ -15 % to +20 % in 1 ft steps."""
    L0 = hull["length_m"]
    lo, hi = L0 * 0.85, L0 * 1.20
    steps = int((hi - lo) * FT) + 1
    return [round(lo + i / FT, 2) for i in range(steps + 1) if lo + i / FT <= hi + 1e-6]


def scaled_hull(hull, length_m):
    """Hull dimensions/mass at a stretched or shortened length."""
    k = length_m / hull["length_m"]
    beam = hull["beam_m"] * k ** 0.5        # beam grows slower than length
    depth = hull["depth_m"] * k ** 0.6
    mass = hull["dry_mass_kg"] * k * (k ** 0.5) * (k ** 0.6)  # ~ L x B x D scaling of laminate area
    return dict(hull, length_m=round(length_m, 2), beam_m=round(beam, 2), depth_m=round(depth, 2),
                dry_mass_kg=round(mass), fuel_l=round(hull["fuel_l"] * k ** 2))


def uscg_small_boat_hp(length_m, beam_m):
    """US capacity-plate formula for boats under 20 ft (remote steering, transom >= 20 in)."""
    f = length_m * FT * beam_m * FT
    if f <= 35:
        return 3
    if f <= 39:
        return 5
    if f <= 42:
        return 7.5
    if f <= 45:
        return 10
    if f <= 52:
        return 15
    return round((2 * f - 90) / 5) * 5


def capacity(hull, length_m=None, mods=()):
    """Capacity plate for a hull at a length with modifications."""
    h = scaled_hull(hull, length_m or hull["length_m"])
    k = h["length_m"] / hull["length_m"]
    hp = hull["max_hp"] * k ** 1.6 * (h["beam_m"] / hull["beam_m"])
    if k < 1.0 and h["length_m"] < 6.1 and "outboard" in hull["drives"]:
        # shortened small boats fall under the small-boat plate formula (never below 60 % of scaled rating)
        hp = min(hp, max(uscg_small_boat_hp(h["length_m"], h["beam_m"]), hp * 0.6))
    weight = max(0.38 * h["dry_mass_kg"], 1.6 * hp + 30) * (1.0 if "outboard" in hull["drives"] else 0.6)
    lo, hi = hull["engine_count"]
    pad = h["beam_m"] * {"offshore_cat": 0.8, "cat_console": 0.8, "performance_cat": 0.8, "gofast": 0.95}.get(hull["style"], 0.62)
    fit = max(1, int(pad / ENGINE_SPACING_M) + 1) if pad >= ENGINE_SPACING_M else 1
    slots = min(hi + (1 if k >= 1.12 else 0), fit)
    extra_mass = 0.0
    for m in mods:
        _, hm, wm, kg_per_m, add, _ = MODS[m]
        hp *= hm
        weight *= wm
        slots = min(slots + add, fit + add)
        extra_mass += kg_per_m * h["length_m"]
    return dict(hull=h, max_hp=int(round(hp / 5) * 5) or 2, max_engine_weight_kg=round(weight),
                max_engines=slots, min_engines=lo, physical_fit=fit, extra_mass_kg=round(extra_mass))


def check(hull, engines, length_m=None, mods=(), unrestricted=False, catalog_shafts=True):
    """Validate a build. engines: list of engine dicts. Returns dict(ok, errors, warnings, penalties, fixes, plate)."""
    plate = capacity(hull, length_m, mods)
    h = plate["hull"]
    errors, warns, fixes = [], [], []
    n = len(engines)
    tot_hp = sum(e["hp"] for e in engines)
    tot_w = sum(e["weight_kg"] for e in engines)
    drives = {e["type"] for e in engines}
    # hard physics: never bypassed
    if n > plate["physical_fit"] + (1 if "wide_transom" in mods else 0):
        errors.append(f"{n} engines do not physically fit on a {h['beam_m']:.2f} m transom (max {plate['physical_fit']}).")
        fixes.append("Fit fewer engines, build the hull longer (wider), or add 'wide_transom'.")
    bad = [d for d in drives if d not in hull["drives"] and not (d == "outboard" and "bracket" in mods)]
    if bad:
        errors.append(f"This hull has no provision for {', '.join(bad)} drives (supports {', '.join(hull['drives'])}).")
        if "outboard" in bad:
            fixes.append("Add the 'bracket' mod to convert to outboard power.")
    if n < plate["min_engines"]:
        errors.append(f"Needs at least {plate['min_engines']} engines.")
    blocking = list(errors)
    # rating limits: blocking unless unrestricted
    over_hp = tot_hp / plate["max_hp"]
    over_w = tot_w / max(plate["max_engine_weight_kg"], 1)
    if n > plate["max_engines"]:
        (warns if unrestricted else errors).append(f"Plate allows {plate['max_engines']} engines, you fitted {n}.")
    if over_hp > 1.0:
        (warns if unrestricted else errors).append(f"{tot_hp:g} hp exceeds the {plate['max_hp']} hp rating ({over_hp*100:.0f} %).")
        for m, v in MODS.items():
            if m not in mods and v[1] > 1.0 and plate["max_hp"] * v[1] >= tot_hp:
                fixes.append(f"Add '{m}' ({v[0]}) -> rating {int(plate['max_hp'] * v[1])} hp.")
        fixes.append("Or build the hull longer, or switch on Unrestricted mode (with physics penalties).")
    if over_w > 1.0:
        (warns if unrestricted else errors).append(f"Engine weight {tot_w} kg exceeds transom capacity {plate['max_engine_weight_kg']} kg.")
        fixes.append("Use lighter engines (two-strokes are lighter), add 'bracket' or 'transom_reinforced'.")
    mass = h["dry_mass_kg"] + plate["extra_mass_kg"] + tot_w
    hp_t = tot_hp / (mass / 1000.0)
    if engines and hp_t < MIN_HP_PER_TONNE_PLANING and not any(e.get("type") == "inboard" and hull["style"] == "trawler" for e in engines):
        warns.append(f"Underpowered: {hp_t:.0f} hp/tonne, it will struggle to get on plane.")
    for e in engines:
        if catalog_shafts and e.get("shafts_in") and h["depth_m"] * 39.37 * 0.45 > max(e["shafts_in"]) + 6:
            warns.append(f"{e['name']}: longest shaft {max(e['shafts_in'])} in is short for this transom; use a jack plate/bracket lowered.")
    # physics penalties for over-rated builds (used by the simulator)
    pen = dict(
        stern_squat=round(max(0.0, over_w - 1.0) * 0.6, 3),
        porpoise_tendency=round(max(0.0, over_hp - 1.0) * 0.8, 3),
        chine_walk=round(max(0.0, over_hp - 1.15) * 0.7, 3),
        swamp_risk_at_rest=round(max(0.0, over_w - 1.25) * 1.2, 3),
        structural_stress=round(max(0.0, over_hp - 1.0) * 0.5 + max(0.0, over_w - 1.0) * 0.5, 3),
    )
    ok = not (blocking if unrestricted else errors)
    return dict(ok=ok, errors=blocking if unrestricted else errors, warnings=warns, fixes=fixes, penalties=pen,
                plate=dict((k, v) for k, v in plate.items() if k != "hull"), hull=h, total_hp=tot_hp,
                total_engine_weight_kg=tot_w, all_up_mass_kg=round(mass), hp_per_tonne=round(hp_t, 1))


def rules_json():
    return dict(mods={k: dict(name=v[0], hp_mult=v[1], weight_mult=v[2], hull_kg_per_m=v[3], extra_engine_slots=v[4],
                              description=v[5]) for k, v in MODS.items()},
                engine_spacing_m=ENGINE_SPACING_M, min_hp_per_tonne_planing=MIN_HP_PER_TONNE_PLANING,
                length_range=[0.85, 1.20], length_step_ft=1,
                scaling=dict(beam_exp=0.5, depth_exp=0.6, hp_exp=1.6, engine_weight_frac_outboard=0.38,
                             engine_weight_frac_inboard=0.228, engine_weight_min="1.6*max_hp+30", extra_engine_slot_at_length_k=1.12),
                penalties=dict(stern_squat="0.6*(weight_ratio-1)", porpoise_tendency="0.8*(hp_ratio-1)",
                               chine_walk="0.7*(hp_ratio-1.15)", swamp_risk_at_rest="1.2*(weight_ratio-1.25)",
                               structural_stress="0.5*(hp_ratio-1)+0.5*(weight_ratio-1)"),
                unrestricted_mode="Sandbox toggle: fit anything that physically fits; over-plate builds get the penalties.")
