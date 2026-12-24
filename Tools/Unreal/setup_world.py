"""Run INSIDE Unreal Editor (Tools > Execute Python Script...) with the BlueCoastWorld level open.
Adds everything the level needs that is not the terrain or the ocean:
sun (moved by the game's time of day), sky atmosphere, real-time sky light, volumetric clouds, height fog,
a global post-process volume (auto exposure range for bright sea + sky), and the Blue Coast world-locations actor.
Safe to run more than once: anything already present is left alone. Saves the level at the end."""
import unreal

actors = unreal.get_editor_subsystem(unreal.EditorActorSubsystem)
level = unreal.get_editor_subsystem(unreal.LevelEditorSubsystem)
existing = actors.get_all_level_actors()
log = []

try:
    _playing = unreal.get_editor_subsystem(unreal.UnrealEditorSubsystem).get_game_world() is not None
except Exception:
    _playing = False
if _playing:
    raise SystemExit("Blue Coast setup: STOP PLAY first (press Esc or the red Stop button), then run this script again.")


def have(cls):
    # cls is either a Python wrapper type (unreal.SkyLight) or an unreal.Class loaded by path (our C++ classes)
    if isinstance(cls, type):
        return any(isinstance(a, cls) for a in existing)
    return any(a.get_class().get_name() == cls.get_name() for a in existing)


def spawn(cls, label, loc=(0, 0, 0), rot=(0, 0, 0)):
    if cls is None:
        log.append(f"could not find class for {label} - build the C++ code first (SETUP.md)")
        return None
    if have(cls):
        log.append(f"kept existing {label}")
        return None
    a = actors.spawn_actor_from_class(cls, unreal.Vector(*loc), unreal.Rotator(*rot))
    if a is None:
        log.append(f"could not add {label} (is the editor in Play mode? press Stop and run again)")
        return None
    a.set_actor_label(label)
    log.append(f"added {label}")
    return a


def try_set(obj, prop, value):
    try:
        obj.set_editor_property(prop, value)
    except Exception as e:  # property names differ slightly between engine versions
        log.append(f"  (could not set {prop}: {e})")


sun = spawn(unreal.DirectionalLight, "Sun", (0, 0, 50000), (0, -45, 200))
if sun:
    c = sun.get_component_by_class(unreal.DirectionalLightComponent)
    c.set_mobility(unreal.ComponentMobility.MOVABLE)
    try_set(c, "atmosphere_sun_light", True)
    try_set(c, "intensity", 10.0)
    try_set(c, "cast_cloud_shadows", True)
    try_set(c, "light_source_angle", 0.53)

spawn(unreal.SkyAtmosphere, "Sky Atmosphere")

sky = spawn(unreal.SkyLight, "Sky Light", (0, 0, 60000))
if sky:
    c = sky.get_component_by_class(unreal.SkyLightComponent)
    c.set_mobility(unreal.ComponentMobility.MOVABLE)
    try_set(c, "real_time_capture", True)

spawn(unreal.VolumetricCloud, "Volumetric Clouds")

fog = spawn(unreal.ExponentialHeightFog, "Height Fog", (0, 0, 0))
if fog:
    c = fog.get_component_by_class(unreal.ExponentialHeightFogComponent)
    try_set(c, "fog_density", 0.01)
    try_set(c, "volumetric_fog", True)

ppv = spawn(unreal.PostProcessVolume, "Global Post Process")
if ppv:
    try_set(ppv, "unbound", True)

spawn(unreal.load_class(None, "/Script/BlueCoast.BlueCoastLocations"), "World Locations (ports, beaches, slipways)")

# Sounds: engine loop + helm effects (key, starter, trim pump, gears). Files named *Loop* repeat.
import os
import glob
audio_src = os.path.join(unreal.Paths.convert_relative_path_to_full(unreal.Paths.project_content_dir()), "Audio", "Source")
sounds_added = 0
# re-import a sound when its WAV changed since the last run (e.g. a retuned trim pump after git pull)
import json as _json
snd_stamp_path = os.path.join(unreal.Paths.convert_relative_path_to_full(unreal.Paths.project_saved_dir()), "BlueCoastSoundImports.json")
try:
    snd_stamps = _json.load(open(snd_stamp_path))
except Exception:
    snd_stamps = {}
for wav in sorted(glob.glob(os.path.join(audio_src, "*.wav"))):
    name = os.path.splitext(os.path.basename(wav))[0]
    stamp = "%d:%d" % (os.path.getsize(wav), int(os.path.getmtime(wav)))
    if unreal.EditorAssetLibrary.does_asset_exist("/Game/Audio/" + name) and snd_stamps.get(name) == stamp:
        continue
    task = unreal.AssetImportTask()
    task.set_editor_property("filename", wav)
    task.set_editor_property("destination_path", "/Game/Audio")
    task.set_editor_property("destination_name", name)
    task.set_editor_property("automated", True)
    task.set_editor_property("replace_existing", True)
    task.set_editor_property("save", True)
    unreal.AssetToolsHelpers.get_asset_tools().import_asset_tasks([task])
    snd = unreal.load_asset("/Game/Audio/" + name)
    if snd:
        try_set(snd, "looping", "Loop" in name)
        unreal.EditorAssetLibrary.save_loaded_asset(snd)
        sounds_added += 1
        snd_stamps[name] = stamp
try:
    with open(snd_stamp_path, "w") as f:
        _json.dump(snd_stamps, f, indent=1)
except Exception:
    pass
log.append(f"imported {sounds_added} sounds (engine + key, starter, trim pump, gears)" if sounds_added else "sounds up to date")

# Master paint material: hull gelcoat colour, accent, antifouling and prop finishes all use it (Color/Metallic/Roughness).
if unreal.EditorAssetLibrary.does_asset_exist("/Game/Boats/M_BlueCoastPaint"):
    log.append("kept existing paint material")
