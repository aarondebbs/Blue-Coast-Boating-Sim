#pragma once

#include "CoreMinimal.h"
#include "Components/SceneComponent.h"
#include "BoatSprayComponent.generated.h"

class UInstancedStaticMeshComponent;
class ABoatPawn;

/**
 * Water effects of a boat, simulated on every machine from the boat's own motion (nothing extra is sent over the network):
 *  - bow spray where the hull cuts the water, growing with speed and moving aft as the boat gets on plane,
 *  - slap bursts when the bow drops into a wave,
 *  - prop wash at the stern under power, and a rooster tail when trimmed up at speed,
 *  - a foam trail on the water that spreads and fades behind the boat.
 * Drawn as instanced soft white puffs (materials /Game/FX/M_SprayDrop and M_SprayFoam, made by Tools/Unreal/setup_world.py).
 */
UCLASS(ClassGroup = (BlueCoast))
class BLUECOAST_API UBoatSprayComponent : public USceneComponent
{
	GENERATED_BODY()

public:
	UBoatSprayComponent();

	virtual void BeginPlay() override;
	virtual void TickComponent(float DeltaTime, ELevelTick TickType, FActorComponentTickFunction* ThisTickFunction) override;

	/** Overall amount of spray (1 = realistic). */
	UPROPERTY(EditAnywhere, Category = "Spray") float Intensity = 1.0f;
	UPROPERTY(EditAnywhere, Category = "Spray") int32 MaxParticles = 2400;

private:
	struct FParticle
	{
		FVector P;
		FVector V;
		float Age = 0.0f;
		float Life = 0.0f;
		float Size = 0.0f;
		float WaterZ = 0.0f;
		bool bFoam = false;
	};

	void Emit(const FVector& Pos, const FVector& Vel, float Size, float Life, bool bFoam, float WaterZ);
	void EmitRate(float& Accum, float Rate, float Dt, TFunctionRef<void()> Fn);

	UPROPERTY() TObjectPtr<UInstancedStaticMeshComponent> Puffs;
	UPROPERTY() TObjectPtr<UInstancedStaticMeshComponent> FoamPatches;
	TArray<FTransform> FoamXforms;

	TArray<FParticle> Particles;
	TArray<FTransform> Xforms;
	int32 NextSlot = 0;
	int32 FoamSampleCursor = 0;
	float BowAccum = 0.0f;
	float WashAccum = 0.0f;
	float FoamAccum = 0.0f;
	float WashFoamAccum = 0.0f;
	float TellAccum = 0.0f;
	float SlapCooldown = 0.0f;
	float PrevBowGap = 0.0f;
	bool bReady = false;
};
