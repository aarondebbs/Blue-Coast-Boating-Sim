"""Build every boat in the game's catalog (Source/BlueCoast/Private/BoatCatalog.cpp) with the boat factory and export FBX
for Unreal: real-world scale, bow along +X, keel at the bottom. Tools/Unreal/setup_world.py imports them to /Game/Boats/SM_<Id>.
Usage: python export_game_boats.py <out_dir> [Id ...]"""
import json, math, os, re, sys
import bpy
import mathutils
sys.path.insert(0, os.path.dirname(__file__))
import render_preview as R  # noqa: E402
import boats  # noqa: E402

ROOT = os.path.join(os.path.dirname(__file__), "..", "..")
CPP = open(os.path.join(ROOT, "Source", "BlueCoast", "Private", "BoatCatalog.cpp")).read()
ROW = re.compile(r'MakeBoat\(TEXT\("(\w+)"\),\s*TEXT\("([^"]+)"\),\s*C::(\w+),.*?\),\s*TEXT\("[^"]*"\),\s*([\d.]+)f,\s*([\d.]+)f,\s*([\d.]+)f,\s*(\d+),\s*(\d+),\s*(\d+)')
PAINT = {"Bowrider": (0.75, 0.04, 0.03), "Runabout": (0.25, 0.08, 0.02), "Offshore": (0.02, 0.02, 0.02),
         "CenterConsole": (0.0, 0.09, 0.35), "DayCruiser": (0.85, 0.86, 0.86), "SportCruiser": (0.85, 0.86, 0.86),
         "CabinCruiser": (0.05, 0.1, 0.2), "RIB": (0.3, 0.32, 0.35), "JetBoat": (0.9, 0.45, 0.02)}

out = os.path.abspath(sys.argv[1])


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
            bpy.ops.object.join()
            ob = bpy.context.active_object
            ob.parent = None
            ob.location = (0, 0, 0)
            tag = f"SM_Prop_{blades}B" + ("_Cup" if cupped else "")
            ob.name = tag
            bpy.ops.export_scene.fbx(filepath=os.path.join(folder, tag + ".fbx"), use_selection=True, apply_unit_scale=True,
                                     apply_scale_options="FBX_SCALE_UNITS", axis_forward="-Z", axis_up="Y", mesh_smooth_type="FACE",
                                     add_leaf_bones=False)
            print("prop", tag, flush=True)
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
    for brand in drives.BRANDS:
        for cls, hp in OB_CLASSES:
            R.reset_scene()
            mats = boats.make_materials(brand=brand)
            bm = dict(paint=mats["engine"], stainless=mats["stainless"], prop=mats["prop"])
            root = drives.outboard("OB", brand, hp, bm, (14, 19, 3, 1), os.path.join(folder, "decals"),
                                   shaft_len=0.508 if hp <= 25 else (0.635 if hp < 200 else 0.762), shape=ob_shape(brand, cls))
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
            bpy.ops.object.join()
            ob = bpy.context.active_object
            bpy.ops.object.parent_clear(type="CLEAR_KEEP_TRANSFORM")
            bpy.ops.object.transform_apply(location=True, rotation=True, scale=True)
            tag = f"SM_OB_{brand}_{cls}"
            ob.name = tag
            e = bpy.data.objects.new("SOCKET_Prop", None)
            bpy.context.scene.collection.objects.link(e)
            e.location = hub
            e.parent = ob
            e.select_set(True)
            ob.select_set(True)
            bpy.ops.export_scene.fbx(filepath=os.path.join(folder, tag + ".fbx"), use_selection=True, apply_unit_scale=True,
                                     apply_scale_options="FBX_SCALE_UNITS", axis_forward="-Z", axis_up="Y", mesh_smooth_type="FACE",
                                     path_mode="COPY", embed_textures=True, add_leaf_bones=False)
            write_sockets(os.path.join(folder, tag + ".fbx"), [("SOCKET_Prop", hub)])
            print("outboard", tag, flush=True)


want = set(sys.argv[2:])
os.makedirs(out, exist_ok=True)
if not want or "props" in want:
    export_props(os.path.join(out, "..", "Props", "Source"))
if not want or "outboards" in want:
    export_outboards(os.path.join(out, "..", "Outboards", "Source"))
rows = ROW.findall(CPP)
assert rows, "could not read BoatCatalog.cpp"
for bid, name, cat, L, B, H, mass, hp, n in rows:
    if want and bid not in want:
        continue
    L, B, H, hp, n = float(L), float(B), float(H), int(hp), int(n)
    R.reset_scene()
    hp_each = max(2.5, hp / n)
    import layouts
    _, has_outboards = layouts.build(cat, L, B, H, n, int(hp_each), "Tidewell", os.path.join(out, "decals"),
                                     PAINT.get(cat, (0.0, 0.09, 0.35)), "bracket" if L > 8.5 else "transom", variant=bid)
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
    for r in roots:
        for ch in list(r.children_recursive):
            bpy.data.objects.remove(ch, do_unlink=True)
        bpy.data.objects.remove(r, do_unlink=True)
    # Driver's eye: standing at the helm, 0.55 m behind the wheel, eyes ~0.45 m above the wheel rim.
    wheel = bpy.data.objects.get("Wheel")
    if wheel:
        w = wheel.matrix_world.translation
        sockets.append(("SOCKET_Eye", mathutils.Vector((w.x - 0.55, 0.0, w.z + 0.45))))
    meshes = [o for o in bpy.context.scene.objects if o.type in ("MESH", "CURVE")]
    bpy.ops.object.select_all(action="DESELECT")
    for o in meshes:
        o.select_set(True)
    bpy.context.view_layer.objects.active = meshes[0]
    bpy.ops.object.convert(target="MESH")       # bake modifiers and curves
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
                             axis_forward="-Z", axis_up="Y", mesh_smooth_type="FACE", path_mode="COPY", embed_textures=True,
                             add_leaf_bones=False)   # Blender's standard export for Unreal: Blender +X arrives as UE +X
    write_sockets(path, sockets)
    print(f"{bid}: {name}  {L} m, {n} x {hp_each:.0f} hp, {tris} tris, sockets {[s for s, _ in sockets]} -> {path}", flush=True)