else:
    try:
        mel = unreal.MaterialEditingLibrary
        mat = unreal.AssetToolsHelpers.get_asset_tools().create_asset("M_BlueCoastPaint", "/Game/Boats", unreal.Material, unreal.MaterialFactoryNew())
        col = mel.create_material_expression(mat, unreal.MaterialExpressionVectorParameter, -500, -200)
        col.set_editor_property("parameter_name", "Color")
        col.set_editor_property("default_value", unreal.LinearColor(0.8, 0.8, 0.8, 1.0))
        met = mel.create_material_expression(mat, unreal.MaterialExpressionScalarParameter, -500, 0)
        met.set_editor_property("parameter_name", "Metallic")
        met.set_editor_property("default_value", 0.0)
        rough = mel.create_material_expression(mat, unreal.MaterialExpressionScalarParameter, -500, 150)
        rough.set_editor_property("parameter_name", "Roughness")
        rough.set_editor_property("default_value", 0.2)
        mel.connect_material_property(col, "", unreal.MaterialProperty.MP_BASE_COLOR)
        mel.connect_material_property(met, "", unreal.MaterialProperty.MP_METALLIC)
        mel.connect_material_property(rough, "", unreal.MaterialProperty.MP_ROUGHNESS)
        mel.recompile_material(mat)
        unreal.EditorAssetLibrary.save_loaded_asset(mat)
        log.append("created paint material (hull colours, antifouling, prop finishes)")
    except Exception as e:
        log.append(f"could not create paint material: {e}")

# Realistic boat surfaces (ABoatPawn::ApplySurfaceMaterials): every factory material slot gets one of these with its
# own Color / Metallic / Roughness / ClearCoat, so gelcoat is glossy, stainless is chrome and windscreens are glass.
def make_boat_material(name, glass):
    path = "/Game/Boats/" + name
    if unreal.EditorAssetLibrary.does_asset_exist(path):
        log.append(f"kept existing {name}")
        return
    try:
        mel = unreal.MaterialEditingLibrary
        mat = unreal.AssetToolsHelpers.get_asset_tools().create_asset(name, "/Game/Boats", unreal.Material, unreal.MaterialFactoryNew())
        def param(cls, pname, default, y):
            e = mel.create_material_expression(mat, cls, -500, y)
            e.set_editor_property("parameter_name", pname)
            e.set_editor_property("default_value", default)
            return e
        col = param(unreal.MaterialExpressionVectorParameter, "Color", unreal.LinearColor(0.8, 0.8, 0.8, 1.0), -250)
        met = param(unreal.MaterialExpressionScalarParameter, "Metallic", 0.0, -50)
        rough = param(unreal.MaterialExpressionScalarParameter, "Roughness", 0.3, 100)
        mel.connect_material_property(col, "", unreal.MaterialProperty.MP_BASE_COLOR)
        mel.connect_material_property(met, "", unreal.MaterialProperty.MP_METALLIC)
        mel.connect_material_property(rough, "", unreal.MaterialProperty.MP_ROUGHNESS)
        if glass:
            mat.set_editor_property("blend_mode", unreal.BlendMode.BLEND_TRANSLUCENT)
            mat.set_editor_property("two_sided", True)
            try_set(mat, "translucency_lighting_mode", unreal.TranslucencyLightingMode.TLM_SURFACE_FORWARD_SHADING)
            op = param(unreal.MaterialExpressionScalarParameter, "Opacity", 0.25, 250)
            # glass reflects more at grazing angles: opacity rises toward the edges
            fres = mel.create_material_expression(mat, unreal.MaterialExpressionFresnel, -500, 400)
            add = mel.create_material_expression(mat, unreal.MaterialExpressionAdd, -250, 300)
            sat = mel.create_material_expression(mat, unreal.MaterialExpressionSaturate, -100, 300)
            mel.connect_material_expressions(op, "", add, "A")
            mel.connect_material_expressions(fres, "", add, "B")
            mel.connect_material_expressions(add, "", sat, "")
            mel.connect_material_property(sat, "", unreal.MaterialProperty.MP_OPACITY)
            spec = mel.create_material_expression(mat, unreal.MaterialExpressionConstant, -250, 450)
            spec.set_editor_property("r", 1.0)
            mel.connect_material_property(spec, "", unreal.MaterialProperty.MP_SPECULAR)
        else:
            mat.set_editor_property("shading_model", unreal.MaterialShadingModel.MSM_CLEAR_COAT)
            cc = param(unreal.MaterialExpressionScalarParameter, "ClearCoat", 0.0, 250)
            ccr = param(unreal.MaterialExpressionScalarParameter, "ClearCoatRoughness", 0.03, 400)
            mel.connect_material_property(cc, "", unreal.MaterialProperty.MP_CUSTOM_DATA0)
            mel.connect_material_property(ccr, "", unreal.MaterialProperty.MP_CUSTOM_DATA1)
        mel.recompile_material(mat)
        unreal.EditorAssetLibrary.save_loaded_asset(mat)
        log.append(f"created {name}")
    except Exception as e:
        log.append(f"could not create {name}: {e}")

