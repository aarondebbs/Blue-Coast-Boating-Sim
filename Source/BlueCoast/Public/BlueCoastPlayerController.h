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

	/** Wheel button name that opens the pause menu (Raw Input). */
	UPROPERTY(EditAnywhere, Category = "Input|Wheel") FName WheelMenuButton = TEXT("GenericUSBController_Button8");

private:
	void OpenWidget(TSharedRef<SWidget> Widget, bool bPauseGame);
	void SendSelectedLoadout();

	TSharedPtr<SWidget> MenuWidget;
	TSharedPtr<SWidget> MenuContainer;
	bool bLoadoutSent = false;
	TWeakObjectPtr<class ABlueCoastShowroom> Showroom;
};
