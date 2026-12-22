"""Hull generator (v2): hull drawn from keel, chine and sheer lines like a real planing-hull lines plan, then lofts its cross-sections into a subdivision-surface mesh.

Units: metres, Blender axes X forward, Y left (Blender is right-handed), Z up.
The FBX exporter converts to Unreal (X forward, Y right, Z up, cm).
"""
import math
import bmesh
import bpy


def smoothstep(a, b, x):
    if x <= a:
        return 0.0
    if x >= b:
        return 1.0
    f = (x - a) / (b - a)
    return f * f * (3 - 2 * f)


class HullSpec:
    def __init__(self, length, beam, height, deadrise=20.0, taper_start=0.42, cockpit=(0.05, 0.6),
                 cockpit_depth=0.45, sheer_rise=0.14, strakes=2, rake=0.13, transom_dead=None,
                 draft=None, boot_stripe=0.09, waterline_rise=0.06, flare=0.22, transom_rake_deg=12.0,
                 sheer_round=0.06, deck_crown=0.02, bow_power=0.75, keel_lift_start=0.55, keel_lift=0.6):
        self.L, self.B, self.H = length, beam, height
        self.deadrise = deadrise
        self.taper_start = taper_start
        self.cockpit = cockpit
        self.cockpit_depth = cockpit_depth
        self.sheer_rise = sheer_rise
        self.strakes = strakes
        self.rake = rake
        # design waterline: height above the keel at the transom (m); rises slightly toward the bow (static trim)
        self.draft = draft if draft is not None else min(0.32 * height, 0.12 + 0.045 * length)
        self.boot_stripe = boot_stripe
        self.flare = flare
        self.transom_rake = math.tan(math.radians(transom_rake_deg))
        self.waterline_rise = waterline_rise
        self.sheer_round = sheer_round          # radius of the rounded hull-to-deck shoulder (m)
        self.deck_crown = deck_crown            # foredeck camber, fraction of the beam
        self.bow_power = bow_power              # higher = finer, sharper entry
        self.keel_lift_start = keel_lift_start  # where the forefoot starts to rise (fraction from the stern)
        self.keel_lift = keel_lift

    def waterline_z(self, t):
        return self.keel_z(0.0) + self.draft + self.waterline_rise * t

    # --- longitudinal shape -------------------------------------------------
    def x(self, t):
        return -self.L / 2 + t * self.L

    def half_beam(self, t):
        b = self.B / 2
        if t > self.taper_start:
            u = min((t - self.taper_start) / (1 - self.taper_start), 1.0)
            b *= max(math.cos(u * math.pi / 2), 0.0) ** self.bow_power
        b *= 0.88 + 0.12 * smoothstep(0, 0.3, t)   # stern tucks in a little: no slab-sided box transom
        return max(b, 0.0)

    def keel_z(self, t):
        return -self.H / 2 + self.H * self.keel_lift * smoothstep(self.keel_lift_start, 1, t) ** 1.6

    def sheer_z(self, t):
        # rising sheer toward the bow with a gentle 'spring' (low point ~40% aft of the bow)
        spring = 0.025 * self.H * math.sin(math.pi * min(t / 0.75, 1.0))
        return self.H / 2 + self.H * self.sheer_rise * t ** 2.2 - spring

    # --- hull lines (how a planing hull is drawn: keel, chine and sheer lines, then sections between them) ---
    def chine_y(self, t):
        """Chine half-breadth. Parallel aft, then sweeps in to meet the stem just above the waterline."""
        b = self.half_beam(t)
        aft = (0.86 - 0.06 * smoothstep(0.3, 0.6, t)) * b                     # flare grows forward
        return aft * (1.0 - smoothstep(0.78, 0.985, t) ** 1.25)

    def chine_z(self, t):
        """Chine height. Low and straight aft (the planing surface), then sweeping up toward the stem,
        ending around 40% of the bow's depth: the chine line seen on the topsides."""
        zk = self.keel_z(t)
        bc = self.chine_y(t)
        aft = zk + bc * math.tan(math.radians(self.deadrise))
        stem_top = self.keel_z(1.0) + 0.42 * (self.sheer_z(1.0) - self.keel_z(1.0))
        z = aft + (stem_top - aft) * smoothstep(0.45, 1.0, t) ** 1.5
        return min(max(z, zk + 0.01), self.sheer_z(t) - 0.15 * self.H)

    def deadrise_at(self, t):
        bc = self.chine_y(t)
        if bc < 1e-3:
            return 60.0
        return math.degrees(math.atan2(self.chine_z(t) - self.keel_z(t), bc))

    def flare_power(self, t):
        """Topside flare: near-vertical topsides aft, increasingly flared (convex) toward the bow."""
        return 1.0 + self.flare * 6.0 * smoothstep(0.35, 1.0, t) ** 1.2

    def inner_half_width(self, t, z, wall=0.07):
        """Clear half-width inside the hull at station t and height z (outer skin minus the moulding thickness):
        the most a part at that height may reach out to without showing through the topsides or the bottom."""
        t = min(max(t, 0.0), 0.995)
        pts, hard = self.section(t)
        outer = pts[:hard[-3] + 1]
        if z >= outer[-1][1]:
            return max(self.gunwale_y(t), 0.0)
        w = 0.0
        for a, b in zip(outer, outer[1:]):
            if (a[1] - z) * (b[1] - z) <= 0 and a[1] != b[1]:
                w = a[0] + (b[0] - a[0]) * (z - a[1]) / (b[1] - a[1])
        return max(w - wall, 0.0)

    def cockpit_window(self, t):
        a, e = self.cockpit
        if e <= a:
            return 0.0
        return smoothstep(a, a + 0.05, t) * (1 - smoothstep(e - 0.05, e, t))

    def sole_z(self, t):
        max_depth = max(self.sheer_z(t) - self.keel_z(t) - self.H * 0.18, 0)
        return self.sheer_z(t) - min(self.H * self.cockpit_depth * self.cockpit_window(t), max_depth)

    def gunwale_y(self, t):
        w = min(max(self.B * 0.07, 0.10), 0.30)
        return max(self.half_beam(t) - w, 0.0)

    # --- cross section ---------------------------------------------------------
    def section(self, t):
        """Starboard-half profile from the keel, round the outside and over the gunwale, into the cockpit.
        Returns list of (y, z, x) and the indices of hard edges (creased)."""
        xc = self.x(t)
        b = self.half_beam(t)
        zk = self.keel_z(t)
        zs = self.sheer_z(t)
        bc = self.chine_y(t)
        zc = self.chine_z(t)
        tan_d = (zc - zk) / max(bc, 1e-4)
        # warped bottom: straight (monohedron) aft, convex forward so the bow sections are fuller than a plain V
        convex = 0.3 * smoothstep(0.5, 1.0, t)
        rake = self.L * self.rake * smoothstep(0.6, 1.0, t) ** 1.4

        tr_w = max(0.0, 1.0 - t / 0.04)

        def xr(z):
            # raked stem at the bow; raked transom at the stern (top of the transom further forward)
            x = xc - rake * min(max((zs - z) / max(zs - zk, 0.01), 0), 1)
            return x + (z - zk) * self.transom_rake * tr_w

        pts, hard = [], []
        # bottom with lifting strakes (each strake = small step)
        n_bottom = 2 + 2 * self.strakes
        for k in range(n_bottom + 1):
            f = k / n_bottom
            y = f * bc
            z = zk + (zc - zk) * (f - convex * f * (1.0 - f))
            pts.append((y, min(z, zc), xr(z)))
            if 0 < k < n_bottom and k % 2 == 0:
                # strake: tiny flat ledge
                pts.append((y + 0.012 * min(bc / max(0.5 * self.half_beam(0.5), 1e-3), 1.0), min(z, zc), xr(z)))
                hard += [len(pts) - 2, len(pts) - 1]
        # reversed chine flat
        hard.append(len(pts) - 1)
        # chine flat (spray rail): full width aft, fading out where the chine runs into the stem
        cw = 0.035 * self.B * min(bc / max(0.5 * self.half_beam(0.5), 1e-3), 1.0) ** 1.5
        pts.append((bc + cw, zc - 0.004, xr(zc)))
        hard.append(len(pts) - 1)
        # topsides with slight flare
        gy = self.gunwale_y(t)
        r = max(min(self.sheer_round, (b - gy) * 0.6, (zs - zc) * 0.3), 0.0)
        flat = bc + cw
        fp = self.flare_power(t)
        for k in range(1, 6):
            f = k / 5
            y = flat + max(b - flat, 0.0) * (1 - (1 - f) ** fp)    # convex flare that rolls out toward the sheer
            z = zc + (zs - r - zc) * f
            pts.append((y, z, xr(z)))
        # rounded shoulder from the topsides over onto the deck (no knife-edge box corner)
        for a in (0.5, 1.0):
            ang = a * math.pi / 2
            y = b - r + r * math.cos(ang)
            z = zs - r + r * math.sin(ang)
            pts.append((y, z, xr(z)))
        hard.append(len(pts) - 1)  # sheer (top of the shoulder)
        # gunwale cap and inner wall
        sole = self.sole_z(t)
        pts.append((gy, zs + 0.01, xr(zs) if tr_w > 0 else xc))
        hard.append(len(pts) - 1)
        pts.append((gy, sole + (zs - sole) * 0.02, xr(sole) if tr_w > 0 else xc))
        hard.append(len(pts) - 1)
        crown = self.B * self.deck_crown * (1 - self.cockpit_window(t))
        pts.append((gy * 0.5, sole + crown * 0.75, xr(sole) if tr_w > 0 else xc))   # cambered deck, not a tent
        pts.append((0.0, sole + crown, xr(sole) if tr_w > 0 else xc))
        return pts, hard


