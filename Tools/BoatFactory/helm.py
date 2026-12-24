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
def dial_png(path, label, maxv, unit, major, red_from=None, div=1):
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
        f0 = red_from / maxv
        for k in range(120):
            f = f0 + (1 - f0) * k / 119
            d.line([pt(f, 0.40), pt(f, 0.455)], fill=(200, 20, 15), width=9)
    n_major = int(maxv / major)
    minor = 5
    for k in range(n_major * minor + 1):
        f = k / (n_major * minor)
        big = k % minor == 0
        d.line([pt(f, 0.385 if big else 0.415), pt(f, 0.455)], fill=(240, 240, 240), width=9 if big else 3)
    f = ImageFont.truetype(FONT, 78)
    for k in range(n_major + 1):
        v = int(k * major / div)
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
    """Chart page with an engine data bar, our own UI."""
    from PIL import Image, ImageDraw, ImageFont
    W, H = 1280, 768
    im = Image.new("RGB", (W, H), (8, 46, 92))
    d = ImageDraw.Draw(im)
    for k in range(5):                                   # depth shading
        d.rectangle([0, 0, W, int(H * (1 - k / 5))], fill=(8 + 10 * k, 46 + 18 * k, 92 + 22 * k))
    d.polygon([(0, 0), (420, 0), (520, 160), (470, 360), (610, 768), (0, 768)], fill=(222, 200, 140))
    d.line([(420, 0), (520, 160), (470, 360), (610, 768)], fill=(60, 60, 60), width=4)
    for x in range(0, W, 160):
        d.line([(x, 0), (x, H)], fill=(40, 90, 140), width=1)
    for y in range(0, H, 160):
        d.line([(0, y), (W, y)], fill=(40, 90, 140), width=1)
    d.line([(760, 520), (980, 220)], fill=(255, 255, 255), width=3)            # course line
    d.polygon([(760, 470), (785, 540), (735, 540)], fill=(255, 80, 20))       # own boat
    d.rectangle([0, 0, W, 70], fill=(14, 14, 18))
    f = ImageFont.truetype(FONT, 40)
    fb = ImageFont.truetype(FONT, 46)
    for i, (k, v) in enumerate((("SOG", "48.2 kn"), ("RPM", "4850"), ("TRIM", "36%"), ("DEPTH", "12.4 m"))):
        d.text((24 + i * 320, 14), k, font=f, fill=(150, 150, 160))
        d.text((24 + i * 320 + 120, 12), v, font=fb, fill=(255, 255, 255))
    d.rectangle([0, H - 60, W, H], fill=(14, 14, 18))
    d.text((24, H - 52), "LVANT  NAV", font=f, fill=(255, 95, 20))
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


def gauge(P, x, y, r, face_mat, steel, glass, needle_m, cap, frac):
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
    P.put(nd, (x + math.cos(a) * r * 0.3, y + math.sin(a) * r * 0.3, 0.034), mathutils.Matrix.Rotation(a, 4, "Z"))
    cp = _new(bpy.ops.mesh.primitive_cylinder_add, vertices=24, radius=r * 0.1, depth=0.006)
    cp.data.materials.append(cap)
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
    big = (("RPM", 7000, "x1000 r/min", 1000, 5800, 1000, 0.68), ("SPEED", 80, "KNOTS", 10, None, 1, 0.6))
    for k, (lab, mx, un, mj, red, dv, fr) in enumerate(big):
        mat = img_mat(f"M_Dial_{lab}", dial_png(os.path.join(tmp, f"dial_{lab}.png"), lab, mx, un, mj, red, dv))
        gauge(P, (-0.13, 0.13)[k], 0.04, 0.085, mat, steel, glass, needle, cap, fr)
    small = (("TRIM", 100, "%", 25, None, 1, 0.36), ("FUEL", 100, "%", 25, None, 1, 0.71),
             ("TEMP", 120, "C", 30, 100, 1, 0.55), ("VOLTS", 16, "V", 4, None, 1, 0.8))
    for k, (lab, mx, un, mj, red, dv, fr) in enumerate(small):
        mat = img_mat(f"M_Dial_{lab}", dial_png(os.path.join(tmp, f"dial_{lab}.png"), lab, mx, un, mj, red, dv))
        gauge(P, -0.195 + k * 0.13, -0.1, 0.038, mat, steel, glass, needle, cap, fr)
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
    switches((x_face - 0.05, y_helm, z_mid - 0.24), math.radians(40))
