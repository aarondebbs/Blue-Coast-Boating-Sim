#pragma once

#include "CoreMinimal.h"
#include "GameFramework/GameStateBase.h"
#include "BlueCoastTypes.h"
#include "BlueCoastGameState.generated.h"

/**
 * Replicates the server's world conditions to every player and applies them locally:
 * sun angle (time of day), fog, and the wind field boats feel. Wave height is applied to the ocean water body
 * by swapping its wave asset to the closest sea-state preset (assets listed in SeaStateWaveAssets).
 */
UCLASS(Config = Game)
class BLUECOAST_API ABlueCoastGameState : public AGameStateBase
{
	GENERATED_BODY()

public:
	ABlueCoastGameState();

	virtual void GetLifetimeReplicatedProps(TArray<FLifetimeProperty>& OutLifetimeProps) const override;
	virtual void Tick(float DeltaSeconds) override;
	virtual void BeginPlay() override;

	/** Server only. */
	void SetEnvironment(const FBlueCoastEnvironment& NewEnv);
	const FBlueCoastEnvironment& GetEnvironment() const { return Env; }
	void SetServerName(const FString& Name) { ServerName = Name; }
	const FString& GetServerName() const { return ServerName; }
	bool AreBoatCollisionsEnabled() const { return bBoatCollisions; }
	void SetBoatCollisions(bool b) { bBoatCollisions = b; }

	/** Current time of day in hours (advances locally between replications). */
	float GetTimeOfDay() const { return LocalTimeOfDay; }
	/** Wind velocity (m/s, world space, the direction the air moves) including gusts at this location and time. */
	FVector GetWindAt(const FVector& WorldLocation) const;

	/** Optional wave assets for sea states (calm..storm), e.g. /Game/Water/Waves/GW_Calm. Edit in DefaultGame.ini. */
	UPROPERTY(Config, EditAnywhere, Category = "Environment") TArray<FSoftObjectPath> SeaStateWaveAssets;
	/** Significant wave height (m) each SeaStateWaveAssets entry represents. */
	UPROPERTY(Config, EditAnywhere, Category = "Environment") TArray<float> SeaStateWaveHeights;

private:
	UFUNCTION() void OnRep_Environment();
	void ApplyEnvironmentToWorld();
	void ApplySun();
	void ApplyWeatherLight();
	void ApplySeaState();

	UPROPERTY(ReplicatedUsing = OnRep_Environment) FBlueCoastEnvironment Env;
	UPROPERTY(Replicated) FString ServerName;
	UPROPERTY(Replicated) bool bBoatCollisions = true;
	/** Server time-of-day snapshot; clients extrapolate from it. */
	UPROPERTY(Replicated) float ServerTimeOfDay = 14.0f;

	float LocalTimeOfDay = 14.0f;
	float SunUpdateAccum = 0.0f;
	float LastSunElevation = -1000.0f, LastSunAzimuth = -1000.0f;   // last applied: the sun is only re-aimed when it has moved
	int32 AppliedWaveIndex = -1;
	float AppliedWaveHeight = -1.0f;
	float AppliedWaveWindDeg = -1000.0f;
	float BaseSunIntensity = -1.0f;
	float BaseSkyIntensity = -1.0f;
	UPROPERTY(Transient) TObjectPtr<class UWaterWavesBase> GeneratedWaves;
};
