"""Export a built Lvant (build_lvant.py .blend) as the game's boat model.

  python3 export_lvant.py -- <lvant.blend> <BoatId, e.g. Lvant21>

Writes Content/Boats/Source/SM_<BoatId>.fbx, Data/BoatSockets/SM_<BoatId>.sockets.json and the boat's own steering
wheel Content/Boats/Props/Source/SM_Wheel_lvsport.fbx.

What the game expects (BoatPawn.cpp):
  * origin at the keel, centred on the hull; Blender +X forward (arrives as Unreal +X); one mesh.
  * the outboards are fitted by the game at SOCKET_Engine (count, model, trim, jack height), so the preview motor goes;
    SOCKET_Prop0.. at the hubs.
  * moving helm parts are the game's own: gauge needles (SOCKET_Gauge<i>_<KIND> + _N + _U), the wheel
    (SOCKET_Wheel_<style> + _N + _U, mesh from Props) and the throttle lever (SOCKET_Throttle0 + _T).
  * material slots are matched by name (SurfaceForSlot): constant surfaces get a slot name the game knows;
    the livery, the quilted leather, carbon and the non-slip are baked to textures in "Baked" slots
    (M_..._Baked_R<roughness>[_CC]), the dials and the chart screen keep their own images ("Decal" slots).
"""
import json
import math
import os
import sys

import bpy  # noqa: I001 (bpy before bmesh)
import bmesh
import mathutils

HERE = os.path.dirname(os.path.abspath(__file__))
ROOT = os.path.normpath(os.path.join(HERE, "..", ".."))
sys.path.insert(0, HERE)

TRI_BUDGET = 150000          # LOD0 without the outboards (the game adds them); Unreal builds the lower LODs


def args():
    a = sys.argv[sys.argv.index("--") + 1:]
    return a[0], a[1]


def evaluated_tris(o):
    dg = bpy.context.evaluated_depsgraph_get()
    e = o.evaluated_get(dg)
    me = e.to_mesh()
    n = sum(len(p.vertices) - 2 for p in me.polygons)
    e.to_mesh_clear()
    return n


def principled(m):
    if not m or not m.use_nodes:
        return None
    return next((n for n in m.node_tree.nodes if n.type == "BSDF_PRINCIPLED"), None)


def hexcol(m):
    b = principled(m)
    c = b.inputs["Base Color"].default_value if b else (0.5, 0.5, 0.5, 1)

    def srgb(x):
        x = max(0.0, min(1.0, x))
        return x * 12.92 if x <= 0.0031308 else 1.055 * x ** (1 / 2.4) - 0.055
    return "".join(f"{int(round(srgb(c[i]) * 255)):02X}" for i in range(3))


# constant surfaces: our material -> a slot name the game's SurfaceForSlot knows
SLOT = {
    "M_Bottom": "M_LV_Bottom_Carbon", "M_Chrome": "M_LV_Stainless", "M_GaugeSteel": "M_LV_GaugeStainless",
    "M_JackRam": "M_LV_Ram_Grip", "M_JackPlate": "M_LV_JackPlate", "M_Plate": "M_LV_TransomJackPlate",
    "M_GaugeGlass": "M_LV_GaugeGlass", "M_Helm": "M_Dash_LV", "M_CupBlack": "M_LV_Cup_Rubber",
    "M_MfdBezel": "M_LV_MfdBezel_Carbon", "M_Key": "M_LV_Key_Rubber", "M_Rocker": "M_LV_Rocker_Rubber",
    "M_ThrottleBody": "M_LV_ThrottleBody_Carbon", "M_ThrottleGrip": "M_LV_ThrottleGrip", "M_HatchGap": "M_LV_HatchGap_Rubber",
    "M_TrimRocker": "M_LV_TrimRocker_Rubber", "M_NeedleCap": "M_Dash_LVCap", "M_Grille": "M_LV_Grille_Rubber",
    "M_HatchLid": "M_White_LVHatch", "M_NavGreen": "M_LV_NavGreen", "M_NavRed": "M_LV_NavRed",
    "M_Thread": "M_LV_Thread_Stitch", "M_Stitch": "M_LV_Stitch", "M_WheelGrip": "M_LV_WheelGrip",
    "M_Satin": "M_LV_Satin_JackPlate", "M_RubRail": "M_LV_RubRail_Rubber",
}
BAKE = {"M_Leather": ("Cockpit", 0.45, False), "M_Carbon": ("Cockpit", 0.3, True), "M_NonSlip": ("Cockpit", 0.8, False),
        "M_Hull_Lvant": ("Hull", 0.15, True)}


