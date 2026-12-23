#include "BlueCoastShowroom.h"

#include "BlueCoastGameInstance.h"
#include "BlueCoastGameState.h"
#include "BlueCoastLocations.h"
#include "GameFramework/Pawn.h"
#include "WaterBodyActor.h"
#include "WaterBodyComponent.h"
#include "BoatPawn.h"
#include "Camera/CameraComponent.h"
#include "Components/PointLightComponent.h"
#include "Components/RectLightComponent.h"
#include "Components/DirectionalLightComponent.h"
#include "Components/SkyLightComponent.h"
#include "Components/ExponentialHeightFogComponent.h"
#include "Components/VolumetricCloudComponent.h"
#include "EngineUtils.h"
#include "Components/SpotLightComponent.h"
#include "Components/StaticMeshComponent.h"
#include "Engine/StaticMesh.h"
#include "Engine/World.h"
#include "Materials/MaterialInstanceDynamic.h"
#include "UObject/ConstructorHelpers.h"

namespace
{
	// Studio: 40 m x 40 m x 14 m box. Cube mesh is 100 cm, so scale = metres.
	constexpr float RoomHalf = 2000.0f;
	constexpr float RoomHeight = 1400.0f;
	constexpr float TurntableTop = 30.0f;
}

ABlueCoastShowroom::ABlueCoastShowroom()
{
	PrimaryActorTick.bCanEverTick = true;
	PrimaryActorTick.bTickEvenWhenPaused = true;
	SetReplicates(false);

	Root = CreateDefaultSubobject<USceneComponent>(TEXT("Root"));
	RootComponent = Root;

	static ConstructorHelpers::FObjectFinder<UStaticMesh> CubeFinder(TEXT("/Engine/BasicShapes/Cube.Cube"));
	static ConstructorHelpers::FObjectFinder<UStaticMesh> CylFinder(TEXT("/Engine/BasicShapes/Cylinder.Cylinder"));
	static ConstructorHelpers::FObjectFinder<UMaterialInterface> MatFinder(TEXT("/Engine/BasicShapes/BasicShapeMaterial.BasicShapeMaterial"));
	CubeMesh = CubeFinder.Succeeded() ? CubeFinder.Object : nullptr;
	CylinderMesh = CylFinder.Succeeded() ? CylFinder.Object : nullptr;
	BaseMaterial = MatFinder.Succeeded() ? MatFinder.Object : nullptr;

	Turntable = CreateDefaultSubobject<UStaticMeshComponent>(TEXT("Turntable"));
	Turntable->SetupAttachment(Root);
	Turntable->SetCollisionEnabled(ECollisionEnabled::NoCollision);
	if (CylinderMesh)
	{
		Turntable->SetStaticMesh(CylinderMesh);
	}
	// 16 m disc, 30 cm tall (cylinder is 100 cm, pivot in the middle).
	Turntable->SetRelativeScale3D(FVector(16.0f, 16.0f, 0.3f));
	Turntable->SetRelativeLocation(FVector(0.0f, 0.0f, TurntableTop * 0.5f));

	Camera = CreateDefaultSubobject<UCameraComponent>(TEXT("Camera"));
	Camera->SetupAttachment(Root);
	Camera->SetFieldOfView(42.0f);
	Camera->SetRelativeLocation(FVector(-1200.0f, -600.0f, 300.0f));

	// Outdoor harbour light: the world's own sun, sky and auto exposure; just a touch of contrast and vignette.
	FPostProcessSettings& PP = Camera->PostProcessSettings;
	PP.bOverride_VignetteIntensity = true;
	PP.VignetteIntensity = 0.3f;
	PP.bOverride_ColorContrast = true;
	PP.ColorContrast = FVector4(1.04f, 1.04f, 1.04f, 1.0f);
	Camera->PostProcessBlendWeight = 1.0f;
}

UStaticMeshComponent* ABlueCoastShowroom::AddSlab(const FName& Name, const FVector& Loc, const FVector& SizeM, const FLinearColor& Color, UStaticMesh* Mesh, float Roughness, float Metallic)
{
	UStaticMeshComponent* C = NewObject<UStaticMeshComponent>(this, Name);
	C->SetupAttachment(Root);
	C->SetCollisionEnabled(ECollisionEnabled::NoCollision);
	C->SetStaticMesh(Mesh);
	C->SetRelativeLocation(Loc);
	C->SetRelativeScale3D(SizeM);
	C->RegisterComponent();
	if (BaseMaterial)
	{
		UMaterialInstanceDynamic* M = UMaterialInstanceDynamic::Create(BaseMaterial, this);
		M->SetVectorParameterValue(TEXT("Color"), Color);
		M->SetScalarParameterValue(TEXT("Metallic"), Metallic);
		M->SetScalarParameterValue(TEXT("Roughness"), Roughness);
		C->SetMaterial(0, M);
	}
	Slabs.Add(C);
	return C;
}

