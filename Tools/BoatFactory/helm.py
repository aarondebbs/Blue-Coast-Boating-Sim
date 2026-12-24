"""Helm instrument cluster for the hand-modelled cockpit: a carbon pod angled at the driver with two large gauges
(tacho and speedometer) and four small ones (trim, fuel, temperature, volts), each a deep stainless bezel, a printed
dial, a 3D needle, a centre cap and a domed glass lens; a multi-function display with a bezel and buttons; a row of
backlit rocker switches, a key and a start button. Our own LVANT brand only."""
import math
import os

import bpy
import mathutils

FONT = "/usr/share/fonts/truetype/freefont/FreeSansBold.ttf"
FONT_I = "/usr/share/fonts/truetype/freefont/FreeSansBoldOblique.ttf"


# ---------------------------------------------------------------------------------------------------------- textures
def dial_png(path, label, maxv, unit, major, red_from=None, div=1, minv=0):
    """High-resolution dial face: soft radial gradient, fine and major ticks, numbers, red zone, labels. The needle
    is modelled, not printed."""
    from PIL import Image, ImageDraw, ImageFont, ImageFilter
    S = 1024
    im = Image.new("RGB", (S, S), (0, 0, 0))
    d = ImageDraw.Draw(im)
    c = S / 2
    for r in range(int(c), 0, -2):                       # face: slightly lighter in the middle
        g = int(10 + 16 * (1 - r / c))
        d.ellipse([c - r, c - r, c + r, c + r], fill=(g, g, g + 2))
    sweep, start = 270.0, 225.0
    ang = lambda f: math.radians(start - f * sweep)
    pt = lambda f, r: (c + r * S * math.cos(ang(f)), c - r * S * math.sin(ang(f)))
    if red_from is not None:                             # red zone arc
        f0 = (red_from - minv) / (maxv - minv)
        for k in range(120):
            f = f0 + (1 - f0) * k / 119
            d.line([pt(f, 0.40), pt(f, 0.455)], fill=(200, 20, 15), width=9)
    n_major = int(round((maxv - minv) / major))
    minor = 5
    for k in range(n_major * minor + 1):
        f = k / (n_major * minor)
        big = k % minor == 0
        d.line([pt(f, 0.385 if big else 0.415), pt(f, 0.455)], fill=(240, 240, 240), width=9 if big else 3)
    f = ImageFont.truetype(FONT, 78)
    for k in range(n_major + 1):
        v = int((minv + k * major) / div)
        t = str(v)
        tw = d.textlength(t, font=f)
        x, y = pt(k / n_major, 0.30)
        d.text((x - tw / 2, y - 42), t, font=f, fill=(245, 245, 245))
    fs = ImageFont.truetype(FONT, 50)
    fl = ImageFont.truetype(FONT_I, 56)
    for t, y, font, col in ((label, 0.63, fs, (220, 220, 220)), (unit, 0.70, ImageFont.truetype(FONT, 38), (170, 170, 170)),
                            ("LVANT", 0.30, fl, (255, 95, 20))):
        tw = d.textlength(t, font=font)
        d.text((c - tw / 2, S * y), t, font=font, fill=col)
    im = im.filter(ImageFilter.GaussianBlur(0.6))
    # outside the face: black (sits under the bezel)
    mask = Image.new("L", (S, S), 0)
    ImageDraw.Draw(mask).ellipse([4, 4, S - 4, S - 4], fill=255)
    out = Image.new("RGB", (S, S), (0, 0, 0))
    out.paste(im, (0, 0), mask)
    out.save(path)
    return path


