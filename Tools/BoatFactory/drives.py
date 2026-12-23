"""Propellers (true helicoidal blades from pitch/diameter), outboard engines with brand-specific cowlings
and decals, sterndrive legs."""
import math
import os

import bmesh
import bpy
from mathutils import Matrix, Vector

from parts import _link, _obj, rounded_box, smooth_tube

INCH = 0.0254


def propeller(name, diameter_in, pitch_in, blades, mat, rotation=1, cupped=False):
    """Prop along -X axis (pushes +X). Each blade is a helicoid surface: axial advance = pitch * angle / 2pi."""
    R = diameter_in * INCH / 2
    P = pitch_in * INCH
    hub_r = R * 0.22
    root = _link(bpy.data.objects.new(name, None))
    bm = bmesh.new()
    nr, nc = 10, 12
    for b in range(blades):
        phase = 2 * math.pi * b / blades
        grid = []
        for i in range(nr + 1):
            r = hub_r * 0.95 + (R - hub_r * 0.95) * (i / nr)
            s = i / nr
            # chord as an arc angle: wide blade, rounded tip, slight skew
            chord = (0.9 - 0.25 * s) * (1 - s ** 6) ** 0.5 * (2 * math.pi / blades) * 0.85 + 0.02
            skew = 0.35 * s ** 1.5
            row = []
            for j in range(nc + 1):
                c = j / nc - 0.5
                th = phase + skew + c * chord
                x = -rotation * P * (c * chord) / (2 * math.pi)
                if cupped and j == nc:
                    x -= 0.004
                row.append(bm.verts.new((x, r * math.cos(th), r * math.sin(th))))
            grid.append(row)
        for i in range(nr):
            for j in range(nc):
                bm.faces.new((grid[i][j], grid[i][j + 1], grid[i + 1][j + 1], grid[i + 1][j]))
    ob = _obj(name + "_Blades", bm, [mat])
    sol = ob.modifiers.new("Thick", "SOLIDIFY")
    sol.thickness = 0.006
    sol.offset = 0
    sub = ob.modifiers.new("Sub", "SUBSURF")
    sub.levels = 1
    sub.render_levels = 2
    ob.parent = root
    bpy.ops.mesh.primitive_cylinder_add(radius=hub_r, depth=R * 0.9, vertices=32, rotation=(0, math.pi / 2, 0))
    hub = bpy.context.active_object
    hub.data.materials.append(mat)
    bpy.ops.object.shade_smooth()
    bev = hub.modifiers.new("Bevel", "BEVEL")
    bev.width = hub_r * 0.3
    bev.segments = 4
    hub.parent = root
    return root


# --- engine brands (fictional) -------------------------------------------------------------
# Each fictional brand wears the general look of a real-world maker (colours, graphic style, lettering
# style, shape of emblem) - never their names, logos or artwork.
BRANDS = {
    # deep-black cowl, silver-grey upright lettering, red/grey stripes (an American performance maker's look)
    "Apex":          dict(shape="racing",   color=(0.012, 0.012, 0.014), accent=(0.75, 0.04, 0.03), text=(0.72, 0.74, 0.76),
                          style="stripes", italic=False, emblem="arrow"),
    # charcoal-grey cowl, white text, red pinstripe (a classic American outboard family's look)
    "Tidewell":      dict(shape="classic",  color=(0.16, 0.17, 0.18), accent=(0.7, 0.05, 0.04), text=(0.92, 0.92, 0.92),
                          style="pinstripe", italic=False, emblem="ring"),
    # pearl white cowl, deep blue lower band, dark blue lettering (a Japanese maker's modern look)
    "Kaizen":        dict(shape="rounded",  color=(0.82, 0.83, 0.84), accent=(0.02, 0.07, 0.3), text=(0.02, 0.07, 0.3),
                          style="band", italic=False, emblem="triad"),
    # white cowl, slate-blue wraparound graphic, bold upright lettering (a North American two-stroke maker's look)
    "Riptide":       dict(shape="boxy",     color=(0.85, 0.86, 0.87), accent=(0.1, 0.2, 0.42), text=(0.08, 0.12, 0.25),
                          style="wrap", italic=False, emblem="shield"),
    # white cowl, red swoosh, black italic lettering (a Japanese motorcycle-and-outboard maker's look)
    "SouthernCross": dict(shape="rounded",  color=(0.86, 0.86, 0.86), accent=(0.78, 0.04, 0.05), text=(0.03, 0.03, 0.03),
                          style="swoosh", italic=True, emblem="star"),
    # light grey cowl, teal-blue graphics (a Japanese small-outboard maker's look)
    "Nordkraft":     dict(shape="classic",  color=(0.55, 0.57, 0.59), accent=(0.0, 0.32, 0.48), text=(0.03, 0.12, 0.2),
                          style="pinstripe", italic=False, emblem="wave"),
    # Italian racing red with gold
    "Velocita":      dict(shape="sculpted", color=(0.42, 0.01, 0.01), accent=(0.9, 0.75, 0.2), text=(0.95, 0.95, 0.95),
                          style="swoosh", italic=True, emblem="star"),
}
BRAND_LABELS = {"Tidewell": "TIDEWELL", "Kaizen": "KAIZEN", "Velocita": "VELOCITA", "Nordkraft": "NORDKRAFT",
                "Apex": "APEX", "SouthernCross": "SOUTHERN CROSS", "Riptide": "RIPTIDE"}


