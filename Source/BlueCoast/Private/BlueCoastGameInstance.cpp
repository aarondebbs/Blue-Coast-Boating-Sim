#include "BlueCoastGameInstance.h"

#include "BoatPawn.h"

#include "BlueCoastSaveGame.h"
#include "Engine/Engine.h"
#include "Engine/World.h"
#include "GameFramework/GameUserSettings.h"
#include "GameFramework/PlayerController.h"
#include "Kismet/GameplayStatics.h"
#include "MoviePlayer.h"
#include "UI/SBlueCoastMenus.h"

DEFINE_LOG_CATEGORY_STATIC(LogBlueCoastGI, Log, All);

namespace
{
	const TCHAR* SaveSlot = TEXT("BlueCoast");
}

void UBlueCoastGameInstance::Init()
{
	Super::Init();
	LoadAll();
	EnsureDefaultGarage();

	PreLoadHandle = FCoreUObjectDelegates::PreLoadMap.AddUObject(this, &UBlueCoastGameInstance::BeginLoadingScreen);
	PostLoadHandle = FCoreUObjectDelegates::PostLoadMapWithWorld.AddUObject(this, &UBlueCoastGameInstance::EndLoadingScreen);

	if (GEngine)
	{
		GEngine->OnNetworkFailure().AddUObject(this, &UBlueCoastGameInstance::HandleNetworkFailure);
		GEngine->OnTravelFailure().AddUObject(this, &UBlueCoastGameInstance::HandleTravelFailure);
	}
	ApplyOptions();
}

void UBlueCoastGameInstance::Shutdown()
{
	FCoreUObjectDelegates::PreLoadMap.Remove(PreLoadHandle);
	FCoreUObjectDelegates::PostLoadMapWithWorld.Remove(PostLoadHandle);
	SaveAll();
	Super::Shutdown();
}

void UBlueCoastGameInstance::LoadAll()
{
	if (UBlueCoastSaveGame* Save = Cast<UBlueCoastSaveGame>(UGameplayStatics::LoadGameFromSlot(SaveSlot, 0)))
	{
		Options = Save->Options;
		ServerSettings = Save->LastServerSettings;
		Garage = Save->Garage;
		SelectedBoat = Save->SelectedBoat;
	}
}

void UBlueCoastGameInstance::SaveAll()
{
	UBlueCoastSaveGame* Save = Cast<UBlueCoastSaveGame>(UGameplayStatics::CreateSaveGameObject(UBlueCoastSaveGame::StaticClass()));
	if (!Save)
	{
		return;
	}
	Save->Options = Options;
	Save->LastServerSettings = ServerSettings;
	Save->Garage = Garage;
	Save->SelectedBoat = SelectedBoat;
	UGameplayStatics::SaveGameToSlot(Save, SaveSlot, 0);
}

void UBlueCoastGameInstance::EnsureDefaultGarage()
{
	if (Garage.Num() > 0)
	{
		SetSelectedBoat(SelectedBoat);
		return;
	}
	// A starter fleet so the garage is never empty: one of each kind.
	auto Add = [this](const TCHAR* Name, int32 Index, const TCHAR* Hull, const TCHAR* Engine, int32 Count, const FLinearColor& Color)
	{
		FBoatLoadout L;
		L.Nickname = Name;
		L.BoatIndex = Index;
		L.HullId = Hull;
		L.EngineId = Engine;
		L.EngineCount = Count;
		L.HullColor = Color;
		Garage.Add(L);
	};
	Add(TEXT("Weekend Bowrider"), 0, TEXT("Coastline21"), TEXT("OB_Kaizen_250"), 1, FLinearColor(0.85f, 0.86f, 0.86f));
	Add(TEXT("Center Console"), 4, TEXT("Reefrunner26"), TEXT("OB_Tidewell_300"), 2, FLinearColor(0.0f, 0.09f, 0.35f));
	Add(TEXT("Go-Fast"), 2, TEXT("Thunderline35"), TEXT("ST_Apex_V8860Racing"), 2, FLinearColor(0.55f, 0.01f, 0.01f));
	Add(TEXT("Tender RIB"), 0, TEXT("Waitemata42"), TEXT("OB_Riptide_40_2S"), 1, FLinearColor(0.45f, 0.47f, 0.5f));
	SelectedBoat = 0;
}

