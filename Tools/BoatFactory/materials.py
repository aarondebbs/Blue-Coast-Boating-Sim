"""PBR materials used by the boat factory (preview renders; Unreal gets matching master materials)."""
import bpy


def _principled(name):
    m = bpy.data.materials.get(name) or bpy.data.materials.new(name)
    m.use_nodes = True
    nt = m.node_tree
    bsdf = nt.nodes.get("Principled BSDF")
    return m, nt, bsdf


def _noise_bump(nt, bsdf, scale, strength, detail=8.0):
    tex = nt.nodes.new("ShaderNodeTexNoise")
    tex.inputs["Scale"].default_value = scale
    tex.inputs["Detail"].default_value = detail
    bump = nt.nodes.new("ShaderNodeBump")
    bump.inputs["Strength"].default_value = strength
    nt.links.new(tex.outputs["Fac"], bump.inputs["Height"])
    nt.links.new(bump.outputs["Normal"], bsdf.inputs["Normal"])


def gelcoat(name, color):
    m, nt, b = _principled(name)
    b.inputs["Base Color"].default_value = (*color, 1)
    b.inputs["Roughness"].default_value = 0.18
    b.inputs["Coat Weight"].default_value = 1.0
    b.inputs["Coat Roughness"].default_value = 0.03
    return m


def antifouling(name, color):
    m, nt, b = _principled(name)
    b.inputs["Base Color"].default_value = (*color, 1)
    b.inputs["Roughness"].default_value = 0.65
    _noise_bump(nt, b, 400.0, 0.05)
    return m


def nonskid(name, color):
    m, nt, b = _principled(name)
    b.inputs["Base Color"].default_value = (*color, 1)
    b.inputs["Roughness"].default_value = 0.55
    _noise_bump(nt, b, 900.0, 0.25, detail=2.0)
    return m


def vinyl(name, color):
    m, nt, b = _principled(name)
    b.inputs["Base Color"].default_value = (*color, 1)
    b.inputs["Roughness"].default_value = 0.42
    b.inputs["Sheen Weight"].default_value = 0.3
    _noise_bump(nt, b, 1500.0, 0.12, detail=4.0)
    return m


def stitch(name, color):
    m, nt, b = _principled(name)
    b.inputs["Base Color"].default_value = (*color, 1)
    b.inputs["Roughness"].default_value = 0.8
    return m


def stainless(name="Stainless"):
    m, nt, b = _principled(name)
    b.inputs["Base Color"].default_value = (0.86, 0.87, 0.89, 1)
    b.inputs["Metallic"].default_value = 1.0
    b.inputs["Roughness"].default_value = 0.12
    return m


def painted_metal(name, color, rough=0.3):
    m, nt, b = _principled(name)
    b.inputs["Base Color"].default_value = (*color, 1)
    b.inputs["Roughness"].default_value = rough
    b.inputs["Coat Weight"].default_value = 0.6
    return m


def glass(name="Glass", tint=(0.55, 0.65, 0.68)):
    m, nt, b = _principled(name)
    b.inputs["Base Color"].default_value = (*tint, 1)
    b.inputs["Roughness"].default_value = 0.0
    b.inputs["Transmission Weight"].default_value = 1.0
    b.inputs["IOR"].default_value = 1.5
    return m


def rubber(name="Rubber"):
    m, nt, b = _principled(name)
    b.inputs["Base Color"].default_value = (0.02, 0.02, 0.022, 1)
    b.inputs["Roughness"].default_value = 0.7
    return m


def water(name="Water"):
    m, nt, b = _principled(name)
    b.inputs["Base Color"].default_value = (0.003, 0.03, 0.045, 1)
    b.inputs["Roughness"].default_value = 0.02
    b.inputs["Transmission Weight"].default_value = 0.0
    b.inputs["IOR"].default_value = 1.33
    b.inputs["Specular IOR Level"].default_value = 0.5
    return m
