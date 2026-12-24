"""Export the user's outboard models (cleaned with clean_outboard.py) as game engines, one per catalog engine.

  python3 export_outboards.py -- <folder with m1..m14 cleaned .blend> [m12 m9 ...]

Each motor is turned to face the boat, scaled to its real size, repainted in its (fictional) brand's colours with
its own cowl graphics, baked to one texture and written as Content/Boats/Outboards/Source/SM_OB_<Brand>_<hp>.fbx
(BoatPawn loads that exact engine before the generic per-class model).

Game frame (BoatPawn BuildEngines / UpdateEngines): origin = trim/tilt pivot at the front of the bracket, which the
game puts (shaft + 5 cm) above the keel, plus the jack plate; so the origin is set (shaft + 5 cm) above the
anti-ventilation plate. The motor trims and tilts about that point. Sockets: SOCKET_Prop (hub; the model's own
propeller stays, SOCKET_PropBuiltIn tells the game not to add one) and SOCKET_Telltale (cooling-water stream).
"""
import json
import os
import sys

import bpy  # noqa: I001
import numpy as np
import mathutils

HERE = os.path.dirname(os.path.abspath(__file__))
ROOT = os.path.normpath(os.path.join(HERE, "..", ".."))
sys.path.insert(0, HERE)
import assemble_lvant as A  # noqa: E402

# id: (brand, hp, overall height m, cowl paint, graphic style). Heights from real engines of that power
# (shaft 20" up to 40 hp, 25" below 200 hp, 30" above, as the game's ShaftCm).
W, BLK = (0.88, 0.89, 0.9), (0.012, 0.012, 0.014)


def st(name, tag, accent, text, fill=(255, 255, 255, 255), italic=True):
    return dict(name=name, tag=tag, accent=accent + (255,), text=text + (255,), fill=fill, italic=italic)


MOTORS = {
    "m12": ("Apex", 450, 2.12, W, st("APEX", "RACING", (235, 85, 20), (30, 32, 36))),
    "m9": ("Apex", 400, 2.0, BLK, st("APEX", "PRO V10", (200, 20, 15), (190, 192, 196), (20, 20, 22, 255))),
    "m11": ("Apex", 300, 1.86, BLK, st("APEX", "PRO XS", (200, 20, 15), (190, 192, 196), (20, 20, 22, 255))),
    "m10": ("Kaizen", 300, 1.86, (0.82, 0.83, 0.84), st("KAIZEN", "FOUR STROKE", (6, 30, 110), (6, 30, 110), italic=False)),
    "m14": ("Riptide", 200, 1.7, W, st("RIPTIDE", "2-STROKE", (30, 60, 120), (20, 30, 64), italic=False)),
    "m3": ("Tidewell", 150, 1.56, (0.16, 0.17, 0.18), st("TIDEWELL", "FOURSTROKE", (180, 20, 15), (235, 235, 235), (40, 42, 45, 255), False)),
    "m7": ("Tidewell", 115, 1.47, (0.16, 0.17, 0.18), st("TIDEWELL", "FOURSTROKE", (180, 20, 15), (235, 235, 235), (40, 42, 45, 255), False)),
    "m1": ("Nordkraft", 115, 1.47, (0.55, 0.57, 0.59), st("NORDKRAFT", "MARINE", (0, 82, 122), (8, 30, 52), italic=False)),
    "m8": ("SouthernCross", 150, 1.56, W, st("SOUTHERN CROSS", "4-STROKE", (200, 12, 14), (10, 10, 10))),
    "m13": ("Velocita", 250, 1.76, (0.42, 0.01, 0.01), st("VELOCITA", "CORSA", (230, 190, 60), (242, 242, 242), (110, 4, 4, 255))),
    "m2": ("Tidewell", 90, 1.36, (0.16, 0.17, 0.18), st("TIDEWELL", "FOURSTROKE", (180, 20, 15), (235, 235, 235), (40, 42, 45, 255), False)),
    "m4": ("Tidewell", 75, 1.3, (0.16, 0.17, 0.18), st("TIDEWELL", "FOURSTROKE", (180, 20, 15), (235, 235, 235), (40, 42, 45, 255), False)),
    "m5": ("Kaizen", 25, 1.1, (0.82, 0.83, 0.84), st("KAIZEN", "FOUR STROKE", (6, 30, 110), (6, 30, 110), italic=False)),
    "m6": ("Kaizen", 20, 1.05, (0.82, 0.83, 0.84), st("KAIZEN", "FOUR STROKE", (6, 30, 110), (6, 30, 110), italic=False)),
}
GAME_TRIS = 15000          # runs on anything: twins and triples stay light


