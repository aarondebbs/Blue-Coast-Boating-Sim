"""Clean up a generated outboard GLB for the game.

  blender -b -P clean_outboard.py -- <in.glb> <out_dir> <name> [height_m] [tris]

  1. Welds the triangle soup, decimates to a game budget (default 40k triangles), LOD1/LOD2 at 1/3 and 1/10.
  2. Scales to the real height (default 1.6 m) and places it: mounting bracket at the origin, X toward the boat, Z up.
  3. Re-bakes colour, normal, roughness and metal from the original onto a clean UV layout. The generator's own
     textures are a confetti of thousands of tiny islands that cannot be edited or mip-mapped without bleeding.
  4. Paints out every bit of lettering and logo on the cowl and upper leg: real makers' names are baked into these
     textures, and the game shows only its own brands. Each thin, contrasting mark is filled with the paint colour
     around it, and the normal map is flattened under it so no embossed letters show either.
  5. Writes FBX + PNGs (2k colour/normal, 1k roughness-metal) and a .blend for checking.
"""
import os
import sys

import bpy
import numpy as np
from scipy import ndimage

BAKE = 2048


def args():
    a = sys.argv[sys.argv.index("--") + 1:]
    return a[0], a[1], a[2], float(a[3]) if len(a) > 3 else 1.6, int(a[4]) if len(a) > 4 else 40000


def verts(ob):
    a = np.empty(len(ob.data.vertices) * 3, np.float32)
    ob.data.vertices.foreach_get("co", a)
    return a.reshape(-1, 3)


def apply(ob, **kw):
    for o in bpy.context.selected_objects:
        o.select_set(False)
    ob.select_set(True)
    bpy.context.view_layer.objects.active = ob
    bpy.ops.object.transform_apply(**kw)


def img_np(img):
    w, h = img.size
    a = np.empty(w * h * 4, np.float32)
    img.pixels.foreach_get(a)
    return a.reshape(h, w, 4)


def save_np(img, arr, path):
    img.pixels.foreach_set(arr.astype(np.float32).ravel())
    img.filepath_raw = path
    img.file_format = "PNG"
    img.save()


def place(ob, height):
    apply(ob, location=True, rotation=True, scale=True)
    v = verts(ob)
    lo, hi = v.min(0), v.max(0)
    h = hi[2] - lo[2]
    # fore-aft axis: the gearcase below the anti-ventilation plate is long fore-aft and thin side to side
    low = v[v[:, 2] < lo[2] + 0.2 * h]
    if np.ptp(low[:, 1]) > np.ptp(low[:, 0]):
        ob.rotation_euler = (0, 0, np.pi / 2)
        apply(ob, rotation=True)
        v = verts(ob)
        lo, hi = v.min(0), v.max(0)
        low = v[v[:, 2] < lo[2] + 0.2 * h]
    # direction: the prop sits at the aft end of the gearcase (the widest part side to side down there),
    # the skeg's leading edge and the bracket are forward
    band = low[low[:, 2] > lo[2] + 0.08 * h]
    wide = band[np.abs(band[:, 1] - np.median(band[:, 1])) > 0.6 * np.ptp(band[:, 1]) / 2]
    if len(wide) and np.median(wide[:, 0]) > np.median(band[:, 0]):
        ob.rotation_euler = (0, 0, np.pi)
        apply(ob, rotation=True)
    v = verts(ob)
    lo, hi = v.min(0), v.max(0)
    s = height / (hi[2] - lo[2])
    ob.scale = (s, s, s)
    apply(ob, scale=True)
    v = verts(ob)
    lo, hi = v.min(0), v.max(0)
    ztop = lo[2] + 0.58 * (hi[2] - lo[2])           # transom top on a 25" leg
    near = v[np.abs(v[:, 2] - ztop) < 0.04]
    xf = near[:, 0].max() if len(near) else hi[0]
    ob.location = (-xf, -(lo[1] + hi[1]) / 2, -ztop)
    apply(ob, location=True)
    v = verts(ob)
    return v.min(0), v.max(0)


def decimated(src, name, budget):
    c = src.copy()
    c.data = src.data.copy()
    c.name = name
    bpy.context.scene.collection.objects.link(c)
    n = len(c.data.polygons)
    if n > budget:
        d = c.modifiers.new("D", "DECIMATE")
        d.ratio = budget / n
        dg = bpy.context.evaluated_depsgraph_get()
        me = bpy.data.meshes.new_from_object(c.evaluated_get(dg))
        c.modifiers.clear()
        c.data = me
    return c