# Baked boat surfaces (Lvant liveries, quilted leather): the boat's own texture on a clear-coat surface.
def make_baked_material():
    name = "M_BlueCoastBaked"
    if unreal.EditorAssetLibrary.does_asset_exist("/Game/Boats/" + name):
        log.append(f"kept existing {name}")
        return
    try:
        mel = unreal.MaterialEditingLibrary
        mat = unreal.AssetToolsHelpers.get_asset_tools().create_asset(name, "/Game/Boats", unreal.Material, unreal.MaterialFactoryNew())
        mat.set_editor_property("shading_model", unreal.MaterialShadingModel.MSM_CLEAR_COAT)
        tex = mel.create_material_expression(mat, unreal.MaterialExpressionTextureSampleParameter2D, -600, -200)
        tex.set_editor_property("parameter_name", "Tex")
        mel.connect_material_property(tex, "RGB", unreal.MaterialProperty.MP_BASE_COLOR)
        for pname, default, prop, y in (("Roughness", 0.4, unreal.MaterialProperty.MP_ROUGHNESS, 100),
                                        ("ClearCoat", 0.0, unreal.MaterialProperty.MP_CUSTOM_DATA0, 250),
                                        ("ClearCoatRoughness", 0.04, unreal.MaterialProperty.MP_CUSTOM_DATA1, 400)):
            e = mel.create_material_expression(mat, unreal.MaterialExpressionScalarParameter, -600, y)
            e.set_editor_property("parameter_name", pname)
            e.set_editor_property("default_value", default)
            mel.connect_material_property(e, "", prop)
        mel.recompile_material(mat)
        unreal.EditorAssetLibrary.save_loaded_asset(mat)
        log.append(f"created {name}")
    except Exception as e:
        log.append(f"could not create {name}: {e}")

make_baked_material()
make_boat_material("M_BlueCoastPBR", False)
make_boat_material("M_BlueCoastGlass", True)

# Town buildings (ABlueCoastTerrain): Maltese limestone facades drawn in world space, so every scaled box gets
# windows a storey apart, stone courses, tone variation per block and green shutters - no texture files needed.
FACADE_HLSL = r"""
float3 n = normalize(Nrm);
float3 p = WPos;
float side = abs(n.z) < 0.5 ? 1.0 : 0.0;
float h = abs(n.x) > abs(n.y) ? p.y : p.x;
float fx = frac(h / 380.0);
float fz = frac(p.z / 330.0);
float cell = frac(sin(dot(floor(float2(h / 380.0, p.z / 330.0)), float2(12.9898, 78.233))) * 43758.5453);
float blk = frac(sin(dot(floor(p.xy / 900.0), float2(39.346, 11.135))) * 24634.6345);
float win = side * step(0.30, fx) * step(fx, 0.62) * step(0.32, fz) * step(fz, 0.82) * step(0.12, cell);
float shut = side * step(0.62, fx) * step(fx, 0.71) * step(0.32, fz) * step(fz, 0.82) * step(0.45, cell);
float sill = side * step(0.27, fx) * step(fx, 0.65) * step(0.28, fz) * step(fz, 0.32);
float course = frac(p.z / 42.0) < 0.05 ? 0.86 : 1.0;
float3 stone = Tint * course * (0.88 + 0.24 * blk);
float3 c = lerp(stone, float3(0.035, 0.05, 0.065), win);
c = lerp(c, float3(0.06, 0.24, 0.13), shut);
c = lerp(c, stone * 1.08, sill);
return c;
"""

def make_facade_material():
    path = "/Game/World/M_Facade"
    if unreal.EditorAssetLibrary.does_asset_exist(path):
        log.append("kept existing M_Facade")
        return
    try:
        mel = unreal.MaterialEditingLibrary
        mat = unreal.AssetToolsHelpers.get_asset_tools().create_asset("M_Facade", "/Game/World", unreal.Material, unreal.MaterialFactoryNew())
        tint = mel.create_material_expression(mat, unreal.MaterialExpressionVectorParameter, -900, -200)
        tint.set_editor_property("parameter_name", "Color")
        tint.set_editor_property("default_value", unreal.LinearColor(0.75, 0.62, 0.42, 1.0))
        wpos = mel.create_material_expression(mat, unreal.MaterialExpressionWorldPosition, -900, 0)
        nrm = mel.create_material_expression(mat, unreal.MaterialExpressionVertexNormalWS, -900, 150)
        cu = mel.create_material_expression(mat, unreal.MaterialExpressionCustom, -500, 0)
        cu.set_editor_property("code", FACADE_HLSL)
        cu.set_editor_property("output_type", unreal.CustomMaterialOutputType.CMOT_FLOAT3)
        ins = []
        for nm in ("Tint", "WPos", "Nrm"):
            ci = unreal.CustomInput()
            ci.set_editor_property("input_name", nm)
            ins.append(ci)
        cu.set_editor_property("inputs", ins)
        mel.connect_material_expressions(tint, "", cu, "Tint")
        mel.connect_material_expressions(wpos, "", cu, "WPos")
        mel.connect_material_expressions(nrm, "", cu, "Nrm")
        mel.connect_material_property(cu, "", unreal.MaterialProperty.MP_BASE_COLOR)
        r = mel.create_material_expression(mat, unreal.MaterialExpressionConstant, -500, 250)
        r.set_editor_property("r", 0.82)
        mel.connect_material_property(r, "", unreal.MaterialProperty.MP_ROUGHNESS)
        mel.recompile_material(mat)
        unreal.EditorAssetLibrary.save_loaded_asset(mat)
        log.append("created M_Facade (limestone, windows, shutters)")
    except Exception as e:
        log.append(f"could not create M_Facade: {e}")

make_facade_material()

# Boat graphics (builder names on the topsides, transom names, outboard decals): the image's alpha cuts out the
# letters. Interchange imports these as opaque materials (transparent parts turn black), so the game swaps them for
# this masked material, with the same texture.
def make_decal_material():
    path = "/Game/Boats/M_BlueCoastDecal"
    if unreal.EditorAssetLibrary.does_asset_exist(path):
        log.append("kept existing M_BlueCoastDecal")
        return
    try:
        mel = unreal.MaterialEditingLibrary
        mat = unreal.AssetToolsHelpers.get_asset_tools().create_asset("M_BlueCoastDecal", "/Game/Boats", unreal.Material, unreal.MaterialFactoryNew())
        mat.set_editor_property("blend_mode", unreal.BlendMode.BLEND_MASKED)
        mat.set_editor_property("two_sided", True)
        tex = mel.create_material_expression(mat, unreal.MaterialExpressionTextureSampleParameter2D, -600, 0)
        tex.set_editor_property("parameter_name", "Tex")
        mel.connect_material_property(tex, "RGB", unreal.MaterialProperty.MP_BASE_COLOR)
        mel.connect_material_property(tex, "A", unreal.MaterialProperty.MP_OPACITY_MASK)
        r = mel.create_material_expression(mat, unreal.MaterialExpressionConstant, -600, 300)
        r.set_editor_property("r", 0.2)
        mel.connect_material_property(r, "", unreal.MaterialProperty.MP_ROUGHNESS)
        mel.recompile_material(mat)
        unreal.EditorAssetLibrary.save_loaded_asset(mat)
        log.append("created M_BlueCoastDecal (masked boat graphics)")
    except Exception as e:
        log.append(f"could not create M_BlueCoastDecal: {e}")