def shaft_m(hp):
    return 0.508 if hp <= 40 else (0.635 if hp < 200 else 0.762)


def measure(v):
    """Anti-ventilation plate height (the widest slice in the lower half), cowl bottom (where the slice width falls
    well below the cowl's from the top down) and the bracket front."""
    lo, hi = v.min(0), v.max(0)
    h = hi[2] - lo[2]
    zs = np.linspace(lo[2] + 0.15 * h, hi[2] - 0.02 * h, 120)
    wid, aft = [], []
    for z in zs:
        b = v[np.abs(v[:, 2] - z) < 0.006 * h]
        wid.append(np.ptp(b[:, 1]) if len(b) > 3 else 0.0)
        aft.append(b[:, 0].min() if len(b) > 3 else hi[0])
    wid, aft = np.array(wid), np.array(aft)
    # the propeller blades are wider than the plate: search above the prop (hub + blade radius)
    lowv = v[v[:, 2] < lo[2] + 0.35 * h]
    xpr = lowv[:, 0].min()
    hubv = v[(v[:, 0] < xpr + 0.14 * h) & (v[:, 2] < lo[2] + 0.24 * h)]
    ztop_prop = hubv[:, 2].max() if len(hubv) else lo[2] + 0.2 * h
    low = (zs > ztop_prop + 0.01 * h) & (zs < lo[2] + 0.5 * h)
    # the plate is a thin fin: a sharp step out aft and sideways against the slices a little above and below it
    d = 3
    score = np.full(len(zs), -1e9)
    for i in range(d, len(zs) - d):
        if low[i]:
            sx = min(aft[i - d], aft[i + d]) - aft[i]
            sw = wid[i] - max(wid[i - d], wid[i + d])
            score[i] = sx + sw
    zp = zs[int(np.argmax(score))] if low.any() else lo[2] + 0.27 * h
    cw = wid[zs > lo[2] + 0.7 * h].max()
    zc = hi[2]
    for z, w in sorted(zip(zs, wid), reverse=True):
        if z < lo[2] + 0.45 * h:
            break
        if w < 0.72 * cw:
            zc = z
            break
    if zc > hi[2] - 0.1 * h:                    # no clear step: cowl from about a third of the way up from the plate
        zc = zp + 0.34 * (hi[2] - zp)
    band = v[(v[:, 2] > zp + 0.1 * h) & (v[:, 2] < zc)]
    xf = band[:, 0].max() if len(band) else hi[0]
    return lo, hi, h, zp, zc, xf


