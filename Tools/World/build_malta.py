"""Builds the game world from the real Maltese islands (Malta, Gozo, Comino and the islets).

Land heights: Copernicus GLO-30 elevation model (30 m), tiles N35E014 and N36E014, from the public bucket
  https://copernicus-dem-30m.s3.amazonaws.com/ (pass the folder holding the two .tif files).
Sea floor: estimated from distance to the coast (no public bathymetry is fetched): shallow bays, 50-100 m offshore.

Writes, like Tools/World/generate_world.py did for the old fictional map:
  Data/World/tiles/height_x{X}_y{Y}.png   4 x 4 tiles of 4033 px, 16-bit, heights -150 .. 900 m
  Data/World/world.json                   locations (real harbours, bays, wrecks, lighthouses), map size
  Data/World/map_preview.png              chart for the in-game map
World: 48 km square centred on the islands; X east, Y north; 2.98 m per tile pixel.
Usage: python build_malta.py <dem_folder>"""
import json, math, os, sys
import numpy as np
from PIL import Image, ImageDraw, ImageFont
from scipy import ndimage
import tifffile

HERE = os.path.dirname(os.path.abspath(__file__))
ROOT = os.path.join(HERE, "..", "..")
OUT = os.path.join(ROOT, "Data", "World")
WORLD_KM = 48.0
TILES, TILE_PX = 4, 4033
FULL = TILES * (TILE_PX - 1) + 1
Z_MIN, Z_MAX = -150.0, 900.0
LAT0, LON0 = 35.93, 14.38
M_LAT = 110574.0
M_LON = 111320.0 * math.cos(math.radians(LAT0))

