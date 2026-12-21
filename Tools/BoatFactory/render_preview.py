"""Studio-on-the-water preview render with Cycles. Usage: python render_preview.py out.png"""
import math
import os
import sys

import bpy

sys.path.insert(0, os.path.dirname(__file__))
import materials as M  # noqa: E402


def reset_scene():
    bpy.ops.wm.read_factory_settings(use_empty=True)
    sc = bpy.context.scene
    sc.render.engine = "CYCLES"
    sc.cycles.device = "CPU"
    sc.cycles.samples = 96
    sc.cycles.use_denoising = True
    sc.render.resolution_x = 1600
    sc.render.resolution_y = 900
    sc.view_settings.view_transform = "AgX"
    try:
        sc.view_settings.look = "AgX - Punchy"
    except TypeError:
        pass
    sc.view_settings.exposure = -0.4
    world = bpy.data.worlds.new("World")
    sc.world = world
    world.use_nodes = True
    nt = world.node_tree
    sky = nt.nodes.new("ShaderNodeTexSky")
    try:
        sky.sky_type = "NISHITA"
    except TypeError:
        pass
    try:
        sky.sun_elevation = math.radians(28)
        sky.sun_rotation = math.radians(215)
    except AttributeError:
        pass
    nt.links.new(sky.outputs["Color"], nt.nodes["Background"].inputs["Color"])
    nt.nodes["Background"].inputs["Strength"].default_value = 0.22
    sun = bpy.data.lights.new("Sun", "SUN")
    sun.energy = 2.6
    sun.angle = math.radians(1.0)
    so = bpy.data.objects.new("Sun", sun)
    so.rotation_euler = (math.radians(62), 0, math.radians(215))
    sc.collection.objects.link(so)
    return sc


def add_ocean(sc, z=0.0):
    bpy.ops.mesh.primitive_plane_add(size=2, location=(0, 0, z))
    ob = bpy.context.active_object
    oc = ob.modifiers.new("Ocean", "OCEAN")
    oc.size = 1.0
    oc.spatial_size = 60
    oc.resolution = 12
    oc.wave_scale = 0.35
    oc.choppiness = 1.1
    oc.wind_velocity = 7
    oc.repeat_x = 6
    oc.repeat_y = 6
    ob.location = (-150, -150, z)
    ob.data.materials.append(M.water())
    for p in ob.data.polygons:
        p.use_smooth = True
    return ob


def camera(sc, loc, target, lens=50):
    cam = bpy.data.cameras.new("Cam")
    cam.lens = lens
    co = bpy.data.objects.new("Cam", cam)
    sc.collection.objects.link(co)
    co.location = loc
    d = [target[i] - loc[i] for i in range(3)]
    co.rotation_euler = (math.atan2(math.hypot(d[0], d[1]), -d[2]), 0, math.atan2(d[1], d[0]) - math.pi / 2)
    sc.camera = co
    return co
