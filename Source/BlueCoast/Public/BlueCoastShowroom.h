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
class ABoatPawn;

/**
 * The garage / main menu stage: a closed studio far above the map with a turntable, studio lights and a camera.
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

	/** Where the studio sits (far above the sea, so the world never shows through). */
	static FVector StageLocation() { return FVector(0.0f, 0.0f, 400000.0f); }

	/** Manual orbit from the garage (gamepad right stick / mouse): adds to the turntable angle. */
	void AddOrbit(float DeltaYawDeg) { ManualYaw += DeltaYawDeg; }

private:
	UStaticMeshComponent* AddSlab(const FName& Name, const FVector& Loc, const FVector& SizeM, const FLinearColor& Color, UStaticMesh* Mesh);
	void RefreshPreview();
	void FrameCamera(float Dt, bool bSnap);

	UPROPERTY(VisibleAnywhere) TObjectPtr<USceneComponent> Root;
	UPROPERTY(VisibleAnywhere) TObjectPtr<UStaticMeshComponent> Turntable;
	UPROPERTY(VisibleAnywhere) TObjectPtr<UCameraComponent> Camera;
	UPROPERTY() TArray<TObjectPtr<UStaticMeshComponent>> Slabs;
	UPROPERTY() TArray<TObjectPtr<USpotLightComponent>> Spots;
	UPROPERTY() TObjectPtr<UPointLightComponent> Fill;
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
