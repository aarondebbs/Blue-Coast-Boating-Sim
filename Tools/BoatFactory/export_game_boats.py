"""Build every boat in the game's catalog (Source/BlueCoast/Private/BoatCatalog.cpp) with the boat factory and export FBX
for Unreal: real-world scale, bow along +X, keel at the bottom. Tools/Unreal/setup_world.py imports them to /Game/Boats/SM_<Id>.
Usage: python export_game_boats.py <out_dir> [Id ...]"""
import json, math, os, re, sys
import bpy
import mathutils
sys.path.insert(0, os.path.dirname(__file__))
import render_preview as R  # noqa: E402
import boats  # noqa: E402
import hull as _hull_mod  # noqa: E402

_specs = []
_orig_build_hull = _hull_mod.build_hull
def _record_build_hull(spec, *a, **k):
    _specs.append(spec)
    return _orig_build_hull(spec, *a, **k)
_hull_mod.build_hull = _record_build_hull

# Fictional builders, one per boat type (invented names, no real marques)
BUILDERS = {"Bowrider": "CORVANE", "Runabout": "TESSALY", "Offshore": "VANTERRA", "CenterConsole": "KESTRIN",
            "DayCruiser": "BRIGHTWAKE", "SportCruiser": "OSPRELLA", "CabinCruiser": "HALCRIST", "RIB": "NAVIDE", "JetBoat": "RIVANO"}