make_decal_material()

# Quay lamp globes (ABlueCoastHarbourLife): glow at night with Color x Intensity as emissive light.
def make_lamp_material():
    path = "/Game/World/M_Lamp"
    if unreal.EditorAssetLibrary.does_asset_exist(path):
        log.append("kept existing M_Lamp")
        return
    try:
        mel = unreal.MaterialEditingLibrary
        mat = unreal.AssetToolsHelpers.get_asset_tools().create_asset("M_Lamp", "/Game/World", unreal.Material, unreal.MaterialFactoryNew())
        col = mel.create_material_expression(mat, unreal.MaterialExpressionVectorParameter, -600, 0)
        col.set_editor_property("parameter_name", "Color")
        col.set_editor_property("default_value", unreal.LinearColor(1.0, 0.72, 0.42, 1.0))
        inten = mel.create_material_expression(mat, unreal.MaterialExpressionScalarParameter, -600, 250)
        inten.set_editor_property("parameter_name", "Intensity")
        inten.set_editor_property("default_value", 40.0)
        mul = mel.create_material_expression(mat, unreal.MaterialExpressionMultiply, -300, 100)
        mel.connect_material_expressions(col, "", mul, "A")
        mel.connect_material_expressions(inten, "", mul, "B")
        mel.connect_material_property(col, "", unreal.MaterialProperty.MP_BASE_COLOR)
        mel.connect_material_property(mul, "", unreal.MaterialProperty.MP_EMISSIVE_COLOR)
        mel.recompile_material(mat)
        unreal.EditorAssetLibrary.save_loaded_asset(mat)
        log.append("created M_Lamp (glowing quay lamps)")
    except Exception as e:
        log.append(f"could not create M_Lamp: {e}")

make_lamp_material()

# Runtime terrain (ABlueCoastTerrain builds the land from Data/World/tiles): ground colour comes from the vertex
# colours (sand / grass / forest / rock / snow by height and slope); a subtle world-space noise breaks up flat areas.
def make_terrain_material():
    path = "/Game/World/M_Terrain"
    if unreal.EditorAssetLibrary.does_asset_exist(path):
        log.append("kept existing M_Terrain")
        return
    try:
        mel = unreal.MaterialEditingLibrary
        mat = unreal.AssetToolsHelpers.get_asset_tools().create_asset("M_Terrain", "/Game/World", unreal.Material, unreal.MaterialFactoryNew())
        mat.set_editor_property("two_sided", True)
        vc = mel.create_material_expression(mat, unreal.MaterialExpressionVertexColor, -700, -200)
        noise = mel.create_material_expression(mat, unreal.MaterialExpressionNoise, -900, 0)
        try_set(noise, "scale", 0.002)
        try_set(noise, "levels", 4)
        rng = mel.create_material_expression(mat, unreal.MaterialExpressionLinearInterpolate, -500, 0)
        lo = mel.create_material_expression(mat, unreal.MaterialExpressionConstant, -700, 80)
        lo.set_editor_property("r", 0.82)
        hi = mel.create_material_expression(mat, unreal.MaterialExpressionConstant, -700, 160)
        hi.set_editor_property("r", 1.12)
        mel.connect_material_expressions(lo, "", rng, "A")
        mel.connect_material_expressions(hi, "", rng, "B")
        mel.connect_material_expressions(noise, "", rng, "Alpha")
        mul = mel.create_material_expression(mat, unreal.MaterialExpressionMultiply, -300, -150)
        mel.connect_material_expressions(vc, "", mul, "A")
        mel.connect_material_expressions(rng, "", mul, "B")
        mel.connect_material_property(mul, "", unreal.MaterialProperty.MP_BASE_COLOR)
        rough = mel.create_material_expression(mat, unreal.MaterialExpressionConstant, -300, 100)
        rough.set_editor_property("r", 0.9)
        mel.connect_material_property(rough, "", unreal.MaterialProperty.MP_ROUGHNESS)
        mel.recompile_material(mat)
        unreal.EditorAssetLibrary.save_loaded_asset(mat)
        log.append("created M_Terrain (runtime land)")
    except Exception as e:
        log.append(f"could not create M_Terrain: {e}")

make_terrain_material()

