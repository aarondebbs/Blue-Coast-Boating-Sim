"""Hand-modelled Lvant cockpit: bucket seats with bolsters and headrests, centre console, rear bench, curved smoked
windscreen with a stainless frame, stitched wheel on a tilt column. Layout follows the user's generated cockpit model
(two buckets forward, helm to starboard, three-seat bench aft); the meshes are built clean here."""
import os
import math

import bpy
import mathutils


def rbox(name, ctr, size, mat, bevel=0.3, rot=(0.0, 0.0, 0.0), seg=4):
    """Soft box: a cube with a rounded bevel (cushions, mouldings). bevel is a fraction of the smallest side."""
    bpy.ops.mesh.primitive_cube_add(size=1, location=ctr, rotation=rot)
    o = bpy.context.active_object
    o.name = name
    o.scale = size
    bpy.ops.object.transform_apply(location=False, rotation=False, scale=True)
    b = o.modifiers.new("Bevel", "BEVEL")
    b.width = min(size) * bevel
    b.segments = seg
    b.limit_method = "NONE"
    o.data.materials.append(mat)
    for p in o.data.polygons:
        p.use_smooth = True
    o.modifiers.new("WN", "WEIGHTED_NORMAL").keep_sharp = False
    return o


def _at(base, pitch, off):
    """World point of a local offset on a part pitched about Y (negative pitch leans the top aft)."""
    return tuple(mathutils.Vector(base) + mathutils.Matrix.Rotation(pitch, 3, "Y") @ mathutils.Vector(off))


def piping(pts, mat, r=0.006):
    """Round welt/piping along a seam (cream, contrasting the leather)."""
    cu = bpy.data.curves.new("Piping", "CURVE")
    cu.dimensions = "3D"
    cu.bevel_depth = r
    cu.bevel_resolution = 2
    sp = cu.splines.new("POLY")
    sp.points.add(len(pts) - 1)
    for p, c in zip(sp.points, pts):
        p.co = (*c, 1)
    o = bpy.data.objects.new("Piping", cu)
    bpy.context.scene.collection.objects.link(o)
    o.data.materials.append(mat)
    return o


def bucket(x, y, floor_z, leather, trim, dark, chrome):
    """Sport bucket seat: a one-piece dark moulded shell that wraps the sides and rises into shoulder wings and an
    integrated headrest; a perforated centre insert in seat and back, framed by cream piping; raised thigh and
    side bolsters in cream; pedestal on a stainless ring."""
    thread = bpy.data.materials.get("M_Thread") or grain_mat("M_Thread", (0.75, 0.68, 0.55), 900.0, 0.1, 0.6)
    rbox("SeatPedestal", (x, y, floor_z + 0.16), (0.26, 0.26, 0.32), dark, 0.15)
    bpy.ops.mesh.primitive_cylinder_add(vertices=32, radius=0.17, depth=0.02, location=(x, y, floor_z + 0.33))
    bpy.context.active_object.data.materials.append(chrome)
    z = floor_z + 0.36
    # base shell and cushion
    rbox("SeatBaseShell", (x - 0.01, y, z - 0.04), (0.52, 0.58, 0.1), dark, 0.3)
    rbox("SeatInsert", (x, y, z + 0.02), (0.46, 0.25, 0.08), leather, 0.45)
    for s in (-1, 1):
        rbox("SeatThigh", (x + 0.01, y + s * 0.195, z + 0.05), (0.47, 0.13, 0.13), trim, 0.48, (s * 0.22, 0, 0))
        piping([(x - 0.22, y + s * 0.13, z + 0.065), (x + 0.22, y + s * 0.13, z + 0.065)], thread)
    rbox("SeatNose", (x + 0.23, y, z + 0.03), (0.06, 0.3, 0.1), trim, 0.45)
    # back: low sport back (only the headrest clears the gunwale, as on the reference boat)
    pitch = -0.26
    base = (x - 0.26, y, z + 0.04)
    at = lambda o: _at(base, pitch, o)
    rbox("SeatBackShell", at((-0.05, 0.0, 0.3)), (0.07, 0.6, 0.62), dark, 0.4, (0, pitch, 0))
    rbox("SeatBackInsert", at((0.02, 0.0, 0.23)), (0.07, 0.25, 0.4), leather, 0.45, (0, pitch, 0))
    for s in (-1, 1):
        rbox("SeatBackBolster", at((0.04, s * 0.2, 0.22)), (0.12, 0.13, 0.42), trim, 0.48, (s * -0.25, pitch, 0))
        rbox("SeatShoulderWing", at((0.0, s * 0.27, 0.45)), (0.12, 0.07, 0.15), dark, 0.4, (s * -0.35, pitch, 0))
        piping([at((0.058, s * 0.13, 0.04)), at((0.058, s * 0.13, 0.43))], thread)
    rbox("SeatHead", at((0.0, 0.0, 0.6)), (0.09, 0.28, 0.17), trim, 0.48, (0, pitch, 0))
    rbox("SeatNeck", at((-0.01, 0.0, 0.48)), (0.07, 0.18, 0.08), dark, 0.4, (0, pitch, 0))
    piping([at((0.058, -0.13, 0.43)), at((0.058, 0.13, 0.43))], thread)


