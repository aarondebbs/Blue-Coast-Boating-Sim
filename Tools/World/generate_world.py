"""Generate the Blue Coast open world: one large coastal region (default 81.3 km x 81.3 km).

Outputs (Data/World/):
  heightmap_8129.png  16-bit grayscale landscape heightmap for UE (Landscape > Import from file, World Partition on)
  world.json          world scale, sea level and every location (ports, marinas, beaches, slipways, fuel docks,
                      sandbars / party coves, fishing grounds, speed-run lanes, lighthouses, wrecks, islands, rivers)
  map_preview.png     annotated chart of the whole world (for the in-game map too)

Scale: 8129 px at 10 m/px = 81.28 km per side. At 35 kn (18 m/s) crossing the diagonal takes ~1.7 h; following the
coastline takes many hours. UE import settings are written into world.json (scale XY = 1000 cm, Z scale).
Usage: python generate_world.py [--size 8129] [--seed 7] [--preview-only]
"""
import argparse
import json
import math
import os

import numpy as np
from PIL import Image, ImageDraw, ImageFont
from scipy import ndimage

OUT = os.path.join(os.path.dirname(__file__), "..", "..", "Data", "World")
WORLD_KM = 120.0
TILES = 4                            # 4 x 4 landscape tiles for World Partition import
TILE_PX = 4033                       # per tile (UE-friendly size); whole world = 16129 px -> 7.44 m/px
M_PER_PX = WORLD_KM * 1000 / 2048    # analysis grid resolution (set in main)
Z_MIN, Z_MAX = -150.0, 900.0         # metres: sea floor to mountain tops
SEA_LEVEL = 0.0

PORT_NAMES = ["Port Halcyon", "Saltmarsh Harbour", "Cape Verity Marina", "Kestrel Bay", "Old Quay", "Brightwater",
              "Coral Point Marina", "Fisher's Rest", "Ravenscar Harbour", "Lantern Cove", "Sandpiper Quay", "Driftwood",
              "Northreach", "Sunfall Marina", "Gull Island Harbour", "Tidewater"]
BEACH_NAMES = ["Silver Strand", "Paradise Sands", "Long Beach", "Shell Bay", "Whitehaven Beach", "Turtle Beach",
               "Sunset Strand", "Pebble Bay", "Dune Run", "Crescent Beach", "Palm Shore", "Sandy Hook", "Blue Lagoon",
               "Seal Rock Beach", "Golden Mile", "Smugglers Beach", "Coconut Cove", "Breakers Beach"]
ISLAND_NAMES = ["Gull Island", "Isla Brava", "Hermit Isle", "Twin Keys", "Lone Pine Key", "Skerry Rocks", "Pelican Key",
                "Iron Isle", "Mangrove Key", "Smugglers Isle", "Seahorse Key", "Black Rock", "Ember Isle", "Puffin Isle"]


def spectral_noise(n, beta, rng):
    """Gaussian random field with 1/f^beta power spectrum (fractal terrain)."""
    k = np.fft.fftfreq(n)
    kx, ky = np.meshgrid(k, k, indexing="ij")
    kk = np.hypot(kx, ky)
    kk[0, 0] = 1.0
    amp = kk ** (-beta / 2.0)
    amp[0, 0] = 0.0
    ph = np.exp(2j * np.pi * rng.random((n, n)))
    f = np.real(np.fft.ifft2(amp * ph))
    return (f - f.mean()) / f.std()


