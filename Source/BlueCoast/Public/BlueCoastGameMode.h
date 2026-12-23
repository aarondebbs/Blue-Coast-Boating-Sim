#pragma once

#include "CoreMinimal.h"
#include "GameFramework/GameModeBase.h"
#include "BlueCoastTypes.h"
#include "BlueCoastGameMode.generated.h"

class ABoatPawn;
class ABlueCoastLocations;

/**
 * Server-side rules: spawns each player's boat at the chosen port, applies the loadout the client brings from its garage
 * (so every player sees it), and pushes the host's server settings (weather etc.) into the replicated game state.
 */
UCLASS()
class BLUECOAST_API ABlueCoastGameMode : public AGameModeBase
{
	GENERATED_BODY()

public:
	ABlueCoastGameMode();

	virtual void InitGame(const FString& MapName, const FString& Options, FString& ErrorMessage) override;
	virtual void InitGameState() override;
	virtual APawn* SpawnDefaultPawnAtTransform_Implementation(AController* NewPlayer, const FTransform& SpawnTransform) override;
	virtual FTransform GetSpawnTransformFor(AController* Player) const;
	virtual void RestartPlayer(AController* NewPlayer) override;
	virtual void StartPlay() override;

	/** Replace the player's boat with the next (+1) or previous (-1) boat in the catalog, at the same spot. */
	UFUNCTION(BlueprintCallable, Category = "Boats")
	void SwitchBoat(APlayerController* PC, int32 Direction);

	/** Respawn the player's boat with this garage loadout (at the same spot). */
	void ApplyLoadout(APlayerController* PC, const FBoatLoadout& Loadout);

protected:
	/** Class used for every boat. Set a Blueprint subclass here to assign an engine sound etc. */
	UPROPERTY(EditDefaultsOnly, Category = "Boats")
	TSubclassOf<ABoatPawn> BoatClass;

	UPROPERTY(EditDefaultsOnly, Category = "Boats")
	int32 StartingBoatIndex = 0;

private:
	ABoatPawn* SpawnBoat(int32 Index, const FTransform& Transform, const FBoatLoadout* Loadout = nullptr);
	ABlueCoastLocations* GetLocations() const;

	void SpawnTraffic();
	/** Once the harbours are built: move players still at their first start point to their harbour's pier heads, then
	 *  start the traffic (the loading screen covers both). */
	void WaitForHarbours();
	bool bHarboursReady = false;
	TMap<TWeakObjectPtr<AController>, TPair<int32, FVector>> FirstSpawns;   // slot and where the boat first appeared
	FTimerHandle TrafficTimer;
	FString SpawnLocationOverride;
	int32 SpawnCounter = 0;
};
