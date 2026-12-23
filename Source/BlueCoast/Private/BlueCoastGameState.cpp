#include "BlueCoastGameState.h"

#include "Components/ExponentialHeightFogComponent.h"
#include "Engine/DirectionalLight.h"
#include "Engine/ExponentialHeightFog.h"
#include "Engine/World.h"
#include "EngineUtils.h"
#include "Net/UnrealNetwork.h"
#include "WaterBodyActor.h"
#include "WaterWaves.h"
#include "GerstnerWaterWaves.h"
#include "Components/DirectionalLightComponent.h"
#include "Components/SkyLightComponent.h"
#include "Engine/SkyLight.h"

ABlueCoastGameState::ABlueCoastGameState()
{
	PrimaryActorTick.bCanEverTick = true;
	PrimaryActorTick.TickInterval = 0.0f;
}

void ABlueCoastGameState::GetLifetimeReplicatedProps(TArray<FLifetimeProperty>& OutLifetimeProps) const
{
	Super::GetLifetimeReplicatedProps(OutLifetimeProps);
	DOREPLIFETIME(ABlueCoastGameState, Env);
	DOREPLIFETIME(ABlueCoastGameState, ServerName);
	DOREPLIFETIME(ABlueCoastGameState, bBoatCollisions);
	DOREPLIFETIME(ABlueCoastGameState, ServerTimeOfDay);
}

void ABlueCoastGameState::BeginPlay()
{
	Super::BeginPlay();
	LocalTimeOfDay = HasAuthority() ? Env.TimeOfDayH : ServerTimeOfDay;
	ApplyEnvironmentToWorld();
}

void ABlueCoastGameState::SetEnvironment(const FBlueCoastEnvironment& NewEnv)
{
	if (!HasAuthority())
	{
		return;
	}
	Env = NewEnv;
	Env.WindSpeedKn = FMath::Clamp(Env.WindSpeedKn, 0.0f, 70.0f);
	Env.WaveHeightM = FMath::Clamp(Env.WaveHeightM, 0.0f, 8.0f);
	Env.TimeOfDayH = FMath::Fmod(FMath::Max(Env.TimeOfDayH, 0.0f), 24.0f);
	LocalTimeOfDay = Env.TimeOfDayH;
	ServerTimeOfDay = LocalTimeOfDay;
	ApplyEnvironmentToWorld();
}

void ABlueCoastGameState::OnRep_Environment()
{
	LocalTimeOfDay = ServerTimeOfDay;
	ApplyEnvironmentToWorld();
}

void ABlueCoastGameState::Tick(float DeltaSeconds)
{
	Super::Tick(DeltaSeconds);
	LocalTimeOfDay = FMath::Fmod(LocalTimeOfDay + DeltaSeconds * Env.TimeScale / 3600.0f, 24.0f);
	if (HasAuthority())
	{
		ServerTimeOfDay = LocalTimeOfDay;
	}
	else if (FMath::Abs(LocalTimeOfDay - ServerTimeOfDay) > 0.25f && FMath::Abs(LocalTimeOfDay - ServerTimeOfDay) < 23.75f)
	{
		LocalTimeOfDay = ServerTimeOfDay; // resync after a big drift
	}
	SunUpdateAccum += DeltaSeconds;
	if (SunUpdateAccum > 0.5f)
	{
		SunUpdateAccum = 0.0f;
		ApplySun();
	}
}

void ABlueCoastGameState::ApplySun()
{
	UWorld* World = GetWorld();
	if (!World)
	{
		return;
	}
	// Simple solar path: sunrise 06:00, noon elevation 62 deg, sunset 18:00; the sun moves from east to west.
	const float H = LocalTimeOfDay;
	const float Elevation = 62.0f * FMath::Sin(PI * (H - 6.0f) / 12.0f);
	const float Azimuth = 90.0f + 180.0f * (H - 6.0f) / 12.0f;
	// Every turn of the sun throws away the cached virtual shadow maps of everything in view (towns: hundreds of
	// thousands of instances) and re-renders them: only re-aim it once it has moved 0.4 deg (invisible in a shadow).
	if (FMath::Abs(Elevation - LastSunElevation) < 0.4f && FMath::Abs(Azimuth - LastSunAzimuth) < 0.4f)
	{
		return;
	}
	LastSunElevation = Elevation;
	LastSunAzimuth = Azimuth;
	for (TActorIterator<ADirectionalLight> It(World); It; ++It)
	{
		It->SetActorRotation(FRotator(-Elevation, Azimuth + 180.0f, 0.0f));
		break; // the main sun only
	}
}

