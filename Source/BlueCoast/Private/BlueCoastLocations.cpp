#include "BlueCoastLocations.h"

#include "Components/SceneComponent.h"
#include "Components/TextRenderComponent.h"
#include "Dom/JsonObject.h"
#include "Misc/FileHelper.h"
#include "Misc/Paths.h"
#include "Serialization/JsonReader.h"
#include "Serialization/JsonSerializer.h"

DEFINE_LOG_CATEGORY_STATIC(LogBlueCoastLocations, Log, All);

ABlueCoastLocations::ABlueCoastLocations()
{
	PrimaryActorTick.bCanEverTick = false;
	RootComponent = CreateDefaultSubobject<USceneComponent>(TEXT("Root"));
	bReplicates = false; // every machine loads the same file
}

void ABlueCoastLocations::BeginPlay()
{
	Super::BeginPlay();
	if (Load() && bShowMarkers && GetNetMode() != NM_DedicatedServer)
	{
		SpawnMarkers();
	}
}

static FVector ReadVec2(const TSharedPtr<FJsonObject>& Obj, const FString& Field, const FVector& Offset)
{
	const TArray<TSharedPtr<FJsonValue>>* Arr = nullptr;
	if (Obj->TryGetArrayField(Field, Arr) && Arr && Arr->Num() >= 2)
	{
		return FVector((*Arr)[0]->AsNumber(), (*Arr)[1]->AsNumber(), 0.0) + Offset;
	}
	return Offset;
}

bool ABlueCoastLocations::Load()
{
	Locations.Reset();
	// Packaged builds: Content/Data/World/world.json (staged as a plain file). Editor: <Project>/Data/World/world.json.
	FString Path = FPaths::Combine(FPaths::ProjectContentDir(), LocationsFile);
	if (!FPaths::FileExists(Path))
	{
		Path = FPaths::Combine(FPaths::ProjectDir(), LocationsFile);
	}
	FString Text;
	if (!FFileHelper::LoadFileToString(Text, *Path))
	{
		UE_LOG(LogBlueCoastLocations, Warning, TEXT("No world locations file at %s (run Tools/World/generate_world.py)"), *Path);
		return false;
	}
	TSharedPtr<FJsonObject> Root;
	if (!FJsonSerializer::Deserialize(TJsonReaderFactory<>::Create(Text), Root) || !Root.IsValid())
	{
		UE_LOG(LogBlueCoastLocations, Error, TEXT("Could not parse %s"), *Path);
		return false;
	}
	const TArray<TSharedPtr<FJsonValue>>* Arr = nullptr;
	if (!Root->TryGetArrayField(TEXT("locations"), Arr) || !Arr)
	{
		return false;
	}
	for (const TSharedPtr<FJsonValue>& V : *Arr)
	{
		const TSharedPtr<FJsonObject> O = V->AsObject();
		if (!O.IsValid())
		{
			continue;
		}
		FBlueCoastLocation L;
		L.Id = O->GetStringField(TEXT("id"));
		L.Name = O->GetStringField(TEXT("name"));
		L.Type = O->GetStringField(TEXT("type"));
		L.Location = O->HasField(TEXT("location_cm")) ? ReadVec2(O, TEXT("location_cm"), WorldOffset) : ReadVec2(O, TEXT("start_cm"), WorldOffset);
		if (O->HasField(TEXT("end_cm")))
		{
			L.End = ReadVec2(O, TEXT("end_cm"), WorldOffset);
		}
		const TArray<TSharedPtr<FJsonValue>>* Services = nullptr;
		if (O->TryGetArrayField(TEXT("services"), Services) && Services)
		{
			for (const TSharedPtr<FJsonValue>& S : *Services)
			{
				L.Services.Add(S->AsString());
			}
		}
		Locations.Add(L);
	}
	UE_LOG(LogBlueCoastLocations, Log, TEXT("Loaded %d world locations"), Locations.Num());
	return Locations.Num() > 0;
}

void ABlueCoastLocations::SpawnMarkers()
{
	for (const FBlueCoastLocation& L : Locations)
	{
		if (!MarkerTypes.Contains(L.Type))
		{
			continue;
		}
		UTextRenderComponent* T = NewObject<UTextRenderComponent>(this);
		T->SetupAttachment(RootComponent);
		T->RegisterComponent();
		T->SetWorldLocation(L.Location + FVector(0.0, 0.0, 2500.0));
		T->SetText(FText::FromString(L.Name));
		T->SetHorizontalAlignment(EHTA_Center);
		T->SetWorldSize(L.Type == TEXT("port") ? 900.0f : 500.0f);
		T->SetTextRenderColor(L.Type == TEXT("port") ? FColor(255, 80, 60) : L.Type.StartsWith(TEXT("hotspot")) ? FColor(255, 60, 200) : FColor::White);
		T->SetCollisionEnabled(ECollisionEnabled::NoCollision);
		T->SetCastShadow(false);
		Markers.Add(T);
	}
}

TArray<const FBlueCoastLocation*> ABlueCoastLocations::FindNearest(const FVector& From, int32 Count, const FString& TypeFilter) const
{
	TArray<const FBlueCoastLocation*> Out;
	for (const FBlueCoastLocation& L : Locations)
	{
		if (TypeFilter.IsEmpty() || L.Type == TypeFilter)
		{
			Out.Add(&L);
		}
	}
	const FVector2D P(From);
	Out.Sort([P](const FBlueCoastLocation& A, const FBlueCoastLocation& B) { return FVector2D::DistSquared(P, FVector2D(A.Location)) < FVector2D::DistSquared(P, FVector2D(B.Location)); });
	if (Out.Num() > Count)
	{
		Out.SetNum(Count);
	}
	return Out;
}

bool ABlueCoastLocations::GetSpawnTransform(const FString& Id, int32 Slot, FTransform& Out) const
{
	const FBlueCoastLocation* Pick = nullptr;
	for (const FBlueCoastLocation& L : Locations)
	{
		if (!Id.IsEmpty() && L.Id == Id)
		{
			Pick = &L;
			break;
		}
		if (!Pick && L.Type == TEXT("port"))
		{
			Pick = &L;
		}
	}
	if (!Pick)
	{
		return false;
	}
	// Ports were placed on the water's edge: start a little offshore, in a row 12 m apart, facing away from the origin of the row.
	const FVector Base = Pick->Location + FVector(0.0, 0.0, 50.0);
	const FVector Row(0.0, 1200.0 * Slot, 0.0);
	Out = FTransform(FRotator(0.0, 0.0, 0.0), Base + Row);
	return true;
}