# V2: detailed ground. Vertex colour (sand / grass / forest / rock / snow) x three noise scales (patches of 200 m,
# 20 m clumps, 2 m grain) so it never reads as flat colour; steeper faces get darker rock banding; wet sand is darker
# and glossier near the waterline.
def make_terrain_material_v2():
    path = "/Game/World/M_TerrainV2"
    if unreal.EditorAssetLibrary.does_asset_exist(path):
        log.append("kept existing M_TerrainV2")
        return
    try:
        mel = unreal.MaterialEditingLibrary
        mat = unreal.AssetToolsHelpers.get_asset_tools().create_asset("M_TerrainV2", "/Game/World", unreal.Material, unreal.MaterialFactoryNew())
        mat.set_editor_property("two_sided", True)
        def const(v, x, y):
            e = mel.create_material_expression(mat, unreal.MaterialExpressionConstant, x, y)
            e.set_editor_property("r", v)
            return e
        def noise(scale, x, y, levels=3):
            e = mel.create_material_expression(mat, unreal.MaterialExpressionNoise, x, y)
            try_set(e, "scale", scale)
            try_set(e, "levels", levels)
            try_set(e, "output_min", 0.0)
            try_set(e, "output_max", 1.0)
            return e
        def lerp(a, b, alpha, x, y):
            e = mel.create_material_expression(mat, unreal.MaterialExpressionLinearInterpolate, x, y)
            mel.connect_material_expressions(a, "", e, "A")
            mel.connect_material_expressions(b, "", e, "B")
            mel.connect_material_expressions(alpha, "", e, "Alpha")
            return e
        def mul(a, b, x, y):
            e = mel.create_material_expression(mat, unreal.MaterialExpressionMultiply, x, y)
            mel.connect_material_expressions(a, "", e, "A")
            mel.connect_material_expressions(b, "", e, "B")
            return e
        vc = mel.create_material_expression(mat, unreal.MaterialExpressionVertexColor, -1200, -300)
        big = lerp(const(0.8, -1200, 0), const(1.15, -1200, 60), noise(0.0005, -1400, 0, 4), -1000, 0)
        mid = lerp(const(0.85, -1200, 200), const(1.1, -1200, 260), noise(0.005, -1400, 200, 3), -1000, 200)
        fine = lerp(const(0.9, -1200, 400), const(1.08, -1200, 460), noise(0.05, -1400, 400, 2), -1000, 400)
        tone = mul(mul(big, mid, -800, 100), fine, -650, 200)
        base = mul(vc, tone, -450, -150)
        # wet band at the waterline: darker
        wpos = mel.create_material_expression(mat, unreal.MaterialExpressionWorldPosition, -1400, 650)
        mask = mel.create_material_expression(mat, unreal.MaterialExpressionComponentMask, -1200, 650)
        try_set(mask, "r", False); try_set(mask, "g", False); try_set(mask, "b", True)
        mel.connect_material_expressions(wpos, "", mask, "")
        wet = mel.create_material_expression(mat, unreal.MaterialExpressionSmoothStep, -1000, 650)
        mel.connect_material_expressions(const(-20.0, -1200, 720), "", wet, "Min")
        mel.connect_material_expressions(const(120.0, -1200, 780), "", wet, "Max")
        mel.connect_material_expressions(mask, "", wet, "Value")
        darken = lerp(const(0.65, -800, 650), const(1.0, -800, 710), wet, -650, 650)
        col = mul(base, darken, -300, -50)
        mel.connect_material_property(col, "", unreal.MaterialProperty.MP_BASE_COLOR)
        rough = lerp(const(0.45, -500, 800), lerp(const(0.8, -700, 850), const(0.95, -700, 900), noise(0.02, -900, 870, 2), -550, 880), wet, -300, 820)
        mel.connect_material_property(rough, "", unreal.MaterialProperty.MP_ROUGHNESS)
        mel.recompile_material(mat)
        unreal.EditorAssetLibrary.save_loaded_asset(mat)
        log.append("created M_TerrainV2 (detailed ground)")
    except Exception as e:
        log.append(f"could not create M_TerrainV2: {e}")

make_terrain_material_v2()

# Spray and foam materials for the boat splash effects (UBoatSprayComponent). Simple, unlit, translucent white:
#  M_SprayDrop: soft-edged puff for spheres (edges fade with fresnel)
#  M_SprayFoam: round soft patch for flat planes on the water (radial gradient from the UVs)
def make_fx_material(name, build):
    path = "/Game/FX/" + name
    if unreal.EditorAssetLibrary.does_asset_exist(path):
        log.append(f"kept existing {name}")
        return
    try:
        mel = unreal.MaterialEditingLibrary
        mat = unreal.AssetToolsHelpers.get_asset_tools().create_asset(name, "/Game/FX", unreal.Material, unreal.MaterialFactoryNew())
        mat.set_editor_property("blend_mode", unreal.BlendMode.BLEND_TRANSLUCENT)
        mat.set_editor_property("shading_model", unreal.MaterialShadingModel.MSM_UNLIT)
        mat.set_editor_property("two_sided", True)
        col = mel.create_material_expression(mat, unreal.MaterialExpressionConstant3Vector, -600, -250)
        col.set_editor_property("constant", unreal.LinearColor(1.0, 1.0, 1.0, 1.0))
        mel.connect_material_property(col, "", unreal.MaterialProperty.MP_EMISSIVE_COLOR)
        build(mel, mat)
        mel.recompile_material(mat)
        unreal.EditorAssetLibrary.save_loaded_asset(mat)
        log.append(f"created {name}")
    except Exception as e:
        log.append(f"could not create {name}: {e}")

def build_drop(mel, mat):
    fres = mel.create_material_expression(mat, unreal.MaterialExpressionFresnel, -800, 0)
    fres.set_editor_property("exponent", 1.5)
    inv = mel.create_material_expression(mat, unreal.MaterialExpressionOneMinus, -600, 0)
    k = mel.create_material_expression(mat, unreal.MaterialExpressionConstant, -600, 120)
    k.set_editor_property("r", 0.75)
    mul = mel.create_material_expression(mat, unreal.MaterialExpressionMultiply, -400, 0)
    mel.connect_material_expressions(fres, "", inv, "")
    mel.connect_material_expressions(inv, "", mul, "A")
    mel.connect_material_expressions(k, "", mul, "B")
    mel.connect_material_property(mul, "", unreal.MaterialProperty.MP_OPACITY)