def bench(x, w, floor_z, leather, trim, dark):
    """Three-seat bench against the aft cockpit wall, with a moulded base and three back pads with headrests."""
    rbox("BenchBase", (x, 0, floor_z + 0.2), (0.5, w, 0.4), dark, 0.12)
    rbox("BenchCushion", (x + 0.02, 0, floor_z + 0.45), (0.5, w - 0.04, 0.11), leather, 0.45)
    n = 3
    pw = (w - 0.06) / n
    for k in range(n):
        y = -w / 2 + 0.03 + pw * (k + 0.5)
        rbox("BenchBack", (x - 0.2, y, floor_z + 0.7), (0.11, pw - 0.03, 0.38), leather, 0.45, (0, -0.18, 0))
        rbox("BenchHeadrest", (x - 0.24, y, floor_z + 0.95), (0.1, pw * 0.6, 0.14), trim, 0.45, (0, -0.18, 0))


def console(x, floor_z, dark, chrome):
    """Centre console between the buckets: moulded box, two cup holders, a grab handle."""
    rbox("Console", (x, 0, floor_z + 0.28), (0.6, 0.22, 0.56), dark, 0.18)
    for k in (-1, 1):
        bpy.ops.mesh.primitive_cylinder_add(vertices=20, radius=0.04, depth=0.02, location=(x + k * 0.12, 0, floor_z + 0.565))
        bpy.context.active_object.data.materials.append(chrome)
        bpy.ops.mesh.primitive_cylinder_add(vertices=20, radius=0.034, depth=0.03, location=(x + k * 0.12, 0, floor_z + 0.565))
        bpy.context.active_object.data.materials.append(bpy.data.materials.get("M_CupBlack") or _black())


def _black():
    m = bpy.data.materials.new("M_CupBlack")
    m.use_nodes = True
    m.node_tree.nodes["Principled BSDF"].inputs["Base Color"].default_value = (0.0, 0.0, 0.0, 1)
    return m


def glass_mat():
    m = bpy.data.materials.new("M_Windscreen")
    m.use_nodes = True
    b = m.node_tree.nodes["Principled BSDF"]
    b.inputs["Base Color"].default_value = (0.03, 0.035, 0.04, 1)
    b.inputs["Roughness"].default_value = 0.02
    b.inputs["Transmission Weight"].default_value = 0.3            # dark smoked acrylic: reads as a screen
    b.inputs["IOR"].default_value = 1.5
    return m


def windscreen(x_base, z_base, width, chrome, height=0.4, rake=0.62, bow=0.16):
    """Curved smoked screen: wraps round in plan (centre further forward), raked aft, with a stainless top rail
    and corner posts."""
    nu, nv = 32, 6
    verts, faces = [], []
    pts_top = []
    for j in range(nv + 1):
        v = j / nv
        for i in range(nu + 1):
            u = i / nu * 2 - 1
            y = u * width / 2
            x = x_base + bow * (1 - u * u) - v * height * math.tan(rake)
            z = z_base + v * height * (1 - 0.25 * u * u)
            verts.append((x, y, z))
            if j == nv:
                pts_top.append((x, y, z))
    for j in range(nv):
        for i in range(nu):
            a = j * (nu + 1) + i
            faces.append((a, a + 1, a + nu + 2, a + nu + 1))
    me = bpy.data.meshes.new("Windscreen")
    me.from_pydata(verts, [], faces)
    o = bpy.data.objects.new("Windscreen", me)
    bpy.context.scene.collection.objects.link(o)
    o.data.materials.append(glass_mat())
    for p in me.polygons:
        p.use_smooth = True
    sol = o.modifiers.new("T", "SOLIDIFY")
    sol.thickness = 0.008
    # stainless rail along the top edge and the two ends
    cu = bpy.data.curves.new("ScreenRail", "CURVE")
    cu.dimensions = "3D"
    cu.bevel_depth = 0.016
    cu.bevel_resolution = 3
    sp = cu.splines.new("POLY")
    sp.points.add(len(pts_top) - 1)
    for p, c in zip(sp.points, pts_top):
        p.co = (*c, 1)
    for end in (0, nu):
        sp = cu.splines.new("POLY")
        sp.points.add(nv)
        for j, p in enumerate(sp.points):
            c = verts[j * (nu + 1) + end]
            p.co = (*c, 1)
    r = bpy.data.objects.new("ScreenRail", cu)
    bpy.context.scene.collection.objects.link(r)
    r.data.materials.append(chrome)
    return o


