#include "BlueCoastPlayerController.h"

#include "BlueCoastGameInstance.h"
#include "BlueCoastGameMode.h"
#include "BlueCoastGameState.h"
#include "BoatPawn.h"
#include "BlueCoastShowroom.h"
#include "BlueCoastLocations.h"
#include "EngineUtils.h"
#include "Components/AudioComponent.h"
#include "Kismet/GameplayStatics.h"
#include "Sound/SoundBase.h"
#include "Camera/PlayerCameraManager.h"
#include "Engine/GameViewportClient.h"
#include "Engine/World.h"
#include "TimerManager.h"
#include "Framework/Application/SlateApplication.h"
#include "GameFramework/PlayerState.h"
#include "InputCoreTypes.h"
#include "UI/SBlueCoastMenus.h"
#include "Widgets/SWeakWidget.h"
#include "Widgets/Layout/SBorder.h"
#include "Widgets/Layout/SBox.h"
#include "Widgets/SBoxPanel.h"
#include "Widgets/Text/STextBlock.h"
#include "Widgets/Notifications/SProgressBar.h"
#include "Styling/CoreStyle.h"
#include "BlueCoastTerrain.h"

ABlueCoastPlayerController::ABlueCoastPlayerController()
{
	bShowMouseCursor = false;
}

void ABlueCoastPlayerController::BeginPlay()
{
	Super::BeginPlay();
	if (!IsLocalController())
	{
		return;
	}
	ShowLoading();
	UBlueCoastGameInstance* GI = GetGameInstance<UBlueCoastGameInstance>();
	if (GI && GI->ShouldShowMainMenu() && GetNetMode() == NM_Standalone)
	{
		ShowMainMenu();
	}
	if (GI)
	{
		SetName(GI->GetOptions().PlayerName);
	}
}

void ABlueCoastPlayerController::ShowLoading()
{
	if (!GEngine || !GEngine->GameViewport || LoadingWidget.IsValid())
	{
		return;
	}
	TWeakObjectPtr<ABlueCoastPlayerController> Self(this);
	auto Progress = [Self]() -> TOptional<float>
	{
		const ABlueCoastTerrain* T = Self.IsValid() ? ABlueCoastTerrain::Get(Self->GetWorld()) : nullptr;
		return T ? T->GetLoadProgress() : 0.02f;
	};
	auto Status = [Self]() -> FText
	{
		const ABlueCoastTerrain* T = Self.IsValid() ? ABlueCoastTerrain::Get(Self->GetWorld()) : nullptr;
		const float P = T ? T->GetLoadProgress() : 0.0f;
		return FText::FromString(P < 0.1f ? TEXT("Reading the charts...") : P < 0.45f ? TEXT("Raising the islands...")
			: P < 0.9f ? TEXT("Shaping the coast...") : TEXT("Building harbours and towns..."));
	};
	auto Opacity = [Self]() -> FLinearColor { return FLinearColor(1, 1, 1, Self.IsValid() ? Self->LoadingFade : 0.0f); };
	LoadingWidget =
		SNew(SBorder)
		.BorderImage(FCoreStyle::Get().GetBrush("WhiteBrush"))
		.BorderBackgroundColor_Lambda([Self]() { return FLinearColor(0.004f, 0.02f, 0.05f, Self.IsValid() ? Self->LoadingFade : 0.0f); })
		.ColorAndOpacity_Lambda(Opacity)
		.HAlign(HAlign_Center)
		.VAlign(VAlign_Center)
		[
			SNew(SVerticalBox)
			+ SVerticalBox::Slot().AutoHeight().HAlign(HAlign_Center).Padding(0, 0, 0, 6)
			[
				SNew(STextBlock).Text(FText::FromString(TEXT("BLUE COAST")))
				.Font(FCoreStyle::GetDefaultFontStyle("Bold", 64)).ColorAndOpacity(FLinearColor(0.85f, 0.93f, 1.0f))
			]
			+ SVerticalBox::Slot().AutoHeight().HAlign(HAlign_Center).Padding(0, 0, 0, 40)
			[
				SNew(STextBlock).Text(FText::FromString(TEXT("MALTA  -  GOZO  -  COMINO")))
				.Font(FCoreStyle::GetDefaultFontStyle("Regular", 16)).ColorAndOpacity(FLinearColor(0.35f, 0.62f, 0.85f))
			]
			+ SVerticalBox::Slot().AutoHeight().HAlign(HAlign_Center)
			[
				SNew(SBox).WidthOverride(520.0f).HeightOverride(6.0f)
				[
					SNew(SProgressBar).Percent_Lambda(Progress).FillColorAndOpacity(FLinearColor(0.2f, 0.6f, 1.0f))
				]
			]
			+ SVerticalBox::Slot().AutoHeight().HAlign(HAlign_Center).Padding(0, 14, 0, 0)
			[
				SNew(STextBlock).Text_Lambda(Status)
				.Font(FCoreStyle::GetDefaultFontStyle("Regular", 13)).ColorAndOpacity(FLinearColor(0.6f, 0.7f, 0.8f))
			]
		];
	GEngine->GameViewport->AddViewportWidgetContent(LoadingWidget.ToSharedRef(), 1000);   // above menus and HUD
	LoadingTime = 0.0f;
	LoadingFade = 1.0f;
	bLoadingDone = false;
}

