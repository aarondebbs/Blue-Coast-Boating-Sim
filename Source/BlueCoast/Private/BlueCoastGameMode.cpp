#include "BlueCoastGameMode.h"

#include "BlueCoastGameInstance.h"
#include "BlueCoastGameState.h"
#include "BlueCoastHUD.h"
#include "BlueCoastPlayerController.h"
#include "BoatCatalog.h"
#include "BoatPawn.h"
#include "Engine/World.h"
#include "EngineUtils.h"
#include "GameFramework/PlayerController.h"
#include "Kismet/GameplayStatics.h"
#include "BlueCoastLocations.h"

ABlueCoastGameMode::ABlueCoastGameMode()
{
	DefaultPawnClass = ABoatPawn::StaticClass();
	HUDClass = ABlueCoastHUD::StaticClass();
	PlayerControllerClass = ABlueCoastPlayerController::StaticClass();
	GameStateClass = ABlueCoastGameState::StaticClass();
	BoatClass = ABoatPawn::StaticClass();
	bUseSeamlessTravel = false;
}

void ABlueCoastGameMode::InitGame(const FString& MapName, const FString& Options, FString& ErrorMessage)
{
	Super::InitGame(MapName, Options, ErrorMessage);
	SpawnLocationOverride = UGameplayStatics::ParseOption(Options, TEXT("Spawn"));
}

void ABlueCoastGameMode::InitGameState()
{
	Super::InitGameState();
	ABlueCoastGameState* GS = GetGameState<ABlueCoastGameState>();
	const UBlueCoastGameInstance* GI = GetGameInstance<UBlueCoastGameInstance>();
	if (GS && GI)
	{
		const FBlueCoastServerSettings& S = const_cast<UBlueCoastGameInstance*>(GI)->GetServerSettings();
		GS->SetServerName(S.ServerName);
		GS->SetBoatCollisions(S.bBoatCollisions);
		GS->SetEnvironment(S.Environment);
		if (SpawnLocationOverride.IsEmpty())
		{
			SpawnLocationOverride = S.SpawnLocationId;
		}
	}
}

ABlueCoastLocations* ABlueCoastGameMode::GetLocations() const
{
	UWorld* World = GetWorld();
	if (!World)
	{
		return nullptr;
	}
	for (TActorIterator<ABlueCoastLocations> It(World); It; ++It)
	{
		return *It;
	}
	// None placed in the level: spawn one so locations always exist.
	FActorSpawnParameters P;
	P.SpawnCollisionHandlingOverride = ESpawnActorCollisionHandlingMethod::AlwaysSpawn;
	return World->SpawnActor<ABlueCoastLocations>(ABlueCoastLocations::StaticClass(), FTransform::Identity, P);
}

FTransform ABlueCoastGameMode::GetSpawnTransformFor(AController* Player) const
{
	if (ABlueCoastLocations* Locs = GetLocations())
	{
		FTransform T;
		// Spread players along the harbour so boats don't spawn inside each other (12 m apart).
		if (Locs->GetSpawnTransform(SpawnLocationOverride, SpawnCounter, T))
		{
			return T;
		}
	}
	// Fallback: a PlayerStart in the level, or the origin.
	if (AActor* Start = const_cast<ABlueCoastGameMode*>(this)->FindPlayerStart(Player))
	{
		return FTransform(FRotator(0.0f, Start->GetActorRotation().Yaw, 0.0f), Start->GetActorLocation());
	}
	return FTransform(FVector(0.0f, SpawnCounter * 1200.0f, 0.0f));
}

void ABlueCoastGameMode::RestartPlayer(AController* NewPlayer)
{
	if (!NewPlayer || NewPlayer->IsPendingKillPending())
	{
		return;
	}
	const FTransform T = GetSpawnTransformFor(NewPlayer);
	++SpawnCounter;
	RestartPlayerAtTransform(NewPlayer, T);
}

ABoatPawn* ABlueCoastGameMode::SpawnBoat(int32 Index, const FTransform& Transform, const FBoatLoadout* Loadout)
{
	UWorld* World = GetWorld();
	if (!World)
	{
		return nullptr;
	}
	UClass* Cls = BoatClass ? BoatClass.Get() : ABoatPawn::StaticClass();
	ABoatPawn* Boat = World->SpawnActorDeferred<ABoatPawn>(Cls, Transform, nullptr, nullptr, ESpawnActorCollisionHandlingMethod::AlwaysSpawn);
	if (Boat)
	{
		Boat->SetBoatIndex(Loadout ? Loadout->BoatIndex : Index);
		if (Loadout)
		{
			Boat->SetLoadout(*Loadout);
		}
		const ABlueCoastGameState* GS = GetGameState<ABlueCoastGameState>();
		Boat->SetCollidesWithBoats(!GS || GS->AreBoatCollisionsEnabled());
		Boat->FinishSpawning(Transform);
	}
	return Boat;
}

APawn* ABlueCoastGameMode::SpawnDefaultPawnAtTransform_Implementation(AController* NewPlayer, const FTransform& SpawnTransform)
{
	UClass* PawnClass = GetDefaultPawnClassForController(NewPlayer);
	if (PawnClass && PawnClass->IsChildOf(ABoatPawn::StaticClass()))
	{
		const FTransform Flat(FRotator(0.0f, SpawnTransform.Rotator().Yaw, 0.0f), SpawnTransform.GetLocation());
		return SpawnBoat(StartingBoatIndex, Flat);
	}
	return Super::SpawnDefaultPawnAtTransform_Implementation(NewPlayer, SpawnTransform);
}

void ABlueCoastGameMode::SwitchBoat(APlayerController* PC, int32 Direction)
{
	if (!PC)
	{
		return;
	}
	ABoatPawn* Old = Cast<ABoatPawn>(PC->GetPawn());
	if (!Old)
	{
		return;
	}

	const int32 NewIndex = UBoatCatalog::WrapIndex(Old->GetBoatIndex() + Direction);
	const FTransform Transform(FRotator(0.0f, Old->GetActorRotation().Yaw, 0.0f), Old->GetActorLocation());

	// Keep the player's colours and garage details on the new hull.
	FBoatLoadout Keep = Old->GetLoadout();
	Keep.BoatIndex = NewIndex;

	PC->UnPossess();
	Old->Destroy();

	if (ABoatPawn* NewBoat = SpawnBoat(NewIndex, Transform, &Keep))
	{
		PC->Possess(NewBoat);
	}
}

void ABlueCoastGameMode::ApplyLoadout(APlayerController* PC, const FBoatLoadout& Loadout)
{
	if (!PC)
	{
		return;
	}
	FBoatLoadout Safe = Loadout;
	Safe.BoatIndex = UBoatCatalog::WrapIndex(Safe.BoatIndex);
	Safe.EngineCount = FMath::Clamp(Safe.EngineCount, 1, 6);
	Safe.Nickname = Safe.Nickname.Left(32);

	FTransform Transform = GetSpawnTransformFor(PC);
	if (ABoatPawn* Old = Cast<ABoatPawn>(PC->GetPawn()))
	{
		Transform = FTransform(FRotator(0.0f, Old->GetActorRotation().Yaw, 0.0f), Old->GetActorLocation());
		PC->UnPossess();
		Old->Destroy();
	}
	if (ABoatPawn* NewBoat = SpawnBoat(Safe.BoatIndex, Transform, &Safe))
	{
		PC->Possess(NewBoat);
	}
}
