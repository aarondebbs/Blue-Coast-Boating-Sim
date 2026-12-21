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
struct FEnvironmentSettings
{
	GENERATED_BODY()

	UPROPERTY(EditAnywhere, BlueprintReadWrite) EWeatherPreset Weather = EWeatherPreset::FairCumulus;
	/** Mean wind speed in knots and the direction it blows FROM (degrees, 0 = north). */
	UPROPERTY(EditAnywhere, BlueprintReadWrite) float WindSpeedKn = 10.0f;
	UPROPERTY(EditAnywhere, BlueprintReadWrite) float WindFromDeg = 220.0f;
	/** Gust strength as a fraction of mean wind (0..1). */
	UPROPERTY(EditAnywhere, BlueprintReadWrite) float Gustiness = 0.3f;
	/** Significant wave height in metres (sea state). */
	UPROPERTY(EditAnywhere, BlueprintReadWrite) float WaveHeightM = 0.6f;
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
struct FServerSettings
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
	UPROPERTY(EditAnywhere, BlueprintReadWrite) FEnvironmentSettings Environment;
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
struct FPlayerOptions
{
	GENERATED_BODY()

	UPROPERTY(EditAnywhere, BlueprintReadWrite) FString PlayerName = TEXT("Skipper");
	UPROPERTY(EditAnywhere, BlueprintReadWrite) ESpeedUnits Units = ESpeedUnits::Knots;
	UPROPERTY(EditAnywhere, BlueprintReadWrite) float MasterVolume = 1.0f;
	UPROPERTY(EditAnywhere, BlueprintReadWrite) float EngineVolume = 1.0f;
	/** 0 Low .. 4 Cinematic (UE scalability). */
	UPROPERTY(EditAnywhere, BlueprintReadWrite) int32 GraphicsQuality = 3;
	UPROPERTY(EditAnywhere, BlueprintReadWrite) bool bFullscreen = true;
	UPROPERTY(EditAnywhere, BlueprintReadWrite) bool bVSync = true;
	UPROPERTY(EditAnywhere, BlueprintReadWrite) float FieldOfView = 80.0f;
	UPROPERTY(EditAnywhere, BlueprintReadWrite) bool bInvertWheelSteering = false;
	UPROPERTY(EditAnywhere, BlueprintReadWrite) bool bInvertWheelPedals = false;
	UPROPERTY(EditAnywhere, BlueprintReadWrite) bool bWheelPedalFullRange = true;
	UPROPERTY(EditAnywhere, BlueprintReadWrite) float SteeringSensitivity = 1.0f;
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
	UPROPERTY(EditAnywhere, BlueprintReadWrite) FString PropId;
	UPROPERTY(EditAnywhere, BlueprintReadWrite) int32 PropPitchIn = 21;
	UPROPERTY(EditAnywhere, BlueprintReadWrite) FString AntifoulingId = TEXT("ablative_black");
	UPROPERTY(EditAnywhere, BlueprintReadWrite) FLinearColor HullColor = FLinearColor(0.0f, 0.09f, 0.35f);
	UPROPERTY(EditAnywhere, BlueprintReadWrite) FLinearColor AccentColor = FLinearColor(0.85f, 0.86f, 0.86f);
	UPROPERTY(EditAnywhere, BlueprintReadWrite) FString Upholstery = TEXT("Bone White");
	UPROPERTY(EditAnywhere, BlueprintReadWrite) FString Stitching = TEXT("Navy");
	UPROPERTY(EditAnywhere, BlueprintReadWrite) FString SteeringWheel = TEXT("Stainless 5-spoke");
	UPROPERTY(EditAnywhere, BlueprintReadWrite) TArray<FString> Mods;
};
