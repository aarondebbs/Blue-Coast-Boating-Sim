#pragma once

#include "CoreMinimal.h"
#include "BlueCoastTypes.generated.h"

UENUM(BlueprintType)
enum class EWeatherPreset : uint8
{
	Clear,
	FairCumulus,
	Overcast,
	Rain,
	Storm,
	Fog
};

/** World conditions. Set by the host (server settings or live from the pause menu) and replicated to every player. */
USTRUCT(BlueprintType)
struct FBlueCoastEnvironment
{
	GENERATED_BODY()

	UPROPERTY(EditAnywhere, BlueprintReadWrite) EWeatherPreset Weather = EWeatherPreset::FairCumulus;
	/** Mean wind speed in knots and the direction it blows FROM (degrees, 0 = north). */
	UPROPERTY(EditAnywhere, BlueprintReadWrite) float WindSpeedKn = 10.0f;
	UPROPERTY(EditAnywhere, BlueprintReadWrite) float WindFromDeg = 220.0f;
	/** Gust strength as a fraction of mean wind (0..1). */
	UPROPERTY(EditAnywhere, BlueprintReadWrite) float Gustiness = 0.3f;
	/** Significant wave height in metres (sea state). */
	UPROPERTY(EditAnywhere, BlueprintReadWrite) float WaveHeightM = 0.3f;
	/** Local time of day 0..24 h and how fast it advances (1 = real time, 0 = frozen). */
	UPROPERTY(EditAnywhere, BlueprintReadWrite) float TimeOfDayH = 14.0f;
	UPROPERTY(EditAnywhere, BlueprintReadWrite) float TimeScale = 10.0f;
	/** 0..1 */
	UPROPERTY(EditAnywhere, BlueprintReadWrite) float FogDensity = 0.02f;
	/** Water temperature affects nothing yet but is shown on the HUD; salinity for fouling growth. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite) float WaterTempC = 24.0f;
	UPROPERTY(EditAnywhere, BlueprintReadWrite) bool bSaltWater = true;
};

USTRUCT(BlueprintType)
struct FBlueCoastServerSettings
{
	GENERATED_BODY()

	UPROPERTY(EditAnywhere, BlueprintReadWrite) FString ServerName = TEXT("Blue Coast Server");
	UPROPERTY(EditAnywhere, BlueprintReadWrite) int32 MaxPlayers = 16;
	UPROPERTY(EditAnywhere, BlueprintReadWrite) int32 Port = 7777;
	UPROPERTY(EditAnywhere, BlueprintReadWrite) FString Password;
	/** Location id from Data/World/world.json where players spawn (empty = first port). */
	UPROPERTY(EditAnywhere, BlueprintReadWrite) FString SpawnLocationId;
	UPROPERTY(EditAnywhere, BlueprintReadWrite) bool bBoatCollisions = true;
	UPROPERTY(EditAnywhere, BlueprintReadWrite) bool bAllowUnrestrictedBuilds = true;
	UPROPERTY(EditAnywhere, BlueprintReadWrite) bool bShowPlayerNames = true;
	UPROPERTY(EditAnywhere, BlueprintReadWrite) FBlueCoastEnvironment Environment;
};

UENUM(BlueprintType)
enum class ESpeedUnits : uint8
{
	Knots,
	MPH,
	KMH
};

/** Per-player options (saved locally, never replicated). */
USTRUCT(BlueprintType)
struct FBlueCoastPlayerOptions
{
	GENERATED_BODY()