void ABlueCoastPlayerController::UpdateLoading(float Dt)
{
	if (!LoadingWidget.IsValid())
	{
		return;
	}
	LoadingTime += Dt;
	const ABlueCoastTerrain* T = ABlueCoastTerrain::Get(GetWorld());
	// done when the world around us is built (at least 1.5 s so it never flashes); never more than 90 s
	if (!bLoadingDone && LoadingTime > 1.5f && ((T && T->IsWorldReady()) || LoadingTime > 90.0f))
	{
		bLoadingDone = true;
		if (APawn* P = GetPawn())
		{
			P->EnableInput(this);
		}
	}
	if (!bLoadingDone)
	{
		if (APawn* P = GetPawn())
		{
			P->DisableInput(this);   // no driving off before the world is there
		}
		return;
	}
	LoadingFade = FMath::Max(LoadingFade - Dt / 0.6f, 0.0f);
	if (LoadingFade <= 0.0f)
	{
		if (GEngine && GEngine->GameViewport)
		{
			GEngine->GameViewport->RemoveViewportWidgetContent(LoadingWidget.ToSharedRef());
		}
		LoadingWidget.Reset();
	}
}

void ABlueCoastPlayerController::ToggleFreeFly()
{
	// Free-fly camera to look round the whole map: WASD / mouse, E/Q up/down, mouse wheel = speed. F6 again to return.
	// (Unreal's debug camera; available in editor and development builds.)
	ConsoleCommand(TEXT("ToggleDebugCamera"));
}

void ABlueCoastPlayerController::EndPlay(const EEndPlayReason::Type Reason)
{
	if (LoadingWidget.IsValid() && GEngine && GEngine->GameViewport)
	{
		GEngine->GameViewport->RemoveViewportWidgetContent(LoadingWidget.ToSharedRef());
		LoadingWidget.Reset();
	}
	CloseMenus();
	if (Showroom.IsValid())
	{
		Showroom->Destroy();
	}
	Super::EndPlay(Reason);
}

