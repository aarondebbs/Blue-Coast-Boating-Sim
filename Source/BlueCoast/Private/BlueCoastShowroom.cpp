#include "BlueCoastShowroom.h"

#include "BlueCoastGameInstance.h"
#include "BoatPawn.h"
#include "Camera/CameraComponent.h"
#include "Components/PointLightComponent.h"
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
	Camera->SetFieldOfView(55.0f);
	Camera->SetRelativeLocation(FVector(-1200.0f, -600.0f, 300.0f));

	// Studio camera: fixed exposure (auto exposure blows the boat out against the dark room), soft bloom, a little vignette.
	FPostProcessSettings& PP = Camera->PostProcessSettings;
	PP.bOverride_AutoExposureMinBrightness = true;
	PP.bOverride_AutoExposureMaxBrightness = true;
	PP.AutoExposureMinBrightness = 5.0f; // EV100 (UE5 extended luminance range)
	PP.AutoExposureMaxBrightness = 5.0f;
	PP.bOverride_AutoExposureBias = true;
	PP.AutoExposureBias = 0.0f;
	PP.bOverride_BloomIntensity = true;
	PP.BloomIntensity = 0.05f;
	PP.bOverride_VignetteIntensity = true;
	PP.VignetteIntensity = 0.45f;
	Camera->PostProcessBlendWeight = 1.0f;
}

UStaticMeshComponent* ABlueCoastShowroom::AddSlab(const FName& Name, const FVector& Loc, const FVector& SizeM, const FLinearColor& Color, UStaticMesh* Mesh)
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
		M->SetScalarParameterValue(TEXT("Metallic"), 0.0f);
		M->SetScalarParameterValue(TEXT("Roughness"), 0.55f);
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

	if (CubeMesh)
	{
		const FLinearColor Floor(0.03f, 0.035f, 0.04f);
		const FLinearColor Wall(0.10f, 0.11f, 0.13f);
		const FLinearColor Ceiling(0.02f, 0.02f, 0.025f);
		const float T = 0.4f; // slab thickness, metres
		AddSlab(TEXT("Floor"), FVector(0, 0, -20.0f), FVector(RoomHalf / 50.0f, RoomHalf / 50.0f, T), Floor, CubeMesh);
		AddSlab(TEXT("Ceiling"), FVector(0, 0, RoomHeight), FVector(RoomHalf / 50.0f, RoomHalf / 50.0f, T), Ceiling, CubeMesh);
		AddSlab(TEXT("WallN"), FVector(RoomHalf, 0, RoomHeight * 0.5f), FVector(T, RoomHalf / 50.0f, RoomHeight / 100.0f), Wall, CubeMesh);
		AddSlab(TEXT("WallS"), FVector(-RoomHalf, 0, RoomHeight * 0.5f), FVector(T, RoomHalf / 50.0f, RoomHeight / 100.0f), Wall, CubeMesh);
		AddSlab(TEXT("WallE"), FVector(0, RoomHalf, RoomHeight * 0.5f), FVector(RoomHalf / 50.0f, T, RoomHeight / 100.0f), Wall, CubeMesh);
		AddSlab(TEXT("WallW"), FVector(0, -RoomHalf, RoomHeight * 0.5f), FVector(RoomHalf / 50.0f, T, RoomHeight / 100.0f), Wall, CubeMesh);
	}
	if (BaseMaterial)
	{
		UMaterialInstanceDynamic* M = UMaterialInstanceDynamic::Create(BaseMaterial, this);
		M->SetVectorParameterValue(TEXT("Color"), FLinearColor(0.03f, 0.033f, 0.037f));
		M->SetScalarParameterValue(TEXT("Metallic"), 0.0f);
		M->SetScalarParameterValue(TEXT("Roughness"), 0.35f);
		Turntable->SetMaterial(0, M);
	}

	// Studio lighting: key, rim and two side spots aimed at the turntable, plus a soft fill.
	struct FSpot { FVector Pos; float Candela; FLinearColor Color; };
	const FSpot SpotDefs[] = {
		{FVector(-900.0f, -900.0f, 1250.0f), 1500.0f, FLinearColor(1.0f, 0.97f, 0.92f)},
		{FVector(900.0f, 800.0f, 1250.0f), 1000.0f, FLinearColor(0.85f, 0.92f, 1.0f)},
		{FVector(0.0f, 1300.0f, 900.0f), 450.0f, FLinearColor(1.0f, 1.0f, 1.0f)},
		{FVector(0.0f, -1300.0f, 900.0f), 450.0f, FLinearColor(1.0f, 1.0f, 1.0f)},
	};
	int32 Idx = 0;
	for (const FSpot& D : SpotDefs)
	{
		USpotLightComponent* S = NewObject<USpotLightComponent>(this, *FString::Printf(TEXT("Spot%d"), Idx++));
		S->SetupAttachment(Root);
		S->SetRelativeLocation(D.Pos);
		S->SetRelativeRotation((FVector(0, 0, 100.0f) - D.Pos).Rotation());
		S->SetIntensityUnits(ELightUnits::Candelas);
		S->SetIntensity(D.Candela);
		S->SetLightColor(D.Color);
		S->SetAttenuationRadius(4000.0f);
		S->SetInnerConeAngle(18.0f);
		S->SetOuterConeAngle(38.0f);
		S->RegisterComponent();
		Spots.Add(S);
	}
	Fill = NewObject<UPointLightComponent>(this, TEXT("Fill"));
	Fill->SetupAttachment(Root);
	Fill->SetRelativeLocation(FVector(-600.0f, 0.0f, 600.0f));
	Fill->SetIntensityUnits(ELightUnits::Candelas);
	Fill->SetIntensity(90.0f);
	Fill->SetAttenuationRadius(5000.0f);
	Fill->SetCastShadows(false);
	Fill->RegisterComponent();

	RefreshPreview();
	FrameCamera(0.0f, true);
}

void ABlueCoastShowroom::EndPlay(const EEndPlayReason::Type Reason)
{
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
	}
	else
	{
		Preview->SetBoatIndex(Load.BoatIndex);
		Preview->SetLoadout(Load);
	}

	// Frame the camera to the boat's size: longer boats need the camera further back.
	const FBoatSpec& S = Preview->GetSpec();
	CamDistance = FMath::Max(S.LengthM * 125.0f, 650.0f);
	CamHeight = FMath::Max(S.HullHeightM * 100.0f + S.LengthM * 18.0f, 180.0f);
}

void ABlueCoastShowroom::FrameCamera(float Dt, bool bSnap)
{
	// Fixed 3/4 front camera; the turntable turns the boat underneath it.
	const FVector Target(0.0f, 0.0f, TurntableTop + CamHeight * 0.35f);
	const FVector Want(-CamDistance * 0.82f, -CamDistance * 0.57f, CamHeight + 60.0f);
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
	Turntable->SetRelativeRotation(FRotator(0.0f, Yaw, 0.0f));
	if (Preview)
	{
		const FBoatSpec& S = Preview->GetSpec();
		// The boat's body is a box centred on the actor: sit its keel on the turntable.
		const FVector Loc = GetActorLocation() + FVector(0.0f, 0.0f, TurntableTop + S.HullHeightM * 50.0f);
		Preview->SetActorLocationAndRotation(Loc, FRotator(0.0f, GetActorRotation().Yaw + Yaw, 0.0f), false, nullptr, ETeleportType::TeleportPhysics);
	}
	FrameCamera(DeltaSeconds, false);
}
