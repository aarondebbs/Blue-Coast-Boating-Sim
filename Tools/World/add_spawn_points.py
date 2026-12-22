"""Adds an offshore spawn point (spawn_cm) and a seaward heading (sea_yaw_deg) to every location in Data/World/world.json,
using the heightmap tiles, with the same rule the game uses to lay quays and piers (ABlueCoastTerrain::BuildPorts):
the seaward direction is the ray (of 32) with the lowest ground out to 1.5 km; the water's edge is the first point below -0.5 m along it.
Spawn = edge + 220 m out to sea (clear of the longest pier, 160 m)."""
import json, math, os
from PIL import Image

HERE = os.path.dirname(os.path.abspath(__file__))
WORLD = os.path.join(HERE, "..", "..", "Data", "World")
TILES, TPX = 4, 4033
FULL = TILES * (TPX - 1) + 1
SIZE_CM = json.load(open(os.path.join(WORLD, "world.json")))["size_km"] * 100000.0
HALF = SIZE_CM / 2
CM_PER_PX = SIZE_CM / (FULL - 1)
ZMIN, ZRANGE = -15000.0, 105000.0
cache = {}
RAYS = (15000.0, 30000.0, 60000.0, 100000.0, 150000.0)   # cm: seaward = lowest mean ground along the ray

def tile(tx, yf):
    k = (tx, yf)
    if k not in cache:
        cache[k] = Image.open(os.path.join(WORLD, "tiles", f"height_x{tx}_y{yf}.png")).load()
    return cache[k]

def height(x, y):   # world cm (origin at map centre) -> cm
    i = int(round((x + HALF) / CM_PER_PX)); j = int(round((y + HALF) / CM_PER_PX))
    if not (0 <= i < FULL and 0 <= j < FULL):
        return -10000.0
    tx = min(i // (TPX - 1), TILES - 1); ty = min(j // (TPX - 1), TILES - 1)
    col = i - tx * (TPX - 1); row = (TPX - 1) - (j - ty * (TPX - 1))
    v = tile(tx, TILES - 1 - ty)[col, row]
    return ZMIN + v / 65535.0 * ZRANGE

def main():
    path = os.path.join(WORLD, "world.json")
    w = json.load(open(path))
    for L in w["locations"]:
        x, y = L["location_cm"][0] - HALF, L["location_cm"][1] - HALF
        best, sea = 1e9, (1.0, 0.0)
        for a in range(32):
            d = (math.cos(a * math.pi / 16), math.sin(a * math.pi / 16))
            z = sum(max(height(x + d[0] * r, y + d[1] * r), -3000.0) for r in RAYS)
            if z < best:
                best, sea = z, d
        ex, ey = x, y
        for k in range(141):
            dd = -30000 + k * 500
            if height(x + sea[0] * dd, y + sea[1] * dd) < -50:
                ex, ey = x + sea[0] * dd, y + sea[1] * dd
                break
        # walk further out until there is at least 2.5 m of water (up to 600 m)
        out = 22000.0
        while out < 150000 and height(ex + sea[0] * out, ey + sea[1] * out) > -250:
            out += 1000
        sx, sy = ex + sea[0] * out, ey + sea[1] * out
        if height(sx, sy) > -150:
            # tidal flat / lagoon: take the nearest water at least 2.5 m deep within 5 km
            found = False
            for r in range(20000, 500001, 10000):
                for k in range(72):
                    px, py = x + math.cos(k * math.pi / 36) * r, y + math.sin(k * math.pi / 36) * r
                    if height(px, py) < -250:
                        sx, sy, found = px, py, True
                        break
                if found:
                    break
        L["spawn_cm"] = [round(sx + HALF, 1), round(sy + HALF, 1)]
        L["sea_yaw_deg"] = round(math.degrees(math.atan2(sea[1], sea[0])), 1)
        L["spawn_depth_m"] = round(-height(sx, sy) / 100.0, 1)
    json.dump(w, open(path, "w"), indent=1)
    shallow = [L["name"] for L in w["locations"] if L["spawn_depth_m"] < 2.0]
    print(len(w["locations"]), "locations; spawn shallower than 2 m:", shallow)

main()