def build_foam(mel, mat):
    uv = mel.create_material_expression(mat, unreal.MaterialExpressionTextureCoordinate, -1000, 0)
    c = mel.create_material_expression(mat, unreal.MaterialExpressionConstant2Vector, -1000, 120)
    c.set_editor_property("r", 0.5)
    c.set_editor_property("g", 0.5)
    dist = mel.create_material_expression(mat, unreal.MaterialExpressionDistance, -850, 40)
    two = mel.create_material_expression(mat, unreal.MaterialExpressionConstant, -850, 160)
    two.set_editor_property("r", 2.0)
    mul = mel.create_material_expression(mat, unreal.MaterialExpressionMultiply, -700, 40)
    inv = mel.create_material_expression(mat, unreal.MaterialExpressionOneMinus, -560, 40)
    sat = mel.create_material_expression(mat, unreal.MaterialExpressionSaturate, -430, 40)
    sq = mel.create_material_expression(mat, unreal.MaterialExpressionMultiply, -300, 40)
    k = mel.create_material_expression(mat, unreal.MaterialExpressionConstant, -300, 160)
    k.set_editor_property("r", 0.55)
    out = mel.create_material_expression(mat, unreal.MaterialExpressionMultiply, -150, 60)
    mel.connect_material_expressions(uv, "", dist, "A")
    mel.connect_material_expressions(c, "", dist, "B")
    mel.connect_material_expressions(dist, "", mul, "A")
    mel.connect_material_expressions(two, "", mul, "B")
    mel.connect_material_expressions(mul, "", inv, "")
    mel.connect_material_expressions(inv, "", sat, "")
    mel.connect_material_expressions(sat, "", sq, "A")
    mel.connect_material_expressions(sat, "", sq, "B")
    mel.connect_material_expressions(sq, "", out, "A")
    mel.connect_material_expressions(k, "", out, "B")
    mel.connect_material_property(out, "", unreal.MaterialProperty.MP_OPACITY)

make_fx_material("M_SprayDrop", build_drop)
make_fx_material("M_SprayFoam", build_foam)

# M_Wake: foam on boats' wake crests; opacity comes from the wake mesh's vertex colour alpha (BoatPawn::UpdateWakeMesh)
def build_wake(mel, mat):
    vc = mel.create_material_expression(mat, unreal.MaterialExpressionVertexColor, -800, 200)
    n = mel.create_material_expression(mat, unreal.MaterialExpressionNoise, -800, 400)
    try_set(n, "scale", 0.02)
    try_set(n, "output_min", 0.4)
    try_set(n, "output_max", 1.0)
    m = mel.create_material_expression(mat, unreal.MaterialExpressionMultiply, -500, 300)
    mel.connect_material_expressions(vc, "A", m, "A")
    mel.connect_material_expressions(n, "", m, "B")
    mel.connect_material_property(m, "", unreal.MaterialProperty.MP_OPACITY)

make_fx_material("M_Wake", build_wake)

# Boat models (built by Tools/BoatFactory/export_game_boats.py)
content = unreal.Paths.convert_relative_path_to_full(unreal.Paths.project_content_dir())
jobs = [(f, "/Game/Boats") for f in sorted(glob.glob(os.path.join(content, "Boats", "Source", "SM_*.fbx")))]
jobs += [(f, "/Game/Boats/Props") for f in sorted(glob.glob(os.path.join(content, "Boats", "Props", "Source", "SM_*.fbx")))]
jobs += [(f, "/Game/Boats/Outboards") for f in sorted(glob.glob(os.path.join(content, "Boats", "Outboards", "Source", "SM_*.fbx")))]
# Re-import a model when its FBX changed since the last run (e.g. after git pull brings new boat models).
import json
stamp_path = os.path.join(unreal.Paths.convert_relative_path_to_full(unreal.Paths.project_saved_dir()), "BlueCoastImports.json")
try:
    stamps = json.load(open(stamp_path))
except Exception:
    stamps = {}
failed = []

def legacy_options():
    opts = unreal.FbxImportUI()
    opts.set_editor_property("import_mesh", True)
    opts.set_editor_property("import_as_skeletal", False)
    opts.set_editor_property("import_materials", True)
    opts.set_editor_property("import_textures", True)
    opts.set_editor_property("mesh_type_to_import", unreal.FBXImportType.FBXIT_STATIC_MESH)
    sm = opts.static_mesh_import_data
    sm.set_editor_property("combine_meshes", True)
    sm.set_editor_property("auto_generate_collision", False)   # physics uses the boat's own body
    try_set(sm, "build_nanite", True)
    return opts

def run_import(fbx, dest, name, opts):
    task = unreal.AssetImportTask()
    task.set_editor_property("filename", fbx)
    task.set_editor_property("destination_path", dest)
    task.set_editor_property("destination_name", name)
    task.set_editor_property("automated", True)
    task.set_editor_property("replace_existing", True)
    task.set_editor_property("save", True)
    if opts is not None:
        task.set_editor_property("options", opts)
    unreal.AssetToolsHelpers.get_asset_tools().import_asset_tasks([task])
    return [str(p) for p in (task.get_editor_property("imported_object_paths") or [])]

def import_model(fbx, dest, name, key):
    """UE 5.9 imports FBX through Interchange, which rejects the old FbxImportUI options ("nothing to import").
    1) Interchange with its default pipeline (static mesh, materials, SOCKET_ empties become sockets).
    2) If that gives no static mesh, the legacy FBX importer (Interchange FBX switched off for this import)."""
    def mesh_ok():
        a = unreal.load_asset(key)
        return isinstance(a, unreal.StaticMesh)
    run_import(fbx, dest, name, None)
    if mesh_ok():
        return True
    try:
        unreal.SystemLibrary.execute_console_command(None, "Interchange.FeatureFlags.Import.FBX false")
        run_import(fbx, dest, name, legacy_options())
    finally:
        unreal.SystemLibrary.execute_console_command(None, "Interchange.FeatureFlags.Import.FBX true")
    return mesh_ok()