void ABlueCoastPlayerController::SetupInputComponent()
{
	Super::SetupInputComponent();
	// Classic key bindings on the controller (work regardless of the possessed pawn and while paused).
	InputComponent->BindKey(EKeys::Escape, IE_Pressed, this, &ABlueCoastPlayerController::TogglePauseMenu).bExecuteWhenPaused = true;
	InputComponent->BindKey(EKeys::Gamepad_Special_Right, IE_Pressed, this, &ABlueCoastPlayerController::TogglePauseMenu).bExecuteWhenPaused = true;
	InputComponent->BindKey(EKeys::H, IE_Pressed, this, &ABlueCoastPlayerController::ToggleDash);
	InputComponent->BindKey(EKeys::F1, IE_Pressed, this, &ABlueCoastPlayerController::ToggleHelp);
	InputComponent->BindKey(EKeys::F3, IE_Pressed, this, &ABlueCoastPlayerController::ToggleTelemetry);
	InputComponent->BindKey(EKeys::F6, IE_Pressed, this, &ABlueCoastPlayerController::ToggleFreeFly);
	InputComponent->BindKey(EKeys::M, IE_Pressed, this, &ABlueCoastPlayerController::OpenMap).bExecuteWhenPaused = true;
	InputComponent->BindKey(EKeys::G, IE_Pressed, this, &ABlueCoastPlayerController::OpenDockyard);
	InputComponent->BindKey(EKeys::Gamepad_LeftThumbstick, IE_Pressed, this, &ABlueCoastPlayerController::OpenDockyard);
	const FKey WheelKey(WheelMenuButton);
	if (WheelKey.IsValid())
	{
		InputComponent->BindKey(WheelKey, IE_Pressed, this, &ABlueCoastPlayerController::TogglePauseMenu).bExecuteWhenPaused = true;
	}
}

bool ABlueCoastPlayerController::IsHost() const
{
	const ENetMode Mode = GetNetMode();
	return Mode == NM_ListenServer || Mode == NM_Standalone;
}

void ABlueCoastPlayerController::OpenWidget(TSharedRef<SWidget> Widget, bool bPauseGame)
{
	CloseMenus();
	UGameViewportClient* VC = GetWorld() ? GetWorld()->GetGameViewport() : nullptr;
	if (!VC)
	{
		return;
	}
	MenuWidget = Widget;
	MenuContainer = SNew(SWeakWidget).PossiblyNullContent(Widget);
	VC->AddViewportWidgetContent(MenuContainer.ToSharedRef(), 100);

	FInputModeUIOnly Mode;
	Mode.SetWidgetToFocus(Widget);
	Mode.SetLockMouseToViewportBehavior(EMouseLockMode::DoNotLock);
	SetInputMode(Mode);
	bShowMouseCursor = true;
	if (bPauseGame && GetNetMode() == NM_Standalone)
	{
		SetPause(true);
	}
	// Gamepad/wheel: give Slate focus so the D-pad / A button navigate the menu.
	if (FSlateApplication::IsInitialized())
	{
		FSlateApplication::Get().SetAllUserFocus(Widget, EFocusCause::SetDirectly);
	}
}

void ABlueCoastPlayerController::ShowMainMenu()
{
	TWeakObjectPtr<UBlueCoastGameInstance> GI = GetGameInstance<UBlueCoastGameInstance>();
	OpenWidget(SNew(SBlueCoastMainMenu).GameInstance(GI).Controller(this), false);
	EnterShowroom();
	if (!IsLocalController())
	{
		return;
	}
	if (!MenuMusic)
	{
		if (USoundBase* Music = LoadObject<USoundBase>(nullptr, TEXT("/Game/Audio/Music_MenuLoop.Music_MenuLoop")))
		{
			MenuMusic = UGameplayStatics::CreateSound2D(this, Music, 1.0f, 1.0f, 0.0f, nullptr, true, false);
		}
	}
	if (MenuMusic)
	{
		// OpenWidget above started a fade-out of any previous menu music: start it again cleanly.
		const float Master = GI.IsValid() ? GI->GetOptions().MasterVolume : 1.0f;
		MenuMusic->SetVolumeMultiplier(0.5f * Master);
		MenuMusic->FadeIn(2.5f, 1.0f);
	}
}