void ABlueCoastGameState::ApplyWeatherLight()
{
	UWorld* World = GetWorld();
	if (!World)
	{
		return;
	}
	// Cloud cover dims and softens the sun; the sky light carries more of the (grey) light.
	float SunScale = 1.0f, SkyScale = 1.0f;
	switch (Env.Weather)
	{
	case EWeatherPreset::Clear:       SunScale = 1.0f;  SkyScale = 1.0f;  break;
	case EWeatherPreset::FairCumulus: SunScale = 0.9f;  SkyScale = 1.0f;  break;
	case EWeatherPreset::Overcast:    SunScale = 0.25f; SkyScale = 0.85f; break;
	case EWeatherPreset::Rain:        SunScale = 0.12f; SkyScale = 0.6f;  break;
	case EWeatherPreset::Storm:       SunScale = 0.05f; SkyScale = 0.4f;  break;
	case EWeatherPreset::Fog:         SunScale = 0.35f; SkyScale = 0.8f;  break;
	}
	for (TActorIterator<ADirectionalLight> It(World); It; ++It)
	{
		if (UDirectionalLightComponent* C = Cast<UDirectionalLightComponent>(It->GetLightComponent()))
		{
			if (BaseSunIntensity < 0.0f)
			{
				BaseSunIntensity = C->Intensity;
			}
			C->SetIntensity(BaseSunIntensity * SunScale);
			C->SetLightSourceAngle(SunScale < 0.5f ? 5.0f : 0.53f); // diffuse sun behind cloud: soft shadows
		}
		break;
	}
	for (TActorIterator<ASkyLight> It(World); It; ++It)
	{
		if (USkyLightComponent* C = It->GetLightComponent())
		{
			if (BaseSkyIntensity < 0.0f)
			{
				BaseSkyIntensity = C->Intensity;
			}
			C->SetIntensity(BaseSkyIntensity * SkyScale);
		}
		break;
	}
}

