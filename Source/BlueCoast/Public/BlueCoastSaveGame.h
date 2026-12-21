#pragma once

#include "CoreMinimal.h"
#include "GameFramework/SaveGame.h"
#include "BlueCoastTypes.h"
#include "BlueCoastSaveGame.generated.h"

/** Everything a player keeps between sessions: options, last server settings and the garage. */
UCLASS()
class BLUECOAST_API UBlueCoastSaveGame : public USaveGame
{
	GENERATED_BODY()

public:
	UPROPERTY() FBlueCoastPlayerOptions Options;
	UPROPERTY() FBlueCoastServerSettings LastServerSettings;
	UPROPERTY() TArray<FBoatLoadout> Garage;
	UPROPERTY() int32 SelectedBoat = 0;
};