void ABlueCoastShowroom::BeginPlay()
{
	Super::BeginPlay();
	if (UMaterialInterface* Paint = LoadObject<UMaterialInterface>(nullptr, TEXT("/Game/Boats/M_BlueCoastPaint.M_BlueCoastPaint")))
	{
		BaseMaterial = Paint;
	}

	// The boat floats in the real harbour, in the world's own daylight (no studio, no hidden world lights).
	Turntable->SetVisibility(false);
	for (TActorIterator<AWaterBody> It(GetWorld()); It; ++It)
	{
		if (UWaterBodyComponent* C = It->GetWaterBodyComponent())
		{
			if (C->GetWaterBodyType() == EWaterBodyType::Ocean || !Water.IsValid())
			{
				Water = C;
			}
		}
	}
	// a soft lamp over the boat so it still shows at night (off in daylight)
	Fill = NewObject<UPointLightComponent>(this, TEXT("Fill"));
	Fill->SetupAttachment(Root);
	Fill->SetRelativeLocation(FVector(-600.0f, -600.0f, 900.0f));
	Fill->SetIntensityUnits(ELightUnits::Candelas);
	Fill->SetIntensity(1500.0f);
	Fill->SetLightColor(FLinearColor(1.0f, 0.9f, 0.78f));
	Fill->SetAttenuationRadius(4000.0f);
	Fill->SetCastShadows(false);
	Fill->RegisterComponent();

	RefreshPreview();
	FrameCamera(0.0f, true);
}

void ABlueCoastShowroom::HideWorldLighting(bool bHide)
{
	if (!bHide)
	{
		for (const TWeakObjectPtr<USceneComponent>& C : HiddenWorldLighting)
		{
			if (C.IsValid())
			{
				C->SetVisibility(true);
			}
		}
		HiddenWorldLighting.Reset();
		return;
	}
	UWorld* World = GetWorld();
	if (!World)
	{
		return;
	}
	for (TActorIterator<AActor> It(World); It; ++It)
	{
		if (*It == this)
		{
			continue;
		}
		TArray<USceneComponent*> Comps;
		It->GetComponents<USceneComponent>(Comps);
		for (USceneComponent* C : Comps)
		{
			const bool bWorldLight = C->IsA<UDirectionalLightComponent>() || C->IsA<USkyLightComponent>()
				|| C->IsA<UExponentialHeightFogComponent>() || C->IsA<UVolumetricCloudComponent>();
			if (bWorldLight && C->IsVisible())
			{
				C->SetVisibility(false);
				HiddenWorldLighting.Add(C);
			}
		}
	}
}

void ABlueCoastShowroom::EndPlay(const EEndPlayReason::Type Reason)
{
	HideWorldLighting(false);
	if (Preview)
	{
		Preview->Destroy();
		Preview = nullptr;
	}
	Super::EndPlay(Reason);
}

void ABlueCoastShowroom::RefreshPreview()
{
	const UBlueCoastGameInstance* GI = GetGameInstance<UBlueCoastGameInstance>();
	const FBoatLoadout* L = GI ? GI->GetSelectedLoadout() : nullptr;
	FBoatLoadout Load = L ? *L : FBoatLoadout();

	FString Text;
	FBoatLoadout::StaticStruct()->ExportText(Text, &Load, nullptr, nullptr, PPF_None, nullptr);
	if (Preview && Text == LastLoadoutText)
	{
		return;
	}
	LastLoadoutText = Text;

	UWorld* World = GetWorld();
	if (!World)
	{
		return;
	}
	if (!Preview)
	{
		const FTransform T(GetActorRotation(), GetActorLocation() + FVector(0, 0, 400.0f));
		Preview = World->SpawnActorDeferred<ABoatPawn>(ABoatPawn::StaticClass(), T, this, nullptr, ESpawnActorCollisionHandlingMethod::AlwaysSpawn);
		if (!Preview)
		{
			return;
		}
		Preview->SetShowroom(true);
		Preview->SetReplicates(false);
		Preview->SetBoatIndex(Load.BoatIndex);
		Preview->SetLoadout(Load);
		Preview->FinishSpawning(T);
		Preview->SetActorEnableCollision(false);
	}
	else
	{
		Preview->SetBoatIndex(Load.BoatIndex);
		Preview->SetLoadout(Load);
	}

	// Frame the camera to the boat's size: longer boats need the camera further back.
	const FBoatSpec& S = Preview->GetSpec();
	CamDistance = FMath::Max(S.LengthM * 150.0f, 780.0f);   // narrower lens: stand further back
	CamHeight = FMath::Max(S.HullHeightM * 100.0f + S.LengthM * 18.0f, 180.0f);
}