def slot_name(m):
    if m.name in SLOT:
        return SLOT[m.name]
    if m.name.startswith("M_Dial_") or m.name == "M_Mfd":
        return m.name.replace("M_", "M_LV_", 1) + "_Decal"
    return f"M_Vinyl_{hexcol(m)}_{m.name[2:]}"          # colour in the name (sRGB hex), the game reads it


def bake_group(objs, tag, size):
    """One shared UV atlas over all objects of the group, the surface colour baked into it (Cycles, diffuse colour)."""
    img = bpy.data.images.new(f"T_{tag}", size, size, alpha=False)
    bpy.ops.object.select_all(action="DESELECT")
    for o in objs:
        o.select_set(True)
        if "BakeUV" not in o.data.uv_layers:
            o.data.uv_layers.new(name="BakeUV")
        o.data.uv_layers.active = o.data.uv_layers["BakeUV"]
    bpy.context.view_layer.objects.active = objs[0]
    if objs[0].name == "Hull" and len(objs) == 1:
        hull_uv(objs[0])
    else:
        bpy.ops.object.mode_set(mode="EDIT")
        bpy.ops.mesh.select_all(action="SELECT")
        bpy.ops.uv.smart_project(angle_limit=math.radians(60), island_margin=0.004, scale_to_bounds=False)
        bpy.ops.uv.pack_islands(margin=0.004, rotate=True)
        bpy.ops.object.mode_set(mode="OBJECT")
    nodes = []
    for o in objs:
        for m in o.data.materials:
            n = m.node_tree.nodes.new("ShaderNodeTexImage")
            n.image = img
            m.node_tree.nodes.active = n
            nodes.append((m, n))
    sc = bpy.context.scene
    sc.render.engine = "CYCLES"
    sc.cycles.samples = 4
    sc.cycles.device = "CPU"
    sc.render.bake.margin = 8
    bpy.ops.object.bake(type="DIFFUSE", pass_filter={"COLOR"}, uv_layer="BakeUV", use_clear=True)
    img.filepath_raw = os.path.join(TMP, f"T_{tag}.png")
    img.file_format = "PNG"
    img.save()
    for m, n in nodes:
        m.node_tree.nodes.remove(n)
    return img


def baked_material(name, img, rough, coat):
    m = bpy.data.materials.new(f"{name}_Baked_R{int(round(rough * 100)):02d}{'_CC' if coat else ''}")
    m.use_nodes = True
    b = principled(m)
    t = m.node_tree.nodes.new("ShaderNodeTexImage")
    t.image = img
    m.node_tree.links.new(t.outputs["Color"], b.inputs["Base Color"])
    b.inputs["Roughness"].default_value = rough
    return m


def single_uv(o):
    """FBX UV channel 0 is what the materials read: keep one layer, named alike on every part."""
    me = o.data
    names = [l.name for l in me.uv_layers]
    keep = "BakeUV" if "BakeUV" in names else (names[0] if names else None)
    for nm in names:
        if nm != keep:
            me.uv_layers.remove(me.uv_layers[nm])
    if keep is None:
        me.uv_layers.new(name="UVMap")
    else:
        me.uv_layers[keep].name = "UVMap"


