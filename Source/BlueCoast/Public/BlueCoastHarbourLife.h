#pragma once

#include "CoreMinimal.h"
#include "GameFramework/Actor.h"
#include "BlueCoastHarbourLife.generated.h"

class UStaticMeshComponent;
class UBoxComponent;
class UPointLightComponent;
class UMaterialInterface;
class UWaterBodyComponent;

/**
 * Life in the harbours, built once the terrain has laid out its ports (ABlueCoastTerrain::BuildPorts):
 *  - boats moored at the marina berths (bow-in) and along the port piers (stern-to), riding the real waves,
 *  - quay lamps that light up from dusk to dawn (the nearest ones cast real light),
 *  - gulls circling and gliding over each harbour.
 * Built the same way on every machine from fixed inputs, so nothing is replicated: a dedicated server builds only the
 * moored boats' collision; players' machines also draw them and add the lamps and gulls.
 */
UCLASS()
class BLUECOAST_API ABlueCoastHarbourLife : public AActor
{
	GENERATED_BODY()

public:
	ABlueCoastHarbourLife();
	virtual void Tick(float DeltaSeconds) override;

	/** True if a moored boat could lie within RadiusCm of this point (used so traffic never spawns inside one). */
	static bool IsNearMooring(const UWorld* World, const FVector& Where, float RadiusCm);

private:
	struct FMoored
	{
		TObjectPtr<UStaticMeshComponent> Mesh;
		TObjectPtr<UBoxComponent> Box;
		FVector Centre = FVector::ZeroVector;   // waterline centre
		float Yaw = 0.0f;
		float HalfLength = 400.0f, HalfBeam = 120.0f, KeelBelowWater = 30.0f, BoxHalfZ = 60.0f;
		float Z = 0.0f, Pitch = 0.0f, Roll = 0.0f;   // smoothed motion
		float Phase = 0.0f;
	};
	struct FGull
	{
		TObjectPtr<UStaticMeshComponent> Body, WingL, WingR;
		FVector Centre = FVector::ZeroVector;
		float Radius = 6000.0f, Height = 2500.0f, Speed = 0.12f, Angle = 0.0f, FlapPhase = 0.0f, Glide = 0.0f;
	};
	struct FLamp
	{
		FVector Head = FVector::ZeroVector;
		TObjectPtr<UStaticMeshComponent> Globe;
	};

	void Build();
	void UpdateMoored(float Dt, const FVector& Cam);
	void UpdateGulls(float Dt, const FVector& Cam);
	void UpdateLamps(const FVector& Cam);
	float WaterZ(const FVector& P) const;
	float CalmWaterZ(const FVector& P) const;
	UMaterialInterface* Colour(const FLinearColor& C, float Rough = 0.7f, float Metal = 0.0f);
	UStaticMeshComponent* NewMesh(class UStaticMesh* Mesh, UMaterialInterface* Mat, bool bMovable);

	bool bBuilt = false;
	float MotionTimer = 0.0f;
	float LampTimer = 0.0f;
	bool bLampsOn = false;
	TWeakObjectPtr<UWaterBodyComponent> Water;
	TArray<FMoored> Moored;
	TArray<FGull> Gulls;
	TArray<FLamp> Lamps;
	UPROPERTY() TArray<TObjectPtr<UPointLightComponent>> LampLights;
	UPROPERTY() TArray<TObjectPtr<UObject>> Keep;   // components and materials made here
	UPROPERTY() TObjectPtr<UMaterialInterface> GlobeOff;
	UPROPERTY() TObjectPtr<UMaterialInterface> GlobeOn;
};
