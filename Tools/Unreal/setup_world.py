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


def have(cls):
    return any(isinstance(a, cls) for a in existing)


def spawn(cls, label, loc=(0, 0, 0), rot=(0, 0, 0)):
    if have(cls):
        log.append(f"kept existing {label}")
        return None
    a = actors.spawn_actor_from_class(cls, unreal.Vector(*loc), unreal.Rotator(*rot))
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

spawn(unreal.load_class(None, "/Script/BlueCoast.WorldLocations"), "World Locations (ports, beaches, slipways)")

# Engine sound loop (the boat plays it, pitch follows rpm)
import os
wav = os.path.join(unreal.Paths.project_content_dir(), "Audio", "Source", "Engine_Loop.wav")
if unreal.EditorAssetLibrary.does_asset_exist("/Game/Audio/Engine_Loop"):
    log.append("kept existing engine sound")
elif os.path.exists(wav):
    task = unreal.AssetImportTask()
    task.set_editor_property("filename", wav)
    task.set_editor_property("destination_path", "/Game/Audio")
    task.set_editor_property("automated", True)
    task.set_editor_property("save", True)
    unreal.AssetToolsHelpers.get_asset_tools().import_asset_tasks([task])
    snd = unreal.load_asset("/Game/Audio/Engine_Loop")
    if snd:
        try_set(snd, "looping", True)
        unreal.EditorAssetLibrary.save_loaded_asset(snd)
        log.append("imported engine sound")
else:
    log.append("engine sound WAV not found: " + wav)

has_ocean = any(a.get_class().get_name() == "WaterBodyOcean" for a in existing)
has_land = any(isinstance(a, unreal.LandscapeProxy) for a in existing)
level.save_current_level()
msg = "\n".join(log)
msg += "\n\nOcean: " + ("found" if has_ocean else "MISSING - add Water Body Ocean (see SETUP.md step 6)")
msg += "\nTerrain: " + ("found" if has_land else "MISSING - import the landscape tiles (see SETUP.md step 5)")
unreal.log(msg)
unreal.EditorDialog.show_message("Blue Coast setup", msg, unreal.AppMsgType.OK)
