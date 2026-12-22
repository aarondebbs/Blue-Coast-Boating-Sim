"""Real buildings, roads, walls, piers and trees for the Maltese islands, from Overture Maps (OpenStreetMap-based).

Writes Data/World/towns.bin, read by ABlueCoastTerrain::BuildTowns (heights come from the game's terrain).
Record: uint8 type, uint8 variant, float x_cm, y_cm, size_x_cm, size_y_cm, size_z_cm, yaw_deg (box centre, footprint, height).
Types: 0 building, 1 road, 2 tree, 3 church (with dome), 4 light building (greenhouse/shed), 5 rubble wall,
       6 bastion / city wall, 7 pier.
Usage:
  python3 Tools/World/fetch_overture.py <folder>        (downloads the Malta extracts, needs internet)
  python3 Tools/World/build_towns.py <dem folder> <overture folder>
Map data (c) OpenStreetMap contributors, Overture Maps Foundation (ODbL).
"""
import math, os, struct, sys
import numpy as np
import pyarrow.parquet as pq
from shapely import wkb
from shapely.geometry import LineString, Polygon, MultiPolygon, box
from shapely import affinity
from scipy import ndimage
sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
import build_malta as BM

rng = np.random.default_rng(5)
DENSE = [(35.898, 14.514, 900), (35.912, 14.503, 1300), (35.919, 14.489, 1000), (35.952, 14.418, 900), (35.886, 14.524, 800)]  # taller blocks


def proj(geom):
    """lon/lat -> game metres (x east, y north, origin at the world centre)."""
    import shapely
    def f(c):
        return np.column_stack(((c[:, 0] - BM.LON0) * BM.M_LON, (c[:, 1] - BM.LAT0) * BM.M_LAT))
    return shapely.transform(geom, f)


def rect_records(poly, t, var, height):
    """Boxes for a footprint: the rotated bounding rectangle when it fits, else strips along the long side."""
    out = []
    if poly.is_empty or poly.area < 6:
        return out
    mrr = poly.minimum_rotated_rectangle
    if mrr.geom_type != "Polygon":
        return out
    c = list(mrr.exterior.coords)
    e1 = (c[1][0] - c[0][0], c[1][1] - c[0][1])
    e2 = (c[2][0] - c[1][0], c[2][1] - c[1][1])
    l1, l2 = math.hypot(*e1), math.hypot(*e2)
    if l1 < l2:
        e1, e2, l1, l2 = e2, e1, l2, l1
    yaw = math.degrees(math.atan2(e1[1], e1[0]))
    if poly.area / max(mrr.area, 1e-6) > 0.78 or poly.area < 120:
        ct = mrr.centroid
        return [(t, var, ct.x, ct.y, l1, l2, height, yaw)]
    # decompose: rotate to the rectangle's axes, cut strips 6 m wide across the long side, box each piece
    ctr = mrr.centroid
    p = affinity.rotate(poly, -yaw, origin=ctr)
    minx, miny, maxx, maxy = p.bounds
    step = 6.0
    x = minx
    while x < maxx - 0.5:
        piece = p.intersection(box(x, miny - 1, min(x + step, maxx), maxy + 1))
        parts = piece.geoms if hasattr(piece, "geoms") else [piece]
        for q in parts:
            if q.geom_type != "Polygon" or q.area < 6:
                continue
            bx0, by0, bx1, by1 = q.bounds
            cc = affinity.rotate(box(bx0, by0, bx1, by1).centroid, yaw, origin=ctr)
            out.append((t, var, cc.x, cc.y, bx1 - bx0, by1 - by0, height, yaw))
        x += step
    return out


def line_records(line, t, width, height, var=0, max_len=30.0):
    out = []
    pts = list(line.coords)
    for (x0, y0), (x1, y1) in zip(pts[:-1], pts[1:]):
        L = math.hypot(x1 - x0, y1 - y0)
        if L < 0.5:
            continue
        n = max(1, int(math.ceil(L / max_len)))
        a = math.degrees(math.atan2(y1 - y0, x1 - x0))
        for k in range(n):
            f0, f1 = k / n, (k + 1) / n
            mx, my = x0 + (x1 - x0) * (f0 + f1) / 2, y0 + (y1 - y0) * (f0 + f1) / 2
            out.append((t, var, mx, my, L / n + width * 0.5, width, height, a))
    return out


def geoms(path, cols=("geometry", "class")):
    t = pq.read_table(path, columns=list(cols))
    for row in t.to_pylist():
        try:
            g = proj(wkb.loads(row["geometry"]))
        except Exception:
            continue
        yield g, row