WHEEL = {}


def wheel(ctr, dark, chrome, radius=0.18, tilt=math.radians(22)):
    """Steering wheel facing the driver (aft), tilted back: stitched rim, three spokes, hub cap, column."""
    pitch = -(math.pi / 2 - tilt)
    rot = (0, pitch, 0)
    bpy.ops.mesh.primitive_torus_add(major_radius=radius, minor_radius=0.019, major_segments=64, minor_segments=16,
                                     location=ctr, rotation=rot)
    rim = bpy.context.active_object
    rim.name = "WheelRim"
    rim.data.materials.append(grain_mat("M_WheelGrip", (0.02, 0.02, 0.022)))
    for p in rim.data.polygons:
        p.use_smooth = True
    thread = bpy.data.materials.get("M_Thread") or grain_mat("M_Thread", (0.75, 0.68, 0.55), 900.0, 0.1, 0.6)
    stitch = stitch_mat(thread)
    for zoff, rr in ((0.018, radius - 0.007), (0.018, radius + 0.007)):   # two seams on the driver's side of the grip
        bpy.ops.mesh.primitive_torus_add(major_radius=rr, minor_radius=0.0022, major_segments=128, minor_segments=6,
                                         location=ctr, rotation=rot)
        st = bpy.context.active_object
        st.name = "WheelStitch"
        st.location = mathutils.Vector(ctr) + mathutils.Euler(rot).to_matrix() @ mathutils.Vector((0, 0, zoff))
        st.data.materials.append(stitch)
    R = mathutils.Euler(rot).to_matrix()
    for ang in (90, 210, 330):
        a = math.radians(ang)
        mid = mathutils.Vector(ctr) + R @ mathutils.Vector((math.cos(a) * radius / 2, math.sin(a) * radius / 2, 0))
        bpy.ops.mesh.primitive_cube_add(size=1, location=mid)
        s = bpy.context.active_object
        s.name = "WheelSpoke"
        s.scale = (radius, 0.03, 0.012)
        s.rotation_euler = (R @ mathutils.Matrix.Rotation(a, 3, "Z")).to_euler()
        s.data.materials.append(satin())
    bpy.ops.mesh.primitive_cylinder_add(vertices=32, radius=0.05, depth=0.04, location=ctr, rotation=rot)
    bpy.context.active_object.data.materials.append(satin())
    bpy.context.active_object.name = "WheelHub"
    bpy.ops.mesh.primitive_torus_add(major_radius=0.05, minor_radius=0.005, location=ctr, rotation=rot)
    bpy.context.active_object.data.materials.append(chrome)
    bpy.context.active_object.name = "WheelHubRing"
    # the game turns the wheel: hub centre, axis toward the driver (N) and the top spoke (U, wheel local +Y)
    WHEEL.clear()
    WHEEL.update(c=mathutils.Vector(ctr), n=(R @ mathutils.Vector((0, 0, 1))).normalized(), u=(R @ mathutils.Vector((0, 1, 0))).normalized())
    # column runs forward and down from the hub into the dash
    axis = R @ mathutils.Vector((0, 0, 1))
    col_c = mathutils.Vector(ctr) - axis * 0.15
    bpy.ops.mesh.primitive_cylinder_add(vertices=16, radius=0.03, depth=0.3, location=col_c, rotation=rot)
    bpy.context.active_object.data.materials.append(dark)
    bpy.context.active_object.name = "SteerColumn"