	UPROPERTY(EditAnywhere, BlueprintReadWrite) FString PlayerName = TEXT("Skipper");
	UPROPERTY(EditAnywhere, BlueprintReadWrite) ESpeedUnits Units = ESpeedUnits::Knots;
	UPROPERTY(EditAnywhere, BlueprintReadWrite) float MasterVolume = 1.0f;
	UPROPERTY(EditAnywhere, BlueprintReadWrite) float EngineVolume = 1.0f;
	/** 0 Low .. 4 Cinematic (UE scalability). */
	UPROPERTY(EditAnywhere, BlueprintReadWrite) int32 GraphicsQuality = 2;   // High by default (Epic costs ~30-40 % more GPU for little visible gain)
	UPROPERTY(EditAnywhere, BlueprintReadWrite) bool bFullscreen = true;
	UPROPERTY(EditAnywhere, BlueprintReadWrite) bool bVSync = true;
	UPROPERTY(EditAnywhere, BlueprintReadWrite) float FieldOfView = 80.0f;
	UPROPERTY(EditAnywhere, BlueprintReadWrite) bool bInvertWheelSteering = false;
	UPROPERTY(EditAnywhere, BlueprintReadWrite) bool bInvertWheelPedals = false;
	UPROPERTY(EditAnywhere, BlueprintReadWrite) bool bWheelPedalFullRange = true;
	UPROPERTY(EditAnywhere, BlueprintReadWrite) float SteeringSensitivity = 1.0f;
	/** false: single-lever control box (push forward from neutral = clunk into gear, further = throttle).
	 *  true: separate gear buttons (F/N/B, A/X/B) and the throttle only sets power. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite) bool bManualGears = false;
	/** Hand throttle: keys and triggers move the lever and it stays where you leave it (detents at neutral and
	 *  in-gear idle). Off: triggers work like pedals (release = back to idle). */
	UPROPERTY(EditAnywhere, BlueprintReadWrite) bool bHandThrottle = true;
	UPROPERTY(EditAnywhere, BlueprintReadWrite) bool bRumble = true;
	UPROPERTY(EditAnywhere, BlueprintReadWrite) float RumbleStrength = 1.0f;
	UPROPERTY(EditAnywhere, BlueprintReadWrite) bool bShowCaptain = true;
	// camera
	UPROPERTY(EditAnywhere, BlueprintReadWrite) float MouseLookSensitivity = 1.0f;
	UPROPERTY(EditAnywhere, BlueprintReadWrite) bool bInvertMouseY = false;
	UPROPERTY(EditAnywhere, BlueprintReadWrite) bool bMouseLookHold = false;      // only look while holding the right mouse button
	UPROPERTY(EditAnywhere, BlueprintReadWrite) float StickLookSensitivity = 1.0f;
	UPROPERTY(EditAnywhere, BlueprintReadWrite) bool bInvertStickY = false;
	UPROPERTY(EditAnywhere, BlueprintReadWrite) float StickDeadzone = 0.15f;
	UPROPERTY(EditAnywhere, BlueprintReadWrite) float CameraAutoCenterDelay = 2.5f; // seconds; 0 = never
	UPROPERTY(EditAnywhere, BlueprintReadWrite) float CameraSmoothing = 1.0f;       // 0 = rigid
	UPROPERTY(EditAnywhere, BlueprintReadWrite) float ChaseDistance = 1.0f;
	UPROPERTY(EditAnywhere, BlueprintReadWrite) float ChaseHeight = 1.0f;
	UPROPERTY(EditAnywhere, BlueprintReadWrite) float ChaseTurnSwing = 0.4f;
	UPROPERTY(EditAnywhere, BlueprintReadWrite) float HelmHeadMotion = 0.6f;
	UPROPERTY(EditAnywhere, BlueprintReadWrite) float HelmHorizonLock = 0.5f;
	UPROPERTY(EditAnywhere, BlueprintReadWrite) bool bWheelForceFeedback = true;
	UPROPERTY(EditAnywhere, BlueprintReadWrite) float WheelForceStrength = 1.0f;
	UPROPERTY(EditAnywhere, BlueprintReadWrite) bool bInvertWheelForce = false;
	// Detailed graphics (-1 = follow the quality preset; 0 Low .. 4 Cinematic)
	UPROPERTY(EditAnywhere, BlueprintReadWrite) int32 ViewDistanceQuality = -1;
	UPROPERTY(EditAnywhere, BlueprintReadWrite) int32 ShadowQuality = -1;
	UPROPERTY(EditAnywhere, BlueprintReadWrite) int32 GlobalIlluminationQuality = -1;
	UPROPERTY(EditAnywhere, BlueprintReadWrite) int32 ReflectionQuality = -1;
	UPROPERTY(EditAnywhere, BlueprintReadWrite) int32 PostProcessQuality = -1;
	UPROPERTY(EditAnywhere, BlueprintReadWrite) int32 TextureQuality = -1;
	UPROPERTY(EditAnywhere, BlueprintReadWrite) int32 EffectsQuality = -1;
	UPROPERTY(EditAnywhere, BlueprintReadWrite) int32 FoliageQuality = -1;
	UPROPERTY(EditAnywhere, BlueprintReadWrite) int32 ShadingQuality = -1;
	/** 0 Off, 1 FXAA, 2 TAA, 3 TSR */
	UPROPERTY(EditAnywhere, BlueprintReadWrite) int32 AntiAliasing = 3;
	/** NVIDIA DLSS (needs the DLSS plugin in Plugins/): 0 Off, 1 Quality, 2 Balanced, 3 Performance, 4 Ultra Performance, 5 DLAA. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite) int32 DLSSMode = 1;
	/** DLSS Frame Generation (RTX 40/50 series only; needs the plugin's Streamline part). */
	UPROPERTY(EditAnywhere, BlueprintReadWrite) bool bFrameGeneration = false;
	UPROPERTY(EditAnywhere, BlueprintReadWrite) float ResolutionScale = 75.0f;   // TSR upscales from 75 %: near-native look, ~40 % fewer pixels shaded
	UPROPERTY(EditAnywhere, BlueprintReadWrite) bool bMotionBlur = true;
	UPROPERTY(EditAnywhere, BlueprintReadWrite) bool bDepthOfField = true;
	UPROPERTY(EditAnywhere, BlueprintReadWrite) bool bBloom = true;
	UPROPERTY(EditAnywhere, BlueprintReadWrite) bool bAmbientOcclusion = true;
	UPROPERTY(EditAnywhere, BlueprintReadWrite) bool bLensFlares = true;
	UPROPERTY(EditAnywhere, BlueprintReadWrite) bool bFilmGrain = false;
	UPROPERTY(EditAnywhere, BlueprintReadWrite) bool bHardwareRayTracing = false;   // unused: ray tracing is not in the project (kept so old settings files load)
	UPROPERTY(EditAnywhere, BlueprintReadWrite) bool bVolumetricClouds = true;
	UPROPERTY(EditAnywhere, BlueprintReadWrite) float Brightness = 2.2f;
	/** 0 = unlimited */
	UPROPERTY(EditAnywhere, BlueprintReadWrite) int32 MaxFPS = 0;
	/** 0 Fullscreen, 1 Borderless window, 2 Window */
	UPROPERTY(EditAnywhere, BlueprintReadWrite) int32 WindowMode = 1;
	/** 0 = desktop resolution */
	UPROPERTY(EditAnywhere, BlueprintReadWrite) int32 ResolutionX = 0;
	UPROPERTY(EditAnywhere, BlueprintReadWrite) int32 ResolutionY = 0;
	// World detail
	UPROPERTY(EditAnywhere, BlueprintReadWrite) float TownDensity = 1.0f;
	/** Boat detail: 0 low (static helm), 1 high (working helm on your boat), 2 ultra (working helms on every boat). */
	UPROPERTY(EditAnywhere, BlueprintReadWrite) int32 BoatDetail = 2;
	/** AI boats cruising round the islands (host / single player). */
	UPROPERTY(EditAnywhere, BlueprintReadWrite) float AIBoatCount = 10.0f;
	UPROPERTY(EditAnywhere, BlueprintReadWrite) float TownDrawDistanceKm = 5.0f;
	UPROPERTY(EditAnywhere, BlueprintReadWrite) FString LastJoinAddress = TEXT("127.0.0.1");
};

