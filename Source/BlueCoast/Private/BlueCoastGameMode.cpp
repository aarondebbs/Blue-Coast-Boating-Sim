#include "BlueCoastGameMode.h"
#include "BlueCoastHarbourLife.h"
#include "BlueCoastTerrain.h"
#include "Components/PrimitiveComponent.h"

#include "BlueCoastGameInstance.h"
#include "BlueCoastGameState.h"
#include "BlueCoastHUD.h"
#include "BlueCoastPlayerController.h"
#include "BoatCatalog.h"
#include "BoatPawn.h"
#include "Engine/World.h"
#include "EngineUtils.h"
#include "TimerManager.h"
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

void ABlueCoastGameMode::StartPlay()
{
	Super::StartPlay();
	// harbour traffic once the world has settled (locations loaded, land heights streaming in)
	GetWorldTimerManager().SetTimer(TrafficTimer, this, &ABlueCoastGameMode::WaitForHarbours, 0.5f, true);
}

void ABlueCoastGameMode::WaitForHarbours()
{
	const ABlueCoastTerrain* T = ABlueCoastTerrain::Get(GetWorld());
	if (!T || !(T->ArePortsBuilt() || (T->IsReady() && GetWorld()->GetTimeSeconds() > 120.0f)))
	{
		return;   // still loading (after 2 minutes with no ports - no locations file - go on without them)
	}
	GetWorldTimerManager().ClearTimer(TrafficTimer);
	bHarboursReady = true;
	ABlueCoastLocations* Locs = GetLocations();
	for (const auto& It : FirstSpawns)
	{
		AController* C = It.Key.Get();
		APawn* P = C ? C->GetPawn() : nullptr;
		FTransform To;
		if (P && Locs && FVector::Dist2D(P->GetActorLocation(), It.Value.Value) < 3000.0f
			&& Locs->GetSpawnTransform(SpawnLocationOverride, It.Value.Key, To))
		{
			P->SetActorLocationAndRotation(To.GetLocation(), To.GetRotation(), false, nullptr, ETeleportType::ResetPhysics);
			if (UPrimitiveComponent* Body = Cast<UPrimitiveComponent>(P->GetRootComponent()))
			{
				Body->SetPhysicsLinearVelocity(FVector::ZeroVector);
				Body->SetPhysicsAngularVelocityInDegrees(FVector::ZeroVector);
			}
		}
	}
	FirstSpawns.Reset();
	SpawnTraffic();
}

void ABlueCoastGameMode::SpawnTraffic()
{
	const UBlueCoastGameInstance* GI = GetGameInstance<UBlueCoastGameInstance>();
	const int32 Count = GI ? FMath::Clamp(FMath::RoundToInt(const_cast<UBlueCoastGameInstance*>(GI)->GetOptions().AIBoatCount), 0, 40) : 10;
	ABlueCoastLocations* Locs = GetLocations();
	if (Count <= 0 || !Locs)
	{
		return;
	}
	TArray<const FBlueCoastLocation*> Starts;
	for (const FBlueCoastLocation& L : Locs->GetLocations())
	{
		if (L.bHasSpawn)
		{
			Starts.Add(&L);
		}
	}
	if (Starts.Num() == 0)
	{
		return;
	}
	FRandomStream Rng(FDateTime::Now().GetTicks() & 0x7fffffff);
	for (int32 i = 0; i < Count; ++i)
	{
		const FBlueCoastLocation* L = Starts[Rng.RandRange(0, Starts.Num() - 1)];
		// spread out round the spot, away from where players start
		const float A = Rng.FRandRange(0.0f, 2.0f * PI);
		FVector Base = L->Spawn;
		FVector HPos;
		float HYaw = 0.0f;
		if (const ABlueCoastTerrain* TerH = ABlueCoastTerrain::Get(GetWorld()); TerH && TerH->GetHarbourSpawn(L->Id, HPos, HYaw))
		{
			Base = HPos;
		}
		FVector Where = Base + FVector(FMath::Cos(A), FMath::Sin(A), 0.0f) * Rng.FRandRange(4000.0f, 15000.0f) + FVector(0, 0, 50.0f);
		// never on top of a boat moored at a berth
		const ABlueCoastTerrain* Ter = ABlueCoastTerrain::Get(GetWorld());
		auto Bad = [&](const FVector& P)
		{
			return ABlueCoastHarbourLife::IsNearMooring(GetWorld(), P, 1200.0f) || (Ter && !Ter->IsWet(P.X, P.Y, -200.0f));
		};
		for (int32 Try = 0; Try < 20 && Bad(Where); ++Try)
		{
			const float A2 = Rng.FRandRange(0.0f, 2.0f * PI);
			Where = Base + FVector(FMath::Cos(A2), FMath::Sin(A2), 0.0f) * Rng.FRandRange(6000.0f, 20000.0f) + FVector(0, 0, 50.0f);
		}
		if (Bad(Where))
		{
			continue;   // no clear water found round this spot
		}
		const FTransform T(FRotator(0.0f, Rng.FRandRange(0.0f, 360.0f), 0.0f), Where);
		if (ABoatPawn* Boat = SpawnBoat(Rng.RandRange(0, UBoatCatalog::NumBoats() - 1), T))
		{
			Boat->SetAIDriven(true);
		}
	}
	UE_LOG(LogTemp, Log, TEXT("Harbour traffic: %d AI boats"), Count);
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
	const int32 Slot = SpawnCounter++;
	RestartPlayerAtTransform(NewPlayer, T);
	if (!bHarboursReady)
	{
		FirstSpawns.Add(NewPlayer, TPair<int32, FVector>(Slot, T.GetLocation()));
	}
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