def grain_mat(name, rgb, scale=700.0, strength=0.3, rough=0.55):
    """Leather/vinyl with a fine grain bump (wheel grip, bolsters, panels)."""
    m = bpy.data.materials.get(name)
    if m:
        return m
    m = bpy.data.materials.new(name)
    m.use_nodes = True
    N, Lk = m.node_tree.nodes, m.node_tree.links
    b = N["Principled BSDF"]
    b.inputs["Base Color"].default_value = (*rgb, 1)
    b.inputs["Roughness"].default_value = rough
    n = N.new("ShaderNodeTexNoise")
    n.inputs["Scale"].default_value = scale
    bu = N.new("ShaderNodeBump")
    bu.inputs["Strength"].default_value = strength
    Lk.new(n.outputs["Fac"], bu.inputs["Height"])
    Lk.new(bu.outputs[0], b.inputs["Normal"])
    return m


def perforated_mat(name, rgb):
    """Perforated leather insert: a fine dot grid in the bump and a slightly darker base."""
    m = bpy.data.materials.new(name)
    m.use_nodes = True
    N, Lk = m.node_tree.nodes, m.node_tree.links
    b = N["Principled BSDF"]
    b.inputs["Base Color"].default_value = (*rgb, 1)
    b.inputs["Roughness"].default_value = 0.6
    tc = N.new("ShaderNodeTexCoord")
    v = N.new("ShaderNodeTexVoronoi")
    v.inputs["Scale"].default_value = 220.0
    v.inputs["Randomness"].default_value = 0.0
    Lk.new(tc.outputs["Object"], v.inputs["Vector"])
    ramp = N.new("ShaderNodeMapRange")
    ramp.inputs["From Min"].default_value = 0.0
    ramp.inputs["From Max"].default_value = 0.18
    Lk.new(v.outputs["Distance"], ramp.inputs["Value"])
    bu = N.new("ShaderNodeBump")
    bu.inputs["Strength"].default_value = 0.5
    Lk.new(ramp.outputs[0], bu.inputs["Height"])
    Lk.new(bu.outputs[0], b.inputs["Normal"])
    return m


def stitch_mat(thread):
    """Dashed thread: alpha-cut stitches along the loop direction."""
    m = bpy.data.materials.get("M_Stitch")
    if m:
        return m
    m = bpy.data.materials.new("M_Stitch")
    m.use_nodes = True
    N, Lk = m.node_tree.nodes, m.node_tree.links
    b = N["Principled BSDF"]
    b.inputs["Base Color"].default_value = (0.78, 0.7, 0.56, 1)
    b.inputs["Roughness"].default_value = 0.7
    tc = N.new("ShaderNodeTexCoord")
    sep = N.new("ShaderNodeSeparateXYZ")
    Lk.new(tc.outputs["Object"], sep.inputs[0])      # torus is centred on its origin
    ang = N.new("ShaderNodeMath")
    ang.operation = "ARCTAN2"
    Lk.new(sep.outputs["Y"], ang.inputs[0])
    Lk.new(sep.outputs["X"], ang.inputs[1])
    sc = N.new("ShaderNodeMath")
    sc.operation = "MULTIPLY"
    sc.inputs[1].default_value = 22.0
    Lk.new(ang.outputs[0], sc.inputs[0])
    fr = N.new("ShaderNodeMath")
    fr.operation = "FRACT"
    Lk.new(sc.outputs[0], fr.inputs[0])
    gt = N.new("ShaderNodeMath")
    gt.operation = "LESS_THAN"
    gt.inputs[1].default_value = 0.6
    Lk.new(fr.outputs[0], gt.inputs[0])
    Lk.new(gt.outputs[0], b.inputs["Alpha"])
    return m


def satin():
    return grain_mat("M_Satin", (0.08, 0.08, 0.09), 50.0, 0.02, 0.3)


def logo(text, loc, size, mat, facing_aft=True):
    """Embroidered/raised maker's name (our own brand)."""
    bpy.ops.object.text_add(location=loc, rotation=(1.5708, 0, -1.5708 if facing_aft else 1.5708))
    t = bpy.context.active_object
    t.data.body = text
    t.data.size = size
    t.data.align_x = "CENTER"
    t.data.align_y = "CENTER"
    t.data.extrude = 0.002
    t.data.materials.append(mat)
    return t