def bake_pass(high, low, kind, img, mat):
    nodes = mat.node_tree.nodes
    tn = nodes.new("ShaderNodeTexImage")
    tn.image = img
    nodes.active = tn
    sc = bpy.context.scene
    for o in bpy.context.selected_objects:
        o.select_set(False)
    high.select_set(True)
    low.select_set(True)
    bpy.context.view_layer.objects.active = low
    kw = dict(type=kind, use_selected_to_active=True, cage_extrusion=0.01, max_ray_distance=0.03, margin=8)
    if kind == "DIFFUSE":
        kw["pass_filter"] = {"COLOR"}
    bpy.ops.object.bake(**kw)
    nodes.remove(tn)


def emit_bake(high, low, socket, img, low_mat):
    """Bake one input of the original material (metallic) through an emission swap."""
    hm = high.data.materials[0]
    nt = hm.node_tree
    bsdf = next(n for n in nt.nodes if n.type == "BSDF_PRINCIPLED")
    out = next(n for n in nt.nodes if n.type == "OUTPUT_MATERIAL")
    old = out.inputs[0].links[0].from_socket
    em = nt.nodes.new("ShaderNodeEmission")
    src = bsdf.inputs[socket]
    if src.links:
        nt.links.new(src.links[0].from_socket, em.inputs[0])
    else:
        v = src.default_value
        em.inputs[0].default_value = (v, v, v, 1)
    nt.links.new(em.outputs[0], out.inputs[0])
    bake_pass(high, low, "EMIT", img, low_mat)
    nt.links.new(old, out.inputs[0])
    nt.nodes.remove(em)


def uv_cover_and_height(ob, size):
    """Per texel: covered by a face, and the world height of that face (for the cowl mask)."""
    me = ob.data
    uv = me.uv_layers.active.data
    cover = np.zeros((size, size), bool)
    zmap = np.full((size, size), -9.0, np.float32)
    me.calc_loop_triangles()
    for tri in me.loop_triangles:
        us = np.array([uv[l].uv[:] for l in tri.loops]) * size
        x0, y0 = np.floor(us.min(0)).astype(int)
        x1, y1 = np.ceil(us.max(0)).astype(int)
        x0, y0 = max(x0, 0), max(y0, 0)
        x1, y1 = min(x1, size - 1), min(y1, size - 1)
        if x1 < x0 or y1 < y0:
            continue
        gx, gy = np.meshgrid(np.arange(x0, x1 + 1) + 0.5, np.arange(y0, y1 + 1) + 0.5)
        a, b, c = us
        d = (b[1] - c[1]) * (a[0] - c[0]) + (c[0] - b[0]) * (a[1] - c[1])
        if abs(d) < 1e-12:
            continue
        l1 = ((b[1] - c[1]) * (gx - c[0]) + (c[0] - b[0]) * (gy - c[1])) / d
        l2 = ((c[1] - a[1]) * (gx - c[0]) + (a[0] - c[0]) * (gy - c[1])) / d
        inside = (l1 >= -0.02) & (l2 >= -0.02) & (1 - l1 - l2 >= -0.02)
        cover[y0:y1 + 1, x0:x1 + 1] |= inside
        zmap[y0:y1 + 1, x0:x1 + 1][inside] = tri.center.z
    return cover, zmap


def paint_out(base, cover, region):
    """Fill thin contrasting marks inside `region` with the paint colour around each mark."""
    rgb = base[..., :3]
    lum = rgb @ np.array([0.3, 0.59, 0.11], np.float32)
    # local paint level from covered texels only (so island gaps do not count as dark marks)
    w = cover.astype(np.float32)
    num = ndimage.uniform_filter(lum * w, 41)
    den = np.maximum(ndimage.uniform_filter(w, 41), 1e-4)
    bg = num / den
    marks = (np.abs(lum - bg) > 0.07) & region & cover
    marks &= ndimage.binary_erosion(cover, iterations=2)   # island edges are not marks
    marks = ndimage.binary_dilation(marks, iterations=3) & cover
    # big flat areas of contrasting paint (two-tone panels) are kept: only marks thinner than ~14 px count
    thick = ndimage.binary_opening(marks, iterations=7)
    marks &= ~ndimage.binary_dilation(thick, iterations=7)
    lab, n = ndimage.label(marks)
    out = rgb.copy()
    objs = ndimage.find_objects(lab)
    for i, sl in enumerate(objs, 1):
        if sl is None:
            continue
        ys = slice(max(sl[0].start - 8, 0), sl[0].stop + 8)
        xs = slice(max(sl[1].start - 8, 0), sl[1].stop + 8)
        hole = lab[ys, xs] == i
        ring = ndimage.binary_dilation(hole, iterations=5) & ~marks[ys, xs] & cover[ys, xs]
        if ring.sum() < 4:
            continue
        out[ys, xs][hole] = np.median(rgb[ys, xs][ring], axis=0)
    res = base.copy()
    res[..., :3] = out
    return res, marks