void ABlueCoastPlayerController::EnterShowroom()
{
	if (!IsLocalController() || !GetWorld())
	{
		return;
	}
	if (!Showroom.IsValid())
	{
		FActorSpawnParameters P;
		P.Owner = this;
		P.SpawnCollisionHandlingOverride = ESpawnActorCollisionHandlingMethod::AlwaysSpawn;
		const FRotator Face(0.0f, GetPawn() ? GetPawn()->GetActorRotation().Yaw : 0.0f, 0.0f);
		Showroom = GetWorld()->SpawnActor<ABlueCoastShowroom>(ABlueCoastShowroom::StaticClass(), ABlueCoastShowroom::StageLocation(GetWorld(), GetPawn()), Face, P);
		if (GetPawn())
		{
			GetPawn()->SetActorHiddenInGame(true);   // the garage shows the boat being built in its place
		}
	}
	if (Showroom.IsValid())
	{
		SetViewTarget(Showroom.Get());
		if (PlayerCameraManager)
		{
			PlayerCameraManager->StartCameraFade(1.0f, 0.0f, 0.8f, FLinearColor::Black, false, false);
		}
	}
}

void ABlueCoastPlayerController::ExitShowroom()
{
	if (Showroom.IsValid())
	{
		Showroom->Destroy();
	}
	Showroom.Reset();
	if (GetPawn())
	{
		GetPawn()->SetActorHiddenInGame(false);
		SetViewTarget(GetPawn());
	}
	if (PlayerCameraManager)
	{
		PlayerCameraManager->StartCameraFade(1.0f, 0.0f, 0.6f, FLinearColor::Black, false, false);
	}
}

void ABlueCoastPlayerController::TogglePauseMenu()
{
	UBlueCoastGameInstance* GI = GetGameInstance<UBlueCoastGameInstance>();
	if (GI && GI->ShouldShowMainMenu())
	{
		return; // the main menu stays up until the player starts or joins
	}
	if (IsMenuOpen())
	{
		CloseMenus();
		return;
	}
	OpenWidget(SNew(SBlueCoastPauseMenu).GameInstance(GI).Controller(this), true);
}

void ABlueCoastPlayerController::OpenMap()
{
	UBlueCoastGameInstance* GI = GetGameInstance<UBlueCoastGameInstance>();
	if ((GI && GI->ShouldShowMainMenu()) || IsMenuOpen())
	{
		return;
	}
	OpenWidget(SNew(SBlueCoastPauseMenu).GameInstance(GI).Controller(this).StartPage(5), true);
}

void ABlueCoastPlayerController::PlayerTick(float DeltaTime)
{
	Super::PlayerTick(DeltaTime);
	UpdateLoading(DeltaTime);
	DockyardCheckTimer -= DeltaTime;
	if (DockyardCheckTimer > 0.0f)
	{
		return;
	}
	DockyardCheckTimer = 0.25f;
	NearbyDockyard.Reset();
	const APawn* Boat = GetPawn();
	if (!Boat || IsMenuOpen())
	{
		return;
	}
	if (!CachedLocations.IsValid())
	{
		for (TActorIterator<ABlueCoastLocations> It(GetWorld()); It; ++It)
		{
			CachedLocations = *It;
			break;
		}
	}
	if (!CachedLocations.IsValid())
	{
		return;
	}
	// every port and marina has a yard: within 150 m of its quay (or its spawn berth) and below 6 knots
	if (Boat->GetVelocity().Size() > 6.0f * 51.44f)
	{
		return;
	}
	const FVector P = Boat->GetActorLocation();
	float Best = 15000.0f * 15000.0f;
	for (const FBlueCoastLocation& L : CachedLocations->GetLocations())
	{
		if (L.Type != TEXT("port") && L.Type != TEXT("marina") && !L.Services.Contains(TEXT("garage")))
		{
			continue;
		}
		const float D = FMath::Min(FVector::DistSquared2D(P, L.Location), L.bHasSpawn ? FVector::DistSquared2D(P, L.Spawn) : 1e30f);
		if (D < Best)
		{
			Best = D;
			NearbyDockyard = L.Name;
		}
	}
}

