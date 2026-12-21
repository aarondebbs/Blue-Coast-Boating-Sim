#include "BlueCoastGameMode.h"

#include "BlueCoastHUD.h"
#include "BoatCatalog.h"
#include "BoatPawn.h"
#include "Engine/World.h"
#include "GameFramework/PlayerController.h"

ABlueCoastGameMode::ABlueCoastGameMode()
{
	DefaultPawnClass = ABoatPawn::StaticClass();
	HUDClass = ABlueCoastHUD::StaticClass();
	BoatClass = ABoatPawn::StaticClass();
}

ABoatPawn* ABlueCoastGameMode::SpawnBoat(int32 Index, const FTransform& Transform)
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
		Boat->SetBoatIndex(Index);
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

	PC->UnPossess();
	Old->Destroy();

	if (ABoatPawn* NewBoat = SpawnBoat(NewIndex, Transform))
	{
		PC->Possess(NewBoat);
	}
}