def mfd_png(path):
    """Chart page: a fractal coastline with depth contours and soundings, harbour breakwater, course line, own boat,
    an engine data bar and soft keys legend. Our own UI."""
    from PIL import Image, ImageDraw, ImageFont, ImageFilter
    import random
    W, H = 1280, 768
    rnd = random.Random(7)

    def coast(x0, amp, n=9):
        pts = [(x0, 0)]
        ys = [0, H]

        def split(a, b, d):
            if d == 0:
                return [b]
            m = ((a[0] + b[0]) / 2 + rnd.uniform(-1, 1) * amp / (2 ** (n - d) * 0.6 + 1), (a[1] + b[1]) / 2)
            return split(a, m, d - 1) + split(m, b, d - 1)
        pts += split((x0, 0), (x0 + 120, H), n)
        return pts
    base = coast(430, 260)
    im = Image.new("RGB", (W, H), (10, 52, 104))
    d = ImageDraw.Draw(im)
    # depth bands: offsets of the coastline, shallow = lighter
    for k, col in ((300, (18, 74, 132)), (190, (34, 98, 158)), (110, (62, 132, 190)), (50, (110, 172, 214))):
        d.polygon([(0, 0)] + [(x + k, y) for x, y in base] + [(0, H)], fill=col)
        d.line([(x + k, y) for x, y in base], fill=(170, 200, 225), width=2)
    d.polygon([(0, 0)] + base + [(0, H)], fill=(226, 206, 150))                       # land
    d.line(base, fill=(70, 60, 40), width=4)
    for _ in range(40):                                                                # inland detail
        x, y = rnd.randint(20, 380), rnd.randint(90, 700)
        d.rectangle([x, y, x + rnd.randint(8, 22), y + rnd.randint(8, 22)], fill=(200, 180, 130))
    d.line([(470, 300), (640, 340), (700, 330)], fill=(90, 90, 90), width=10)          # breakwater
    d.ellipse([694, 324, 706, 336], fill=(0, 200, 60))                                  # harbour light
    f_s = ImageFont.truetype(FONT, 22)
    for _ in range(26):                                                                # soundings
        x, y = rnd.randint(620, 1250), rnd.randint(90, 700)
        d.text((x, y), str(rnd.randint(4, 48)), font=f_s, fill=(200, 220, 240))
    d.line([(760, 600), (900, 420), (1100, 200)], fill=(255, 255, 255), width=4)        # route
    for p in ((900, 420), (1100, 200)):
        d.ellipse([p[0] - 9, p[1] - 9, p[0] + 9, p[1] + 9], outline=(255, 255, 255), width=3)
    d.polygon([(760, 560), (782, 625), (738, 625)], fill=(255, 90, 20), outline=(255, 255, 255))
    im = im.filter(ImageFilter.SMOOTH)
    d = ImageDraw.Draw(im)
    d.rectangle([0, 0, W, 72], fill=(14, 14, 18))
    f = ImageFont.truetype(FONT, 34)
    fb = ImageFont.truetype(FONT, 44)
    for i, (k, v) in enumerate((("SOG", "48.2kn"), ("RPM", "4850"), ("TRIM", "36%"), ("DEPTH", "12.4m"))):
        d.text((22 + i * 318, 18), k, font=f, fill=(150, 150, 160))
        d.text((22 + i * 318 + (92 if k != "DEPTH" else 118), 12), v, font=fb, fill=(255, 255, 255))
    d.rectangle([0, H - 56, W, H], fill=(14, 14, 18))
    d.text((22, H - 48), "LVANT NAV", font=f, fill=(255, 95, 20))
    for i, t in enumerate(("CHART", "SONAR", "ENGINE", "ROUTE", "MENU")):
        d.text((330 + i * 190, H - 46), t, font=ImageFont.truetype(FONT, 28), fill=(190, 190, 200))
    d.text((W - 240, 90), "0.5 nm", font=f_s, fill=(255, 255, 255))
    d.line([(W - 240, 120), (W - 120, 120)], fill=(255, 255, 255), width=3)
    im.save(path)
    return path