void ABlueCoastShowroom::FrameCamera(float Dt, bool bSnap)
{
	// Fixed 3/4 front camera; the turntable turns the boat underneath it.
	const float Z0 = (bHaveSeaZ ? SmoothSeaZ : 0.0f) - GetActorLocation().Z;   // camera heights are above the sea
	const FVector Target(0.0f, 0.0f, Z0 + CamHeight * 0.35f);
	const FVector Want(-CamDistance * 0.82f, -CamDistance * 0.57f, Z0 + CamHeight + 60.0f);
	const FVector Now = bSnap ? Want : FMath::VInterpTo(Camera->GetRelativeLocation(), Want, Dt, 3.0f);
	Camera->SetRelativeLocation(Now);
	Camera->SetRelativeRotation((Target - Now).Rotation());
}

void ABlueCoastShowroom::Tick(float DeltaSeconds)
{
	Super::Tick(DeltaSeconds);

	PollTimer -= DeltaSeconds;
	if (PollTimer <= 0.0f)
	{
		PollTimer = 0.2f;
		RefreshPreview();
	}

	SpinYaw = FMath::Fmod(SpinYaw + DeltaSeconds * 9.0f, 360.0f); // one turn every 40 s
	const float Yaw = SpinYaw + ManualYaw;
	if (Fill)
	{
		const ABlueCoastGameState* GS = GetWorld()->GetGameState<ABlueCoastGameState>();
		const float H = GS ? GS->GetTimeOfDay() : 12.0f;
		Fill->SetVisibility(H < 6.8f || H > 19.2f);
	}
	if (Preview)
	{
		const FBoatSpec& S = Preview->GetSpec();
		// afloat at its design draft on the real sea surface, turning slowly on the spot
		const float Sea = WaterZ(GetActorLocation());
		SmoothSeaZ = bHaveSeaZ ? FMath::FInterpTo(SmoothSeaZ, Sea, DeltaSeconds, 1.5f) : Sea;
		bHaveSeaZ = true;
		const float Draft = S.HullHeightM * 100.0f * ABoatPawn::DefaultDraftFraction();
		const FVector Loc(GetActorLocation().X, GetActorLocation().Y, SmoothSeaZ - Draft + S.HullHeightM * 50.0f);
		Preview->SetActorLocationAndRotation(Loc, FRotator(0.0f, GetActorRotation().Yaw + Yaw, 0.0f), false, nullptr, ETeleportType::TeleportPhysics);
	}
	FrameCamera(DeltaSeconds, false);
}

float ABlueCoastShowroom::WaterZ(const FVector& P) const
{
	if (const UWaterBodyComponent* W = Water.Get())
	{
		return W->QueryWaterInfoClosestToWorldLocation(P, EWaterBodyQueryFlags::ComputeLocation | EWaterBodyQueryFlags::IncludeWaves).GetWaterSurfaceLocation().Z;
	}
	return ABoatPawn::DefaultSeaLevelZ();
}

FVector ABlueCoastShowroom::StageLocation(const UWorld* World, const APawn* PlayerBoat)
{
	if (PlayerBoat)
	{
		return FVector(PlayerBoat->GetActorLocation().X, PlayerBoat->GetActorLocation().Y, 0.0f);
	}
	if (World)
	{
		for (TActorIterator<ABlueCoastLocations> It(const_cast<UWorld*>(World)); It; ++It)
		{
			FTransform T;
			if (It->GetSpawnTransform(FString(), 0, T))
			{
				return FVector(T.GetLocation().X, T.GetLocation().Y, 0.0f);
			}
		}
	}
	return FVector::ZeroVector;
}
