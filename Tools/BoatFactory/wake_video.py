"""Render a short chase-camera video of a boat on plane with its wake (Cycles).

Wake model (boat frame, boat moving +x at U m/s):
  * Kelvin pattern: transverse waves (k = g/U^2) inside the wedge plus divergent chevron waves along the arms.
    Planing hulls at high Froude number show a narrower wake angle than the 19.47 deg displacement limit
    (measured ~ 1/Fr), so the arm angle depends on speed.
  * stern 'hole' + rooster tail hump right behind the transom, prop wash (aerated white water) widening aft
  * bow/side spray sheets along the chines, foam on the breaking crests of the divergent waves
  * ambient sea: sum of directional Gerstner-like waves in world space so the sea scrolls past the boat
Usage: python wake_video.py OUT_DIR [frames] [samples] [res_x]
"""
import math
import os
import sys

import bpy
import numpy as np

sys.path.insert(0, os.path.dirname(__file__))
import boats  # noqa: E402
import render_preview as R  # noqa: E402

G = 9.81
U = 16.0              # m/s (~31 kn)
X_TRANSOM = -4.1
BEAM = 2.7
FPS = 24

SEA = [  # (amplitude m, wavelength m, direction deg, phase)
    (0.16, 22.0, 200, 0.0), (0.10, 13.0, 230, 1.3), (0.07, 8.5, 170, 2.1), (0.045, 5.0, 250, 0.4),
    (0.03, 3.1, 190, 4.0), (0.02, 2.2, 215, 5.2),
]


def sea_height(X, Y, t):
    z = np.zeros_like(X)
    dx = np.zeros_like(X)
    for a, lam, d, ph in SEA:
        k = 2 * math.pi / lam
        w = math.sqrt(G * k)
        c, s = math.cos(math.radians(d)), math.sin(math.radians(d))
        th = k * (X * c + Y * s) - w * t + ph
        z += a * np.cos(th)
        dx += a * k * np.sin(th)   # slope magnitude proxy for whitecaps
    return z, np.abs(dx)


def wake(xb, yb, rng_noise):
    """Wake height and foam in boat frame. xb along boat (+ bow), yb lateral."""
    d = X_TRANSOM - xb                      # distance behind transom
    ay = np.abs(yb)
    behind = d > 0
    dd = np.maximum(d, 0.0)
    Fr = U / math.sqrt(G * 7.9)
    arm = math.radians(min(19.47, 19.47 * 1.0 / max(Fr * 0.55, 1.0)))   # narrower at planing speed
    wedge = dd * math.tan(arm) + BEAM / 2
    kt = G / U ** 2
    decay = 1.0 / np.sqrt(1 + dd / 6.0)
    # transverse waves inside the wedge (weak for planing boats)
    trans = 0.06 * np.cos(kt * dd) * np.exp(-(ay / (wedge + 1e-3)) ** 4) * decay * behind
    # divergent chevrons along the arms
    s = (ay - wedge)
    band = np.exp(-(s / (0.6 + 0.07 * dd)) ** 2)
    kd = kt * 4.5
    phase = kd * (dd * 0.55 + ay * 1.6)
    crest = np.cos(phase + 0.35 * np.sin(phase))          # sharper crests, flatter troughs
    div = 0.5 * band * crest * decay * behind
    # stern hole and rooster hump, prop wash
    hole = -0.35 * np.exp(-(dd / 2.0) ** 2) * np.exp(-(ay / (BEAM * 0.45)) ** 2) * behind
    hump = 0.32 * np.exp(-((dd - 6.0) / 3.0) ** 2) * np.exp(-(ay / (BEAM * 0.35 + 0.03 * dd)) ** 2) * behind
    wash_w = BEAM * 0.5 + 0.06 * dd
    wash = np.exp(-(ay / wash_w) ** 2) * np.exp(-dd / 70.0) * behind
    turb = 0.05 * rng_noise * wash
    # bow wave sheets along the hull sides (ahead of transom)
    along = (xb > X_TRANSOM) & (xb < 3.5)
    side = 0.18 * np.exp(-((ay - (BEAM / 2 + 0.35)) / 0.35) ** 2) * along * np.clip((xb - X_TRANSOM) / 2, 0, 1) \
        * np.clip((3.5 - xb) / 2.0, 0, 1)
    inside = (ay < BEAM / 2 - 0.05) & (xb > X_TRANSOM) & (xb < 4.4)
    h = trans + div + hole + hump + turb + side
    h = np.where(inside, -0.35, h)           # water under the hull pushed down (hidden by hull)
    foam = np.clip(wash * (0.55 + 0.55 * rng_noise) * np.exp(-(ay / (wash_w * 0.9)) ** 2) * (1 + 1.2 * np.exp(-dd / 14.0)), 0, 1)
    foam = np.maximum(foam, np.clip(band * np.maximum(np.cos(phase), 0) ** 6 * decay * 2.2 * behind, 0, 1) * (0.6 + 0.4 * np.exp(-dd / 25.0)))
    foam = np.maximum(foam, np.clip(side / 0.18, 0, 1) * 0.7)
    foam *= np.clip(1.15 - dd / 140.0, 0, 1)
    return h, foam, wash


