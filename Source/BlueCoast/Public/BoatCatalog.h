#pragma once

#include "CoreMinimal.h"
#include "Kismet/BlueprintFunctionLibrary.h"
#include "EngineCatalog.h"
#include "BoatCatalog.generated.h"

UENUM(BlueprintType)
enum class EBoatCategory : uint8
{
	Bowrider,
	Runabout,
	Offshore,
	CenterConsole,
	DayCruiser,
	SportCruiser,
	CabinCruiser,
	RIB,
	JetBoat
};

/** Real-world specification of one boat. All boats are original designs. */
USTRUCT(BlueprintType)
struct FBoatSpec
{
	GENERATED_BODY()

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Boat") FName Id;
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Boat") FText DisplayName;
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Boat") EBoatCategory Category = EBoatCategory::Bowrider;
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Boat") FString Origin;
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Boat") FString Description;

	/** Hull dimensions in metres. HullHeightM is keel to deck (not the superstructure). */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Boat|Hull") float LengthM = 7.0f;
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Boat|Hull") float BeamM = 2.5f;
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Boat|Hull") float HullHeightM = 1.3f;
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Boat|Hull") float MassKg = 2000.0f;

	/** Total power of all engines. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Boat|Engine") float EnginePowerHP = 300.0f;
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Boat|Engine") int32 EngineCount = 1;
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Boat|Engine") float TopSpeedKnots = 45.0f;
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Boat|Engine") float PlaningSpeedKnots = 15.0f;
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Boat|Engine") float MaxSteerDeg = 30.0f;
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Boat|Engine") float MaxRPM = 6000.0f;
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Boat|Engine") bool bJetDrive = false;

	/** Optional asset paths, e.g. /Game/Boats/Bowrider/SM_Bowrider.SM_Bowrider. Empty = placeholder box. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Boat|Assets") FString MeshPath;
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Boat|Assets") FString EngineSoundPath;
};

UCLASS()
class BLUECOAST_API UBoatCatalog : public UBlueprintFunctionLibrary
{
	GENERATED_BODY()

public:
	/** All boats in the game (C++ access, no copy). */
	static const TArray<FBoatSpec>& Boats();

	UFUNCTION(BlueprintPure, Category = "Boats")
	static TArray<FBoatSpec> GetAllBoats();

	UFUNCTION(BlueprintPure, Category = "Boats")
	static int32 NumBoats();

	/** Index wraps around, so any integer is valid. */
	UFUNCTION(BlueprintPure, Category = "Boats")
	static FBoatSpec GetBoat(int32 Index);

	UFUNCTION(BlueprintPure, Category = "Boats")
	static int32 WrapIndex(int32 Index);

	UFUNCTION(BlueprintPure, Category = "Boats")
	static FString CategoryToString(EBoatCategory Category);

	/** The only drive type this hull is built for: outboard hulls take outboards, sport cruisers sterndrives,
	 *  runabouts and cabin cruisers shaft inboards, jet boats jets. The garage only offers engines of this kind. */
	static EEngineKind DriveKind(const FBoatSpec& Spec);
};