def fix_mesh_build(key):
    """Shading quality: keep the exporter's hard/soft edges (never recompute normals), MikkTSpace tangents in high
    precision (no blotchy reflections on glossy gelcoat), full-precision UVs (sharp decals and gauge faces)."""
    try:
        mesh = unreal.load_asset(key)
        sub = unreal.get_editor_subsystem(unreal.StaticMeshEditorSubsystem)
        bs = sub.get_lod_build_settings(mesh, 0)
        for prop, val in (("recompute_normals", False), ("recompute_tangents", True), ("use_mikk_t_space", True),
                          ("use_high_precision_tangent_basis", True), ("use_full_precision_u_vs", True),
                          ("remove_degenerates", True), ("compute_weighted_normals", False)):
            try_set(bs, prop, val)
        sub.set_lod_build_settings(mesh, 0, bs)
        unreal.EditorAssetLibrary.save_asset(key)
    except Exception as e:
        log.append(f"build settings not set on {key}: {e}")

def add_lods(key):
    """Distance versions for the detailed boats (weak PCs and non-Nanite paths): about 40k, 10k and 2k triangles."""
    if "/SM_Lvant" not in key:
        return
    try:
        mesh = unreal.load_asset(key)
        opts = unreal.EditorScriptingMeshReductionOptions()
        steps = []
        for pct, screen in ((1.0, 1.0), (0.53, 0.45), (0.13, 0.2), (0.027, 0.07)):
            st = unreal.EditorScriptingMeshReductionSettings()
            st.set_editor_property("percent_triangles", pct)
            st.set_editor_property("screen_size", screen)
            steps.append(st)
        opts.set_editor_property("reduction_settings", steps)
        opts.set_editor_property("auto_compute_lod_screen_size", False)
        unreal.get_editor_subsystem(unreal.StaticMeshEditorSubsystem).set_lods(mesh, opts)
        unreal.EditorAssetLibrary.save_asset(key)
        log.append(f"LODs built for {key}")
    except Exception as e:
        log.append(f"LODs not built for {key}: {e}")


imported = 0
for fbx, dest in jobs:
    name = os.path.splitext(os.path.basename(fbx))[0]
    key = dest + "/" + name
    size = os.path.getsize(fbx)
    if unreal.EditorAssetLibrary.does_asset_exist(key) and stamps.get(key) == size:
        continue
    if import_model(fbx, dest, name, key):
        fix_mesh_build(key)
        add_lods(key)
        stamps[key] = size      # only remember models that really imported, so a failure is retried next run
        imported += 1
    else:
        failed.append(name)
try:
    json.dump(stamps, open(stamp_path, "w"), indent=1)
except Exception:
    pass
log.append(f"imported {imported} boat, outboard and prop models" if imported else "boat, outboard and prop models already imported (or none found)")
if failed:
    log.append(f"FAILED to import {len(failed)} models: {', '.join(failed[:8])}{' ...' if len(failed) > 8 else ''}")
# Sockets: UE 5.9's Interchange importer drops the SOCKET_ empties, so add them from the exporter's
# SM_*.sockets.json files (Unreal cm). Done every run, so it also repairs models imported earlier.
sock_fixed, sock_err = 0, ""
for fbx, dest in jobs:
    name = os.path.splitext(os.path.basename(fbx))[0]
    sj = os.path.join(unreal.Paths.convert_relative_path_to_full(unreal.Paths.project_dir()), "Data", "BoatSockets", name + ".sockets.json")
    a = unreal.load_asset(dest + "/" + name)
    if not os.path.exists(sj) or not isinstance(a, unreal.StaticMesh):
        continue
    try:
        for sname, (x, y, z) in json.load(open(sj)).items():
            old = a.find_socket(sname)
            if old is not None:
                a.remove_socket(old)
            sock = unreal.new_object(unreal.StaticMeshSocket, a)
            sock.set_editor_property("socket_name", sname)
            sock.set_editor_property("relative_location", unreal.Vector(x, y, z))
            a.add_socket(sock)
        unreal.EditorAssetLibrary.save_loaded_asset(a)
        sock_fixed += 1
    except Exception as e:
        sock_err = str(e)
log.append(f"added sockets to {sock_fixed} models" + (f" (error: {sock_err})" if sock_err else ""))

# Material usage flags: Nanite meshes and the instanced spray need them, or Unreal draws the grey default material.
for mpath in ("/Game/Boats/M_BlueCoastPBR", "/Game/Boats/M_BlueCoastGlass", "/Game/Boats/M_BlueCoastPaint",
              "/Game/FX/M_SprayDrop", "/Game/FX/M_SprayFoam"):
    m = unreal.load_asset(mpath)
    if not m:
        continue
    for flag in ("used_with_nanite", "used_with_instanced_static_meshes", "used_with_static_lighting"):
        try:
            m.set_editor_property(flag, True)
        except Exception:
            pass
    unreal.MaterialEditingLibrary.recompile_material(m)
    unreal.EditorAssetLibrary.save_loaded_asset(m)
log.append("material usage flags set (Nanite, instanced spray)")

# sockets drive the engine/prop/eye placement in game: report a boat that lost them in the import
for fbx, dest in jobs:
    name = os.path.splitext(os.path.basename(fbx))[0]
    if dest != "/Game/Boats":
        continue
    a = unreal.load_asset(dest + "/" + name)
    if isinstance(a, unreal.StaticMesh):
        try:
            has_eye = a.find_socket("SOCKET_Eye") is not None   # every boat model has this socket
        except Exception:
            has_eye = True   # cannot check on this engine version: say nothing
        if not has_eye:
            log.append(f"WARNING {name}: imported without sockets")