def main():
    src, out_dir, name, height, tris = args()
    out_dir = os.path.abspath(out_dir)
    os.makedirs(out_dir, exist_ok=True)
    bpy.ops.wm.read_factory_settings(use_empty=True)
    bpy.ops.import_scene.gltf(filepath=src)
    meshes = [o for o in bpy.data.objects if o.type == "MESH"]
    for o in list(bpy.data.objects):
        if o.type != "MESH":
            bpy.data.objects.remove(o)
    high = meshes[0]
    high.parent = None
    lo, hi = place(high, height)
    ztop = 0.0

    # weld the soup so decimation can collapse edges (UVs stay per corner)
    import bmesh
    bm = bmesh.new()
    bm.from_mesh(high.data)
    bmesh.ops.remove_doubles(bm, verts=bm.verts, dist=1e-5)
    bm.to_mesh(high.data)
    bm.free()

    # clean, watertight low mesh: voxel remesh of the original, smooth the cowl shell (generators mould the maker's
    # lettering into the surface), then decimate. All surface detail comes back through the bake.
    work = high.copy()
    work.data = high.data.copy()
    work.name = "Work"
    bpy.context.scene.collection.objects.link(work)
    rm = work.modifiers.new("R", "REMESH")
    rm.mode = "VOXEL"
    rm.voxel_size = float(os.environ.get("OB_VOXEL_MM", "8")) / 1000 * height / 1.6
    rm.adaptivity = 0.0
    dg = bpy.context.evaluated_depsgraph_get()
    me = bpy.data.meshes.new_from_object(work.evaluated_get(dg))
    work.modifiers.clear()
    work.data = me
    bm = bmesh.new()
    bm.from_mesh(work.data)
    sel = [vv for vv in bm.verts if vv.co.z > -0.12 * height]
    for _ in range(12):
        bmesh.ops.smooth_laplacian_vert(bm, verts=sel, lambda_factor=0.5, lambda_border=0.0,
                                        use_x=True, use_y=True, use_z=True, preserve_volume=True)
    # the lower unit keeps its own design: only a light de-noise of the voxel steps (blades and skeg stay sharp)
    low = [vv for vv in bm.verts if vv.co.z <= -0.12 * height]
    for _ in range(int(os.environ.get("OB_LOWER_SMOOTH", "0"))):
        bmesh.ops.smooth_laplacian_vert(bm, verts=low, lambda_factor=0.3, lambda_border=0.0,
                                        use_x=True, use_y=True, use_z=True, preserve_volume=True)
    # the midsection skirt under the cowl comes out torn near the bracket on some models: smooth that band harder
    mid = [vv for vv in bm.verts if -0.33 * height < vv.co.z <= -0.12 * height]
    for _ in range(int(os.environ.get("OB_MID_SMOOTH", "0"))):
        bmesh.ops.smooth_laplacian_vert(bm, verts=mid, lambda_factor=0.5, lambda_border=0.0,
                                        use_x=True, use_y=True, use_z=True, preserve_volume=True)
    bm.to_mesh(work.data)
    bm.free()
    low = decimated(work, f"SM_{name}_LOD0", tris)
    bpy.data.objects.remove(work)
    bpy.context.view_layer.objects.active = low
    for o in bpy.context.selected_objects:
        o.select_set(False)
    low.select_set(True)
    while low.data.uv_layers:
        low.data.uv_layers.remove(low.data.uv_layers[0])
    low.data.uv_layers.new(name="UVMap")
    bpy.ops.object.mode_set(mode="EDIT")
    bpy.ops.mesh.select_all(action="SELECT")
    bpy.ops.uv.smart_project(angle_limit=1.15, island_margin=0.004)
    bpy.ops.object.mode_set(mode="OBJECT")

    mat = bpy.data.materials.new(f"M_{name}")
    mat.use_nodes = True
    low.data.materials.clear()
    low.data.materials.append(mat)
    sc = bpy.context.scene
    sc.render.engine = "CYCLES"
    sc.cycles.samples = 4
    sc.cycles.device = "CPU"

    imgs = {}
    for key, colour in (("D", True), ("N", False), ("R", False), ("M", False)):
        im = bpy.data.images.new(f"T_{name}_{key}", BAKE, BAKE, alpha=False)
        if not colour:
            im.colorspace_settings.name = "Non-Color"
        imgs[key] = im
    bake_pass(high, low, "DIFFUSE", imgs["D"], mat)
    bake_pass(high, low, "NORMAL", imgs["N"], mat)
    bake_pass(high, low, "ROUGHNESS", imgs["R"], mat)
    emit_bake(high, low, "Metallic", imgs["M"], mat)

    cover, zmap = uv_cover_and_height(low, BAKE)
    region = (zmap > ztop - 0.12 * height) & cover    # cowl and upper leg
    base = img_np(imgs["D"])
    base, marks = paint_out(base, cover, region)
    # then repaint the cowl shell flat, one paint colour per UV island: no lettering, logo or decal survives,
    # whatever its contrast; the game puts its own graphics on top
    isl, n = ndimage.label(cover)
    reg_isl = isl * region
    for i, sl in enumerate(ndimage.find_objects(reg_isl), 1):
        if sl is None:
            continue
        sel = reg_isl[sl] == i
        if sel.sum() < 16:
            continue
        base[sl][sel, :3] = np.median(base[sl][sel, :3], axis=0)
    marks = marks | region
    save_np(imgs["D"], base, os.path.join(out_dir, f"T_{name}_D.png"))
    nrm = img_np(imgs["N"])
    flat = ndimage.binary_dilation(marks, iterations=2)
    nrm[flat] = (0.5, 0.5, 1.0, 1.0)
    save_np(imgs["N"], nrm, os.path.join(out_dir, f"T_{name}_N.png"))
    r = img_np(imgs["R"])
    m = img_np(imgs["M"])
    rm = np.zeros((BAKE // 2, BAKE // 2, 4), np.float32)
    rm[..., 0] = 1.0                                   # R: unused (AO 1)
    rm[..., 1] = r[::2, ::2, 0]                       # G: roughness
    rm[..., 2] = m[::2, ::2, 0]                       # B: metal
    rm[..., 3] = 1.0
    orm = bpy.data.images.new(f"T_{name}_ORM", BAKE // 2, BAKE // 2, alpha=False)
    orm.colorspace_settings.name = "Non-Color"
    save_np(orm, rm, os.path.join(out_dir, f"T_{name}_ORM.png"))
    print("MARKS", int(marks.sum()), "of", int((region & cover).sum()))

    # final material on the low meshes
    nt = mat.node_tree
    bsdf = nt.nodes["Principled BSDF"]
    td = nt.nodes.new("ShaderNodeTexImage"); td.image = imgs["D"]
    nt.links.new(td.outputs[0], bsdf.inputs["Base Color"])
    tn = nt.nodes.new("ShaderNodeTexImage"); tn.image = imgs["N"]
    nm = nt.nodes.new("ShaderNodeNormalMap")
    nt.links.new(tn.outputs[0], nm.inputs["Color"])
    nt.links.new(nm.outputs[0], bsdf.inputs["Normal"])
    to = nt.nodes.new("ShaderNodeTexImage"); to.image = orm
    sp = nt.nodes.new("ShaderNodeSeparateColor")
    nt.links.new(to.outputs[0], sp.inputs[0])
    nt.links.new(sp.outputs[1], bsdf.inputs["Roughness"])
    nt.links.new(sp.outputs[2], bsdf.inputs["Metallic"])

    l1 = decimated(low, f"SM_{name}_LOD1", tris // 3)
    l2 = decimated(low, f"SM_{name}_LOD2", tris // 10)
    for o in (low, l1, l2):
        print("LOD", o.name, len(o.data.polygons))
    bpy.data.objects.remove(high)
    bpy.ops.wm.save_as_mainfile(filepath=os.path.join(out_dir, f"{name}.blend"))
    for o in bpy.context.scene.objects:
        o.select_set(o.type == "MESH")
    bpy.ops.export_scene.fbx(filepath=os.path.join(out_dir, f"SM_{name}.fbx"), use_selection=True, apply_unit_scale=True,
                             axis_forward="X", axis_up="Z", path_mode="RELATIVE", mesh_smooth_type="FACE")
    print("DONE", name, "height", round(float(hi[2] - lo[2]), 3))


main()