# Real places (approximate positions; harbour/beach points are snapped to the water's edge)
PLACES = [
    # ports
    ("port", "Valletta Grand Harbour", 35.8935, 14.5185, ["fuel", "slipway", "boat shop", "garage", "repair", "restaurant", "spawn"]),
    ("port", "Marsaxlokk", 35.8420, 14.5440, ["fuel", "slipway", "repair", "restaurant", "spawn"]),
    ("port", "Marsaskala", 35.8615, 14.5665, ["slipway", "restaurant", "spawn"]),
    ("port", "St Paul's Bay", 35.9500, 14.4040, ["fuel", "slipway", "boat shop", "restaurant", "spawn"]),
    ("port", "Cirkewwa", 35.9890, 14.3290, ["spawn"]),
    ("port", "Mgarr (Gozo)", 36.0245, 14.2985, ["fuel", "slipway", "boat shop", "garage", "repair", "restaurant", "spawn"]),
    ("port", "Marsalforn", 36.0720, 14.2580, ["slipway", "restaurant", "spawn"]),
    ("port", "Sliema", 35.9050, 14.5060, ["restaurant", "boat shop", "spawn"]),
    # marinas
    ("marina", "Msida & Ta' Xbiex Marina", 35.8975, 14.4955, ["berths", "fuel", "spawn"]),
    ("marina", "Grand Harbour Marina", 35.8885, 14.5200, ["berths", "fuel", "spawn"]),
    ("marina", "Portomaso Marina", 35.9215, 14.4925, ["berths", "spawn"]),
    ("marina", "Mgarr Marina", 36.0255, 14.2965, ["berths", "fuel", "spawn"]),
    # fuel
    ("fuel_dock", "Msida fuel berth", 35.8960, 14.4930, ["fuel", "ice", "bait"]),
    ("fuel_dock", "Marsaxlokk fuel", 35.8405, 14.5420, ["fuel", "ice", "bait"]),
    ("fuel_dock", "St Paul's Bay fuel", 35.9480, 14.4010, ["fuel", "ice"]),
    ("fuel_dock", "Mgarr fuel", 36.0240, 14.2995, ["fuel", "ice", "bait"]),
    # slipways
    ("slipway", "Ghar Lapsi", 35.8265, 14.4230, ["launch/retrieve", "trailer parking"]),
    ("slipway", "Wied iz-Zurrieq", 35.8200, 14.4565, ["launch/retrieve"]),
    ("slipway", "Mistra Bay", 35.9575, 14.3830, ["launch/retrieve", "trailer parking"]),
    ("slipway", "Salina Bay", 35.9480, 14.4225, ["launch/retrieve", "trailer parking"]),
    ("slipway", "Birzebbuga", 35.8250, 14.5285, ["launch/retrieve", "trailer parking"]),
    ("slipway", "Dwejra Inland Sea", 36.0500, 14.1895, ["launch/retrieve"]),
    ("slipway", "Xlendi", 36.0290, 14.2150, ["launch/retrieve"]),
    # beaches
    ("beach", "Golden Bay", 35.9340, 14.3440, ["anchorage", "swim area (5 kn zone)"]),
    ("beach", "Mellieha Bay", 35.9730, 14.3560, ["anchorage", "swim area (5 kn zone)"]),
    ("beach", "Paradise Bay", 35.9835, 14.3330, ["anchorage"]),
    ("beach", "Pretty Bay", 35.8255, 14.5270, ["anchorage", "swim area (5 kn zone)"]),
    ("beach", "Ramla Bay", 36.0620, 14.2840, ["anchorage", "swim area (5 kn zone)"]),
    ("beach", "Hondoq ir-Rummien", 36.0205, 14.3090, ["anchorage"]),
    ("beach", "Gnejna Bay", 35.9195, 14.3440, ["anchorage"]),
    ("beach", "St Peter's Pool", 35.8340, 14.5620, ["anchorage"]),
    # hotspots / dock and dine
    ("hotspot_sandbar", "Blue Lagoon", 36.0135, 14.3235, ["raft-up", "anchorage", "music"]),
    ("hotspot_sandbar", "Crystal Lagoon", 36.0090, 14.3360, ["raft-up", "anchorage"]),
    ("hotspot_speed", "Qawra Straight", 35.9720, 14.4450, ["GPS speed trap", "leaderboard"]),
    ("hotspot_speed", "Gozo Channel Run", 36.0050, 14.2750, ["GPS speed trap", "leaderboard"]),
    ("dock_and_dine", "St Julian's Bay", 35.9195, 14.4905, ["tie-up", "restaurant"]),
    ("dock_and_dine", "Xlendi Bay", 36.0295, 14.2160, ["tie-up", "restaurant"]),
    ("dock_and_dine", "Marsaxlokk waterfront", 35.8415, 14.5455, ["tie-up", "restaurant"]),
    # lighthouses
    ("lighthouse", "Delimara Light", 35.8290, 14.5650, []),
    ("lighthouse", "Giordan Light", 36.0720, 14.2180, []),
    ("lighthouse", "St Elmo Breakwater Light", 35.9030, 14.5230, []),
    # wrecks (dive sites)
    ("wreck", "Um El Faroud", 35.8230, 14.4370, []),
    ("wreck", "Rozi tug", 35.9895, 14.3335, []),
    ("wreck", "P29 patrol boat", 35.9870, 14.3360, []),
    ("wreck", "Imperial Eagle", 35.9585, 14.4140, []),
    ("wreck", "MV Karwela", 36.0215, 14.3050, []),
    # fishing grounds
    ("fishing_ground", "Hurd's Bank", 35.9000, 14.6200, []),
    ("fishing_ground", "Filfla Bank", 35.7750, 14.4000, []),
    ("fishing_ground", "North Comino Ground", 36.0450, 14.3600, []),
    # islands
    ("island", "Malta", 35.8900, 14.4300, []),
    ("island", "Gozo", 36.0420, 14.2450, []),
    ("island", "Comino", 36.0110, 14.3350, []),
    ("island", "Filfla", 35.7875, 14.4100, []),
    ("island", "St Paul's Islands", 35.9660, 14.4000, []),
    ("island", "Fungus Rock", 36.0460, 14.1900, []),
]
SHORE = {"port", "marina", "fuel_dock", "slipway", "beach", "dock_and_dine", "lighthouse"}
OFFSHORE = {"wreck", "fishing_ground", "hotspot_speed", "hotspot_sandbar"}


def to_xy(lat, lon):
    return (lon - LON0) * M_LON, (lat - LAT0) * M_LAT


def load_dem(folder):
    n35 = tifffile.imread(os.path.join(folder, "n35e014.tif")).astype(np.float32)
    n36 = tifffile.imread(os.path.join(folder, "n36e014.tif")).astype(np.float32)
    dem = np.vstack([n36, n35])          # rows: 37N (top) .. 35N; cols 14E .. 15E
    return dem


def dem_rc(lat, lon):
    return (37.0 - lat) * 3600 - 0.5, (lon - 14.0) * 3600 - 0.5