def build_height(n, seed):
    rng = np.random.default_rng(seed)
    base_n = min(n, 2048)
    u = np.linspace(0, 1, base_n)
    X, Y = np.meshgrid(u, u, indexing="ij")
    # large-scale layout: mainland in the north/east, open ocean south/west, a long peninsula and an archipelago
    mainland = np.clip((Y * 1.3 + X * 0.45 - 1.02) * 3.0, -1.5, 1.5)
    peninsula = 1.3 * np.exp(-(((X - 0.62) / 0.045) ** 2)) * np.clip((Y - 0.42) / 0.25, 0, 1)
    arch = np.zeros_like(X)
    for _ in range(40):
        cx, cy = rng.uniform(0.08, 0.55), rng.uniform(0.08, 0.6)
        r = rng.uniform(0.012, 0.05)
        arch += rng.uniform(0.9, 1.6) * np.exp(-(((X - cx) ** 2 + (Y - cy) ** 2) / (r * r)))
    big_island = 1.5 * np.exp(-(((X - 0.3) / 0.09) ** 2 + ((Y - 0.42) / 0.06) ** 2))
    field = mainland + peninsula + arch + big_island - 0.55
    field += 0.55 * spectral_noise(base_n, 3.2, rng) + 0.04 * spectral_noise(base_n, 2.4, rng)
    # rivers: carve meandering channels from the mainland to the sea
    rivers = []
    for rx0, ry0, rx1, ry1 in [(0.85, 0.95, 0.74, 0.62), (0.45, 0.98, 0.42, 0.7), (0.98, 0.7, 0.86, 0.5)]:
        pts = []
        for t in np.linspace(0, 1, 400):
            x = rx0 + (rx1 - rx0) * t + 0.025 * math.sin(t * 9 + rx0 * 10)
            y = ry0 + (ry1 - ry0) * t + 0.02 * math.cos(t * 7 + ry0 * 10)
            pts.append((x, y))
        rivers.append(pts)
        for x, y in pts:
            d2 = (X - x) ** 2 + (Y - y) ** 2
            field = np.minimum(field, field - 1.6 * np.exp(-d2 / (0.0016 ** 2)))
            field = np.where(d2 < 0.0016 ** 2, np.maximum(field, -0.12), field)   # rivers ~1.5 m deep, navigable
    if base_n != n:
        field = ndimage.zoom(field, n / base_n, order=3)
        rng2 = np.random.default_rng(seed + 1)
        tile = spectral_noise(1024, 2.0, rng2)
        reps = int(math.ceil(n / 1024))
        detail = np.tile(tile, (reps, reps))[:n, :n]
        field += 0.03 * detail
    # shape: shelf + beaches (flat near 0), cliffs where steep, mountains inland
    h = np.where(field < 0, field * 45.0, field)
    land = field > 0
    h = np.where(land, 0.4 + 18 * field ** 1.4 + 420 * np.clip(field - 0.45, 0, None) ** 1.5, h)
    h = np.where((field > -0.15) & (field < 0), field * 12.0, h)      # shallow shelf / sandbars
    h = np.clip(h, Z_MIN, Z_MAX)
    return h, rivers


