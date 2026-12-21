"""Game icon: a hero shot of a centre console at speed on deep blue water (Cycles), then framed with PIL (make_icon.py)."""
import math, os, sys
import bpy
sys.path.insert(0, os.path.join(os.path.dirname(__file__), "..", "BoatFactory"))
import render_preview as R  # noqa: E402
import boats  # noqa: E402

out = sys.argv[1] if len(sys.argv) > 1 else "icon_render.png"
sc = R.reset_scene()
sc.render.resolution_x = sc.render.resolution_y = 1024
sc.cycles.samples = 64
spec = boats.center_console(brand="Tidewell", decal_dir=os.path.join(os.path.dirname(os.path.abspath(out)), "decals"),
                            mount="bracket", paint=(0.0, 0.09, 0.35))
roots = [o for o in sc.objects if o.parent is None and o.type in ("MESH", "EMPTY", "CURVE")]
rig = bpy.data.objects.new("Rig", None)
sc.collection.objects.link(rig)
for o in roots:
    o.parent = rig
rig.location = (0, 0, -spec.waterline_z(0) + 0.22)
rig.rotation_euler = (math.radians(4), math.radians(-4.5), 0)   # bow up, slight bank into a turn
R.add_ocean(sc)
R.camera(sc, (9.5, -8.5, 2.4), (0.5, 0.0, 0.6), lens=30)
sc.render.filepath = out
bpy.ops.render.render(write_still=True)