def hull_uv(o):
    """The hull gets a fixed layout (smart projection collapses on its long n-gon panels): each face goes to the tile
    of its main direction, projected flat - topsides by length and height, bottom and deck by length and beam."""
    import numpy as np
    me = o.data
    if "BakeUV" not in me.uv_layers:
        me.uv_layers.new(name="BakeUV")
    v = np.array([x.co[:] for x in me.vertices])
    lo, hi = v.min(0), v.max(0)
    sz = hi - lo
    # cockpit walls face inward and lie over the topsides / transom in projection: they get tiles of their own
    tiles = {"-Y": (0, 0, 1, 0.2), "+Y": (0, 0.205, 1, 0.2), "-Z": (0, 0.41, 1, 0.2), "+Z": (0, 0.615, 1, 0.18),
             "-Yi": (0, 0.8, 1, 0.07), "+Yi": (0, 0.875, 1, 0.07),
             "-X": (0, 0.95, 0.25, 0.045), "+X": (0.25, 0.95, 0.25, 0.045), "-Xi": (0.5, 0.95, 0.25, 0.045), "+Xi": (0.75, 0.95, 0.25, 0.045)}
    uv = me.uv_layers["BakeUV"].data
    for p in me.polygons:
        n = p.normal
        c = p.center
        ax = max(range(3), key=lambda i: abs(n[i]))
        key = ("+" if n[ax] > 0 else "-") + "XYZ"[ax]
        if ax == 1 and n.y * c.y < 0:
            key += "i"
        elif ax == 0 and ((n.x < 0 and c.x > lo[0] + 0.3) or (n.x > 0 and c.x < hi[0] - 0.3)):
            key += "i"
        u0, v0, w, h = tiles[key]
        a, b = {0: (1, 2), 1: (0, 2), 2: (0, 1)}[ax]
        for li in p.loop_indices:
            co = me.vertices[me.loops[li].vertex_index].co
            uv[li].uv = (u0 + w * (0.002 + 0.996 * (co[a] - lo[a]) / sz[a]), v0 + h * (0.01 + 0.98 * (co[b] - lo[b]) / sz[b]))


