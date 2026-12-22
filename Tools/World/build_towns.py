"""Towns, roads and trees for the Maltese islands.

Writes Data/World/towns.bin, read by ABlueCoastTerrain::BuildTowns. Positions only (the game sets heights from its
own terrain). Record: uint8 type, uint8 variant, float x_cm, y_cm, size_x_cm, size_y_cm, size_z_cm, yaw_deg.
Types: 0 building block, 1 road segment, 2 tree, 3 church, 4 farmhouse.
Usage: python3 Tools/World/build_towns.py <dem folder with n35e014.tif and n36e014.tif>
"""
import math, os, struct, sys
import numpy as np
from scipy import ndimage
sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
import build_malta as BM

# (name, lat, lon, radius m) - approximate built-up areas of the real towns and villages
TOWNS = [
    ("Valletta", 35.898, 14.514, 800), ("Floriana", 35.892, 14.505, 550), ("Sliema", 35.912, 14.503, 1200),
    ("St Julian's", 35.919, 14.489, 950), ("Gzira", 35.905, 14.492, 700), ("Msida", 35.897, 14.486, 700),
    ("Birkirkara", 35.896, 14.462, 1500), ("Hamrun", 35.885, 14.484, 850), ("Qormi", 35.876, 14.471, 1150),
    ("Paola", 35.873, 14.507, 900), ("Tarxien", 35.866, 14.514, 650), ("Fgura", 35.870, 14.522, 700),
    ("Three Cities", 35.886, 14.524, 850), ("Zabbar", 35.876, 14.537, 900), ("Zejtun", 35.856, 14.533, 950),
    ("Marsaskala", 35.861, 14.566, 850), ("Marsaxlokk", 35.842, 14.544, 550), ("Birzebbuga", 35.826, 14.527, 850),
    ("Gudja", 35.849, 14.502, 450), ("Luqa", 35.860, 14.489, 700), ("Kirkop", 35.842, 14.485, 450),
    ("Mqabba", 35.845, 14.468, 450), ("Zurrieq", 35.831, 14.474, 750), ("Qrendi", 35.835, 14.458, 450),
    ("Siggiewi", 35.855, 14.437, 750), ("Zebbug", 35.872, 14.441, 850), ("Attard", 35.890, 14.443, 900),
    ("Balzan", 35.898, 14.454, 500), ("Rabat", 35.881, 14.398, 900), ("Mdina", 35.886, 14.403, 250),
    ("Mosta", 35.909, 14.426, 1300), ("Naxxar", 35.914, 14.444, 1000), ("San Gwann", 35.906, 14.476, 850),
    ("Swieqi", 35.922, 14.478, 800), ("Pembroke", 35.927, 14.476, 550), ("Gharghur", 35.924, 14.452, 450),
    ("St Paul's Bay", 35.948, 14.401, 1100), ("Bugibba", 35.952, 14.418, 1000), ("Qawra", 35.956, 14.425, 700),
    ("Mellieha", 35.957, 14.362, 950), ("Mgarr", 35.920, 14.367, 550), ("Dingli", 35.861, 14.383, 450),
    ("Victoria", 36.044, 14.240, 950), ("Xaghra", 36.050, 14.265, 650), ("Nadur", 36.038, 14.295, 650),
    ("Ghajnsielem", 36.027, 14.286, 600), ("Marsalforn", 36.071, 14.259, 450), ("Xlendi", 36.030, 14.217, 280),
    ("Zebbug Gozo", 36.072, 14.237, 380), ("Gharb", 36.060, 14.209, 400), ("Sannat", 36.024, 14.243, 400),
    ("Xewkija", 36.033, 14.258, 500), ("Kercem", 36.042, 14.227, 380), ("Qala", 36.036, 14.310, 420),
    ("Munxar", 36.030, 14.234, 330), ("Fontana", 36.037, 14.237, 280),
]
KEEP_CLEAR = [(35.857, 14.477, 1500)]   # Malta International Airport

BLOCK = 30.0       # m grid for town blocks
TREE_GRID = 55.0


