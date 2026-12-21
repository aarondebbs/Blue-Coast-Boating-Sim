#pragma once

#include "CoreMinimal.h"
#include "Engine/GameInstance.h"
#include "BlueCoastTypes.h"
#include "BlueCoastGameInstance.generated.h"

class UBlueCoastSaveGame;

/**
 * Lives for the whole game session (survives map travel).
 * Hosting = open the world map as a listen server; joining = travel to host IP:port. Players forward UDP 7777 on the host.
 * Shows a loading screen during every map load and keeps the local save (options, server settings, garage).
 */
UCLASS()
class BLUECOAST_API UBlueCoastGameInstance : public UGameInstance
{
	GENERATED_BODY()

public:
	virtual void Init() override;
	virtual void Shutdown() override;

	/** Open the world as a listen server with these settings. */
	UFUNCTION(BlueprintCallable, Category = "Network") void HostGame(const FBlueCoastServerSettings& Settings);
	/** Connect to "ip" or "ip:port". */
	UFUNCTION(BlueprintCallable, Category = "Network") void JoinGame(const FString& Address);
	/** Disconnect / stop hosting and return to the main menu. */
	UFUNCTION(BlueprintCallable, Category = "Network") void ReturnToMainMenu();
	/** Single-player free roam (no listen socket). */
	UFUNCTION(BlueprintCallable, Category = "Network") void PlayOffline(const FBlueCoastServerSettings& Settings);

	UFUNCTION(BlueprintCallable, Category = "Save") void SaveAll();
	UFUNCTION(BlueprintCallable, Category = "Options") void ApplyOptions();

	FBlueCoastPlayerOptions& GetOptions() { return Options; }
	FBlueCoastServerSettings& GetServerSettings() { return ServerSettings; }
	TArray<FBoatLoadout>& GetGarage() { return Garage; }
	int32 GetSelectedBoat() const { return SelectedBoat; }
	void SetSelectedBoat(int32 Index) { SelectedBoat = Garage.Num() ? FMath::Clamp(Index, 0, Garage.Num() - 1) : 0; }
	const FBoatLoadout* GetSelectedLoadout() const { return Garage.IsValidIndex(SelectedBoat) ? &Garage[SelectedBoat] : nullptr; }

	/** True on the first world load of the session (the main menu is shown on top of the world). */
	bool ShouldShowMainMenu() const { return bShowMainMenu; }
	void SetShowMainMenu(bool b) { bShowMainMenu = b; }

	/** Map that holds the open world. Change in DefaultGame.ini: [/Script/BlueCoast.BlueCoastGameInstance] WorldMap=/Game/Maps/BlueCoastWorld */
	UPROPERTY(Config, EditAnywhere, Category = "Maps") FString WorldMap = TEXT("/Game/Maps/BlueCoastWorld");
	UPROPERTY(Config, EditAnywhere, Category = "Maps") FString MenuMap = TEXT("/Game/Maps/BlueCoastWorld");

	/** Status text shown on the loading screen and main menu (e.g. connection errors). */
	FString StatusMessage;

private:
	void LoadAll();
	void EnsureDefaultGarage();
	void BeginLoadingScreen(const FString& MapName);
	void EndLoadingScreen(UWorld* LoadedWorld);
	void HandleNetworkFailure(UWorld* World, class UNetDriver* NetDriver, ENetworkFailure::Type FailureType, const FString& ErrorString);
	void HandleTravelFailure(UWorld* World, ETravelFailure::Type FailureType, const FString& ErrorString);
	FString BuildTravelOptions(const FBlueCoastServerSettings& Settings, bool bListen) const;

	FBlueCoastPlayerOptions Options;
	FBlueCoastServerSettings ServerSettings;
	TArray<FBoatLoadout> Garage;
	int32 SelectedBoat = 0;
	bool bShowMainMenu = true;
	FDelegateHandle PreLoadHandle;
	FDelegateHandle PostLoadHandle;
};