def build_water(nx=520, ny=300):
    u = np.linspace(-1, 1, nx)
    xs = np.where(u < 0, -260 * np.abs(u) ** 2.2, 900 * u ** 2.6)       # dense near the boat, far horizon ahead
    xs = np.unique(np.round(xs, 3))
    nx = len(xs)
    v = np.linspace(-1, 1, ny)
    yv = np.sign(v) * np.abs(v) ** 2.2 * 500
    X, Y = np.meshgrid(xs, yv, indexing="ij")
    me = bpy.data.meshes.new("Water")
    verts = np.stack([X.ravel(), Y.ravel(), np.zeros(X.size)], 1)
    faces = []
    for i in range(nx - 1):
        for j in range(ny - 1):
            a = i * ny + j
            faces.append((a, a + ny, a + ny + 1, a + 1))
    me.from_pydata(verts.tolist(), [], faces)
    me.update()
    for p in me.polygons:
        p.use_smooth = True
    attr = me.color_attributes.new("foam", "FLOAT_COLOR", "POINT")
    ob = bpy.data.objects.new("Water", me)
    bpy.context.scene.collection.objects.link(ob)
    ob.data.materials.append(water_material())
    return ob, X, Y, attr


def water_material():
    m = bpy.data.materials.new("SeaFoam")
    m.use_nodes = True
    nt = m.node_tree
    nt.nodes.clear()
    out = nt.nodes.new("ShaderNodeOutputMaterial")
    water = nt.nodes.new("ShaderNodeBsdfPrincipled")
    water.inputs["Base Color"].default_value = (0.004, 0.035, 0.05, 1)
    water.inputs["Roughness"].default_value = 0.03
    water.inputs["IOR"].default_value = 1.333
    try:
        water.inputs["Transmission Weight"].default_value = 0.0
    except KeyError:
        pass
    foam = nt.nodes.new("ShaderNodeBsdfPrincipled")
    foam.inputs["Base Color"].default_value = (0.85, 0.9, 0.92, 1)
    foam.inputs["Roughness"].default_value = 0.55
    try:
        foam.inputs["Subsurface Weight"].default_value = 0.3
    except KeyError:
        pass
    attr = nt.nodes.new("ShaderNodeAttribute")
    attr.attribute_name = "foam"
    noise = nt.nodes.new("ShaderNodeTexNoise")
    noise.inputs["Scale"].default_value = 1.4
    noise.inputs["Detail"].default_value = 12
    noise.inputs["Roughness"].default_value = 0.65
    tc = nt.nodes.new("ShaderNodeTexCoord")
    nt.links.new(tc.outputs["Object"], noise.inputs["Vector"])
    mul = nt.nodes.new("ShaderNodeMath")
    mul.operation = "MULTIPLY"
    nt.links.new(attr.outputs["Fac"], mul.inputs[0])
    nt.links.new(noise.outputs["Fac"], mul.inputs[1])
    ramp = nt.nodes.new("ShaderNodeValToRGB")
    ramp.color_ramp.elements[0].position = 0.3
    ramp.color_ramp.elements[1].position = 0.6
    mul2 = nt.nodes.new("ShaderNodeMath")
    mul2.operation = "MULTIPLY"
    mul2.inputs[1].default_value = 1.6
    nt.links.new(mul.outputs[0], mul2.inputs[0])
    nt.links.new(mul2.outputs[0], ramp.inputs["Fac"])
    mix = nt.nodes.new("ShaderNodeMixShader")
    nt.links.new(ramp.outputs["Color"], mix.inputs["Fac"])
    nt.links.new(water.outputs[0], mix.inputs[1])
    nt.links.new(foam.outputs[0], mix.inputs[2])
    # aerated prop-wash tint (turquoise below the foam) via volume absorption-free trick: emission-free lighter base
    nt.links.new(mix.outputs[0], out.inputs["Surface"])
    return m