void UBlueCoastGameInstance::ApplyOptions()
{
	if (UGameUserSettings* GUS = GEngine ? GEngine->GetGameUserSettings() : nullptr)
	{
		GUS->SetOverallScalabilityLevel(FMath::Clamp(Options.GraphicsQuality, 0, 4));
		GUS->SetFullscreenMode(Options.bFullscreen ? EWindowMode::WindowedFullscreen : EWindowMode::Windowed);
		GUS->SetVSyncEnabled(Options.bVSync);
		GUS->ApplySettings(false);
	}
	// Live update of the boat the local player is driving (FOV, wheel inversion).
	if (UWorld* World = GetWorld())
	{
		for (FConstPlayerControllerIterator It = World->GetPlayerControllerIterator(); It; ++It)
		{
			APlayerController* PC = It->Get();
			if (PC && PC->IsLocalController())
			{
				if (ABoatPawn* Boat = Cast<ABoatPawn>(PC->GetPawn()))
				{
					Boat->ApplyPlayerOptions(Options);
				}
			}
		}
	}
}

FString UBlueCoastGameInstance::BuildTravelOptions(const FBlueCoastServerSettings& Settings, bool bListen) const
{
	FString Opt = bListen ? TEXT("listen") : TEXT("");
	Opt += FString::Printf(TEXT("?MaxPlayers=%d"), FMath::Clamp(Settings.MaxPlayers, 1, 64));
	if (!Settings.SpawnLocationId.IsEmpty())
	{
		Opt += TEXT("?Spawn=") + Settings.SpawnLocationId;
	}
	return Opt;
}

void UBlueCoastGameInstance::HostGame(const FBlueCoastServerSettings& Settings)
{
	ServerSettings = Settings;
	bShowMainMenu = false;
	SaveAll();
	StatusMessage = FString::Printf(TEXT("Hosting '%s' on UDP port %d (forward this port on your router)"), *Settings.ServerName, Settings.Port);
	// The listen port comes from [URL] Port in DefaultEngine.ini or the -port= command line (default 7777).
	UGameplayStatics::OpenLevel(this, FName(*WorldMap), true, BuildTravelOptions(Settings, true));
}

void UBlueCoastGameInstance::PlayOffline(const FBlueCoastServerSettings& Settings)
{
	ServerSettings = Settings;
	bShowMainMenu = false;
	SaveAll();
	StatusMessage = TEXT("Free roam (offline)");
	UGameplayStatics::OpenLevel(this, FName(*WorldMap), true, BuildTravelOptions(Settings, false));
}

void UBlueCoastGameInstance::JoinGame(const FString& Address)
{
	FString Addr = Address.TrimStartAndEnd();
	if (Addr.IsEmpty())
	{
		StatusMessage = TEXT("Enter the host's IP address (e.g. 86.12.34.56 or 86.12.34.56:7777)");
		return;
	}
	if (!Addr.Contains(TEXT(":")))
	{
		Addr += TEXT(":7777");
	}
	Options.LastJoinAddress = Address;
	bShowMainMenu = false;
	SaveAll();
	StatusMessage = TEXT("Connecting to ") + Addr + TEXT(" ...");
	if (APlayerController* PC = GetFirstLocalPlayerController())
	{
		PC->ClientTravel(Addr + TEXT("?Name=") + Options.PlayerName, TRAVEL_Absolute);
	}
}

void UBlueCoastGameInstance::ReturnToMainMenu()
{
	bShowMainMenu = true;
	SaveAll();
	UGameplayStatics::OpenLevel(this, FName(*MenuMap), true);
}

void UBlueCoastGameInstance::HandleNetworkFailure(UWorld* World, UNetDriver* NetDriver, ENetworkFailure::Type FailureType, const FString& ErrorString)
{
	UE_LOG(LogBlueCoastGI, Warning, TEXT("Network failure: %s"), *ErrorString);
	StatusMessage = TEXT("Connection lost: ") + ErrorString;
	bShowMainMenu = true;
}

void UBlueCoastGameInstance::HandleTravelFailure(UWorld* World, ETravelFailure::Type FailureType, const FString& ErrorString)
{
	UE_LOG(LogBlueCoastGI, Warning, TEXT("Travel failure: %s"), *ErrorString);
	StatusMessage = TEXT("Could not join: ") + ErrorString;
	bShowMainMenu = true;
}

void UBlueCoastGameInstance::BeginLoadingScreen(const FString& MapName)
{
	if (IsRunningDedicatedServer() || !FSlateApplication::IsInitialized())
	{
		return;
	}
	FLoadingScreenAttributes Attr;
	Attr.bAutoCompleteWhenLoadingCompletes = true;
	Attr.bWaitForManualStop = false;
	Attr.MinimumLoadingScreenDisplayTime = 1.5f;
	Attr.WidgetLoadingScreen = SNew(SBlueCoastLoadingScreen).Status(StatusMessage);
	GetMoviePlayer()->SetupLoadingScreen(Attr);
}

void UBlueCoastGameInstance::EndLoadingScreen(UWorld* LoadedWorld)
{
}