def sea_floor(dem):
    """Combined field on the DEM grid: land heights, estimated depths at sea."""
    r0, r1 = int(dem_rc(36.20, 14)[0]), int(dem_rc(35.66, 14)[0])
    c0, c1 = int(dem_rc(36, 14.06)[1]), int(dem_rc(36, 14.70)[1])
    crop = dem[r0:r1, c0:c1].copy()
    land = crop > 0.4
    land = ndimage.binary_opening(land, iterations=1) | (crop > 3.0)
    d = ndimage.distance_transform_edt(~land, sampling=(3600 ** -1 * M_LAT, 3600 ** -1 * M_LON))
    rng = np.random.default_rng(3)
    noise = ndimage.gaussian_filter(rng.standard_normal(crop.shape), 18) * 40
    depth = 1.2 + 40 * (1 - np.exp(-d / 900)) + 70 * (1 - np.exp(-np.maximum(d - 2500, 0) / 5000)) + noise * np.clip(d / 3000, 0, 1)
    depth = np.maximum(depth, 0.8)
    # the Gozo / Comino channel is shallow (about 20-40 m)
    lat = 36.20 - (np.arange(crop.shape[0]) + 0.5) / 3600
    lon = 14.06 + (np.arange(crop.shape[1]) + 0.5) / 3600
    LA, LO = np.meshgrid(lat, lon, indexing="ij")
    chan = np.exp(-(((LA - 36.005) / 0.02) ** 2 + ((LO - 14.31) / 0.05) ** 2))
    depth = depth * (1 - 0.55 * chan)
    h = np.where(land, np.maximum(crop, 0.5), -depth)
    return h, (r0, c0)


def snap(h, org, lat, lon, want_land_edge=True, max_m=1500):
    """Nearest grid point on the water's edge (land next to water), or nearest water for offshore places."""
    r, c = dem_rc(lat, lon)
    r, c = int(round(r)) - org[0], int(round(c)) - org[1]
    R = int(max_m / 30) + 1
    best, bd = (r, c), 1e18
    for dr in range(-R, R + 1):
        for dc in range(-R, R + 1):
            rr, cc = r + dr, c + dc
            if not (1 <= rr < h.shape[0] - 1 and 1 <= cc < h.shape[1] - 1):
                continue
            if want_land_edge:
                ok = h[rr, cc] > 0 and (h[rr - 1:rr + 2, cc - 1:cc + 2] < 0).any()
            else:
                ok = h[rr, cc] < -3
            if ok:
                dd = (dr * 30.7) ** 2 + (dc * 24.9) ** 2
                if dd < bd:
                    best, bd = (rr, cc), dd
    rr, cc = best
    return 37.0 - (rr + org[0] + 0.5) / 3600, 14.0 + (cc + org[1] + 0.5) / 3600


def export_tiles(h, org):
    os.makedirs(os.path.join(OUT, "tiles"), exist_ok=True)
    cell = WORLD_KM * 1000 / (FULL - 1)
    for tx in range(TILES):
        for ty in range(TILES):
            gi = np.arange(TILE_PX) + tx * (TILE_PX - 1)
            gj = np.arange(TILE_PX) + ty * (TILE_PX - 1)
            GI, GJ = np.meshgrid(gi, gj, indexing="ij")
            x = -WORLD_KM * 500 + GI * cell
            y = -WORLD_KM * 500 + GJ * cell
            lat = LAT0 + y / M_LAT
            lon = LON0 + x / M_LON
            r, c = dem_rc(lat, lon)
            v = ndimage.map_coordinates(h, [r - org[0], c - org[1]], order=1, mode="nearest", cval=-120)
            q = np.clip((v - Z_MIN) / (Z_MAX - Z_MIN) * 65535, 0, 65535).astype(np.uint16)
            Image.fromarray(q.T[::-1].copy()).save(os.path.join(OUT, "tiles", f"height_x{tx}_y{TILES - 1 - ty}.png"))
            print("tile", tx, ty, flush=True)