def _font(size, italic=True):
    from PIL import ImageFont
    for p in (["/usr/share/fonts/truetype/dejavu/DejaVuSans-BoldOblique.ttf"] if italic else []) + ["/usr/share/fonts/truetype/dejavu/DejaVuSans-Bold.ttf"]:
        if os.path.exists(p):
            return ImageFont.truetype(p, size)
    return ImageFont.load_default()


def _rgba(c, a=255):
    return tuple(int(max(min(x, 1.0), 0.0) ** (1 / 2.2) * 255) for x in c) + (a,)


def decal_texture(brand, hp, out_dir):
    """Cowl side graphic (PNG with alpha): large brand name, a two-tone swept stripe and a boxed horsepower badge."""
    from PIL import Image, ImageDraw
    os.makedirs(out_dir, exist_ok=True)
    path = os.path.join(out_dir, f"T_Decal5_{brand}_{hp}.png")
    if os.path.exists(path):
        return path
    W, H = 2048, 512
    img = Image.new("RGBA", (W, H), (0, 0, 0, 0))
    d = ImageDraw.Draw(img)
    cfg = BRANDS[brand]
    acc, txt = _rgba(cfg["accent"]), _rgba(cfg["text"])
    dark = _rgba(tuple(c * 0.35 for c in cfg["accent"]))
    st = cfg.get("style", "stripes")
    if st == "stripes":      # two-tone swept stripes running aft, thinning forward
        d.polygon([(0, 300), (W, 210), (W, 262), (0, 372)], fill=acc)
        d.polygon([(0, 390), (W, 284), (W, 300), (0, 412)], fill=dark)
        d.polygon([(0, 426), (W * 0.7, 350), (W * 0.7, 358), (0, 436)], fill=acc)
    elif st == "pinstripe":  # one fine straight line under the name
        d.rectangle((60, 300, W - 60, 314), fill=acc)
    elif st == "band":       # solid lower band across the whole cowl side
        d.rectangle((0, 330, W, H), fill=acc)
        d.rectangle((0, 318, W, 324), fill=dark)
    elif st == "wrap":       # wide graphic that wraps up from the back, forward edge cut at an angle
        d.polygon([(0, 260), (W * 0.42, 260), (W * 0.30, H), (0, H)], fill=acc)
        d.polygon([(W * 0.44, 260), (W * 0.47, 260), (W * 0.35, H), (W * 0.32, H)], fill=acc)
    else:                    # "swoosh": one curved sweep rising forward
        pts = [(x, 420 - 170 * (x / W) ** 1.6) for x in range(0, W + 1, 64)]
        pts += [(x, 470 - 150 * (x / W) ** 1.6) for x in range(W, -1, -64)]
        d.polygon(pts, fill=acc)
    label = BRAND_LABELS[brand]
    size = 200
    it = cfg.get("italic", True)
    f = _font(size, it)
    while d.textlength(label, font=f) > W - 760 and size > 40:   # leave room for the hp badge
        size -= 8
        f = _font(size, it)
    if it:
        # slant the lettering by shearing it (works whatever fonts the machine has)
        from PIL import Image as _I
        lay = _I.new("RGBA", (W, H), (0, 0, 0, 0))
        ImageDraw.Draw(lay).text((90, 40 + (200 - size) // 2), label, font=f, fill=txt)
        k = 0.22
        lay = lay.transform((W, H), _I.AFFINE, (1, k, -k * 240, 0, 1, 0), resample=_I.BICUBIC)
        img.alpha_composite(lay)
    else:
        d.text((90, 40 + (200 - size) // 2), label, font=f, fill=txt)
    # horsepower badge: rounded box, accent outline, number + "HP"
    bx, by, bw, bh = W - 560, 30, 470, 190
    d.rounded_rectangle((bx, by, bx + bw, by + bh), radius=40, fill=_rgba(cfg["color"]), outline=acc, width=14)
    n = _font(140, italic=True)
    d.text((bx + 40, by + 18), str(hp), font=n, fill=txt)
    d.text((bx + bw - 140, by + 70), "HP", font=_font(80, italic=False), fill=acc)
    img.save(path)
    return path


def badge_texture(brand, out_dir):
    """Top-of-cowl badge: brand initial in a ring (square PNG with alpha)."""
    from PIL import Image, ImageDraw
    path = os.path.join(out_dir, f"T_Badge2_{brand}.png")
    if os.path.exists(path):
        return path
    os.makedirs(out_dir, exist_ok=True)
    S = 512
    img = Image.new("RGBA", (S, S), (0, 0, 0, 0))
    d = ImageDraw.Draw(img)
    cfg = BRANDS[brand]
    acc, col, txt = _rgba(cfg["accent"]), _rgba(cfg["color"]), _rgba(cfg["text"])
    em = cfg.get("emblem", "ring")
    c = S / 2
    if em == "arrow":      # forward-pointing chevron in a rounded square
        d.rounded_rectangle((24, 24, S - 24, S - 24), radius=90, fill=acc)
        d.polygon([(130, 140), (390, c), (130, S - 140), (190, c)], fill=txt)
    elif em == "triad":    # three overlapping rings (a fictional emblem)
        for k in range(3):
            a = math.radians(90 + 120 * k)
            x, y = c + 85 * math.cos(a), c - 85 * math.sin(a)
            d.ellipse((x - 120, y - 120, x + 120, y + 120), outline=acc, width=26)
    elif em == "shield":
        d.polygon([(60, 50), (S - 60, 50), (S - 60, 260), (c, S - 40), (60, 260)], fill=acc)
        d.polygon([(110, 100), (S - 110, 100), (S - 110, 250), (c, S - 110), (110, 250)], fill=col)
    elif em == "star":     # five-point star (Southern Cross / racing star)
        pts = []
        for k in range(10):
            r = 230 if k % 2 == 0 else 95
            a = math.radians(90 + 36 * k)
            pts.append((c + r * math.cos(a), c - r * math.sin(a)))
        d.polygon(pts, fill=acc)
    elif em == "wave":
        d.ellipse((16, 16, S - 16, S - 16), fill=acc)
        for k in range(3):
            y = 200 + k * 70
            d.arc((70, y - 60, c, y + 60), 200, 340, fill=col, width=24)
            d.arc((c, y - 60, S - 70, y + 60), 200, 340, fill=col, width=24)
    else:                  # ring with the initial
        d.ellipse((16, 16, S - 16, S - 16), fill=acc)
        d.ellipse((56, 56, S - 56, S - 56), fill=col)
        f = _font(300, italic=False)
        ch = BRAND_LABELS[brand][0]
        bb = d.textbbox((0, 0), ch, font=f)
        d.text(((S - bb[2] - bb[0]) / 2, (S - bb[3] - bb[1]) / 2), ch, font=f, fill=txt)
    img.save(path)
    return path


def _decal_material(path, name):
    m = bpy.data.materials.new(name)
    m.use_nodes = True
    nt = m.node_tree
    b = nt.nodes["Principled BSDF"]
    tex = nt.nodes.new("ShaderNodeTexImage")
    tex.image = bpy.data.images.load(path)
    nt.links.new(tex.outputs["Color"], b.inputs["Base Color"])
    nt.links.new(tex.outputs["Alpha"], b.inputs["Alpha"])
    b.inputs["Roughness"].default_value = 0.2
    b.inputs["Coat Weight"].default_value = 1.0
    try:
        m.blend_method = "HASHED"
    except AttributeError:
        pass
    return m


def _superellipse_ring(bm, cx, hl, hw, z, n=28, e=3.2):
    ring = []
    for k in range(n):
        a = 2 * math.pi * k / n
        c, si = math.cos(a), math.sin(a)
        x = hl * math.copysign(abs(c) ** (2 / e), c)
        y = hw * math.copysign(abs(si) ** (2 / e), si)
        ring.append(bm.verts.new((cx + x, y, z)))
    return ring


# Cowling profiles per shape: lists of (height fraction, length fraction, width fraction, x shift fraction)
COWL_PROFILES = {
    "classic":  [(0.0, 1.0, 1.0, 0.0), (0.25, 1.02, 1.03, 0.0), (0.6, 1.0, 1.0, -0.02), (0.85, 0.95, 0.94, -0.04), (0.96, 0.84, 0.82, -0.06), (1.0, 0.6, 0.55, -0.08)],
    "rounded":  [(0.0, 1.0, 1.0, 0.0), (0.3, 1.03, 1.04, -0.01), (0.62, 0.98, 0.97, -0.04), (0.84, 0.86, 0.84, -0.08), (0.95, 0.66, 0.62, -0.11), (1.0, 0.35, 0.3, -0.13)],
    "sculpted": [(0.0, 1.0, 1.0, 0.0), (0.2, 1.04, 1.05, 0.0), (0.5, 1.0, 0.98, -0.04), (0.75, 0.94, 0.9, -0.09), (0.92, 0.82, 0.76, -0.14), (1.0, 0.55, 0.45, -0.18)],
    "racing":   [(0.0, 1.0, 1.0, 0.0), (0.35, 0.98, 0.98, -0.04), (0.7, 0.88, 0.84, -0.12), (0.9, 0.72, 0.66, -0.2), (1.0, 0.45, 0.38, -0.26)],
    # older two-stroke look: squared-off box with a flat lid and a sharp shoulder
    "boxy":     [(0.0, 1.0, 1.0, 0.0), (0.15, 1.03, 1.04, 0.0), (0.8, 1.02, 1.02, -0.01), (0.94, 0.97, 0.96, -0.02), (1.0, 0.88, 0.86, -0.03)],
    # modern big-block four-stroke: tall, narrow-waisted hood that leans aft
    "tall":     [(0.0, 1.0, 1.0, 0.0), (0.18, 1.05, 1.06, 0.01), (0.45, 1.02, 1.0, -0.03), (0.7, 0.96, 0.9, -0.08), (0.88, 0.84, 0.74, -0.13), (1.0, 0.58, 0.46, -0.17)],
}
COWL_SIZE = {"classic": (0.66, 0.46, 0.66), "rounded": (0.68, 0.47, 0.62), "sculpted": (0.64, 0.45, 0.78), "racing": (0.74, 0.42, 0.52),
             "boxy": (0.62, 0.44, 0.58), "tall": (0.7, 0.44, 0.92)}


def _egg_pts(cx, l, w, z, n=32, e=2.4, nose=0.16):
    """Plan section of a cowl at height z: rounded, slightly narrower at the front (+X, toward the boat).
    Point 0 is the front, then round the port side (+Y) to the back and the starboard side: same order as _foil_ring."""
    pts = []
    for k in range(n):
        a = 2 * math.pi * k / n
        c, si = math.cos(a), math.sin(a)
        x = l / 2 * math.copysign(abs(c) ** (2 / e), c)
        y = w / 2 * math.copysign(abs(si) ** (2 / e), si) * (1 - nose * max(c, 0.0))
        pts.append((cx + x, y, z))
    return pts


# shape: (lean aft per height, top dome fraction, front slope, nose taper)
COWL_STYLE = {"classic": (0.10, 0.28, 0.10, 0.14), "rounded": (0.16, 0.38, 0.14, 0.18), "sculpted": (0.20, 0.32, 0.2, 0.2),
              "racing": (0.26, 0.4, 0.24, 0.22), "boxy": (0.04, 0.16, 0.04, 0.08), "tall": (0.18, 0.3, 0.18, 0.2)}


def _cowling_mesh(name, shape, scale, mat):
    """Engine hood: egg-shaped sections lofted up from the parting line, leaning aft, with a domed top
    and a front face that slopes back (the way real outboard hoods look from the side)."""
    l, w, h = [c * scale for c in COWL_SIZE[shape]]
    lean, dome, fslope, nose = COWL_STYLE.get(shape, COWL_STYLE["classic"])
    bm = bmesh.new()
    rings = []
    steps = 22
    for i in range(steps + 1):
        f = i / steps
        # waist just above the parting line, fullest at ~30%, then rounding over into the dome
        bulge = 1.0 + 0.05 * math.sin(math.pi * min(f / 0.6, 1.0))
        top = f > 1 - dome and math.sqrt(max(1 - ((f - (1 - dome)) / dome) ** 2, 0.0)) or 1.0
        lf = bulge * (0.35 + 0.65 * top) * (1 - fslope * f * 0.5)
        wf = bulge * (0.3 + 0.7 * top)
        xs = -lean * l * f ** 1.3 - fslope * l * 0.25 * f
        rings.append([bm.verts.new(p) for p in _egg_pts(xs, l * lf, w * wf, f * h, nose=nose)])
    for a, b2 in zip(rings, rings[1:]):
        n = len(a)
        for k in range(n):
            bm.faces.new((a[k], a[(k + 1) % n], b2[(k + 1) % n], b2[k]))
    c = sum((v.co for v in rings[-1]), Vector()) / len(rings[-1])
    top_v = bm.verts.new((c.x, 0, h + 0.01 * scale))
    n = len(rings[-1])
    for k in range(n):
        bm.faces.new((rings[-1][k], rings[-1][(k + 1) % n], top_v))
    bm.faces.new(rings[0][::-1])
    bmesh.ops.recalc_face_normals(bm, faces=bm.faces)
    ob = _obj(name, bm, [mat])
    for f in ob.data.polygons:
        f.use_smooth = True
    return ob, (l, w, h)


def _foil_pts(x_le, chord, thick, z, n=24, y0=0.0):
    pts = []
    for k in range(n):
        a = 2 * math.pi * k / n
        u = (1 - math.cos(a)) / 2
        yt = 5 * thick * (0.2969 * math.sqrt(u) - 0.126 * u - 0.3516 * u ** 2 + 0.2843 * u ** 3 - 0.1036 * u ** 4) * chord
        pts.append((x_le - u * chord, y0 + (yt if a < math.pi else -yt), z))
    return pts


def _foil_ring(bm, x_le, chord, thick, z, n=24, y0=0.0):
    """One NACA-style section (rounded leading edge at x_le, facing +X; sharp-ish trailing edge aft) at height z."""
    ring = []
    for k in range(n):
        a = 2 * math.pi * k / n
        u = (1 - math.cos(a)) / 2          # 0 at the leading edge .. 1 at the trailing edge
        yt = 5 * thick * (0.2969 * math.sqrt(u) - 0.126 * u - 0.3516 * u ** 2 + 0.2843 * u ** 3 - 0.1036 * u ** 4) * chord
        ring.append(bm.verts.new((x_le - u * chord, y0 + (yt if a < math.pi else -yt), z)))
    return ring


def _loft(name, rings_fn, count, mat, cap=True, subsurf=1):
    bm = bmesh.new()
    rings = [rings_fn(bm, i) for i in range(count)]
    for a, b in zip(rings, rings[1:]):
        n = len(a)
        for k in range(n):
            bm.faces.new((a[k], a[(k + 1) % n], b[(k + 1) % n], b[k]))
    if cap:
        bm.faces.new(list(reversed(rings[0])))
        bm.faces.new(rings[-1])
    bmesh.ops.recalc_face_normals(bm, faces=bm.faces)
    me = bpy.data.meshes.new(name)
    bm.to_mesh(me)
    bm.free()
    for f in me.polygons:
        f.use_smooth = True
    ob = _link(bpy.data.objects.new(name, me))
    me.materials.append(mat)
    if subsurf:
        m = ob.modifiers.new("Sub", "SUBSURF")
        m.levels = m.render_levels = subsurf
    return ob


def _foil_strut(name, stations, mat, n=24):
    """Vertical foil lofted through stations [(z, x_le, chord, thickness), ...] bottom to top."""
    return _loft(name, lambda bm, i: _foil_ring(bm, stations[i][1], stations[i][2], stations[i][3], stations[i][0], n), len(stations), mat)


def _torpedo(name, x_nose, length, z, r, mat, n=24, m=14):
    """Gearcase torpedo: bullet nose, full body, tapering to the prop hub (open aft end hidden by the hub)."""
    def ring(bm, i):
        u = i / (m - 1)
        prof = math.sqrt(max(1 - ((0.3 - u) / 0.3) ** 2, 0.0)) if u < 0.3 else 1 - 0.38 * ((u - 0.3) / 0.7) ** 1.6
        rr = max(r * prof, r * 0.04)
        x = x_nose - u * length
        return [bm.verts.new((x, rr * math.cos(2 * math.pi * k / n), z + rr * 1.05 * math.sin(2 * math.pi * k / n))) for k in range(n)]
    return _loft(name, ring, m, mat)


def outboard(name, brand, hp, brand_mats, prop_cfg, out_dir, shaft_len=0.635, shape=None):
    """Outboard engine; origin at the transom mounting bolt line (top of bracket, the trim/tilt pivot). Faces +X (bow)."""
    cfg = dict(BRANDS[brand])
    if shape:
        cfg["shape"] = shape
    s = max(0.8, min((hp / 300) ** 0.33, 1.35))
    root = _link(bpy.data.objects.new(name, None))
    paint = brand_mats["paint"]
    # transom bracket (stainless)
    # clamp bracket: two side plates either side of the swivel tube, tilt tube across the top
    for side in (1, -1):
        rounded_box(name + f"_BracketPlate{side}", (0.16, 0.022, 0.34), brand_mats["stainless"], 0.01, 2, (-0.06, side * 0.11 * s, -0.11)).parent = root
    bpy.ops.mesh.primitive_cylinder_add(radius=0.03, depth=0.26 * s, vertices=20, location=(-0.04, 0, 0.02), rotation=(math.pi / 2, 0, 0))
    tube = bpy.context.active_object
    tube.name = name + "_TiltTube"
    tube.data.materials.append(brand_mats["stainless"])
    bpy.ops.object.shade_smooth()
    tube.parent = root
    bpy.ops.mesh.primitive_cylinder_add(radius=0.05 * s, depth=0.36, vertices=24, location=(-0.13 * s, 0, -0.12))
    sw = bpy.context.active_object
    sw.name = name + "_Swivel"
    sw.data.materials.append(brand_mats.get("paint"))
    bpy.ops.object.shade_smooth()
    sw.parent = root
    # cowling: lower chaps + upper cowl
    cx = -0.4 * s
    cowl, (cl, cw, ch) = _cowling_mesh(name + "_Cowl", cfg["shape"], s, paint)
    # lower cowl (chaps): flows from the hood's base section down and in to the streamlined leg
    nose = COWL_STYLE.get(cfg["shape"], COWL_STYLE["classic"])[3]
    def chaps_ring(bm, i):
        u = i / 8                                   # 0 at the parting line .. 1 at the leg
        e = u * u * (3 - 2 * u)
        top = _egg_pts(cx, cl * 1.02, cw * 1.02, 0.16, 32, nose=nose)
        bot = [(p.x, p.y, p.z) for p in [Vector(q) for q in _foil_pts(cx + 0.18 * s, 0.46 * s, 0.3, -0.05, 32)]]
        z = 0.16 - u * 0.21
        return [bm.verts.new((a[0] + (b[0] - a[0]) * e, a[1] + (b[1] - a[1]) * e, z)) for a, b in zip(top, bot)]
    _loft(name + "_Chaps", chaps_ring, 9, paint, cap=True, subsurf=1).parent = root
    cowl.location = (cx, 0, 0.16)
    cowl.parent = root
    # decals both sides
    path = decal_texture(brand, hp, out_dir)
    dm = _decal_material(path, f"M_Decal_{brand}_{hp}")
    for side in (1, -1):
        bpy.ops.mesh.primitive_plane_add(size=1)
        pl = bpy.context.active_object
        pl.scale = (cl * 0.8 * (-1 if side > 0 else 1), cl * 0.2, 1)
        pl.rotation_euler = (math.radians(90) * side, 0, 0)
        pl.location = (cx - 0.02 * s, side * (cw / 2 * 0.97 + 0.004), 0.16 + ch * 0.42)
        pl.location.y = side * (cw / 2 * 1.08 + 0.02)
        bpy.ops.object.transform_apply(location=False, rotation=False, scale=True)  # keep rotation: the wrap projects along the local normal
        bpy.ops.object.mode_set(mode="EDIT")
        bpy.ops.mesh.subdivide(number_cuts=12)
        bpy.ops.object.mode_set(mode="OBJECT")
        wrap = pl.modifiers.new("Wrap", "SHRINKWRAP")   # lie on the curved hood
        wrap.target = cowl
        wrap.wrap_method = "PROJECT"
        wrap.use_project_z = True
        wrap.use_negative_direction = True
        wrap.use_positive_direction = True
        wrap.offset = 0.003
        pl.data.materials.append(dm)
        pl.parent = root
    bpy.ops.mesh.primitive_plane_add(size=1)
    bdg = bpy.context.active_object
    bdg.name = name + "_Badge"
    bdg.scale = (min(cl, cw) * 0.32, min(cl, cw) * 0.32, 1)
    bdg.location = (cx - cl * 0.22, 0, 0.16 + ch + 0.006)
    bdg.data.materials.append(_decal_material(badge_texture(brand, out_dir), f"M_Badge_{brand}"))
    bdg.parent = root
    # accent band round the chaps
    _loft(name + "_ChapsBand", lambda bm, i: [bm.verts.new(p) for p in _egg_pts(cx, cl * 1.035, cw * 1.035, 0.12 + 0.022 * i, 32, nose=nose)], 2,
          brand_mats.get("accent", brand_mats["stainless"]), subsurf=0).parent = root
    # parting line between cowl and chaps (dark rubber seal band) and rear intake vents
    _loft(name + "_Seal", lambda bm, i: [bm.verts.new(p) for p in _egg_pts(cx, cl * 1.03, cw * 1.03, 0.152 + 0.016 * i, 32, nose=nose)], 2,
          brand_mats.get("dark", brand_mats["prop"]), subsurf=0).parent = root
    # midsection / driveshaft housing: streamlined foil, chord tapering toward the plate, leading edge raked
    mid_top, plate_z = -0.02, -(shaft_len + 0.05)
    H = mid_top - plate_z
    st = []
    for k in range(7):
        u = k / 6                                  # 0 at the plate .. 1 under the chaps
        chord = (0.30 + 0.16 * u ** 1.5) * s
        st.append((plate_z + u * H, cx + 0.12 * s + 0.04 * s * u, chord, 0.30 - 0.06 * u))
    _foil_strut(name + "_Mid", st, paint).parent = root
    # exhaust relief outlet and water pickup on the midsection
    for side in (1, -1):
        rounded_box(name + f"_Relief{side}", (0.05 * s, 0.004, 0.02 * s), brand_mats.get("dark", brand_mats["prop"]), 0.004, 2,
                    (cx - 0.08 * s, side * 0.045 * s, mid_top - 0.12)).parent = root
    # anti-ventilation (cavitation) plate: foil-shaped plan, with the trim tab / anode under it aft
    plate = _loft(name + "_Plate", lambda bm, i: _foil_ring(bm, cx + 0.16 * s, 0.5 * s, 0.75, plate_z + (0.006 if i else -0.006), 32), 2, paint, subsurf=0)
    plate.parent = root
    rounded_box(name + "_TrimTab", (0.09 * s, 0.03 * s, 0.03 * s), brand_mats["stainless"], 0.01, 2, (cx - 0.24 * s, 0, plate_z - 0.025)).parent = root
    # gearcase: foil strut down to a bullet torpedo, then the skeg
    tz = plate_z - 0.15 * s
    gst = [(tz, cx + 0.2 * s, 0.4 * s, 0.22), (plate_z - 0.005, cx + 0.15 * s, 0.38 * s, 0.24)]
    _foil_strut(name + "_Strut", gst, paint).parent = root
    _torpedo(name + "_Torpedo", cx + 0.23 * s, 0.42 * s, tz, 0.068 * s, paint).parent = root
    _foil_strut(name + "_Skeg", [(tz - 0.2 * s, cx - 0.02 * s, 0.13 * s, 0.14), (tz - 0.03 * s, cx + 0.12 * s, 0.3 * s, 0.16)], paint).parent = root
    # water intake grilles on the gearcase sides
    for side in (1, -1):
        for k in range(3):
            rounded_box(name + f"_Intake{side}_{k}", (0.03 * s, 0.003, 0.006), brand_mats.get("dark", brand_mats["prop"]), 0.002, 1,
                        (cx + 0.12 * s, side * 0.03 * s, tz + 0.05 * s + k * 0.012)).parent = root
    # propeller
    d_in, p_in, nb, rot = prop_cfg
    pr = propeller(name + "_Prop", d_in, p_in, nb, brand_mats["prop"], rotation=rot)
    pr.location = (cx - 0.22 * s, 0, tz)
    pr.parent = root
    # steering arm & trim rams
    for side in (1, -1):
        # inside the clamp bracket (plates at +-0.11 s, 0.022 thick): ram surface 6 mm clear of the plate's inner face
        bpy.ops.mesh.primitive_cylinder_add(radius=0.025, depth=0.28, vertices=16, location=(-0.03, side * (0.11 * s - 0.042), -0.25), rotation=(0, math.radians(15), 0))
        ram = bpy.context.active_object
        ram.data.materials.append(brand_mats["stainless"])
        bpy.ops.object.shade_smooth()
        ram.parent = root
    # rigging: corrugated rigging hose from the front of the cowl into the boat over the transom, carrying the
    # control cables, battery cables, fuel line and engine harness; plus the hydraulic steering lines from the ram
    from mathutils import Vector as _V
    dark = brand_mats.get("dark", brand_mats["prop"])
    front = cx + cl * 0.48
    hose = [_V((front, 0.05 * s, 0.16 + ch * 0.22)), _V((front + 0.12, 0.07 * s, 0.24 + ch * 0.2)), _V((0.08, 0.08 * s, 0.38)), _V((0.34, 0.08 * s, 0.44))]
    smooth_tube(name + "_RiggingHose", hose, 0.024 * s, dark).parent = root
    # corrugations: thin rings along the hose
    for k in range(1, 24):
        u = k / 24
        segf = u * (len(hose) - 1)
        i0 = min(int(segf), len(hose) - 2)
        f = segf - i0
        pnt = hose[i0].lerp(hose[i0 + 1], f)
        d = (hose[i0 + 1] - hose[i0]).normalized()
        bpy.ops.mesh.primitive_torus_add(major_radius=0.024 * s, minor_radius=0.0035 * s, major_segments=16, minor_segments=6, location=pnt)
        ring = bpy.context.active_object
        ring.rotation_euler = d.to_track_quat("Z", "Y").to_euler()
        ring.data.materials.append(dark)
        ring.parent = root
    # rubber boot where the hose enters the cowl, and the grommet at the transom
    for k, (pnt, rr) in enumerate(((hose[0], 0.04 * s), (hose[2], 0.036 * s))):
        bpy.ops.mesh.primitive_cylinder_add(radius=rr, depth=0.05, vertices=20, location=pnt)
        boot = bpy.context.active_object
        boot.rotation_euler = (hose[min(k * 2 + 1, 3)] - pnt).normalized().to_track_quat("Z", "Y").to_euler()
        boot.data.materials.append(dark)
        bpy.ops.object.shade_smooth()
        boot.parent = root
    # loose wires bundled beside the hose (red battery positive, black negative, yellow trim, grey harness) with zip ties
    # they run along the hose's underside and go into the transom grommet with it (before, they ran on past the
    # grommet beside the hose and cut through its boot and the transom)
    for j, colname in enumerate(("wire_red", "wire_black", "wire_yellow", "wire_grey")):
        m = brand_mats.get(colname) or _wire_mat(colname)
        off = _V((0.0, (-0.012 + 0.008 * j) * s, -0.024 * s - 0.006))
        pts = [hose[1] + off, hose[1].lerp(hose[2], 0.55) + off, hose[2] + off * 0.25]
        smooth_tube(name + f"_Wire{j}", pts, 0.0045, m).parent = root
    for k in range(3):
        pnt = hose[1].lerp(hose[2], 0.15 + 0.3 * k) + _V((0, 0, -0.012 * s))
        bpy.ops.mesh.primitive_torus_add(major_radius=0.022 * s, minor_radius=0.002, major_segments=12, minor_segments=4, location=pnt)
        tie = bpy.context.active_object
        tie.rotation_euler = (hose[2] - hose[1]).normalized().to_track_quat("Z", "Y").to_euler()
        tie.data.materials.append(dark)
        tie.parent = root
    # hydraulic steering lines from the ram ends up over the transom
    for side in (1, -1):
        # from the ram's top end (x +0.006, z -0.115), up inside the bracket plates and clear of the tilt tube, above
        # the bracket top (the transom top, z 0.06) and only then forward over it into the boat; they used to start
        # inside the bracket plate and run forward through the transom below its top
        smooth_tube(name + f"_HydLine{side}", [_V((0.006, side * (0.11 * s - 0.042), -0.115)), _V((0.012, side * 0.08 * s, 0.0)),
                                               _V((0.02, side * 0.085 * s, 0.13)), _V((0.12, side * 0.08 * s, 0.26)),
                                               _V((0.34, side * 0.06 * s, 0.42))],
                    0.006, dark).parent = root
    return root


def _wire_mat(colname):
    """Glossy PVC wire insulation colours."""
    if colname in bpy.data.materials:
        return bpy.data.materials[colname]
    rgb = {"wire_red": (0.6, 0.02, 0.02), "wire_black": (0.01, 0.01, 0.01), "wire_yellow": (0.7, 0.55, 0.02), "wire_grey": (0.3, 0.3, 0.3)}[colname]
    m = bpy.data.materials.new(colname)
    m.use_nodes = True
    b = m.node_tree.nodes["Principled BSDF"]
    b.inputs["Base Color"].default_value = (*rgb, 1)
    b.inputs["Roughness"].default_value = 0.35
    return m
