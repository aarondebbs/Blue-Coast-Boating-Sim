#include "BlueCoastGameInstance.h"
#include "HAL/IConsoleManager.h"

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
	const FBlueCoastPlayerOptions& O = Options;
	if (UGameUserSettings* GUS = GEngine ? GEngine->GetGameUserSettings() : nullptr)
	{
		const int32 Preset = FMath::Clamp(O.GraphicsQuality, 0, 4);
		GUS->SetOverallScalabilityLevel(Preset);
		auto Q = [Preset](int32 V) { return V < 0 ? Preset : FMath::Clamp(V, 0, 4); };
		GUS->SetViewDistanceQuality(Q(O.ViewDistanceQuality));
		GUS->SetShadowQuality(Q(O.ShadowQuality));
		GUS->SetGlobalIlluminationQuality(Q(O.GlobalIlluminationQuality));
		GUS->SetReflectionQuality(Q(O.ReflectionQuality));
		GUS->SetPostProcessingQuality(Q(O.PostProcessQuality));
		GUS->SetTextureQuality(Q(O.TextureQuality));
		GUS->SetVisualEffectQuality(Q(O.EffectsQuality));
		GUS->SetFoliageQuality(Q(O.FoliageQuality));
		GUS->SetShadingQuality(Q(O.ShadingQuality));
		GUS->SetResolutionScaleNormalized(FMath::Clamp(O.ResolutionScale, 30.0f, 100.0f) / 100.0f);
		const int32 Mode = FMath::Clamp(O.WindowMode, 0, 2);
		GUS->SetFullscreenMode(Mode == 0 ? EWindowMode::Fullscreen : Mode == 1 ? EWindowMode::WindowedFullscreen : EWindowMode::Windowed);
		if (O.ResolutionX > 0 && O.ResolutionY > 0)
		{
			GUS->SetScreenResolution(FIntPoint(O.ResolutionX, O.ResolutionY));
		}
		else
		{
			GUS->SetScreenResolution(GUS->GetDesktopResolution());
		}
		GUS->SetVSyncEnabled(O.bVSync);
		GUS->SetFrameRateLimit(O.MaxFPS > 0 ? float(O.MaxFPS) : 0.0f);
		GUS->ApplySettings(false);
	}
	// rendering features the presets don't cover separately
	auto CVar = [](const TCHAR* Name, int32 V)
	{
		if (IConsoleVariable* C = IConsoleManager::Get().FindConsoleVariable(Name))
		{
			C->Set(V, ECVF_SetByGameSetting);
		}
	};
	auto CVarF = [](const TCHAR* Name, float V)
	{
		if (IConsoleVariable* C = IConsoleManager::Get().FindConsoleVariable(Name))
		{
			C->Set(V, ECVF_SetByGameSetting);
		}
	};
	static const int32 AAMethod[] = { 0, 1, 2, 4 };
	CVar(TEXT("r.AntiAliasingMethod"), AAMethod[FMath::Clamp(O.AntiAliasing, 0, 3)]);
	CVar(TEXT("r.MotionBlurQuality"), O.bMotionBlur ? 4 : 0);
	CVar(TEXT("r.DepthOfFieldQuality"), O.bDepthOfField ? 2 : 0);
	CVar(TEXT("r.BloomQuality"), O.bBloom ? 5 : 0);
	CVar(TEXT("r.AmbientOcclusionLevels"), O.bAmbientOcclusion ? -1 : 0);
	CVar(TEXT("r.LensFlareQuality"), O.bLensFlares ? 2 : 0);
	CVar(TEXT("r.FilmGrain"), O.bFilmGrain ? 1 : 0);
	// hardware ray tracing is not in this project (r.RayTracing=False): always software Lumen, no ray-tracing scene
	CVar(TEXT("r.Lumen.HardwareRayTracing"), 0);
	CVar(TEXT("r.RayTracing.Enable"), 0);
	CVar(TEXT("r.VolumetricCloud"), O.bVolumetricClouds ? 1 : 0);
	// "Low" is a real low-end mode for weak PCs (integrated graphics, old GTX cards): no Lumen (sky light only), no
	// virtual shadow maps (classic cascaded shadows, short range), screen-space reflections off, no volumetric fog or
	// clouds, fewer town pieces, 60 % render resolution. Medium and up use the normal pipeline.
	const bool bPotato = FMath::Clamp(O.GraphicsQuality, 0, 4) == 0;
	CVar(TEXT("r.DynamicGlobalIlluminationMethod"), bPotato ? 0 : 1);
	CVar(TEXT("r.ReflectionMethod"), bPotato ? 0 : 1);
	CVar(TEXT("r.Shadow.Virtual.Enable"), bPotato ? 0 : 1);
	CVarF(TEXT("r.Shadow.DistanceScale"), bPotato ? 0.4f : 1.0f);
	CVar(TEXT("r.Shadow.CSM.MaxCascades"), bPotato ? 2 : 4);
	CVar(TEXT("r.VolumetricFog"), bPotato ? 0 : 1);
	if (bPotato)
	{
		CVar(TEXT("r.VolumetricCloud"), 0);
		CVarF(TEXT("bc.TownDensity"), FMath::Min(FMath::Clamp(O.TownDensity, 0.1f, 1.0f), 0.4f));
		CVarF(TEXT("bc.TownCoastBandM"), 250.0f);
		CVarF(TEXT("r.ScreenPercentage"), FMath::Min(FMath::Clamp(O.ResolutionScale, 30.0f, 100.0f), 60.0f));
	}
	else
	{
		CVarF(TEXT("bc.TownCoastBandM"), 500.0f);
	}
	// NVIDIA DLSS: only when the plugin is installed (its console variables exist) - without it, TSR as before.
	// DLSS upscales from a fixed share of the screen per mode, which replaces the render-resolution slider.
	if (IConsoleManager::Get().FindConsoleVariable(TEXT("r.NGX.DLSS.Enable")))
	{
		static const float DlssPct[] = { 100.0f, 66.7f, 58.0f, 50.0f, 33.3f, 100.0f };
		const int32 M = FMath::Clamp(O.DLSSMode, 0, 5);
		CVar(TEXT("r.NGX.Enable"), M > 0 ? 1 : 0);
		CVar(TEXT("r.NGX.DLSS.Enable"), (M >= 1 && M <= 4) ? 1 : 0);
		CVar(TEXT("r.NGX.DLAA.Enable"), M == 5 ? 1 : 0);
		if (M > 0)
		{
			CVar(TEXT("r.AntiAliasingMethod"), 4);   // DLSS takes over the temporal anti-aliasing pass
			CVarF(TEXT("r.ScreenPercentage"), DlssPct[M]);
		}
		CVar(TEXT("r.Streamline.DLSSG.Enable"), (M > 0 && O.bFrameGeneration) ? 1 : 0);   // no-op on cards without it
	}
	CVarF(TEXT("bc.TownDensity"), bPotato ? FMath::Min(FMath::Clamp(O.TownDensity, 0.1f, 1.0f), 0.4f) : FMath::Clamp(O.TownDensity, 0.1f, 1.0f));
	if (IConsoleVariable* BD = IConsoleManager::Get().FindConsoleVariable(TEXT("bc.BoatDetail")))
	{
		BD->Set(FMath::Clamp(O.BoatDetail, 0, 2), ECVF_SetByGameSetting);
	}
	CVarF(TEXT("bc.TownDrawDistanceKm"), FMath::Clamp(O.TownDrawDistanceKm, 1.0f, 30.0f));
	if (GEngine)
	{
		GEngine->DisplayGamma = FMath::Clamp(O.Brightness, 1.5f, 3.2f);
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
