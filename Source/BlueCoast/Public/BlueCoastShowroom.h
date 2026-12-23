#pragma once

#include "CoreMinimal.h"
#include "GameFramework/Actor.h"
#include "BlueCoastShowroom.generated.h"

class UStaticMeshComponent;
class UStaticMesh;
class UMaterialInterface;
class UCameraComponent;
class USpotLightComponent;
class UPointLightComponent;
class URectLightComponent;
class ABoatPawn;

/**
 * The garage / main menu stage: the selected boat afloat in the real harbour, in the world's own light, turning slowly
 * under an orbiting camera.
 * Local only (never replicated). It shows the selected garage boat turning slowly and refreshes the boat
 * whenever the garage build changes, so every edit is visible at once.
 */
UCLASS(NotPlaceable)
class BLUECOAST_API ABlueCoastShowroom : public AActor
{
	GENERATED_BODY()

public:
	ABlueCoastShowroom();

	virtual void BeginPlay() override;
	virtual void EndPlay(const EEndPlayReason::Type Reason) override;
	virtual void Tick(float DeltaSeconds) override;

	/** Where the garage stage goes: the player's own boat in the harbour, else the default harbour start. */
	static FVector StageLocation(const UWorld* World, const APawn* PlayerBoat);

	/** Manual orbit from the garage (gamepad right stick / mouse): adds to the turntable angle. */
	void AddOrbit(float DeltaYawDeg) { ManualYaw += DeltaYawDeg; }

private:
	UStaticMeshComponent* AddSlab(const FName& Name, const FVector& Loc, const FVector& SizeM, const FLinearColor& Color, UStaticMesh* Mesh, float Roughness = 0.85f, float Metallic = 0.0f);
	void RefreshPreview();
	void FrameCamera(float Dt, bool bSnap);
	float WaterZ(const FVector& P) const;
	TWeakObjectPtr<class UWaterBodyComponent> Water;
	float SmoothSeaZ = 0.0f;
	bool bHaveSeaZ = false;

	UPROPERTY(VisibleAnywhere) TObjectPtr<USceneComponent> Root;
	UPROPERTY(VisibleAnywhere) TObjectPtr<UStaticMeshComponent> Turntable;
	UPROPERTY(VisibleAnywhere) TObjectPtr<UCameraComponent> Camera;
	UPROPERTY() TArray<TObjectPtr<UStaticMeshComponent>> Slabs;
	UPROPERTY() TArray<TObjectPtr<USpotLightComponent>> Spots;
	UPROPERTY() TObjectPtr<UPointLightComponent> Fill;
	UPROPERTY() TArray<TObjectPtr<URectLightComponent>> Softboxes;
	UPROPERTY() TObjectPtr<UStaticMeshComponent> TurntableRim;
	/** World sun, sky light and fog hidden while the studio is up (they leak into the closed room and wash it out). */
	TArray<TWeakObjectPtr<USceneComponent>> HiddenWorldLighting;
	void HideWorldLighting(bool bHide);
	UPROPERTY() TObjectPtr<UStaticMesh> CubeMesh;
	UPROPERTY() TObjectPtr<UStaticMesh> CylinderMesh;
	UPROPERTY() TObjectPtr<UMaterialInterface> BaseMaterial;
	UPROPERTY() TObjectPtr<ABoatPawn> Preview;

	FString LastLoadoutText;
	float PollTimer = 0.0f;
	float SpinYaw = 0.0f;
	float ManualYaw = 0.0f;
	float CamDistance = 1200.0f;
	float CamHeight = 300.0f;
};