# --------------------------------------------------------------------------------------------------------- materials
def _m(name, rgb, rough, metal=0.0, emit=None, trans=0.0):
    m = bpy.data.materials.get(name)
    if m:
        return m
    m = bpy.data.materials.new(name)
    m.use_nodes = True
    b = m.node_tree.nodes["Principled BSDF"]
    b.inputs["Base Color"].default_value = (*rgb, 1)
    b.inputs["Roughness"].default_value = rough
    b.inputs["Metallic"].default_value = metal
    if trans:
        b.inputs["Transmission Weight"].default_value = trans
        b.inputs["IOR"].default_value = 1.5
    if emit:
        b.inputs["Emission Color"].default_value = (*emit[0], 1)
        b.inputs["Emission Strength"].default_value = emit[1]
    return m


def img_mat(name, path, emit=0.6, rough=0.3):
    m = bpy.data.materials.new(name)
    m.use_nodes = True
    nt = m.node_tree
    b = nt.nodes["Principled BSDF"]
    t = nt.nodes.new("ShaderNodeTexImage")
    t.image = bpy.data.images.load(path)
    nt.links.new(t.outputs[0], b.inputs["Base Color"])
    nt.links.new(t.outputs[0], b.inputs["Emission Color"])
    b.inputs["Emission Strength"].default_value = emit
    b.inputs["Roughness"].default_value = rough
    return m


def carbon_mat():
    """Carbon-fibre weave for the pod: a 2x2 twill from two wave textures, glossy clear coat."""
    m = bpy.data.materials.get("M_Carbon")
    if m:
        return m
    m = bpy.data.materials.new("M_Carbon")
    m.use_nodes = True
    N, Lk = m.node_tree.nodes, m.node_tree.links
    b = N["Principled BSDF"]
    tc = N.new("ShaderNodeTexCoord")
    ch = N.new("ShaderNodeTexChecker")
    ch.inputs["Scale"].default_value = 700.0
    ch.inputs["Color1"].default_value = (0.012, 0.012, 0.014, 1)
    ch.inputs["Color2"].default_value = (0.045, 0.045, 0.05, 1)
    Lk.new(tc.outputs["Object"], ch.inputs["Vector"])
    Lk.new(ch.outputs["Color"], b.inputs["Base Color"])
    b.inputs["Roughness"].default_value = 0.35
    b.inputs["Coat Weight"].default_value = 1.0
    b.inputs["Coat Roughness"].default_value = 0.03
    return m


# ------------------------------------------------------------------------------------------------------------- parts
class Panel:
    """Local frame of the dash face: origin at the cluster centre, +Z towards the driver, +Y up the face, +X to the
    driver's right."""

    def __init__(self, ctr, tilt):
        # local Z (normal) -> world (-cos t, 0, sin t); local Y (up) -> world (sin t, 0, cos t); local X -> world -Y
        n = mathutils.Vector((-math.cos(tilt), 0, math.sin(tilt)))
        up = mathutils.Vector((math.sin(tilt), 0, math.cos(tilt)))
        rx = up.cross(n)
        R = mathutils.Matrix((rx, up, n)).transposed()
        self.M = mathutils.Matrix.Translation(ctr) @ R.to_4x4()

    def put(self, o, loc=(0, 0, 0), rot=None):
        L = mathutils.Matrix.Translation(loc)
        if rot is not None:
            L = L @ rot
        o.matrix_world = self.M @ L @ o.matrix_world
        return o


def _new(op, **kw):
    op(location=(0, 0, 0), **kw)
    o = bpy.context.active_object
    for p in getattr(o.data, "polygons", []):
        p.use_smooth = True
    return o


THROTTLE = {}
MARKS = []      # (kind, centre, face normal, 12 o'clock unit vector, needle length): the game's needle sockets


