#pragma once

#include "CoreMinimal.h"
#include "GameFramework/PlayerController.h"
#include "BlueCoastTypes.h"
#include "BlueCoastPlayerController.generated.h"

class SWidget;

/**
 * Owns the menus (main menu at startup, pause menu in game) and the client->server requests:
 * sending the selected garage boat (so everyone sees your build), swapping boats, and (host) live environment changes.
 * Pause menu: Esc on keyboard, Start/Options on a gamepad, or the wheel's mapped Menu button.
 */
UCLASS()
class BLUECOAST_API ABlueCoastPlayerController : public APlayerController
{
	GENERATED_BODY()

public:
	ABlueCoastPlayerController();

	virtual void BeginPlay() override;
	virtual void EndPlay(const EEndPlayReason::Type Reason) override;
	virtual void SetupInputComponent() override;
	virtual void OnPossess(APawn* InPawn) override;
	virtual void AcknowledgePossession(APawn* P) override;

	void ShowMainMenu();
	void TogglePauseMenu();
	void CloseMenus();
	bool IsMenuOpen() const { return MenuWidget.IsValid(); }

	/** Cut to the garage studio (turntable with your selected boat), fading in from black. */
	void EnterShowroom();
	/** Back to your boat's camera. */
	void ExitShowroom();
	bool IsInShowroom() const { return Showroom.IsValid(); }
	class ABlueCoastShowroom* GetShowroom() const { return Showroom.Get(); }

	/** Bring garage boat #Index: sent to the server, which respawns your boat with that loadout. */
	void SelectGarageBoat(int32 Index);

	/** Host only: change weather/wind/waves/time for everyone. */
	UFUNCTION(Server, Reliable) void ServerSetEnvironment(const FBlueCoastEnvironment& NewEnv);
	UFUNCTION(Server, Reliable) void ServerSetLoadout(const FBoatLoadout& Loadout);

	bool IsHost() const;

	// --- navigation and HUD (local player only)
	void SetWaypoint(const FVector& Where, const FString& Label) { Waypoint = Where; WaypointLabel = Label; bHasWaypoint = true; }
	void ClearWaypoint() { bHasWaypoint = false; WaypointLabel.Reset(); }
	bool HasWaypoint() const { return bHasWaypoint; }
	const FVector& GetWaypoint() const { return Waypoint; }
	const FString& GetWaypointLabel() const { return WaypointLabel; }
	/** H: switch between the clean HUD and the full instrument dash (first person always shows the dash). */
	bool IsFullDash() const { return bFullDash; }
	/** F1: show the controls list. */
	bool IsHelpShown() const { return bShowHelp; }
	bool IsTelemetryShown() const { return bShowTelemetry; }
	/** M / gamepad Back: open the pause menu straight on the map. */
	void OpenMap();
	/** Dockyard within reach (a port or marina, boat nearly stopped): name for the HUD prompt, empty if none. */
	const FString& GetNearbyDockyard() const { return NearbyDockyard; }
	void OpenDockyard();
	virtual void PlayerTick(float DeltaTime) override;

	/** Wheel button name that opens the pause menu (Raw Input). */
	UPROPERTY(EditAnywhere, Category = "Input|Wheel") FName WheelMenuButton = TEXT("GenericUSBController_Button8");

private:
	// loading screen: shown from the start until the land, ports and towns around the player are built
	void ShowLoading();
	void UpdateLoading(float Dt);
	TSharedPtr<SWidget> LoadingWidget;
	float LoadingTime = 0.0f;
	float LoadingShown = 0.0f;
	float LoadingFade = 1.0f;
	bool bLoadingDone = false;
	void ToggleFreeFly();
	void OpenWidget(TSharedRef<SWidget> Widget, bool bPauseGame);
	void SendSelectedLoadout();

	TSharedPtr<SWidget> MenuWidget;
	TSharedPtr<SWidget> MenuContainer;
	bool bLoadoutSent = false;
	void ToggleDash() { bFullDash = !bFullDash; }
	void ToggleHelp() { bShowHelp = !bShowHelp; }
	void ToggleTelemetry() { bShowTelemetry = !bShowTelemetry; }
	bool bShowTelemetry = false;
	FVector Waypoint = FVector::ZeroVector;
	FString WaypointLabel;
	bool bHasWaypoint = false;
	bool bFullDash = false;
	bool bShowHelp = false;
	FString NearbyDockyard;
	float DockyardCheckTimer = 0.0f;
	TWeakObjectPtr<class ABlueCoastLocations> CachedLocations;
	TWeakObjectPtr<class ABlueCoastShowroom> Showroom;
	/** Chill music loop that plays under the main menu (Content/Audio/Source/Music_MenuLoop.wav). */
	UPROPERTY(Transient) TObjectPtr<class UAudioComponent> MenuMusic;
};