def _graphic_png(path, lines, w, h, colour, accent):
    """lines: [(text, size fraction of h, italic, colour)] stacked; transparent background."""
    from PIL import Image, ImageDraw
    import drives as D
    img = Image.new("RGBA", (w, h), (0, 0, 0, 0))
    d = ImageDraw.Draw(img)
    y = 0
    lines = [l if len(l) == 5 else (*l, None) for l in lines]
    total = sum(frac * 1.15 for _, frac, _, _, _ in lines)
    y = int(h * (1 - total) / 2)
    for text, frac, italic, col, stroke in lines:
        size = int(h * frac)
        f = D._font(size, italic)
        while d.textlength(text, font=f) > w * 0.86 and size > 20:   # shrink to fit, with a margin each end
            size -= 6
            f = D._font(size, italic)
        tw = d.textlength(text, font=f)
        if stroke:   # outlined racing lettering: thick outline colour round the fill
            d.text(((w - tw) / 2, y), text, font=f, fill=col, stroke_width=max(4, size // 14), stroke_fill=stroke)
        else:
            d.text(((w - tw) / 2, y), text, font=f, fill=col)
        y += int(h * frac * 1.15)
    img.save(path)
    return path


def _decal_on_hull(name, mat, centre, normal, width, height, hull_ob):
    """Thin decal sheet laid on the hull skin (shrink-wrapped to the curved topsides / transom)."""
    import drives as D
    bpy.ops.mesh.primitive_grid_add(x_subdivisions=32, y_subdivisions=8, size=1)
    pl = bpy.context.active_object
    pl.name = name
    pl.scale = (width, height, 1)
    pl.rotation_euler = mathutils.Vector(normal).to_track_quat("Z", "Y").to_euler()
    pl.location = centre
    bpy.ops.object.transform_apply(location=False, rotation=False, scale=True)  # keep rotation: the wrap projects along the local normal
    sw = pl.modifiers.new("Wrap", "SHRINKWRAP")
    sw.target = hull_ob
    sw.wrap_method = "PROJECT"          # straight in along the decal's normal: lands on the outer skin, never the cockpit wall
    sw.use_project_z = True
    sw.use_negative_direction = True
    sw.use_positive_direction = False
    sw.project_limit = 0.6           # rays that miss the skin must not travel on to the far side
    sw.offset = 0.01
    pl.data.materials.append(mat)
    return pl


def boat_graphics(bid, name, cat, decal_dir):
    """Builder logo + model name on both topsides, model name on the transom."""
    import drives as D
    if not _specs:
        return
    sp = _specs[-1]
    hull_ob = bpy.data.objects["Hull"]
    os.makedirs(decal_dir, exist_ok=True)
    paint = PAINT_BY_ID.get(bid, PAINT.get(cat, (0.0, 0.09, 0.35)))
    light = sum(paint) / 3 > 0.35
    ink = (20, 28, 42, 255) if light else (240, 240, 238, 255)
    gold = (196, 160, 70, 255)
    builder = "LVANT MARINE" if bid.startswith("Lvant") else "XLOKK MARINE" if bid.startswith("Xlokk") else BUILDERS.get(cat, "CORVANE")
    model = re.sub(r"\s+(Bowrider|Sport Cuddy|Cuddy|Go-Fast|Offshore|Open|RIB|Sports|Speedster|Speedboat|Lancha|Fast Open|Race|Classic)$", "", name)
    if bid.startswith("Lvant"):
        # Lvant Marine house style: big outlined italic wordmark with a small "powerboats" line under it, aft on the
        # topsides; the model number as a bold italic mark with a swept underline, forward
        red = (214, 38, 30, 255)
        main = red if not light or sum(paint) > 2.0 else (240, 240, 238, 255)
        side_png = _graphic_png(os.path.join(decal_dir, f"T_Hull2_{bid}.png"),
                                [("LVANT", 0.56, True, main, ink if light else (20, 20, 22, 255)), ("powerboats", 0.28, False, ink)], 2048, 512, ink, gold)
        num = re.sub(r"\D", "", bid)
        tr_png = _graphic_png(os.path.join(decal_dir, f"T_Transom2_{bid}.png"), [("LV" + num, 0.6, True, ink, main), ("////////", 0.22, True, main)], 2048, 512, ink, gold)
    else:
        side_png = _graphic_png(os.path.join(decal_dir, f"T_Hull2_{bid}.png"), [(builder, 0.42, True, ink), (model.upper(), 0.3, True, gold)], 2048, 512, ink, gold)
        tr_png = _graphic_png(os.path.join(decal_dir, f"T_Transom2_{bid}.png"), [(model.upper(), 0.5, False, ink), ("BLUE COAST", 0.3, False, gold)], 2048, 512, ink, gold)
    side_mat = D._decal_material(side_png, f"M_HullGraphic_{bid}")
    tr_mat = D._decal_material(tr_png, f"M_TransomName_{bid}")
    t = 0.33 if bid.startswith("Lvant") else 0.6     # Lvant: wordmark aft, under the cockpit
    zw = sp.waterline_z(t) + sp.boot_stripe + 0.05
    zs = sp.sheer_z(t) - 0.12
    # keep the logo clear of hull stripes: fit it between the boot stripe and the lowest stripe near this station
    for o in bpy.context.scene.objects:
        if o.type == "MESH" and o.name.startswith("Stripe") and not o.name.startswith("StripeBoot"):
            zz = [(o.matrix_world @ v.co).z for v in o.data.vertices if abs((o.matrix_world @ v.co).x - sp.x(t)) < 1.2]
            if zz:
                zs = min(zs, min(zz) - 0.05)
    avail = zs - zw
    if avail > 0.18 and cat != "RIB":
        h = min(avail * 0.8, 0.55)
        w = h * 4
        zc = zw + avail * 0.5
        y = sp.inner_half_width(t, zc, wall=0.0)
        for side in (1, -1):
            _decal_on_hull(f"HullGraphic{side}", side_mat, (sp.x(t), side * (y + 0.4), zc), (0, side, 0), w, h, hull_ob)
    zt0 = sp.waterline_z(0.0) + sp.boot_stripe + 0.05
    zt1 = sp.sheer_z(0.0) - 0.05
    if zt1 - zt0 > 0.15:
        h = min((zt1 - zt0) * 0.45, 0.3)
        zc = zt1 - h * 0.7
        xt = sp.x(0.0) + (zc - sp.keel_z(0.0)) * sp.transom_rake
        _decal_on_hull("TransomName", tr_mat, (xt - 0.4, 0.0, zc), (-1, 0, 0), h * 4, h, hull_ob)


ROOT = os.path.join(os.path.dirname(__file__), "..", "..")
CPP = open(os.path.join(ROOT, "Source", "BlueCoast", "Private", "BoatCatalog.cpp")).read()
ROW = re.compile(r'MakeBoat\(TEXT\("(\w+)"\),\s*TEXT\("([^"]+)"\),\s*C::(\w+),.*?\),\s*TEXT\("[^"]*"\),\s*([\d.]+)f,\s*([\d.]+)f,\s*([\d.]+)f,\s*(\d+),\s*(\d+),\s*(\d+)')
PAINT = {"Bowrider": (0.75, 0.04, 0.03), "Runabout": (0.25, 0.08, 0.02), "Offshore": (0.02, 0.02, 0.02),
         "CenterConsole": (0.0, 0.09, 0.35), "DayCruiser": (0.85, 0.86, 0.86), "SportCruiser": (0.85, 0.86, 0.86),
         "CabinCruiser": (0.05, 0.1, 0.2), "RIB": (0.3, 0.32, 0.35), "JetBoat": (0.9, 0.45, 0.02)}

PAINT_BY_ID = {"Lvant17": (0.75, 0.03, 0.02), "Lvant19": (0.85, 0.86, 0.86), "Lvant21": (0.02, 0.02, 0.025), "Lvant23": (0.85, 0.86, 0.86),
               "Lvant33": (0.02, 0.12, 0.55),
               "Lampuka18": (0.85, 0.86, 0.86), "Xlokk26": (0.85, 0.86, 0.86), "Xlokk30": (0.02, 0.05, 0.12), "Xlokk35": (0.85, 0.86, 0.86),
               "Xlokk40": (0.2, 0.22, 0.25), "Xlokk45": (0.85, 0.86, 0.86), "Solent32": (0.85, 0.86, 0.86), "Solent36": (0.85, 0.86, 0.86),
               "Solent42": (0.85, 0.86, 0.86), "Baltic46": (0.85, 0.86, 0.86)}   # white hull, navy trim (Maltese style)

out = os.path.abspath(sys.argv[1])



def clean_for_game(objs, sharp_deg=40.0, layer_mm=1.5):
    """Run on the parts just before they are joined into one game mesh. Fixes what shows up in Unreal as artifacts:
    - flicker (z-fighting): a part lying flat on another (rub-rail insert on the rail, numbers on a dial, ticks under numbers).
      The smaller part of each touching pair is lifted off the bigger one by layer_mm per layer along its normals.
    - black / spiky shading: smooth shading across hard edges (box corners, rails) - edges sharper than sharp_deg are split;
      zero-area faces (NaN normals and tangents) are removed; n-gons are triangulated so every engine shades them the same."""
    import bmesh
    from mathutils.kdtree import KDTree
    meshes = [o for o in objs if o.type == "MESH" and len(o.data.polygons)]
    # bake each part's transform into its vertices first: many parts are unit cubes scaled to a few millimetres,
    # and a lift along local normals would be divided by that scale (spiky, exploded gauges)
    # world matrices first, for all of them: flattening a parent would otherwise drag its children (gauge
    # lettering parented to the dial ended up offset and mangled)
    worlds = {o.name: o.matrix_world.copy() for o in meshes}
    for o in meshes:
        if o.parent is not None:
            o.parent = None
        o.matrix_world = worlds[o.name]
    for o in meshes:
        if o.data.users > 1:
            o.data = o.data.copy()
        mw = worlds[o.name]
        o.data.transform(mw)
        if mw.determinant() < 0:
            o.data.flip_normals()
        o.matrix_world = mathutils.Matrix.Identity(4)
    lim = math.radians(sharp_deg)
    LETTERING = ("_Num", "_Title", "_Logo", "Text", "Label", "Badge")
    for o in meshes:
        if any(k in o.name for k in LETTERING):
            # lettering from fonts: its faces are n-gons with the holes of 0, 4, 8, A... bridged in; re-triangulating or
            # merging them fills the holes (blobby numbers). Leave the geometry exactly as Blender made it, shade flat.
            for f in o.data.polygons:
                f.use_smooth = False
            continue
        bm = bmesh.new()
        bm.from_mesh(o.data)
        bmesh.ops.remove_doubles(bm, verts=bm.verts, dist=5e-5)
        bmesh.ops.dissolve_degenerate(bm, edges=bm.edges, dist=1e-5)
        bad = [f for f in bm.faces if f.calc_area() < 1e-9]
        if bad:
            bmesh.ops.delete(bm, geom=bad, context="FACES")
        ng = [f for f in bm.faces if len(f.verts) > 4]
        if ng:
            bmesh.ops.triangulate(bm, faces=ng, quad_method="BEAUTY", ngon_method="BEAUTY")
        bm.normal_update()
        for e in bm.edges:
            lf = e.link_faces
            if len(lf) == 2 and e.smooth and lf[0].normal.length > 0.5 and lf[1].normal.length > 0.5 and lf[0].normal.angle(lf[1].normal) > lim:
                e.smooth = False
            elif len(lf) != 2:
                e.smooth = False         # open borders and fins: never average normals across them
        bm.to_mesh(o.data)
        bm.free()
        o.data.update()
    # z-fighting: faces of different parts that lie in the same plane, facing the same way
    centres, owner = [], []
    area = {}
    for i, o in enumerate(meshes):
        if any(k in o.name for k in LETTERING):          # printing: already spaced off its face in parts.py
            area[i] = 1e9
            continue
        if "Glass" in o.name or "Windscreen" in o.name:   # see-through: never lifted, never a base
            area[i] = 1e9
            continue
        mw = o.matrix_world
        n3 = mw.to_3x3().inverted_safe().transposed()
        a = 0.0
        for f in o.data.polygons:
            a += f.area
            centres.append((mw @ f.center, (n3 @ f.normal).normalized(), i, 0.5 * math.sqrt(max(f.area, 1e-12))))
        area[i] = a
    kd = KDTree(len(centres))
    for k, (c, _, _, _) in enumerate(centres):
        kd.insert(c, k)
    kd.balance()
    pairs = {}
    cn, cc = {}, {}                      # per part: sum and count of its touching faces' normals
    for k, (c, n, i, rk) in enumerate(centres):
        for co, j, _ in kd.find_range(c, 0.05):
            cj, nj, oj, rj = centres[j]
            dv = cj - c
            gap = abs(dv.dot(n))
            along = (dv - n * dv.dot(n)).length
            # same plane, same facing, and really on top of each other (not two ticks side by side)
            if oj != i and j > k and n.dot(nj) > 0.98 and gap < 0.0005 and along < 0.8 * max(rk, rj):
                key = (min(i, oj), max(i, oj))
                pairs[key] = pairs.get(key, 0) + 1
                cn.setdefault(i, mathutils.Vector()); cn[i] += n
                cn.setdefault(oj, mathutils.Vector()); cn[oj] += nj
                cc[i] = cc.get(i, 0) + 1; cc[oj] = cc.get(oj, 0) + 1
    over = {}                            # overlay part -> parts it sits on
    for (a_, b_), cnt in pairs.items():
        if cnt >= 2:
            top, base = (a_, b_) if area[a_] <= area[b_] else (b_, a_)
            over.setdefault(top, set()).add(base)
    level = {i: 0 for i in range(len(meshes))}
    for _ in range(4):                   # stacked overlays: numbers over ticks over the dial
        for top, bases in over.items():
            level[top] = max(level[top], 1 + max(level[b] for b in bases))
    lifted = 0
    for i, lv in level.items():
        if lv <= 0:
            continue
        o = meshes[i]
        d = min(lv, 4) * layer_mm / 1000.0          # vertices are in world metres now
        avg = cn.get(i, mathutils.Vector()) / max(cc.get(i, 1), 1)
        if avg.length > 0.97:
            # the touching faces all face one way (lettering, badges, ticks, flat trim): move the part as a whole,
            # so thin lettering keeps its shape
            off = avg.normalized() * d
            for v in o.data.vertices:
                v.co += off
        else:
            for v in o.data.vertices:            # curved trim (rub-rail insert): lift along its own normals
                v.co += v.normal * d
        o.data.update()
        lifted += 1
    return lifted


def export_props(folder):
    """One prop model per blade count (2-6), 16 in diameter, 21 in pitch, hub at the origin, shaft along X.
    The game scales it to the chosen diameter and spins it at prop rpm."""
    import drives, materials as Mt
    os.makedirs(folder, exist_ok=True)
    for blades in (2, 3, 4, 5, 6):
        for cupped in (False, True):
            R.reset_scene()
            mat = Mt.stainless("PropStainless")
            root = drives.propeller("Prop", 16, 21, blades, mat, rotation=1, cupped=cupped)
            kids = [o for o in root.children_recursive if o.type == "MESH"]
            bpy.ops.object.select_all(action="DESELECT")
            for o in kids:
                o.select_set(True)
            bpy.context.view_layer.objects.active = kids[0]
            bpy.ops.object.convert(target="MESH")
            clean_for_game(bpy.context.selected_objects)
            bpy.ops.object.join()
            ob = bpy.context.active_object
            ob.parent = None
            ob.location = (0, 0, 0)
            tag = f"SM_Prop_{blades}B" + ("_Cup" if cupped else "")
            ob.name = tag
            bpy.ops.export_scene.fbx(filepath=os.path.join(folder, tag + ".fbx"), use_selection=True, apply_unit_scale=True,
                                     apply_scale_options="FBX_SCALE_UNITS", axis_forward="-Z", axis_up="Y", mesh_smooth_type="EDGE",
                                     add_leaf_bones=False)
            print("prop", tag, flush=True)
def export_wheels(folder):
    """One steering wheel per style, hub at the origin, wheel axis along Z, spoke reference along X (the game turns it)."""
    import materials as Mt, parts
    os.makedirs(folder, exist_ok=True)
    import re as _re
    ids = [r[0] for r in ROW.findall(CPP)]
    for style in ["stainless5", "sport3", "classic_wood", "racing"] + ids:
        R.reset_scene()
        parts.HELM.clear()
        if style in ids:
            parts.HELM.update(parts.helm_theme(style))
        mats = {"stainless": Mt.stainless("WheelStainless"), "grip": Mt.vinyl("WheelGrip", (0.02, 0.02, 0.02)),
                "wood": Mt.vinyl("WheelWood", (0.35, 0.16, 0.06)), "carbon": Mt.vinyl("WheelCarbon", (0.03, 0.03, 0.035))}
        root = parts.steering_wheel("Wheel", style, mats)
        kids = [o for o in root.children_recursive if o.type in ("MESH", "CURVE")]
        bpy.ops.object.select_all(action="DESELECT")
        for o in kids:
            o.select_set(True)
        bpy.context.view_layer.objects.active = kids[0]
        bpy.ops.object.convert(target="MESH")
        clean_for_game(bpy.context.selected_objects)
        bpy.ops.object.join()
        ob = bpy.context.active_object
        mw = ob.matrix_world.copy()
        ob.parent = None
        ob.matrix_world = mw
        bpy.ops.object.transform_apply(location=True, rotation=True, scale=True)
        tag = f"SM_Wheel_{parts.HELM['wheel'] if parts.HELM else style}"
        ob.name = tag
        bpy.ops.export_scene.fbx(filepath=os.path.join(folder, tag + ".fbx"), use_selection=True, apply_unit_scale=True,
                                 apply_scale_options="FBX_SCALE_UNITS", axis_forward="-Z", axis_up="Y", mesh_smooth_type="EDGE",
                                 add_leaf_bones=False)
        print("wheel", tag, flush=True)


# Outboards are separate models so the game can show the engine count, trim and tilt, and jack plate height.
# One model per brand and power class; origin = trim/tilt pivot on the transom bracket, SOCKET_Prop at the hub.
def write_sockets(fbx_path, sockets):
    """Socket positions next to the FBX (Unreal cm, Y flipped): UE 5.9's Interchange importer drops SOCKET_ empties,
    so Tools/Unreal/setup_world.py adds the sockets from this file after the import."""
    data = {n: [round(p[0] * 100, 2), round(-p[1] * 100, 2), round(p[2] * 100, 2)] for n, p in sockets}
    # kept outside Content/ (the editor would offer to import a .json there as a DataTable)
    folder = os.path.join(os.path.dirname(os.path.abspath(__file__)), "..", "..", "Data", "BoatSockets")
    os.makedirs(folder, exist_ok=True)
    name = os.path.splitext(os.path.basename(fbx_path))[0]
    with open(os.path.join(folder, name + ".sockets.json"), "w") as f:
        json.dump(data, f, indent=1)


OB_CLASSES = [("S", 6), ("M", 25), ("L", 60), ("XL", 115), ("XXL", 200), ("V8", 300), ("V12", 450)]


def ob_shape(brand, cls):
    import drives
    base = drives.BRANDS[brand]["shape"]
    if cls in ("V8", "V12"):
        return "tall"                         # modern big-block hoods
    if brand == "Apex" and cls in ("S", "M", "L", "XL"):
        return "boxy"                         # classic two-stroke boxes
    return base


def export_outboards(folder):
    import drives
    os.makedirs(folder, exist_ok=True)
    jobs = [(b, c, hp, ob_shape(b, c), "") for b in drives.BRANDS for c, hp in OB_CLASSES]
    # the Apex classic carb V6s (175, 200: class XXL) keep the tall boxy two-stroke hood: an extra "_Boxy" mesh
    jobs.append(("Apex", "XXL", 200, "boxy", "_Boxy"))
    for brand, cls, hp, shape, suffix in jobs:
        if True:
            R.reset_scene()
            mats = boats.make_materials(brand=brand)
            import materials as Mt
            bm = dict(paint=mats["engine"], stainless=mats["stainless"], prop=mats["prop"], dark=mats["grip"],
                      accent=Mt.gelcoat("M_EngineAccent_" + brand, drives.BRANDS[brand]["accent"]))
            root = drives.outboard("OB", brand, hp, bm, (14, 19, 3, 1), os.path.join(folder, "decals"),
                                   shaft_len=0.508 if hp <= 25 else (0.635 if hp < 200 else 0.762), shape=shape)
            prop = bpy.data.objects["OB_Prop"]
            bpy.context.view_layer.update()
            hub = prop.matrix_world.translation.copy()
            for ch in list(prop.children_recursive):
                bpy.data.objects.remove(ch, do_unlink=True)
            bpy.data.objects.remove(prop, do_unlink=True)
            kids = [o for o in root.children_recursive if o.type in ("MESH", "CURVE")]
            bpy.ops.object.select_all(action="DESELECT")
            for o in kids:
                o.select_set(True)
            bpy.context.view_layer.objects.active = kids[0]
            bpy.ops.object.convert(target="MESH")
            clean_for_game(bpy.context.selected_objects)
            bpy.ops.object.join()
            ob = bpy.context.active_object
            bpy.ops.object.parent_clear(type="CLEAR_KEEP_TRANSFORM")
            bpy.ops.object.transform_apply(location=True, rotation=True, scale=True)
            tag = f"SM_OB_{brand}_{cls}{suffix}"
            ob.name = tag
            e = bpy.data.objects.new("SOCKET_Prop", None)
            bpy.context.scene.collection.objects.link(e)
            e.location = hub
            e.parent = ob
            e.select_set(True)
            ob.select_set(True)
            bpy.ops.export_scene.fbx(filepath=os.path.join(folder, tag + ".fbx"), use_selection=True, apply_unit_scale=True,
                                     apply_scale_options="FBX_SCALE_UNITS", axis_forward="-Z", axis_up="Y", mesh_smooth_type="EDGE",
                                     path_mode="COPY", embed_textures=True, add_leaf_bones=False)
            write_sockets(os.path.join(folder, tag + ".fbx"), [("SOCKET_Prop", hub)])
            print("outboard", tag, flush=True)


want = set(sys.argv[2:])
os.makedirs(out, exist_ok=True)
if not want or "props" in want:
    export_props(os.path.join(out, "..", "Props", "Source"))
    export_wheels(os.path.join(out, "..", "Props", "Source"))
if not want or "outboards" in want:
    export_outboards(os.path.join(out, "..", "Outboards", "Source"))
rows = ROW.findall(CPP)
assert rows, "could not read BoatCatalog.cpp"
for bid, name, cat, L, B, H, mass, hp, n in rows:
    if want and bid not in want:
        continue
    L, B, H, hp, n = float(L), float(B), float(H), int(hp), int(n)
    R.reset_scene()
    _specs.clear()
    import parts as _parts
    _parts.GAUGE_MARKS.clear()
    _parts.HELM.clear()
    _parts.HELM.update(_parts.helm_theme(bid))
    hp_each = max(2.5, hp / n)
    import layouts
    if bid.startswith("Lvant"):
        cat = "SportClassic"            # its own hull and layout (the game still treats it as an Offshore-type boat)
    _, has_outboards = layouts.build(cat, L, B, H, n, int(hp_each), "Tidewell", os.path.join(out, "decals"),
                                     PAINT_BY_ID.get(bid, PAINT.get(cat, (0.0, 0.09, 0.35))), "bracket" if L > 8.5 and not bid.startswith("Lvant") else "transom", variant=bid)
    boat_graphics(bid, name, cat, os.path.join(out, "decals"))
    # Origin = hull keel, centred on the hull (not on the motors/T-top), so the game can seat it on its physics body.
    import mathutils
    hull_ob = bpy.data.objects["Hull"]
    bpy.context.view_layer.update()
    hv = [hull_ob.matrix_world @ mathutils.Vector(v) for v in hull_ob.bound_box]
    shift = mathutils.Vector((-(min(v.x for v in hv) + max(v.x for v in hv)) / 2, -(min(v.y for v in hv) + max(v.y for v in hv)) / 2, -min(v.z for v in hv)))
    for o in bpy.context.scene.objects:
        if o.parent is None:
            o.location = o.location + shift
    bpy.context.view_layer.update()
    # Props become separate, swappable, spinning parts in the game: remove them here and leave a socket at each hub.
    sockets = []
    props = sorted([o for o in bpy.context.scene.objects if o.type == "EMPTY" and o.name.startswith("Outboard") and o.name.endswith("_Prop")],
                   key=lambda o: o.matrix_world.translation.y)
    for i, pr in enumerate(props):
        sockets.append((f"SOCKET_Prop{i}", pr.matrix_world.translation.copy()))
    # Engines: the game fits the chosen outboards (count, model, trim, jack plate) at these mount points.
    roots = sorted([o for o in bpy.context.scene.objects if o.type == "EMPTY" and re.fullmatch(r"Outboard\d+", o.name)],
                   key=lambda o: o.matrix_world.translation.y)
    if roots:
        mid = roots[len(roots) // 2].matrix_world.translation
        sockets.append(("SOCKET_Engine", mathutils.Vector((mid.x, 0.0, mid.z))))
    else:
        sockets.append(("SOCKET_Inboard", mathutils.Vector((0.0, 0.0, 0.0))))   # inboard/jet: no outboards fitted
    for r in ([] if os.environ.get("BC_KEEP_OUTBOARDS") else roots):   # preview renders can keep the motors
        for ch in list(r.children_recursive):
            bpy.data.objects.remove(ch, do_unlink=True)
        bpy.data.objects.remove(r, do_unlink=True)
    # Driver's eye: standing at the helm, 0.55 m behind the wheel, eyes ~0.45 m above the wheel rim.
    wheel = bpy.data.objects.get("Wheel")
    if wheel:
        w = wheel.matrix_world.translation
        sockets.append(("SOCKET_Eye", mathutils.Vector((w.x - 0.55, w.y, w.z + 0.45))))   # behind the wheel, on the helm side
    # Moving helm parts: the gauge needles, the wheel and the throttle levers are separate in the game.
    # Each gets a pivot socket plus _N / _U (or _T) points that give its orientation (sockets carry positions only).
    for i, (kind, c, nrm, up, rad) in enumerate(_parts.GAUGE_MARKS):
        g = f"SOCKET_Gauge{i}_{kind}"
        c = c + shift                       # marks were recorded before the model was re-centred on the keel
        sockets += [(g, c.copy()), (g + "_N", c + nrm * 0.05), (g + "_U", c + up * rad)]   # _U: needle tip length
    wheels = [o for o in bpy.context.scene.objects if o.type == "EMPTY" and "wheel_style" in o.keys()]
    if wheels:
        wr = wheels[0]
        m3 = wr.matrix_world.to_3x3()
        wc = wr.matrix_world.translation.copy()
        sockets += [(f"SOCKET_Wheel_{wr['wheel_style']}", wc), ("SOCKET_Wheel_N", wc + (m3 @ mathutils.Vector((0, 0, 1))).normalized() * 0.1),
                    ("SOCKET_Wheel_U", wc + (m3 @ mathutils.Vector((1, 0, 0))).normalized() * 0.1)]
        for ch in list(wr.children_recursive):
            bpy.data.objects.remove(ch, do_unlink=True)
        bpy.data.objects.remove(wr, do_unlink=True)
    levers = [o for o in bpy.context.scene.objects if o.type == "CURVE" and o.name.startswith("Throttle")]
    for i, lv in enumerate(sorted(levers, key=lambda o: o.name)[:2]):
        pts = [lv.matrix_world @ bp.co for bp in lv.data.splines[0].bezier_points]
        if len(pts) >= 2:
            sockets += [(f"SOCKET_Throttle{i}", pts[0].copy()), (f"SOCKET_Throttle{i}_T", pts[-1].copy())]
            bpy.data.objects.remove(lv, do_unlink=True)
    meshes = [o for o in bpy.context.scene.objects if o.type in ("MESH", "CURVE")]
    bpy.ops.object.select_all(action="DESELECT")
    for o in meshes:
        o.select_set(True)
    bpy.context.view_layer.objects.active = meshes[0]
    bpy.ops.object.convert(target="MESH")       # bake modifiers and curves
    print("  cleaned; lifted", clean_for_game(bpy.context.selected_objects), "overlay parts off z-fighting", flush=True)
    bpy.ops.object.join()                       # one static mesh per boat
    ob = bpy.context.active_object
    ob.name = f"SM_{bid}"
    bpy.ops.object.transform_apply(location=True, rotation=True, scale=True)
    for sname, pos in sockets:                  # Unreal turns child empties named SOCKET_* into mesh sockets
        e = bpy.data.objects.new(sname, None)
        bpy.context.scene.collection.objects.link(e)
        e.location = pos
        e.parent = ob
        e.select_set(True)
    ob.select_set(True)
    bpy.context.view_layer.objects.active = ob
    tris = sum(len(p.vertices) - 2 for p in ob.data.polygons)
    path = os.path.join(out, f"SM_{bid}.fbx")
    bpy.ops.export_scene.fbx(filepath=path, use_selection=True, apply_unit_scale=True, apply_scale_options="FBX_SCALE_UNITS",
                             axis_forward="-Z", axis_up="Y", mesh_smooth_type="EDGE", path_mode="COPY", embed_textures=True,
                             add_leaf_bones=False)   # Blender's standard export for Unreal: Blender +X arrives as UE +X
    write_sockets(path, sockets)
    print(f"{bid}: {name}  {L} m, {n} x {hp_each:.0f} hp, {tris} tris, sockets {[s for s, _ in sockets]} -> {path}", flush=True)