def gauge(P, x, y, r, face_mat, steel, glass, needle_m, cap, frac, kind=None):
    # cup and bezel
    cup = _new(bpy.ops.mesh.primitive_cylinder_add, vertices=48, radius=r * 1.12, depth=0.03)
    cup.data.materials.append(steel)
    P.put(cup, (x, y, 0.012))
    bz = _new(bpy.ops.mesh.primitive_torus_add, major_radius=r * 1.06, minor_radius=r * 0.09, major_segments=64, minor_segments=16)
    bz.data.materials.append(steel)
    P.put(bz, (x, y, 0.03))
    # dial face with UVs (u right, v up)
    f = _new(bpy.ops.mesh.primitive_circle_add, vertices=64, radius=r, fill_type="TRIFAN")
    me = f.data
    uv = me.uv_layers.new()
    for poly in me.polygons:
        for li in poly.loop_indices:
            co = me.vertices[me.loops[li].vertex_index].co
            uv.data[li].uv = (0.5 + co.x / (2 * r), 0.5 + co.y / (2 * r))
    me.materials.append(face_mat)
    P.put(f, (x, y, 0.0285))
    # needle: from the centre out at the value angle (225 deg at 0, clockwise 270)
    a = math.radians(225 - frac * 270)
    nd = _new(bpy.ops.mesh.primitive_cube_add, size=1)
    nd.scale = (r * 0.82, r * 0.045, 0.002)
    bpy.ops.object.transform_apply(scale=True)
    nd.data.materials.append(needle_m)
    nd.name = "GaugeNeedle"
    if kind:
        M3 = P.M.to_3x3()
        MARKS.append((kind, P.M @ mathutils.Vector((x, y, 0.034)), (M3 @ mathutils.Vector((0, 0, 1))).normalized(),
                      (M3 @ mathutils.Vector((0, 1, 0))).normalized(), r * 0.82))
    P.put(nd, (x + math.cos(a) * r * 0.3, y + math.sin(a) * r * 0.3, 0.034), mathutils.Matrix.Rotation(a, 4, "Z"))
    cp = _new(bpy.ops.mesh.primitive_cylinder_add, vertices=24, radius=r * 0.1, depth=0.006)
    cp.data.materials.append(cap)
    cp.name = "GaugeCap"
    P.put(cp, (x, y, 0.037))
    # domed glass lens
    ln = _new(bpy.ops.mesh.primitive_uv_sphere_add, segments=48, ring_count=24, radius=1.0)
    ln.scale = (r * 1.0, r * 1.0, r * 0.18)
    bpy.ops.object.transform_apply(scale=True)
    ln.data.materials.append(glass)
    P.put(ln, (x, y, 0.03))


def cluster(ctr, tilt, tmp):
    os.makedirs(tmp, exist_ok=True)
    P = Panel(ctr, tilt)
    steel = _m("M_GaugeSteel", (0.92, 0.92, 0.93), 0.12, 1.0)
    glass = _m("M_GaugeGlass", (1, 1, 1), 0.0, trans=1.0)
    needle = _m("M_Needle", (1.0, 0.3, 0.02), 0.3, emit=((1.0, 0.3, 0.02), 2.0))
    cap = _m("M_NeedleCap", (0.02, 0.02, 0.02), 0.3)
    carbon = carbon_mat()
    # pod: carbon face plate with a raised rim
    pod = _new(bpy.ops.mesh.primitive_cube_add, size=1)
    pod.scale = (0.56, 0.3, 0.03)
    bpy.ops.object.transform_apply(scale=True)
    b = pod.modifiers.new("B", "BEVEL")
    b.width = 0.02
    b.segments = 4
    pod.data.materials.append(carbon)
    P.put(pod, (0, 0, 0))
    # ranges match the game's needles (BoatPawn UpdateHelm): RPM 0-8000, SPEED 0-90 kn, TEMP 40-120 C, VOLT 8-16 V
    big = (("RPM", 8000, "x1000 r/min", 1000, 6000, 1000, 0.6, 0), ("SPEED", 90, "KNOTS", 15, None, 1, 0.55, 0))
    for k, (lab, mx, un, mj, red, dv, fr, mn) in enumerate(big):
        mat = img_mat(f"M_Dial_{lab}", dial_png(os.path.join(tmp, f"dial_{lab}.png"), lab, mx, un, mj, red, dv, mn))
        gauge(P, (-0.13, 0.13)[k], 0.04, 0.085, mat, steel, glass, needle, cap, fr, lab)
    small = (("TRIM", 100, "%", 25, None, 1, 0.36, 0, "TRIM"), ("FUEL", 100, "%", 25, None, 1, 0.71, 0, "FUEL"),
             ("TEMP", 120, "C", 20, 100, 1, 0.5, 40, "TEMP"), ("VOLTS", 16, "V", 2, None, 1, 0.8, 8, "VOLT"))
    for k, (lab, mx, un, mj, red, dv, fr, mn, kind) in enumerate(small):
        mat = img_mat(f"M_Dial_{lab}", dial_png(os.path.join(tmp, f"dial_{lab}.png"), lab, mx, un, mj, red, dv, mn))
        gauge(P, -0.195 + k * 0.13, -0.1, 0.038, mat, steel, glass, needle, cap, fr, kind)
    return P