def export(mid, src):
    brand, hp, height, paint, style = MOTORS[mid]
    bpy.ops.wm.read_factory_settings(use_empty=True)
    with bpy.data.libraries.load(src) as (s, d):
        d.objects = [n for n in s.objects if n.endswith("_LOD0")]
    o = d.objects[0]
    bpy.context.scene.collection.objects.link(o)
    A.fix_motor_facing(o)
    A.drop_crumbs(o)
    if mid == "m12":
        A.patch_skirt(o)
    v = np.array([x.co[:] for x in o.data.vertices])
    k = height / np.ptp(v[:, 2])
    for x in o.data.vertices:
        x.co = x.co * k
    v = v * k
    lo, hi, h, zp, zc, xf = measure(v)
    yc = (lo[1] + hi[1]) / 2
    tmp = os.path.join(OUTDIR, f"ob_{mid}")
    os.makedirs(tmp, exist_ok=True)
    A.paint_motor(o, os.path.join(tmp, "x.blend"), str(hp), paint, style, zc=zc)
    # hub and telltale in model space, before the move to the pivot
    lowv = v[v[:, 2] < lo[2] + 0.35 * h]
    xpr = lowv[:, 0].min()
    hubv = v[(v[:, 0] < xpr + 0.14 * h) & (v[:, 2] < lo[2] + 0.24 * h)]
    hub = hubv.mean(0) if len(hubv) else np.array([xpr, yc, lo[2] + 0.15 * h])
    tb = v[np.abs(v[:, 2] - (zc - 0.02 * h)) < 0.01 * h]
    tell = np.array([tb[:, 0].min() if len(tb) else lo[0], yc, zc - 0.02 * h])
    # game triangle budget (twin/triple rigs): decimate, then bake the painted surface into the model's own UVs
    n = sum(len(p.vertices) - 2 for p in o.data.polygons)
    if n > GAME_TRIS:
        dm = o.modifiers.new("D", "DECIMATE")
        dm.ratio = GAME_TRIS / n
        bpy.context.view_layer.objects.active = o
        bpy.ops.object.modifier_apply(modifier="D")
    img = bpy.data.images.new(f"T_OB_{brand}_{hp}", 2048, 2048, alpha=False)
    m = o.data.materials[0]
    t = m.node_tree.nodes.new("ShaderNodeTexImage")
    t.image = img
    m.node_tree.nodes.active = t
    sc = bpy.context.scene
    sc.render.engine = "CYCLES"
    sc.cycles.samples = 4
    sc.render.bake.margin = 8
    bpy.ops.object.select_all(action="DESELECT")
    o.select_set(True)
    bpy.context.view_layer.objects.active = o
    bpy.ops.object.bake(type="DIFFUSE", pass_filter={"COLOR"}, use_clear=True)
    img.filepath_raw = os.path.join(tmp, f"T_OB_{brand}_{hp}.png")
    img.file_format = "PNG"
    img.save()
    nm = bpy.data.materials.new(f"M_OB_{brand}_{hp}_Baked_R28_CC")
    nm.use_nodes = True
    b = next(x for x in nm.node_tree.nodes if x.type == "BSDF_PRINCIPLED")
    ti = nm.node_tree.nodes.new("ShaderNodeTexImage")
    ti.image = img
    nm.node_tree.links.new(ti.outputs["Color"], b.inputs["Base Color"])
    o.data.materials.clear()
    o.data.materials.append(nm)
    # origin: tilt pivot = bracket front, (shaft + 5 cm) above the plate
    piv = mathutils.Vector((xf, yc, zp + shaft_m(hp) + 0.05))
    o.data.transform(mathutils.Matrix.Translation(-piv))
    o.location = (0, 0, 0)
    sockets = [("SOCKET_Prop", hub - np.array(piv)), ("SOCKET_PropBuiltIn", hub - np.array(piv)),
               ("SOCKET_Telltale", tell - np.array(piv))]
    tag = f"SM_OB_{brand}_{hp}"
    o.name = tag
    bpy.ops.object.select_all(action="DESELECT")
    for nme, p in sockets:
        e = bpy.data.objects.new(nme, None)
        sc.collection.objects.link(e)
        e.location = mathutils.Vector(p)
        e.parent = o
        e.select_set(True)
    o.select_set(True)
    folder = os.path.join(ROOT, "Content", "Boats", "Outboards", "Source")
    out = os.path.join(folder, tag + ".fbx")
    bpy.ops.export_scene.fbx(filepath=out, use_selection=True, apply_unit_scale=True, apply_scale_options="FBX_SCALE_UNITS",
                             axis_forward="-Z", axis_up="Y", mesh_smooth_type="EDGE", path_mode="COPY", embed_textures=True,
                             add_leaf_bones=False)
    data = {n_: [round(float(p[0]) * 100, 2), round(-float(p[1]) * 100, 2), round(float(p[2]) * 100, 2)] for n_, p in sockets}
    with open(os.path.join(ROOT, "Data", "BoatSockets", tag + ".sockets.json"), "w") as f:
        json.dump(data, f, indent=1)
    bpy.ops.wm.save_as_mainfile(filepath=os.path.join(tmp, tag + ".blend"))
    print(f"EXPORTED {tag}: {mid}, {height} m, plate {zp - lo[2]:.2f} m up, cowl from {zc - lo[2]:.2f} m, "
          f"{sum(len(p.vertices) - 2 for p in o.data.polygons)} tris", flush=True)


if __name__ == "__main__":
    a = sys.argv[sys.argv.index("--") + 1:]
    OUTDIR = os.path.abspath(a[0])
    for mid in (a[1:] or list(MOTORS)):
        src = os.path.join(OUTDIR, "m12hr" if mid == "m12" else mid, f"OBX_{mid[1:]}.blend")
        export(mid, src)