def _insert_levels(pts, outer_count, levels):
    """Insert exactly one point per z level on the outer hull polyline (keel -> sheer), keeping every
    station's vertex count identical so lofted faces never twist. Where a level is not crossed
    (e.g. the waterline below the raised forefoot), a duplicate point is placed at the matching end."""
    outer = list(pts[:outer_count])
    for z in sorted(levels):
        placed = False
        for i in range(len(outer) - 1):
            p, q = outer[i], outer[i + 1]
            if (p[1] - z) * (q[1] - z) < 0 or p[1] == z:
                u = 0.0 if q[1] == p[1] else (z - p[1]) / (q[1] - p[1])
                outer.insert(i + 1, (p[0] + (q[0] - p[0]) * u, z, p[2] + (q[2] - p[2]) * u))
                placed = True
                break
        if not placed:
            if z < outer[0][1]:
                outer.insert(1, outer[0])
            else:
                outer.insert(len(outer) - 1, outer[-1])
    return outer + list(pts[outer_count:]), len(outer)


def build_hull(spec, name="Hull", stations=72):
    """Hull object with material slots: 0 Topsides, 1 Antifouling (below waterline), 2 Deck, 3 Boot stripe.
    Every station has exact vertices at the waterline and the top of the boot stripe, so the
    antifouling line is perfectly straight and level like a real painted waterline."""
    me = bpy.data.meshes.new(name)
    ob = bpy.data.objects.new(name, me)
    bpy.context.scene.collection.objects.link(ob)
    bm = bmesh.new()

    ts = [0.0] + [((i / (stations - 1)) ** 0.9) * 0.997 for i in range(1, stations)]
    raw = []
    for t in ts:
        pts, hard = spec.section(t)
        sheer_i = hard[-3]
        wl = spec.waterline_z(t)
        pts2, n_outer = _insert_levels(pts, sheer_i + 1, [wl, wl + spec.boot_stripe])
        raw.append((t, pts2, n_outer, [p for i, p in enumerate(pts) if i in set(hard)]))
    assert len(set(len(r[1]) for r in raw)) == 1, "stations differ in vertex count"
    rings = []
    meta = []
    for (t, pts2, n_outer, hard_pts) in raw:
        rings.append([bm.verts.new((x, y, z)) for (y, z, x) in pts2])
        meta.append((t, n_outer, set(hard_pts), pts2))
    bm.verts.ensure_lookup_table()

    crease = bm.edges.layers.float.new("crease_edge")
    n = len(rings[0])
    for i in range(len(rings) - 1):
        a, b = rings[i], rings[i + 1]
        t0, n_outer0, _, pts0 = meta[i]
        wl = spec.waterline_z(t0)
        for k in range(n - 1):
            try:
                f = bm.faces.new((a[k], a[k + 1], b[k + 1], b[k]))
            except ValueError:
                continue
            if k < n_outer0 - 1:
                zmid = (pts0[k][1] + pts0[k + 1][1]) / 2
                if zmid < wl:
                    f.material_index = 1
                elif zmid < wl + spec.boot_stripe:
                    f.material_index = 3
                else:
                    f.material_index = 0
            else:
                f.material_index = 2
            f.smooth = True
    tr = rings[0]
    try:
        bm.faces.new(tr[:]).material_index = 0
    except ValueError:
        pass
    bm.edges.ensure_lookup_table()

    # crease chines, strakes, sheer, gunwale and the transom; also the paint lines
    for i in range(len(rings) - 1):
        _, _, hard_pts, pts0 = meta[i]
        wl = spec.waterline_z(meta[i][0])
        for k, p in enumerate(pts0):
            is_paint_line = abs(p[1] - wl) < 1e-6 or abs(p[1] - (wl + spec.boot_stripe)) < 1e-6
            if p in hard_pts or is_paint_line:
                e = bm.edges.get((rings[i][k], rings[i + 1][k]))
                if e:
                    e[crease] = 1.0 if p in hard_pts else 0.6
    # transom edge: crisp along the bottom, softly radiused round the topsides corners (moulded GRP, not plywood)
    n_out0 = meta[0][1]
    zc0 = min(p[1] for p in meta[0][3][:n_out0]) + (spec.sheer_z(0.0) - spec.keel_z(0.0)) * 0.3
    for k in range(n - 1):
        e = bm.edges.get((tr[k], tr[k + 1]))
        if e:
            e[crease] = 1.0 if (k >= n_out0 - 1 or meta[0][3][k][1] < zc0) else 0.35

    bmesh.ops.remove_doubles(bm, verts=bm.verts, dist=1e-5)
    bmesh.ops.recalc_face_normals(bm, faces=bm.faces)
    # The half-hull is an open surface, so the automatic recalculation can leave the deck/cockpit facing down
    # (seen in game as a see-through floor). Force outside faces outward and deck faces up / inboard.
    flip = []
    for f in bm.faces:
        n = f.normal
        if abs(n.x) > 0.7:
            continue
        score = (n.z - n.y) if f.material_index == 2 else (n.y - n.z)
        if score < 0:
            flip.append(f)
    if flip:
        bmesh.ops.reverse_faces(bm, faces=flip)
    bm.to_mesh(me)
    bm.free()

    mir = ob.modifiers.new("Mirror", "MIRROR")
    mir.use_axis = (False, True, False)
    mir.use_clip = True
    mir.use_mirror_merge = True
    mir.merge_threshold = 0.003
    sub = ob.modifiers.new("Subdivision", "SUBSURF")
    sub.levels = 2
    sub.render_levels = 2
    return ob