void ABlueCoastPlayerController::OpenDockyard()
{
	UBlueCoastGameInstance* GI = GetGameInstance<UBlueCoastGameInstance>();
	if ((GI && GI->ShouldShowMainMenu()) || IsMenuOpen() || NearbyDockyard.IsEmpty())
	{
		return;
	}
	OpenWidget(SNew(SBlueCoastPauseMenu).GameInstance(GI).Controller(this).StartPage(1).Dockyard(true).DockyardName(NearbyDockyard), true);
}

void ABlueCoastPlayerController::CloseMenus()
{
	if (MenuMusic && MenuMusic->IsPlaying())
	{
		MenuMusic->FadeOut(1.5f, 0.0f);
	}
	if (MenuContainer.IsValid())
	{
		if (UGameViewportClient* VC = GetWorld() ? GetWorld()->GetGameViewport() : nullptr)
		{
			VC->RemoveViewportWidgetContent(MenuContainer.ToSharedRef());
		}
	}
	MenuContainer.Reset();
	MenuWidget.Reset();
	if (Showroom.IsValid())
	{
		ExitShowroom();
	}
	if (IsLocalController())
	{
		SetInputMode(FInputModeGameOnly());
		bShowMouseCursor = false;
		if (IsPaused())
		{
			SetPause(false);
		}
	}
}

void ABlueCoastPlayerController::OnPossess(APawn* InPawn)
{
	Super::OnPossess(InPawn);
	if (Showroom.IsValid())
	{
		SetViewTarget(Showroom.Get()); // stay in the studio while a menu shows it
	}
}

void ABlueCoastPlayerController::AcknowledgePossession(APawn* P)
{
	Super::AcknowledgePossession(P);
	if (Showroom.IsValid())
	{
		SetViewTarget(Showroom.Get());
	}
	// First boat after joining: tell the server what we brought from our garage (once).
	if (!bLoadoutSent)
	{
		bLoadoutSent = true;
		// Next frame: on a listen server the respawn would otherwise destroy the pawn mid-possession.
		GetWorldTimerManager().SetTimerForNextTick(this, &ABlueCoastPlayerController::SendSelectedLoadout);
	}
}

void ABlueCoastPlayerController::SendSelectedLoadout()
{
	if (const UBlueCoastGameInstance* GI = GetGameInstance<UBlueCoastGameInstance>())
	{
		if (const FBoatLoadout* L = GI->GetSelectedLoadout())
		{
			ServerSetLoadout(*L);
		}
	}
}

void ABlueCoastPlayerController::SelectGarageBoat(int32 Index)
{
	if (UBlueCoastGameInstance* GI = GetGameInstance<UBlueCoastGameInstance>())
	{
		GI->SetSelectedBoat(Index);
		GI->SaveAll();
		SendSelectedLoadout();
	}
}

void ABlueCoastPlayerController::ServerSetLoadout_Implementation(const FBoatLoadout& Loadout)
{
	if (ABlueCoastGameMode* GM = GetWorld() ? GetWorld()->GetAuthGameMode<ABlueCoastGameMode>() : nullptr)
	{
		GM->ApplyLoadout(this, Loadout);
	}
}

void ABlueCoastPlayerController::ServerSetEnvironment_Implementation(const FBlueCoastEnvironment& NewEnv)
{
	// Only the host's own controller may change the world (it is the local controller on the listen server).
	if (!IsLocalController())
	{
		return;
	}
	if (ABlueCoastGameState* GS = GetWorld() ? GetWorld()->GetGameState<ABlueCoastGameState>() : nullptr)
	{
		GS->SetEnvironment(NewEnv);
	}
}