# Terrain look: a landscape material that paints the coast by height and slope (no textures needed):
# wet/dry sand at the waterline, grass and scrub inland, rock on cliffs and high ground.
LAND = "/Game/World/M_BlueCoastLand"
def build_land_material():
    if unreal.EditorAssetLibrary.does_asset_exist(LAND):
        return unreal.load_asset(LAND)
    mel = unreal.MaterialEditingLibrary
    mat = unreal.AssetToolsHelpers.get_asset_tools().create_asset("M_BlueCoastLand", "/Game/World", unreal.Material, unreal.MaterialFactoryNew())
    E = lambda cls, x, y: mel.create_material_expression(mat, cls, x, y)
    def const(v, x, y):
        c = E(unreal.MaterialExpressionConstant, x, y)
        c.set_editor_property("r", v)
        return c
    def col(r, g, b, x, y):
        c = E(unreal.MaterialExpressionConstant3Vector, x, y)
        c.set_editor_property("constant", unreal.LinearColor(r, g, b, 1.0))
        return c
    def ramp(src, lo, hi, x, y):
        """saturate((src - lo) / (hi - lo))"""
        sub = E(unreal.MaterialExpressionSubtract, x, y)
        mel.connect_material_expressions(src, "", sub, "A")
        mel.connect_material_expressions(const(lo, x - 150, y + 60), "", sub, "B")
        div = E(unreal.MaterialExpressionDivide, x + 150, y)
        mel.connect_material_expressions(sub, "", div, "A")
        mel.connect_material_expressions(const(hi - lo, x, y + 120), "", div, "B")
        sat = E(unreal.MaterialExpressionSaturate, x + 300, y)
        mel.connect_material_expressions(div, "", sat, "")
        return sat
    def lerp(a, b, alpha, x, y):
        l = E(unreal.MaterialExpressionLinearInterpolate, x, y)
        mel.connect_material_expressions(a, "", l, "A")
        mel.connect_material_expressions(b, "", l, "B")
        mel.connect_material_expressions(alpha, "", l, "Alpha")
        return l
    wp = E(unreal.MaterialExpressionWorldPosition, -1800, 0)
    z = E(unreal.MaterialExpressionComponentMask, -1600, 0)
    for ch, on in (("r", False), ("g", False), ("b", True), ("a", False)):
        z.set_editor_property(ch, on)
    mel.connect_material_expressions(wp, "", z, "")
    nrm = E(unreal.MaterialExpressionVertexNormalWS, -1800, 400)
    nz = E(unreal.MaterialExpressionComponentMask, -1600, 400)
    for ch, on in (("r", False), ("g", False), ("b", True), ("a", False)):
        nz.set_editor_property(ch, on)
    mel.connect_material_expressions(nrm, "", nz, "")
    wet = col(0.32, 0.27, 0.19, -900, -400)
    sand = col(0.72, 0.62, 0.45, -900, -300)
    grass = col(0.16, 0.25, 0.08, -900, -200)
    scrub = col(0.30, 0.30, 0.16, -900, -100)
    rock = col(0.27, 0.25, 0.23, -900, 0)
    c1 = lerp(wet, sand, ramp(z, 0.0, 120.0, -1400, -500), -600, -400)       # wet sand right at the waterline
    c2 = lerp(c1, grass, ramp(z, 250.0, 700.0, -1400, -300), -450, -300)    # beach -> grass a few metres up
    c3 = lerp(c2, scrub, ramp(z, 8000.0, 20000.0, -1400, -100), -300, -200) # drier scrub on the hills
    steep = E(unreal.MaterialExpressionOneMinus, -1400, 400)
    mel.connect_material_expressions(nz, "", steep, "")
    slope = ramp(steep, 0.18, 0.4, -1250, 400)                               # cliffs and steep banks
    high = ramp(z, 30000.0, 45000.0, -1400, 200)                             # bare high ground
    rmix = E(unreal.MaterialExpressionMax, -700, 300)
    mel.connect_material_expressions(slope, "", rmix, "A")
    mel.connect_material_expressions(high, "", rmix, "B")
    c4 = lerp(c3, rock, rmix, -150, -100)
    mel.connect_material_property(c4, "", unreal.MaterialProperty.MP_BASE_COLOR)
    mel.connect_material_property(const(0.92, -150, 150), "", unreal.MaterialProperty.MP_ROUGHNESS)
    mel.recompile_material(mat)
    unreal.EditorAssetLibrary.save_loaded_asset(mat)
    log.append("created terrain material (sand, grass, scrub, rock)")
    return mat

lands = [a for a in existing if isinstance(a, unreal.LandscapeProxy)]
if lands:
    try:
        land_mat = build_land_material()
        n = 0
        for a in lands:
            if a.get_editor_property("landscape_material") != land_mat:
                a.set_editor_property("landscape_material", land_mat)
                n += 1
        log.append(f"terrain material applied to {n} landscape(s)" if n else "terrain material already applied")
    except Exception as e:
        log.append(f"could not set up the terrain material: {e}")

has_ocean = any(a.get_class().get_name() == "WaterBodyOcean" for a in existing)
# An old hand-made Landscape doubles the land (the game builds the island itself at runtime from Data/World/tiles,
# with the sea level, harbours and towns fitted to it): remove every Landscape actor and its streaming proxies.
removed_land = 0
for a in [a for a in actors.get_all_level_actors() if isinstance(a, unreal.LandscapeProxy)]:
    try:
        if actors.destroy_actor(a):
            removed_land += 1
    except Exception as e:
        log.append(f"could not remove {a.get_name()}: {e}")
if removed_land:
    log.append(f"removed {removed_land} old Landscape actor(s): the game builds the island itself")
has_land = any(isinstance(a, unreal.LandscapeProxy) for a in actors.get_all_level_actors())
level.save_current_level()
msg = "\n".join(log)
msg += "\n\nOcean: " + ("found" if has_ocean else "MISSING - add Water Body Ocean (see SETUP.md step 6)")
msg += "\nTerrain: " + ("an old Landscape is still in the level and could not be removed (World Partition: unload/lock?) - it doubles the land" if has_land else "built automatically by the game at runtime from Data/World/tiles (no import needed)")
unreal.log(msg)
try:   # the same summary as a file: Saved/Logs/BlueCoastSetup.log
    with open(os.path.join(unreal.Paths.convert_relative_path_to_full(unreal.Paths.project_log_dir()), "BlueCoastSetup.log"), "w") as f:
        f.write(msg)
except Exception:
    pass
unreal.EditorDialog.show_message("Blue Coast setup", msg, unreal.AppMsgType.OK)