def landmarks():
    """Hand-placed landmarks the map data has no shape for (real positions, simplified forms)."""
    out = []

    def at(lat, lon):
        return BM.to_xy(lat, lon)

    def row(lat0, lon0, lat1, lon1, step, make):
        (x0, y0), (x1, y1) = at(lat0, lon0), at(lat1, lon1)
        L = math.hypot(x1 - x0, y1 - y0)
        yaw = math.degrees(math.atan2(y1 - y0, x1 - x0))
        n = max(1, int(L // step))
        for i in range(n + 1):
            f = i / n
            make(x0 + (x1 - x0) * f, y0 + (y1 - y0) * f, yaw, L)
        return yaw, L, ((x0 + x1) / 2, (y0 + y1) / 2)

    # Upper Barrakka Gardens: the arcaded terrace on St Peter & Paul bastion, over the Saluting Battery
    yaw, L, (cx, cy) = row(35.8961, 14.5117, 35.8951, 14.5127, 5.0, lambda x, y, a, L: out.append((0, 2, x, y, 1.6, 1.6, 7.0, a)))
    out.append((8, 7, cx, cy, L + 3, 5.0, 1.2, yaw))                                  # arcade roof
    yaw2, L2, (bx, by) = row(35.8952, 14.5131, 35.8946, 14.5139, 999, lambda *a: None)
    out.append((6, 0, bx, by, L2 + 10, 18.0, 3.0, yaw2))                               # Saluting Battery platform
    for i in range(8):                                                               # the battery's guns
        f = (i + 0.5) / 8
        gx, gy = at(35.8952 + (35.8946 - 35.8952) * f, 14.5131 + (14.5139 - 14.5131) * f)
        out.append((8, 4, gx, gy, 3.2, 0.5, 0.5, yaw2 + 90))
    # Barrakka Lift: the 58 m lift tower from the waterfront up to the gardens, and its bridge
    lx, ly = at(35.8957, 14.5137)
    out.append((8, 0, lx, ly, 6.0, 6.0, 58.0, 30.0))
    bx2, by2 = at(35.8956, 14.5132)
    out.append((8, 52, bx2, by2, 40.0, 4.0, 1.5, 120.0))
    # St Elmo and Ricasoli breakwater lighthouses at the Grand Harbour mouth, and the St Elmo breakwater bridge
    for lat, lon in ((35.9041, 14.5245), (35.9026, 14.5262)):
        hx, hy = at(lat, lon)
        out.append((8, 4, hx, hy, 3.5, 3.5, 11.0, 0.0))     # tower
        out.append((8, 15, hx, hy, 4.5, 4.5, 2.5, 0.0))     # lantern
    yaw3, L3, (sx_, sy_) = row(35.9024, 14.5201, 35.9030, 14.5214, 999, lambda *a: None)
    out.append((8, 6, sx_, sy_, L3, 5.0, 1.2, yaw3))                                  # bridge deck
    for f in (0.2, 0.5, 0.8):                                                         # its piers
        px, py = sx_ + (f - 0.5) * L3 * math.cos(math.radians(yaw3)), sy_ + (f - 0.5) * L3 * math.sin(math.radians(yaw3))
        out.append((7, 0, px, py, 3.0, 5.0, 6.0, yaw3))
    # Fort St Elmo, Fort St Angelo, Fort Ricasoli and Fort Manoel: keep-height blocks inside their walls
    for lat, lon, sx, sy, h, a in ((35.9022, 14.5190, 90, 70, 16, 40), (35.8925, 14.5183, 70, 50, 22, 30),
                                   (35.8990, 14.5270, 120, 50, 14, 45), (35.9025, 14.5040, 80, 80, 14, 0)):
        fx, fy = at(lat, lon)
        out.append((6, 0, fx, fy, sx, sy, h * 0.4, a))
    print(f"landmarks: {len(out)} records")
    return out


def main():
    ovt = sys.argv[2]
    recs = []
    dense = [(*BM.to_xy(la, lo), R) for la, lo, R in DENSE]

    # buildings
    nb = 0
    for g, row in geoms(os.path.join(ovt, "buildings.parquet"), ("geometry", "class", "height", "num_floors")):
        polys = g.geoms if isinstance(g, MultiPolygon) else [g]
        cls = row["class"] or ""
        for poly in polys:
            if poly.geom_type != "Polygon":
                continue
            c = poly.centroid
            inner = any(math.hypot(c.x - x, c.y - y) < R for x, y, R in dense)
            if row["height"]:
                h = float(row["height"])
            elif row["num_floors"]:
                h = row["num_floors"] * 3.2 + 0.6
            elif cls in ("greenhouse", "shed", "hut", "garage", "garages", "roof", "boathouse"):
                h = 3.0
            elif cls in ("industrial", "warehouse"):
                h = 8.0
            elif cls in ("hotel",):
                h = float(rng.integers(6, 12)) * 3.2
            elif cls in ("apartments",):
                h = float(rng.integers(4, 8)) * 3.2
            elif cls in ("house", "detached", "semidetached_house", "bungalow", "terrace"):
                h = float(rng.integers(2, 3)) * 3.2
            else:
                h = float(rng.integers(3, 7) if inner else rng.integers(2, 4)) * 3.2 + 0.6
            if cls in ("church", "cathedral", "basilica") and poly.area > 250:
                mrr = poly.minimum_rotated_rectangle
                cc = list(mrr.exterior.coords)
                l1, l2 = math.hypot(cc[1][0] - cc[0][0], cc[1][1] - cc[0][1]), math.hypot(cc[2][0] - cc[1][0], cc[2][1] - cc[1][1])
                yaw = math.degrees(math.atan2(cc[1][1] - cc[0][1], cc[1][0] - cc[0][0])) if l1 >= l2 else math.degrees(math.atan2(cc[2][1] - cc[1][1], cc[2][0] - cc[1][0]))
                recs.append((3, 0, mrr.centroid.x, mrr.centroid.y, max(l1, l2), min(l1, l2), max(14.0, min(l1, l2) * 0.8), yaw))
                nb += 1
                continue
            t = 4 if cls in ("greenhouse", "shed", "hut", "roof") else 0
            r = rect_records(poly, t, int(rng.integers(0, 4)), h)
            recs += r
            nb += 1

    # roads (driveable), widths in metres
    W = {"motorway": 12, "trunk": 11, "primary": 9, "secondary": 8, "tertiary": 7, "unclassified": 5.5, "residential": 5.5,
         "living_street": 4.5, "service": 4, "pedestrian": 5}
    for g, row in geoms(os.path.join(ovt, "roads.parquet"), ("geometry", "class", "subtype")):
        if row.get("subtype") not in (None, "road") or row["class"] not in W or g.geom_type != "LineString":
            continue
        recs += line_records(g, 1, W[row["class"]], 0.3, max_len=15.0)   # short segments follow the ground closely

    # walls, bastions, piers
    for g, row in geoms(os.path.join(ovt, "infra.parquet")):
        cls = row["class"]
        lines = [g] if g.geom_type == "LineString" else (list(g.geoms) if g.geom_type == "MultiLineString" else
                [g.exterior] if g.geom_type == "Polygon" else [])
        if cls in ("wall", "retaining_wall"):
            for ln in lines:
                recs += line_records(LineString(ln.coords), 5, 0.6, 1.4, max_len=25.0)
        elif cls == "city_wall":
            for ln in lines:
                recs += line_records(LineString(ln.coords), 6, 6.0, 14.0, max_len=25.0)
        elif cls in ("pier", "breakwater", "groyne"):
            top = 1.2 if cls == "pier" else 4.5      # breakwaters: armour rock several metres above the sea
            if g.geom_type == "Polygon":
                recs += rect_records(g, 7, 0, top)
            else:
                for ln in lines:
                    recs += line_records(LineString(ln.coords), 7, 4.0 if cls == "pier" else 8.0, top)

    recs += landmarks()

    # trees: in parks, gardens, orchards, and scattered over farmland edges
    for g, row in geoms(os.path.join(ovt, "landuse.parquet")):
        cls = row["class"]
        dens = {"park": 1 / 250, "garden": 1 / 300, "orchard": 1 / 80, "cemetery": 1 / 300, "village_green": 1 / 300,
                "nature_reserve": 1 / 400, "farmland": 1 / 1500, "meadow": 1 / 1200, "vineyard": 1 / 800}.get(cls)
        if not dens or g.geom_type not in ("Polygon", "MultiPolygon"):
            continue
        n = min(400, int(g.area * dens))
        if n <= 0:
            continue
        x0, y0, x1, y1 = g.bounds
        from shapely import contains_xy
        px = rng.uniform(x0, x1, n * 3)
        py = rng.uniform(y0, y1, n * 3)
        ok = contains_xy(g, px, py)
        for x, y in list(zip(px[ok], py[ok]))[:n]:
            s = rng.uniform(4, 9)
            recs.append((2, int(rng.choice([0, 0, 1, 2])), x, y, s, s, s * rng.uniform(0.9, 1.4), rng.uniform(0, 360)))

    out = os.path.join(BM.OUT, "towns.bin")
    with open(out, "wb") as f:
        f.write(b"BCT1")
        f.write(struct.pack("<i", len(recs)))
        for t, v, x, y, sx, sy, sz, a in recs:
            f.write(struct.pack("<BBffffff", t, v, x * 100, y * 100, sx * 100, sy * 100, sz * 100, a))
    counts = np.bincount([r[0] for r in recs], minlength=8)
    print(f"towns.bin: {len(recs)} records from {nb} real buildings; boxes {counts[0]}, roads {counts[1]}, trees {counts[2]}, "
          f"churches {counts[3]}, light {counts[4]}, walls {counts[5]}, bastions {counts[6]}, piers {counts[7]}")


if __name__ == "__main__":
    main()