def preview(h, org, locs, path, n=2048):
    s = np.linspace(-WORLD_KM * 500, WORLD_KM * 500, n)
    X, Y = np.meshgrid(s, s[::-1])          # image rows: north at the top
    r, c = dem_rc(LAT0 + Y / M_LAT, LON0 + X / M_LON)
    hs = ndimage.map_coordinates(h, [r - org[0], c - org[1]], order=1, mode="nearest")
    deep, shelf = np.array([0.02, 0.12, 0.30]), np.array([0.15, 0.55, 0.65])
    t = np.clip(-hs / 80.0, 0, 1)[..., None]
    water = shelf * (1 - t) + deep * t
    lt = np.clip(hs / 250.0, 0, 1)[..., None]
    land = np.where(hs[..., None] < 4, np.array([0.88, 0.82, 0.62]), np.array([0.62, 0.58, 0.42]) * (1 - lt) + np.array([0.78, 0.72, 0.6]) * lt)
    img = np.where(hs[..., None] > 0, land, water)
    gy, gx = np.gradient(hs)
    shade = np.clip(1 + (gx - gy) * 0.08, 0.6, 1.3)[..., None]
    img = np.clip(img * np.where(hs[..., None] > 0, shade, 1), 0, 1)
    im = Image.fromarray((img * 255).astype(np.uint8))
    dr = ImageDraw.Draw(im)
    font = ImageFont.truetype("/usr/share/fonts/truetype/dejavu/DejaVuSans-Bold.ttf", 22)
    small = ImageFont.truetype("/usr/share/fonts/truetype/dejavu/DejaVuSans.ttf", 15)
    col = dict(port=(220, 30, 30), marina=(240, 120, 0), beach=(255, 220, 0), slipway=(160, 80, 255), hotspot_sandbar=(255, 0, 200),
               hotspot_speed=(255, 80, 80), fishing_ground=(0, 255, 160), lighthouse=(255, 255, 255), wreck=(120, 120, 120),
               fuel_dock=(0, 200, 255), dock_and_dine=(255, 160, 200), island=(30, 60, 20))
    k = n / (WORLD_KM * 1000)
    for l in locs:
        x = (l["location_cm"][0] / 100) * k
        y = n - (l["location_cm"][1] / 100) * k
        cc = col.get(l["type"], (255, 255, 255))
        rad = 9 if l["type"] == "port" else 6
        if l["type"] == "island":
            dr.text((x - 30, y - 10), l["name"], fill=(40, 40, 30), font=font if l["name"] in ("Malta", "Gozo", "Comino") else small)
            continue
        dr.ellipse([x - rad, y - rad, x + rad, y + rad], fill=cc, outline=(0, 0, 0))
        f = font if l["type"] == "port" else small
        dr.text((x + 11, y - 9), l["name"], fill=(255, 255, 255), font=f, stroke_width=3, stroke_fill=(0, 0, 0))
    y0 = 20
    for name, cc in col.items():
        dr.rectangle([20, y0, 36, y0 + 16], fill=cc, outline=(0, 0, 0))
        dr.text((44, y0 - 1), name.replace("_", " "), fill=(255, 255, 255), font=small, stroke_width=2, stroke_fill=(0, 0, 0))
        y0 += 22
    km5 = 5000 * k
    dr.rectangle([20, n - 38, 20 + km5, n - 28], fill=(255, 255, 255), outline=(0, 0, 0))
    dr.text((24, n - 64), "5 km", fill=(255, 255, 255), font=font, stroke_width=3, stroke_fill=(0, 0, 0))
    im.save(path)


def main():
    dem = load_dem(sys.argv[1])
    h, org = sea_floor(dem)
    locs = []
    for typ, name, lat, lon, services in PLACES:
        if typ in SHORE:
            lat, lon = snap(h, org, lat, lon, True)
        elif typ in OFFSHORE:
            lat, lon = snap(h, org, lat, lon, False, 3000)
        x, y = to_xy(lat, lon)
        l = dict(type=typ, name=name, location_cm=[round(x * 100 + WORLD_KM * 5e4, 1), round(y * 100 + WORLD_KM * 5e4, 1)])
        if services:
            l["services"] = services
        l["id"] = f"{typ}_{name}".replace(" ", "_").replace("'", "").replace("(", "").replace(")", "").replace("&", "and")
        locs.append(l)
    info = dict(size_px=2048, metres_per_px=WORLD_KM * 1000 / 2048, size_km=WORLD_KM, sea_level_m=0.0, z_min_m=Z_MIN, z_max_m=Z_MAX,
                source="Copernicus GLO-30 DEM (land); sea floor estimated", region="Maltese islands",
                ue_import=dict(heightmap_tiles="tiles/height_x{X}_y{Y}.png", tiles=TILES, tile_px=TILE_PX,
                               scale_xy_cm=round(WORLD_KM * 1e5 / (FULL - 1), 3), note="The game builds the land at runtime (ABlueCoastTerrain)."),
                locations=locs)
    os.makedirs(OUT, exist_ok=True)
    json.dump(info, open(os.path.join(OUT, "world.json"), "w"), indent=1)
    export_tiles(h, org)
    preview(h, org, locs, os.path.join(OUT, "map_preview.png"))
    print(len(locs), "locations; land", round(float((h > 0).mean()), 3))


if __name__ == "__main__":
    main()