def main():
    out_dir = sys.argv[1] if len(sys.argv) > 1 and not sys.argv[1].startswith("-") else "wake_frames"
    frames = int(sys.argv[2]) if len(sys.argv) > 2 else 96
    samples = int(sys.argv[3]) if len(sys.argv) > 3 else 24
    resx = int(sys.argv[4]) if len(sys.argv) > 4 else 1280
    os.makedirs(out_dir, exist_ok=True)
    sc = R.reset_scene()
    sc.render.resolution_x, sc.render.resolution_y = resx, int(resx * 9 / 16)
    sc.cycles.samples = samples
    sc.world.node_tree.nodes["Background"].inputs["Strength"].default_value = 0.25
    spec = boats.center_console(brand="Velocita", decal_dir=os.path.join(out_dir, "decals"), mount="bracket")
    roots = [o for o in sc.objects if o.parent is None and o.type in ("MESH", "EMPTY", "CURVE")]
    rig = bpy.data.objects.new("BoatRig", None)
    sc.collection.objects.link(rig)
    for o in roots:
        o.parent = rig
    # planing attitude: lifted, bow up
    rig.location = (0, 0, -spec.waterline_z(0) + 0.22)
    rig.rotation_euler = (0, math.radians(-3.8), 0)
    water, X, Y, attr = build_water()
    rng = np.random.default_rng(1)
    noise_field = rng.standard_normal(X.shape)
    from scipy.ndimage import gaussian_filter
    noise_field = gaussian_filter(noise_field, 1.2)
    noise_field /= np.abs(noise_field).max()
    cam = R.camera(sc, (-24.0, -11.0, 6.5), (-6.0, 0.0, 0.0), lens=32)
    import wake_sim
    from scipy.ndimage import map_coordinates
    sim = wake_sim.WakeSim(U=U, transom_x=X_TRANSOM, beam=BEAM)
    sim.spin_up(12.0)
    ix = (X - sim.x[0]) / sim.dx
    iy = (Y - sim.y[0]) / sim.dy
    inside = (ix >= 0) & (ix <= len(sim.x) - 1) & (iy >= 0) & (iy <= len(sim.y) - 1)
    for f in range(frames):
        t = f / FPS
        for _ in range(2):
            sim.step(1.0 / (FPS * 2))
        zs, slope = sea_height(X + U * t, Y, t)
        zw = np.where(inside, map_coordinates(sim.eta, [ix, iy], order=1, mode="nearest"), 0.0)
        fm = np.where(inside, map_coordinates(sim.foam, [ix, iy], order=1, mode="nearest"), 0.0)
        hull = (np.abs(Y) < BEAM / 2 - 0.05) & (X > X_TRANSOM) & (X < 4.4)
        Z = np.where(hull, -0.45, zs * (1 - 0.5 * np.clip(fm, 0, 1)) + zw)
        foam = np.clip(fm * 0.9 + np.clip((slope - 0.27) * 4, 0, 0.2), 0, 1)
        co = np.stack([X.ravel(), Y.ravel(), Z.ravel()], 1).astype(np.float32)
        water.data.vertices.foreach_set("co", co.ravel())
        col = np.repeat(foam.ravel()[:, None], 4, 1).astype(np.float32)
        col[:, 3] = 1
        attr.data.foreach_set("color", col.ravel())
        water.data.update()
        # boat rides the sea: heave + pitch/roll from local sea surface
        hz, _ = sea_height(np.array([0.0 + U * t, -3.0 + U * t, 3.0 + U * t]), np.array([0.0, 0.0, 0.0]), t)
        rig.location.z = -spec.waterline_z(0) + 0.22 + hz[0] * 0.6
        rig.rotation_euler = (math.radians(1.2 * math.sin(t * 1.7)), math.radians(-3.8) + (hz[1] - hz[2]) / 6.0 * 0.6, 0)
        cam.location.z = 6.5 + 0.15 * math.sin(t * 1.1)
        sc.render.filepath = os.path.join(out_dir, f"f_{f:04d}.png")
        bpy.ops.render.render(write_still=True)
        print("frame", f, flush=True)


if __name__ == "__main__":
    main()