def mfd(ctr, tilt, tmp):
    P = Panel(ctr, tilt)
    bez = _new(bpy.ops.mesh.primitive_cube_add, size=1)
    bez.scale = (0.34, 0.22, 0.025)
    bpy.ops.object.transform_apply(scale=True)
    bz = bez.modifiers.new("B", "BEVEL")
    bz.width = 0.012
    bz.segments = 3
    bez.data.materials.append(_m("M_MfdBezel", (0.015, 0.015, 0.017), 0.25))
    P.put(bez, (0, 0, 0))
    sc = _new(bpy.ops.mesh.primitive_plane_add, size=1)
    sc.scale = (0.29, 0.174, 1)
    bpy.ops.object.transform_apply(scale=True)
    sc.data.materials.append(img_mat("M_Mfd", mfd_png(os.path.join(tmp, "mfd.png")), 1.5, 0.05))
    P.put(sc, (-0.015, 0.01, 0.0131))
    for k in range(5):                                   # soft keys down the right side
        bt = _new(bpy.ops.mesh.primitive_cube_add, size=1)
        bt.scale = (0.022, 0.022, 0.01)
        bpy.ops.object.transform_apply(scale=True)
        bt.data.materials.append(_m("M_Key", (0.05, 0.05, 0.055), 0.6))
        P.put(bt, (0.148, 0.075 - k * 0.037, 0.016))


def switches(ctr, tilt, n=6):
    """Rocker switch row with backlit legends, plus key and start button."""
    P = Panel(ctr, tilt)
    plate = _new(bpy.ops.mesh.primitive_cube_add, size=1)
    plate.scale = (0.5, 0.08, 0.012)
    bpy.ops.object.transform_apply(scale=True)
    plate.data.materials.append(carbon_mat())
    P.put(plate, (0, 0, 0))
    body = _m("M_Rocker", (0.02, 0.02, 0.022), 0.45)
    lit = _m("M_RockerLit", (0.1, 0.5, 1.0), 0.3, emit=((0.1, 0.5, 1.0), 4.0))
    for k in range(n):
        x = -0.2 + k * 0.058
        r = _new(bpy.ops.mesh.primitive_cube_add, size=1)
        r.scale = (0.03, 0.05, 0.014)
        bpy.ops.object.transform_apply(scale=True)
        bv = r.modifiers.new("B", "BEVEL")
        bv.width = 0.004
        bv.segments = 2
        r.data.materials.append(body)
        P.put(r, (x, 0, 0.012), mathutils.Matrix.Rotation(0.12, 4, "X"))
        led = _new(bpy.ops.mesh.primitive_cube_add, size=1)
        led.scale = (0.012, 0.004, 0.002)
        bpy.ops.object.transform_apply(scale=True)
        led.data.materials.append(lit)
        P.put(led, (x, 0.012, 0.021))
    steel = _m("M_GaugeSteel", (0.92, 0.92, 0.93), 0.12, 1.0)
    key = _new(bpy.ops.mesh.primitive_cylinder_add, vertices=32, radius=0.016, depth=0.012)
    key.data.materials.append(steel)
    P.put(key, (0.17, 0, 0.008))
    st = _new(bpy.ops.mesh.primitive_cylinder_add, vertices=32, radius=0.02, depth=0.012)
    st.data.materials.append(_m("M_Start", (0.8, 0.02, 0.01), 0.3, emit=((1.0, 0.05, 0.02), 1.5)))
    P.put(st, (0.22, 0, 0.008))
    ring = _new(bpy.ops.mesh.primitive_torus_add, major_radius=0.021, minor_radius=0.003)
    ring.data.materials.append(steel)
    P.put(ring, (0.22, 0, 0.014))