void ABlueCoastGameState::ApplySeaState()
{
	UWorld* World = GetWorld();
	if (!World)
	{
		return;
	}
	// Optional hand-made wave assets (DefaultGame.ini) win; otherwise generate a sea from wave height + wind.
	if (SeaStateWaveAssets.Num() > 0 && SeaStateWaveAssets.Num() == SeaStateWaveHeights.Num())
	{
		int32 Best = 0;
		for (int32 i = 1; i < SeaStateWaveHeights.Num(); ++i)
		{
			if (FMath::Abs(SeaStateWaveHeights[i] - Env.WaveHeightM) < FMath::Abs(SeaStateWaveHeights[Best] - Env.WaveHeightM))
			{
				Best = i;
			}
		}
		if (Best != AppliedWaveIndex)
		{
			if (UWaterWavesBase* Waves = Cast<UWaterWavesBase>(SeaStateWaveAssets[Best].TryLoad()))
			{
				for (TActorIterator<AWaterBody> It(World); It; ++It)
				{
					if (It->GetWaterBodyType() == EWaterBodyType::Ocean)
					{
						It->SetWaterWaves(Waves);
					}
				}
				AppliedWaveIndex = Best;
			}
		}
		return;
	}

	const float Hs = FMath::Clamp(Env.WaveHeightM, 0.0f, 8.0f);
	if (FMath::Abs(Hs - AppliedWaveHeight) < 0.01f && FMath::Abs(Env.WindFromDeg - AppliedWaveWindDeg) < 1.0f)
	{
		return;
	}
	AppliedWaveHeight = Hs;
	AppliedWaveWindDeg = Env.WindFromDeg;

	// Gerstner sea: a sum of 16 wave trains. Significant height Hs ~ 6.5 x the largest amplitude for this spread;
	// the longest waves grow with the sea (~30 x Hs, wind sea), short ripples stay ~1.5 m. Low steepness = rolling,
	// realistic swells instead of spiky "cartoon" waves. Units: cm.
	UGerstnerWaterWaves* Waves = NewObject<UGerstnerWaterWaves>(this);
	UGerstnerWaterWaveGeneratorSimple* Gen = NewObject<UGerstnerWaterWaveGeneratorSimple>(Waves);
	Gen->NumWaves = 16;
	Gen->Seed = 1234;
	Gen->MinWavelength = 150.0f;
	Gen->MaxWavelength = FMath::Max(Hs * 3000.0f, 800.0f);
	Gen->WavelengthFalloff = 2.0f;
	Gen->MaxAmplitude = FMath::Max(Hs * 100.0f / 6.5f, 0.5f);
	Gen->MinAmplitude = FMath::Max(Gen->MaxAmplitude * 0.04f, 0.2f);
	Gen->AmplitudeFalloff = 2.0f;
	Gen->WindAngleDeg = Env.WindFromDeg + 180.0f; // waves run downwind
	Gen->DirectionAngularSpreadDeg = 70.0f;
	Gen->SmallWaveSteepness = 0.25f;
	Gen->LargeWaveSteepness = Hs > 2.5f ? 0.2f : 0.12f;
	Gen->SteepnessFalloff = 1.0f;
	Waves->GerstnerWaveGenerator = Gen;
	Waves->RecomputeWaves(false);
	for (TActorIterator<AWaterBody> It(World); It; ++It)
	{
		if (It->GetWaterBodyType() == EWaterBodyType::Ocean)
		{
			It->SetWaterWaves(Waves);
		}
	}
	GeneratedWaves = Waves;
}

void ABlueCoastGameState::ApplyEnvironmentToWorld()
{
	UWorld* World = GetWorld();
	if (!World)
	{
		return;
	}
	ApplySun();

	float Fog = Env.FogDensity;
	switch (Env.Weather)
	{
	case EWeatherPreset::Overcast: Fog = FMath::Max(Fog, 0.035f); break;
	case EWeatherPreset::Rain:     Fog = FMath::Max(Fog, 0.06f); break;
	case EWeatherPreset::Storm:    Fog = FMath::Max(Fog, 0.09f); break;
	case EWeatherPreset::Fog:      Fog = FMath::Max(Fog, 0.4f); break;
	default: break;
	}
	for (TActorIterator<AExponentialHeightFog> It(World); It; ++It)
	{
		if (UExponentialHeightFogComponent* C = It->GetComponent())
		{
			C->SetFogDensity(Fog);
		}
	}

	ApplyWeatherLight();
	ApplySeaState();
}

FVector ABlueCoastGameState::GetWindAt(const FVector& WorldLocation) const
{
	const float Time = GetServerWorldTimeSeconds();
	// Gusts: slow + fast noise, coherent over ~200 m, so nearby boats feel the same gust.
	const float P = WorldLocation.X / 20000.0f + WorldLocation.Y / 23000.0f;
	const float Gust = 0.65f * FMath::PerlinNoise1D(Time * 0.07f + P) + 0.35f * FMath::PerlinNoise1D(Time * 0.31f + P * 2.3f);
	const float Speed = Env.WindSpeedKn * 0.514444f * FMath::Max(0.0f, 1.0f + Env.Gustiness * Gust * 1.6f);
	// Wind FROM WindFromDeg (0 = north = +X in our world), so the air moves the opposite way.
	const float ToRad = FMath::DegreesToRadians(Env.WindFromDeg + 180.0f + 8.0f * Gust);
	return FVector(FMath::Cos(ToRad), FMath::Sin(ToRad), 0.0f) * Speed;
}