def dash(x1, w, floor_z, dark, trim, chrome):
    """Moulded dash across the front of the cockpit: lower body, padded top roll, gauge pod hood over the helm."""
    vinyl = grain_mat("M_DashVinyl", (0.025, 0.025, 0.028), 500.0, 0.45, 0.5)
    rbox("DashBody", (x1 + 0.13, 0, floor_z + 0.42), (0.3, w + 0.1, 0.84), vinyl, 0.12)
    # a stitched seam line across the dash face, below the top roll
    bpy.ops.mesh.primitive_cylinder_add(vertices=8, radius=0.003, depth=w, location=(x1 - 0.022, 0, floor_z + 0.79),
                                        rotation=(1.5708, 0, 0))
    bpy.context.active_object.data.materials.append(grain_mat("M_Thread", (0.75, 0.68, 0.55), 900.0, 0.1, 0.6))
    rbox("DashTopRoll", (x1 - 0.06, 0, floor_z + 0.86), (0.16, w + 0.06, 0.1), trim, 0.45)
    rbox("GaugeHood", (x1 - 0.02, -w * 0.22, floor_z + 0.93), (0.22, w * 0.5, 0.06), trim, 0.45, (0, -0.25, 0))


def side_panels(x0, x1, w, floor_z, trim, dark, chrome):
    """Upholstered side panels on the cockpit walls with a speaker grille each side."""
    grille = grain_mat("M_Grille", (0.01, 0.01, 0.012), 260.0, 0.8, 0.7)
    for s in (-1, 1):
        y = s * (w / 2 + 0.085)
        xa, xb = x0 + 0.75, x1 - 0.55
        rbox("SidePanel", ((xa + xb) / 2, y, floor_z + 0.5), (xb - xa, 0.04, 0.34), trim, 0.45)
        for xx in ((xa + xb) / 2,):
            bpy.ops.mesh.primitive_cylinder_add(vertices=32, radius=0.075, depth=0.02, location=(xx, y - s * 0.022, floor_z + 0.5),
                                                rotation=(1.5708, 0, 0))
            bpy.context.active_object.data.materials.append(grille)
            bpy.ops.mesh.primitive_torus_add(major_radius=0.078, minor_radius=0.008, location=(xx, y - s * 0.03, floor_z + 0.5),
                                             rotation=(1.5708, 0, 0))
            bpy.context.active_object.data.materials.append(chrome)


def build(lines, floor_z, leather, trim, dark, chrome):
    """Places everything; returns (x0, x1, w) of the seating area for the dash/fittings code."""
    trim = grain_mat("M_TrimGrain", tuple(trim.node_tree.nodes["Principled BSDF"].inputs["Base Color"].default_value[:3]))
    orange = grain_mat("M_LogoOrange", (0.9, 0.25, 0.03), 900.0, 0.1, 0.4)
    a, e = lines.cockpit
    x0, x1 = lines.x(a), lines.x(e)
    w = lines.half_beam((a + e) / 2) * 2 * lines.cockpit_w - 0.22
    xs = x1 - 0.85
    ys = w * 0.26
    bucket(xs, -ys, floor_z, leather, trim, dark, chrome)     # helm (starboard)
    bucket(xs, ys, floor_z, leather, trim, dark, chrome)
    console(xs + 0.05, floor_z, dark, chrome)
    bench(x0 + 0.38, w - 0.06, floor_z, leather, trim, dark)
    # low and close, below the driver's sight line to the gauges (sport-boat style)
    wheel((xs + 0.42, -ys, floor_z + 0.64), dark, chrome, radius=0.16, tilt=math.radians(32))
    dash(x1, w, floor_z, dark, trim, chrome)
    side_panels(x0, x1, w, floor_z, trim, dark, chrome)
    for yy in (-ys, ys):        # LVANT on the back of each bucket headrest
        p = _at((xs - 0.26, yy, floor_z + 0.4), -0.26, (-0.095, 0, 0.47))
        logo("LVANT", p, 0.05, orange)
    # screen sits on the deck just ahead of the cockpit opening
    t = (x1 + 0.05 + lines.L / 2) / lines.L
    zd = lines.sheer_z(t) + lines.crown(t)
    if os.environ.get("LV_WINDSCREEN"):          # off by default: open dash like the classic sport boats
        windscreen(x1 + 0.05, zd - 0.01, lines.half_beam(t) * 2 * 0.86, chrome)
    return x0, x1, w