def main():
    global TMP
    blend, bid = args()
    bpy.ops.wm.open_mainfile(filepath=os.path.abspath(blend))
    TMP = os.path.join(os.path.dirname(os.path.abspath(blend)), "export_" + bid)
    os.makedirs(TMP, exist_ok=True)
    sc = bpy.context.scene
    bpy.context.view_layer.update()
    V = mathutils.Vector

    # ---- sockets (Blender space, before the move to the keel origin) ----
    sockets = []
    motors = sorted([o for o in bpy.data.objects if o.name.startswith("Motor")], key=lambda o: o.matrix_world.translation.y)
    plates = sorted([o for o in bpy.data.objects if o.name.startswith("JackMotorPlate")], key=lambda o: o.matrix_world.translation.y)
    for i, mo in enumerate(motors):
        w = [mo.matrix_world @ v.co for v in mo.data.vertices]
        zlo = min(p.z for p in w)
        h = max(p.z for p in w) - zlo
        xmin = min(p.x for p in w)
        hub = [p for p in w if p.x < xmin + 0.14 * h and p.z < zlo + 0.24 * h]
        c = sum(hub, V()) / len(hub)
        sockets.append((f"SOCKET_Prop{i}", c))
    if plates:
        p = plates[len(plates) // 2].matrix_world.translation
        sockets.append(("SOCKET_Engine", V((p.x - 0.015, 0.0, p.z))))      # aft face of the motor plate: bracket pivot
        sockets.append(("SOCKET_JackPlate", V((p.x, 0.0, p.z))))           # modelled jack plate: no extra setback in game
    # helm marks stored by build_lvant.py: gauge pivots (the needles go, the game draws them), wheel, throttle
    gi = 0
    marks = json.loads(bpy.data.texts["LV_HELM"].as_string()) if "LV_HELM" in bpy.data.texts else None
    assert marks, "build_lvant.py did not store the helm marks (LV_HELM text block)"
    for kind, c, n, u, ln in marks["gauges"]:
        c, n, u = V(c), V(n), V(u)
        g = f"SOCKET_Gauge{gi}_{kind}"
        sockets += [(g, c), (g + "_N", c + n * 0.05), (g + "_U", c + u * (ln / 0.9))]
        gi += 1
    wh = marks["wheel"]
    wc, wn, wu = V(wh["c"]), V(wh["n"]), V(wh["u"])
    sockets += [("SOCKET_Wheel_lvsport", wc), ("SOCKET_Wheel_N", wc + wn * 0.1), ("SOCKET_Wheel_U", wc + wu * 0.1)]
    th = marks["throttle"]
    sockets += [("SOCKET_Throttle0", V(th["p"])), ("SOCKET_Throttle0_T", V(th["t"]))]
    sockets.append(("SOCKET_Eye", V((wc.x - 0.55, wc.y, wc.z + 0.45))))

    # ---- the wheel becomes its own prop: hub at the origin, axis along Z, top spoke along X ----
    wheel_parts = [o for o in bpy.data.objects if o.name.startswith(("WheelRim", "WheelStitch", "WheelSpoke", "WheelHub"))]
    export_wheel(wheel_parts, wc, wn, wu)

    # ---- parts the game draws itself, or fits itself ----
    gone = [o for o in bpy.data.objects if o.name.startswith(("Motor", "GaugeNeedle", "GaugeCap", "ThrottleArm", "ThrottleGrip",
                                                              "TrimRocker", "NeutralLock", "Wheel"))]
    gone += [o for o in bpy.data.objects if o.type not in ("MESH", "CURVE")]
    for o in gone:
        bpy.data.objects.remove(o, do_unlink=True)

    # ---- bake modifiers and curves into plain meshes ----
    obs = [o for o in bpy.data.objects]
    bpy.ops.object.select_all(action="DESELECT")
    for o in obs:
        o.select_set(True)
    bpy.context.view_layer.objects.active = next(o for o in obs if o.type == "MESH")
    bpy.ops.object.convert(target="MESH")
    obs = [o for o in bpy.data.objects if o.type == "MESH"]

    # ---- triangle budget: thin out the densest parts first (never the hull's shape lines) ----
    tot = sum(evaluated_tris(o) for o in obs)
    heavy = sorted(obs, key=evaluated_tris, reverse=True)
    for o in heavy:
        if tot <= TRI_BUDGET:
            break
        n = evaluated_tris(o)
        if n < 3000:
            break
        target = max(2500, n - (tot - TRI_BUDGET))
        r = max(0.25, target / n)
        d = o.modifiers.new("Dec", "DECIMATE")
        d.ratio = r
        d.use_collapse_triangulate = True
        bpy.context.view_layer.objects.active = o
        bpy.ops.object.modifier_apply(modifier="Dec")
        tot -= n - evaluated_tris(o)
    print("tris after budget", tot, flush=True)

    # ---- bake the textured surfaces ----
    groups = {}
    for o in obs:
        mats = [m for m in o.data.materials if m]
        if mats and all(m.name in BAKE for m in mats):
            groups.setdefault(BAKE[mats[0].name][0], []).append(o)
    for tag, objs in groups.items():
        size = 4096
        img = bake_group(objs, f"LV_{bid}_{tag}", size)
        cache = {}
        for o in objs:
            for i, m in enumerate(o.data.materials):
                _, rough, coat = BAKE[m.name]
                key = (rough, coat)
                if key not in cache:
                    # the boat id in the name: Unreal shares materials by name, so one boat's livery must not reach another
                    cache[key] = baked_material(f"M_{bid}_{tag}{len(cache)}", img, rough, coat)
                o.data.materials[i] = cache[key]
        print("baked", tag, len(objs), "parts", flush=True)

    # ---- every other surface: a slot name the game's materials know ----
    for o in obs:
        for i, m in enumerate(o.data.materials):
            if m and "_Baked_" not in m.name:
                nm = slot_name(m)
                m2 = bpy.data.materials.get(nm)
                if m2 is None:
                    m2 = m.copy()
                    m2.name = nm
                o.data.materials[i] = m2
        single_uv(o)

    # ---- keel origin, centred on the hull ----
    hull = bpy.data.objects["Hull"]
    hv = [hull.matrix_world @ V(b) for b in hull.bound_box]
    shift = V((-(min(v.x for v in hv) + max(v.x for v in hv)) / 2, -(min(v.y for v in hv) + max(v.y for v in hv)) / 2, -min(v.z for v in hv)))
    for o in obs:
        if o.parent is None:
            o.location += shift
    sockets = [(n, p + shift) for n, p in sockets]
    bpy.context.view_layer.update()

    # ---- one mesh, sockets as child empties, FBX ----
    bpy.ops.object.select_all(action="DESELECT")
    for o in obs:
        o.select_set(True)
    bpy.context.view_layer.objects.active = hull
    bpy.ops.object.join()
    ob = bpy.context.active_object
    ob.name = f"SM_{bid}"
    bpy.ops.object.transform_apply(location=True, rotation=True, scale=True)
    for sname, pos in sockets:
        e = bpy.data.objects.new(sname, None)
        sc.collection.objects.link(e)
        e.location = pos
        e.parent = ob
        e.select_set(True)
    ob.select_set(True)
    out = os.path.join(ROOT, "Content", "Boats", "Source", f"SM_{bid}.fbx")
    bpy.ops.export_scene.fbx(filepath=out, use_selection=True, apply_unit_scale=True, apply_scale_options="FBX_SCALE_UNITS",
                             axis_forward="-Z", axis_up="Y", mesh_smooth_type="EDGE", path_mode="COPY", embed_textures=True,
                             add_leaf_bones=False)
    data = {n: [round(p[0] * 100, 2), round(-p[1] * 100, 2), round(p[2] * 100, 2)] for n, p in sockets}
    os.makedirs(os.path.join(ROOT, "Data", "BoatSockets"), exist_ok=True)
    with open(os.path.join(ROOT, "Data", "BoatSockets", f"SM_{bid}.sockets.json"), "w") as f:
        json.dump(data, f, indent=1)
    tris = sum(len(p.vertices) - 2 for p in ob.data.polygons)
    print(f"EXPORTED {bid}: {tris} tris, {len(ob.data.materials)} slots, {len(sockets)} sockets -> {out}", flush=True)


def export_wheel(parts, c, n, u):
    """SM_Wheel_lvsport: our stitched three-spoke wheel. Game frame: X = top spoke (U), Z = axis toward the driver (N)."""
    y = n.cross(u)
    F = mathutils.Matrix((u, y, n)).transposed().to_4x4()
    F.translation = c
    Finv = F.inverted()
    keep = []
    for o in parts:
        d = o.copy()
        d.data = o.data.copy() if o.data else None
        bpy.context.scene.collection.objects.link(d)
        d.matrix_world = Finv @ o.matrix_world
        keep.append(d)
    bpy.ops.object.select_all(action="DESELECT")
    for o in keep:
        o.select_set(True)
    bpy.context.view_layer.objects.active = keep[0]
    bpy.ops.object.convert(target="MESH")
    for o in keep:
        for i, m in enumerate(o.data.materials):
            nm = {"M_WheelGrip": "M_LVW_Grip", "M_Stitch": "M_LVW_Stitch", "M_Thread": "M_LVW_Stitch",
                  "M_Satin": "M_LVW_JackPlate", "M_Chrome": "M_LVW_Stainless"}.get(m.name, f"M_Vinyl_{hexcol(m)}_W")
            m2 = bpy.data.materials.get(nm) or m.copy()
            m2.name = nm
            o.data.materials[i] = m2
    bpy.ops.object.join()
    ob = bpy.context.active_object
    ob.name = "SM_Wheel_lvsport"
    bpy.ops.object.transform_apply(location=True, rotation=True, scale=True)
    folder = os.path.join(ROOT, "Content", "Boats", "Props", "Source")
    os.makedirs(folder, exist_ok=True)
    bpy.ops.export_scene.fbx(filepath=os.path.join(folder, "SM_Wheel_lvsport.fbx"), use_selection=True, apply_unit_scale=True,
                             apply_scale_options="FBX_SCALE_UNITS", axis_forward="-Z", axis_up="Y", mesh_smooth_type="EDGE",
                             add_leaf_bones=False)
    bpy.data.objects.remove(ob, do_unlink=True)
    print("wheel SM_Wheel_lvsport", flush=True)


if __name__ == "__main__":
    main()