def build(x_face, y_helm, z_mid, tmp, tilt=math.radians(18)):
    """x_face: dash face; y_helm: helm centreline; z_mid: height of the gauge centres."""
    cluster((x_face - 0.03, y_helm, z_mid), tilt, tmp)
    mfd((x_face - 0.03, y_helm + 0.52, z_mid - 0.02), tilt, tmp)
    switches((x_face - 0.05, y_helm + 0.52, z_mid - 0.22), math.radians(40))   # under the MFD, clear of the wheel


def throttle(x, y, z):
    """Side-mount throttle/shift on the starboard cockpit wall: moulded body with a stainless face plate, curved
    lever arm, padded T-grip with a trim rocker and neutral-lock trigger, a red lanyard kill switch with a coiled cord."""
    body_m = _m("M_ThrottleBody", (0.02, 0.02, 0.022), 0.4)
    steel = _m("M_GaugeSteel", (0.92, 0.92, 0.93), 0.12, 1.0)
    grip = _m("M_ThrottleGrip", (0.015, 0.015, 0.017), 0.7)
    red = _m("M_KillRed", (0.75, 0.02, 0.01), 0.35)
    bpy.ops.mesh.primitive_cube_add(size=1, location=(x, y, z))
    b = bpy.context.active_object
    b.name = "ThrottleBody"
    b.scale = (0.24, 0.07, 0.14)
    bpy.ops.object.transform_apply(scale=True)
    bv = b.modifiers.new("B", "BEVEL")
    bv.width = 0.025
    bv.segments = 5
    b.data.materials.append(body_m)
    for p in b.data.polygons:
        p.use_smooth = True
    bpy.ops.mesh.primitive_cylinder_add(vertices=48, radius=0.065, depth=0.012, location=(x, y + 0.04, z), rotation=(1.5708, 0, 0))
    bpy.context.active_object.data.materials.append(steel)
    # lever arm: a curved tube from the hub up and forward (ahead of neutral)
    cu = bpy.data.curves.new("ThrottleArm", "CURVE")
    cu.dimensions = "3D"
    cu.bevel_depth = 0.012
    cu.bevel_resolution = 3
    sp = cu.splines.new("BEZIER")
    sp.bezier_points.add(1)
    p0, p1 = sp.bezier_points
    yl = y + 0.06
    p0.co = (x, yl, z)
    p0.handle_left = (x - 0.03, yl, z - 0.03)
    p0.handle_right = (x + 0.03, yl, z + 0.08)
    p1.co = (x + 0.12, yl + 0.03, z + 0.2)
    p1.handle_left = (x + 0.08, yl + 0.02, z + 0.17)
    p1.handle_right = (x + 0.16, yl + 0.04, z + 0.23)
    arm = bpy.data.objects.new("ThrottleArm", cu)
    bpy.context.scene.collection.objects.link(arm)
    arm.data.materials.append(steel)
    # T-grip across the top
    gx, gy, gz = x + 0.12, yl + 0.03, z + 0.21
    THROTTLE.clear()
    THROTTLE.update(p=[x, yl, z], t=[gx, gy + 0.05, gz])      # the game's lever: pivot and knob
    bpy.ops.mesh.primitive_cylinder_add(vertices=32, radius=0.022, depth=0.14, location=(gx, gy + 0.05, gz), rotation=(1.5708, 0, 0))
    g = bpy.context.active_object
    g.name = "ThrottleGrip"
    bv = g.modifiers.new("B", "BEVEL")
    bv.width = 0.012
    bv.segments = 4
    g.data.materials.append(grip)
    for p in g.data.polygons:
        p.use_smooth = True
    bpy.ops.mesh.primitive_cube_add(size=1, location=(gx - 0.012, gy + 0.11, gz + 0.012))
    tr = bpy.context.active_object
    tr.name = "TrimRocker"
    tr.scale = (0.012, 0.022, 0.008)
    tr.data.materials.append(_m("M_TrimRocker", (0.25, 0.25, 0.27), 0.4))
    bpy.ops.mesh.primitive_cube_add(size=1, location=(gx - 0.02, gy + 0.03, gz - 0.025))
    nl = bpy.context.active_object
    nl.name = "NeutralLock"
    nl.scale = (0.01, 0.03, 0.012)
    nl.data.materials.append(steel)
    # kill switch with a coiled lanyard hanging down
    kx, ky, kz = x - 0.08, y + 0.045, z - 0.04
    bpy.ops.mesh.primitive_cylinder_add(vertices=32, radius=0.018, depth=0.015, location=(kx, ky, kz), rotation=(1.5708, 0, 0))
    bpy.context.active_object.data.materials.append(red)
    coil = bpy.data.curves.new("Lanyard", "CURVE")
    coil.dimensions = "3D"
    coil.bevel_depth = 0.003
    sp = coil.splines.new("POLY")
    pts = [(kx + 0.012 * math.cos(t * 0.9), ky + 0.02 + 0.012 * math.sin(t * 0.9), kz - 0.01 - t * 0.004) for t in range(60)]
    sp.points.add(len(pts) - 1)
    for p, c in zip(sp.points, pts):
        p.co = (*c, 1)
    ln = bpy.data.objects.new("Lanyard", coil)
    bpy.context.scene.collection.objects.link(ln)
    ln.data.materials.append(red)


