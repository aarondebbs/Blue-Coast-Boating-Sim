#pragma once

#include "CoreMinimal.h"
#include "GameFramework/GameModeBase.h"
#include "BlueCoastGameMode.generated.h"

class ABoatPawn;

UCLASS()
class BLUECOAST_API ABlueCoastGameMode : public AGameModeBase
{
	GENERATED_BODY()

public:
	ABlueCoastGameMode();

	/** Replace the player's boat with the next (+1) or previous (-1) boat in the catalog, at the same spot. */
	UFUNCTION(BlueprintCallable, Category = "Boats")
	void SwitchBoat(APlayerController* PC, int32 Direction);

	virtual APawn* SpawnDefaultPawnAtTransform_Implementation(AController* NewPlayer, const FTransform& SpawnTransform) override;

protected:
	/** Class used for every boat. Set a Blueprint subclass here to assign an engine sound etc. */
	UPROPERTY(EditDefaultsOnly, Category = "Boats")
	TSubclassOf<ABoatPawn> BoatClass;

	UPROPERTY(EditDefaultsOnly, Category = "Boats")
	int32 StartingBoatIndex = 0;

private:
	ABoatPawn* SpawnBoat(int32 Index, const FTransform& Transform);
};