def find_locations(h, rivers, seed):
    rng = np.random.default_rng(seed + 2)
    n = h.shape[0]
    s = max(1, n // 1024)
    hs = h[::s, ::s]
    land = hs > 0
    water = ~land
    wl, _ = ndimage.label(water)
    edge = set(np.unique(np.concatenate([wl[0], wl[-1], wl[:, 0], wl[:, -1]]))) - {0}
    sea = np.isin(wl, list(edge))
    water = sea                                    # lakes/ponds are not navigable sea
    coast = land & ndimage.binary_dilation(water) | water & ndimage.binary_dilation(land)
    # shelter = how much land surrounds a water cell (bays, harbours)
    shelter = ndimage.uniform_filter(land.astype(float), size=31)
    gy, gx = np.gradient(hs)
    slope = np.hypot(gx, gy) / (M_PER_PX * s)
    dist_land = ndimage.distance_transform_edt(water) * M_PER_PX * s
    labels, nl = ndimage.label(land)
    sizes = ndimage.sum(land, labels, range(1, nl + 1)) * (M_PER_PX * s) ** 2
    locs = []

    def to_world(i, j):
        return [round(i * s * M_PER_PX * 100.0, 1), round(j * s * M_PER_PX * 100.0, 1)]   # UE cm

    def pick(mask, score, count, min_sep_px, name_pool, kind, extra=None):
        cand = np.argwhere(mask)
        if len(cand) == 0:
            return []
        sc = score[mask] + rng.random(len(cand)) * 1e-3
        order = np.argsort(-sc)
        chosen = []
        for idx in order:
            p = cand[idx]
            if all((p[0] - q[0]) ** 2 + (p[1] - q[1]) ** 2 > min_sep_px ** 2 for q in chosen) and \
               all((p[0] - q[0]) ** 2 + (p[1] - q[1]) ** 2 > 12 ** 2 for q in [tuple(l["_px"]) for l in locs]):
                chosen.append(tuple(p))
            if len(chosen) >= count:
                break
        out = []
        for k, p in enumerate(chosen):
            d = dict(type=kind, name=name_pool[k % len(name_pool)] if name_pool else f"{kind} {k + 1}",
                     location_cm=to_world(*p), _px=p)
            if extra:
                d.update(extra(p))
            out.append(d)
        locs.extend(out)
        return out

    coast_water = coast & water & (hs > -6)
    ports = pick(coast_water & (shelter > 0.45), shelter, 14, 110, PORT_NAMES, "port",
                 lambda p: dict(services=["fuel", "slipway", "boat shop", "garage", "repair", "restaurant", "spawn"]))
    pick(coast_water & (shelter > 0.35) & (shelter < 0.6), shelter, 10, 140, [f"{p['name']} Marina" for p in ports] or None,
         "marina", lambda p: dict(services=["berths", "fuel", "spawn"]))
    beach_mask = coast & land & (slope < 0.04) & (hs < 3)
    pick(beach_mask, -slope, 22, 120, BEACH_NAMES, "beach", lambda p: dict(services=["anchorage", "swim area (5 kn zone)"]))
    pick(coast & land & (slope < 0.08) & (shelter > 0.3), shelter, 24, 90, None, "slipway",
         lambda p: dict(services=["launch/retrieve", "trailer parking"]))
    sandbar = water & (hs > -2.5) & (dist_land > 300)
    pick(sandbar, -np.abs(hs + 1), 8, 160, ["The Sandbar", "Party Cove", "Shallow Flats", "Turquoise Bank", "Sunbar",
                                          "Hidden Lagoon", "Mirror Flats", "Raft-Up Reef"], "hotspot_sandbar",
         lambda p: dict(services=["raft-up", "anchorage", "music"]))
    dropoff = water & (hs < -40) & (slope > 0.03)
    pick(dropoff, slope, 10, 200, ["The Canyon", "Marlin Ledge", "Blue Hole", "Tuna Hump", "Deep Wall", "The Shelf",
                                    "Wahoo Bank", "Shark Ridge", "Dolphin Drop", "The Abyss"], "fishing_ground")
    cl = coast & land
    thr = np.percentile(slope[cl], 90) if cl.any() else 0
    pick(cl & (slope >= thr), slope, 10, 120, ["North Head Light", "Cape Verity Light", "Black Rock Light", "Sentinel Point",
         "Gull Light", "Ravens Light", "Lantern Point", "Storm Point Light", "Harbour Light", "South Cape Light"], "lighthouse")
    pick(water & (hs < -15) & (hs > -60), rng.random(hs.shape), 9, 250, ["Wreck of the Merriweather", "Old Freighter",
         "Sunken Tug", "The Liberty Wreck", "Barge Reef", "Ghost Schooner", "Ferry Wreck", "Plane Wreck", "Steamer Ribs"], "wreck")
    pick(water & (dist_land > 1500) & (hs > -60), rng.random(hs.shape), 6, 120, ["Speed Trap Alley", "Mirror Mile",
         "The Straight", "Thunder Run", "Offshore Mile", "Glass Flats"], "hotspot_speed",
         lambda p: dict(services=["GPS speed trap", "leaderboard"]))
    pick(coast_water & (shelter > 0.3), shelter, 6, 150, ["Waterfront Bar", "Dock & Dine", "The Crab Shack", "Sunset Grill",
         "Tiki Dock", "Harbour Club"], "dock_and_dine", lambda p: dict(services=["tie-up", "restaurant"]))
    pick(water & (dist_land > 6000), rng.random(hs.shape), 2, 200, ["Platform Delta", "Platform Kilo"], "offshore_platform")
    pick(coast_water & (shelter > 0.4), shelter, 12, 160, None, "fuel_dock", lambda p: dict(services=["fuel", "ice", "bait"]))
    # islands with names
    order = np.argsort(-sizes)
    k = 0
    for li in order[1:]:
        if sizes[li] < 2e5 or k >= len(ISLAND_NAMES):
            continue
        cy = ndimage.center_of_mass(land, labels, li + 1)
        p = (int(cy[0]), int(cy[1]))
        locs.append(dict(type="island", name=ISLAND_NAMES[k], location_cm=to_world(*p), _px=p,
                         area_km2=round(sizes[li] / 1e6, 2)))
        k += 1
    # river mouths
    for ri, pts in enumerate(rivers):
        x, y = pts[-1]
        p = (int(x * (hs.shape[0] - 1)), int(y * (hs.shape[1] - 1)))
        locs.append(dict(type="river", name=["Silverrun River", "Reed River", "Kingfisher Creek"][ri],
                         location_cm=to_world(*p), _px=p, note="no-wake zone, navigable inland"))
    # speed-run lanes between pairs of ports (long open water)
    lanes = []
    if len(ports) >= 2:
        for a in range(len(ports)):
            for b in range(a + 1, len(ports)):
                pa, pb = np.array(ports[a]["_px"]), np.array(ports[b]["_px"])
                dkm = np.linalg.norm(pa - pb) * s * M_PER_PX / 1000
                # only lanes over open water (sample the straight line)
                ok = all(not land[int(pa[0] + (pb[0] - pa[0]) * u), int(pa[1] + (pb[1] - pa[1]) * u)]
                         for u in np.linspace(0.05, 0.95, 60))
                if 10 < dkm < 60 and ok:
                    lanes.append((dkm, a, b))
        lanes.sort(reverse=True)
        for dkm, a, b in lanes[:6]:
            locs.append(dict(type="speed_run", name=f"{ports[a]['name']} - {ports[b]['name']} Run",
                             start_cm=ports[a]["location_cm"], end_cm=ports[b]["location_cm"], length_km=round(dkm, 1),
                             _px=ports[a]["_px"]))
    return locs, s


def preview(h, locs, s, path):
    hs = h[::s, ::s]
    n = hs.shape[0]
    img = np.zeros((n, n, 3), np.float32)
    deep, shelf = np.array([0.02, 0.12, 0.30]), np.array([0.15, 0.55, 0.65])
    t = np.clip(-hs / 80.0, 0, 1)[..., None]
    water = shelf * (1 - t) + deep * t
    land_t = np.clip(hs / 400.0, 0, 1)[..., None]
    land = np.array([0.85, 0.80, 0.58]) * (hs[..., None] < 3) + (np.array([0.25, 0.45, 0.2]) * (1 - land_t) + np.array([0.55, 0.5, 0.45]) * land_t) * (hs[..., None] >= 3)
    img = np.where(hs[..., None] > 0, land, water)
    gy, gx = np.gradient(hs)
    shade = np.clip(1 + (gx - gy) * 0.02, 0.6, 1.3)[..., None]
    img = np.clip(img * np.where(hs[..., None] > 0, shade, 1), 0, 1)
    im = Image.fromarray((img.transpose(1, 0, 2)[::-1] * 255).astype(np.uint8)).resize((2048, 2048), Image.LANCZOS)
    dr = ImageDraw.Draw(im)
    try:
        font = ImageFont.truetype("/usr/share/fonts/truetype/dejavu/DejaVuSans-Bold.ttf", 18)
        small = ImageFont.truetype("/usr/share/fonts/truetype/dejavu/DejaVuSans.ttf", 13)
    except OSError:
        font = small = ImageFont.load_default()
    col = dict(port=(220, 30, 30), marina=(240, 120, 0), beach=(255, 220, 0), slipway=(160, 80, 255), hotspot_sandbar=(255, 0, 200),
               fishing_ground=(0, 255, 160), lighthouse=(255, 255, 255), wreck=(120, 120, 120), offshore_platform=(0, 0, 0),
               fuel_dock=(0, 200, 255), island=(30, 60, 20), river=(0, 90, 255))
    k = 2048 / n

    def P(px):
        return (px[0] * k, (n - 1 - px[1]) * k)

    for l in locs:
        if l["type"] == "speed_run":
            continue
        x, y = P(l["_px"])
        c = col.get(l["type"], (255, 255, 255))
        r = 9 if l["type"] in ("port",) else 6
        dr.ellipse([x - r, y - r, x + r, y + r], fill=c, outline=(0, 0, 0))
        if l["type"] in ("port", "island", "hotspot_sandbar", "river", "offshore_platform"):
            dr.text((x + 11, y - 9), l["name"], fill=(255, 255, 255), font=font, stroke_width=3, stroke_fill=(0, 0, 0))
        elif l["type"] in ("beach", "fishing_ground", "wreck"):
            dr.text((x + 8, y - 7), l["name"], fill=(255, 255, 230), font=small, stroke_width=2, stroke_fill=(0, 0, 0))
    for l in locs:
        if l["type"] == "speed_run":
            a = [v / (M_PER_PX * 100 * s) for v in l["start_cm"]]
            b = [v / (M_PER_PX * 100 * s) for v in l["end_cm"]]
            dr.line([P(a), P(b)], fill=(255, 80, 80), width=2)
    # legend + scale bar
    y0 = 20
    for name, c in col.items():
        dr.rectangle([20, y0, 36, y0 + 16], fill=c, outline=(0, 0, 0))
        dr.text((44, y0 - 1), name.replace("_", " "), fill=(255, 255, 255), font=small, stroke_width=2, stroke_fill=(0, 0, 0))
        y0 += 22
    km10 = 10000 / (M_PER_PX * s) * k
    dr.rectangle([20, 2010, 20 + km10, 2020], fill=(255, 255, 255), outline=(0, 0, 0))
    dr.text((24, 1985), "10 km", fill=(255, 255, 255), font=font, stroke_width=3, stroke_fill=(0, 0, 0))
    im.save(path)


def value_noise(x, y, seed):
    """Smooth lattice noise evaluated at world coordinates (continuous across tiles)."""
    xi, yi = np.floor(x).astype(np.int64), np.floor(y).astype(np.int64)
    fx, fy = x - xi, y - yi
    ux, uy = fx * fx * (3 - 2 * fx), fy * fy * (3 - 2 * fy)

    def hsh(i, j):
        v = (i * 374761393 + j * 668265263 + seed * 2147483647) & 0xFFFFFFFF
        v = (v ^ (v >> 13)) * 1274126177 & 0xFFFFFFFF
        return (v & 0xFFFF) / 32767.5 - 1.0

    a, b, c, d = hsh(xi, yi), hsh(xi + 1, yi), hsh(xi, yi + 1), hsh(xi + 1, yi + 1)
    return (a * (1 - ux) + b * ux) * (1 - uy) + (c * (1 - ux) + d * ux) * uy


def export_tiles(h_base, seed):
    """Upsample the 2048 base to TILES x TILES tiles of TILE_PX and add continuous fine detail (dunes, rocks, gullies)."""
    os.makedirs(os.path.join(OUT, "tiles"), exist_ok=True)
    full = TILES * (TILE_PX - 1) + 1
    nb = h_base.shape[0]
    for tx in range(TILES):
        for ty in range(TILES):
            gx0, gy0 = tx * (TILE_PX - 1), ty * (TILE_PX - 1)
            gi = np.arange(TILE_PX) + gx0
            gj = np.arange(TILE_PX) + gy0
            GI, GJ = np.meshgrid(gi, gj, indexing="ij")
            bi, bj = GI * (nb - 1) / (full - 1), GJ * (nb - 1) / (full - 1)
            h = ndimage.map_coordinates(h_base, [bi, bj], order=3, mode="nearest")
            wx, wy = GI * WORLD_KM * 1000 / (full - 1), GJ * WORLD_KM * 1000 / (full - 1)   # metres
            det = np.zeros_like(h)
            for o, (wl, amp) in enumerate([(400, 6.0), (150, 2.5), (60, 1.0), (25, 0.4)]):
                det += amp * value_noise(wx / wl, wy / wl, seed + o)
            land_w = np.clip(h / 8.0, 0, 1)                 # detail mostly on land, gentle on beaches/sea floor
            h = h + det * (0.15 + 0.85 * land_w)
            h = np.where((h_base.min() < 0) & (np.abs(h) < 1.0), h * 0.6, h)   # keep the waterline crisp
            q = np.clip((h - Z_MIN) / (Z_MAX - Z_MIN) * 65535, 0, 65535).astype(np.uint16)
            Image.fromarray(q.T[::-1].copy()).save(os.path.join(OUT, "tiles", f"height_x{tx}_y{TILES - 1 - ty}.png"))
            print("tile", tx, ty, flush=True)


def main():
    ap = argparse.ArgumentParser()
    ap.add_argument("--size", type=int, default=8129)
    ap.add_argument("--seed", type=int, default=7)
    ap.add_argument("--preview-only", action="store_true")
    a = ap.parse_args()
    os.makedirs(OUT, exist_ok=True)
    global M_PER_PX
    n = 2048
    M_PER_PX = WORLD_KM * 1000 / n
    h, rivers = build_height(n, a.seed)
    locs, s = find_locations(h, rivers, a.seed)
    km = WORLD_KM
    info = dict(
        size_px=n, metres_per_px=M_PER_PX, size_km=round(km, 2), sea_level_m=SEA_LEVEL, z_min_m=Z_MIN, z_max_m=Z_MAX,
        ue_import=dict(heightmap_tiles="tiles/height_x{X}_y{Y}.png", tiles=TILES, tile_px=TILE_PX,
                       scale_xy_cm=round(WORLD_KM * 1e5 / (TILES * (TILE_PX - 1)), 3),
                       scale_z=round((Z_MAX - Z_MIN) * 100 / 512.0, 3),   # UE: 100% Z scale = 512 m range
                       location_z_cm=round((Z_MAX + Z_MIN) / 2 * 100, 1), world_partition=True,
                       water_ocean_z_cm=0.0,
                       note="Landscape > Import from File (pick height_x0_y0.png), Section Size 63x63 quads, 4x4 sections per component, then set the Landscape actor Location to (-6000000, -6000000, location_z_cm). Water Body Ocean at Z=0."),
        crossing_time_h_at_35kn=round(km * math.sqrt(2) * 1000 / (35 * 0.5144) / 3600, 2),
        locations=[{k: v for k, v in l.items() if k != "_px"} for l in locs],
    )
    for l in info["locations"]:
        l["id"] = f"{l['type']}_{l['name']}".replace(" ", "_").replace("'", "")
    with open(os.path.join(OUT, "world.json"), "w") as f:
        json.dump(info, f, indent=1)
    # Copy the game reads in packaged builds (Content/Data/World is staged as plain files).
    content = os.path.join(os.path.dirname(os.path.dirname(OUT)), "Content", "Data", "World")
    os.makedirs(content, exist_ok=True)
    with open(os.path.join(content, "world.json"), "w") as f:
        json.dump(info, f, indent=1)
    if not a.preview_only:
        export_tiles(h, a.seed)
    preview(h, locs, s, os.path.join(OUT, "map_preview.png"))
    from collections import Counter
    print(f"{km:.1f} km world, {len(locs)} locations:", dict(Counter(l['type'] for l in locs)),
          f"diagonal at 35 kn: {info['crossing_time_h_at_35kn']} h")


if __name__ == "__main__":
    main()