def nonslip_mat():
    """Grey closed-cell foam decking with brushed grooves and a darker border line (the cockpit sole)."""
    m = bpy.data.materials.new("M_NonSlip")
    m.use_nodes = True
    N, Lk = m.node_tree.nodes, m.node_tree.links
    b = N["Principled BSDF"]
    b.inputs["Roughness"].default_value = 0.85
    tc = N.new("ShaderNodeTexCoord")
    w = N.new("ShaderNodeTexWave")
    w.wave_type = "BANDS"
    w.bands_direction = "X"
    w.inputs["Scale"].default_value = 14.0
    w.inputs["Distortion"].default_value = 0.0
    Lk.new(tc.outputs["Object"], w.inputs["Vector"])
    n = N.new("ShaderNodeTexNoise")
    n.inputs["Scale"].default_value = 300.0
    mix = N.new("ShaderNodeMath")
    mix.operation = "ADD"
    Lk.new(w.outputs["Fac"], mix.inputs[0])
    sc = N.new("ShaderNodeMath")
    sc.operation = "MULTIPLY"
    sc.inputs[1].default_value = 0.3
    Lk.new(n.outputs["Fac"], sc.inputs[0])
    Lk.new(sc.outputs[0], mix.inputs[1])
    bu = N.new("ShaderNodeBump")
    bu.inputs["Strength"].default_value = 0.4
    Lk.new(mix.outputs[0], bu.inputs["Height"])
    Lk.new(bu.outputs[0], b.inputs["Normal"])
    ramp = N.new("ShaderNodeValToRGB")
    ramp.color_ramp.elements[0].color = (0.2, 0.21, 0.22, 1)
    ramp.color_ramp.elements[1].color = (0.32, 0.33, 0.34, 1)
    Lk.new(w.outputs["Fac"], ramp.inputs[0])
    Lk.new(ramp.outputs[0], b.inputs["Base Color"])
    return m