def main():
    rng = np.random.default_rng(11)
    dem = BM.load_dem(sys.argv[1])
    h, org = BM.sea_floor(dem)
    land = h > 0
    sea_dist = ndimage.distance_transform_edt(land, sampling=(30.7, 24.9))
    gy, gx = np.gradient(h, 30.7, 24.9)
    slope = np.hypot(gx, gy)

    def field(x, y):
        lat = BM.LAT0 + y / BM.M_LAT
        lon = BM.LON0 + x / BM.M_LON
        r, c = BM.dem_rc(lat, lon)
        co = [np.asarray(r) - org[0], np.asarray(c) - org[1]]
        return (ndimage.map_coordinates(h, co, order=1, mode="nearest"),
                ndimage.map_coordinates(sea_dist, co, order=1, mode="nearest"),
                ndimage.map_coordinates(slope, co, order=1, mode="nearest"))

    towns = [(n, *BM.to_xy(la, lo), R) for n, la, lo, R in TOWNS]
    clear = [(*BM.to_xy(la, lo), R) for la, lo, R in KEEP_CLEAR]
    half = BM.WORLD_KM * 500
    recs = []

    # town blocks on a grid; each town has its own street direction
    xs = np.arange(-half, half, BLOCK)
    X, Y = np.meshgrid(xs, xs, indexing="ij")
    X = X.ravel() + rng.uniform(-3, 3, X.size)
    Y = Y.ravel() + rng.uniform(-3, 3, Y.size)
    dens = np.zeros(X.size)
    yaw = np.zeros(X.size)
    for k, (n, tx, ty, R) in enumerate(towns):
        d = np.hypot(X - tx, Y - ty)
        v = np.clip(1.25 - d / R, 0, 1) ** 0.8
        better = v > dens
        dens = np.where(better, v, dens)
        yaw = np.where(better, (k * 37.0) % 90.0, yaw)
    for cx, cy, R in clear:
        dens[np.hypot(X - cx, Y - cy) < R] = 0
    hz, sd, sl = field(X, Y)
    ok = (hz > 1.0) & (sd > 35) & (sl < 0.3) & (rng.random(X.size) < dens * 0.92)
    for x, y, a, d in zip(X[ok], Y[ok], yaw[ok], dens[ok]):
        floors = rng.integers(2, 4) + (1 if d > 0.85 and rng.random() < 0.5 else 0) + (3 if d > 0.95 and rng.random() < 0.06 else 0)
        recs.append((0, int(rng.integers(0, 4)), x, y, rng.uniform(18, 26), rng.uniform(14, 22), floors * 3.1, a))

    # parish church with a dome in every town centre
    for n, tx, ty, R in towns:
        hz, sd, _ = field(np.array([tx]), np.array([ty]))
        if hz[0] > 1 and sd[0] > 30:
            recs.append((3, 0, tx, ty, 40.0, 22.0, 18.0, rng.uniform(0, 90)))

    # countryside farmhouses (whole island lightly built up)
    fx = rng.uniform(-half, half, 60000)
    fy = rng.uniform(-half, half, 60000)
    hz, sd, sl = field(fx, fy)
    ok = (hz > 2) & (sd > 60) & (sl < 0.2) & (rng.random(fx.size) < 0.35)
    for cx, cy, R in clear:
        ok &= np.hypot(fx - cx, fy - cy) > R
    for x, y in zip(fx[ok], fy[ok]):
        recs.append((4, int(rng.integers(0, 4)), x, y, rng.uniform(9, 15), rng.uniform(8, 12), rng.choice([3.2, 6.2]), rng.uniform(0, 90)))

    # main roads between neighbouring towns (on each island), 20 m segments
    seg = 0
    for i, (n1, x1, y1, _) in enumerate(towns):
        dists = sorted(((math.hypot(x2 - x1, y2 - y1), j) for j, (_, x2, y2, _) in enumerate(towns) if j != i))
        for dd, j in dists[:3]:
            if j < i or dd > 6000:
                continue
            x2, y2 = towns[j][1], towns[j][2]
            nseg = max(2, int(dd / 20))
            px = np.linspace(x1, x2, nseg + 1)
            py = np.linspace(y1, y2, nseg + 1)
            # gentle bends so roads are not ruler-straight
            off = np.sin(np.linspace(0, math.pi, nseg + 1)) * rng.uniform(-0.08, 0.08) * dd
            nx, ny = -(y2 - y1) / dd, (x2 - x1) / dd
            px, py = px + nx * off, py + ny * off
            hz, sd, _ = field(px, py)
            if (hz < 0.5).mean() > 0.1:
                continue          # crosses the sea
            for k in range(nseg):
                mx, my = (px[k] + px[k + 1]) / 2, (py[k] + py[k + 1]) / 2
                L = math.hypot(px[k + 1] - px[k], py[k + 1] - py[k])
                a = math.degrees(math.atan2(py[k + 1] - py[k], px[k + 1] - px[k]))
                recs.append((1, 0, mx, my, L + 1.5, 8.0, 0.3, a))
                seg += 1

    # trees: carob, olive, pine; outside dense town centres
    tx_ = np.arange(-half, half, TREE_GRID)
    TX, TY = np.meshgrid(tx_, tx_, indexing="ij")
    TX = TX.ravel() + rng.uniform(-20, 20, TX.size)
    TY = TY.ravel() + rng.uniform(-20, 20, TY.size)
    hz, sd, sl = field(TX, TY)
    tdens = np.zeros(TX.size)
    for n, cx, cy, R in towns:
        tdens = np.maximum(tdens, np.clip(1.1 - np.hypot(TX - cx, TY - cy) / R, 0, 1))
    ok = (hz > 1.5) & (sd > 25) & (sl < 0.5) & (tdens < 0.6) & (rng.random(TX.size) < 0.3)
    for x, y in zip(TX[ok], TY[ok]):
        s = rng.uniform(4, 9)
        recs.append((2, int(rng.integers(0, 3)), x, y, s, s, s * rng.uniform(0.9, 1.4), rng.uniform(0, 360)))

    out = os.path.join(BM.OUT, "towns.bin")
    with open(out, "wb") as f:
        f.write(b"BCT1")
        f.write(struct.pack("<i", len(recs)))
        for t, v, x, y, sx, sy, sz, a in recs:
            f.write(struct.pack("<BBffffff", t, v, x * 100, y * 100, sx * 100, sy * 100, sz * 100, a))
    counts = np.bincount([r[0] for r in recs], minlength=5)
    print(f"towns.bin: {len(recs)} records; blocks {counts[0]}, roads {counts[1]}, trees {counts[2]}, churches {counts[3]}, farmhouses {counts[4]}")


if __name__ == "__main__":
    main()