/** One boat in a player's garage. Ids refer to Data/catalog.json. Sent to the server when joining so everyone sees it. */
USTRUCT(BlueprintType)
struct FBoatLoadout
{
	GENERATED_BODY()

	UPROPERTY(EditAnywhere, BlueprintReadWrite) FString Nickname = TEXT("My Boat");
	/** Physics template in UBoatCatalog (until every catalog hull has its own physics entry). */
	UPROPERTY(EditAnywhere, BlueprintReadWrite) int32 BoatIndex = 0;
	UPROPERTY(EditAnywhere, BlueprintReadWrite) FString HullId;
	UPROPERTY(EditAnywhere, BlueprintReadWrite) float LengthM = 0.0f;
	UPROPERTY(EditAnywhere, BlueprintReadWrite) FString EngineId;
	UPROPERTY(EditAnywhere, BlueprintReadWrite) int32 EngineCount = 1;
	UPROPERTY(EditAnywhere, BlueprintReadWrite) FString Mount = TEXT("transom");
	UPROPERTY(EditAnywhere, BlueprintReadWrite) float JackPlateIn = 0.0f;
	/** Jack plate: 0 = fixed (set at the dock), 1 = hydraulic (raise / lower while driving, up to JackPlateIn of travel). */
	UPROPERTY(EditAnywhere, BlueprintReadWrite) int32 JackPlateType = 0;
	UPROPERTY(EditAnywhere, BlueprintReadWrite) FString PropId;
	/** Prop pitch in inches (0 = matched to the boat). */
	UPROPERTY(EditAnywhere, BlueprintReadWrite) int32 PropPitchIn = 0;
	/** Horsepower of each engine (0 = the boat's stock power). */
	UPROPERTY(EditAnywhere, BlueprintReadWrite) float EngineHP = 0.0f;
	UPROPERTY(EditAnywhere, BlueprintReadWrite) int32 PropBlades = 3;
	/** Prop diameter in inches (0 = matched to the engine). */
	UPROPERTY(EditAnywhere, BlueprintReadWrite) float PropDiameterIn = 0.0f;
	/** Cupped trailing edges: more bite when trimmed out / surfacing, a little more load. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite) bool bPropCupped = false;
	/** Lower-unit gear ratio (engine turns per prop turn). */
	UPROPERTY(EditAnywhere, BlueprintReadWrite) float GearRatio = 1.85f;
	/** Prop design family (BoatTuning::PropFamily). 0 = custom: blades and cup chosen by hand. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite) int32 PropFamily = 0;
	/** Prop material and finish (BoatTuning::PropFinish), e.g. polished stainless, black aluminium, nibral bronze. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite) int32 PropFinish = 4;
	UPROPERTY(EditAnywhere, BlueprintReadWrite) FString AntifoulingId = TEXT("ablative_black");
	UPROPERTY(EditAnywhere, BlueprintReadWrite) FLinearColor HullColor = FLinearColor(0.0f, 0.09f, 0.35f);
	UPROPERTY(EditAnywhere, BlueprintReadWrite) FLinearColor AccentColor = FLinearColor(0.85f, 0.86f, 0.86f);
	UPROPERTY(EditAnywhere, BlueprintReadWrite) FString Upholstery = TEXT("Bone White");
	UPROPERTY(EditAnywhere, BlueprintReadWrite) FString Stitching = TEXT("Navy");
	UPROPERTY(EditAnywhere, BlueprintReadWrite) FString SteeringWheel = TEXT("Stainless 5-spoke");
	UPROPERTY(EditAnywhere, BlueprintReadWrite) TArray<FString> Mods;
};
