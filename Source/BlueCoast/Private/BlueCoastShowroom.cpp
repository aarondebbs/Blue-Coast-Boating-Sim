#include "BlueCoastShowroom.h"

#include "BlueCoastGameInstance.h"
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

	// Studio camera: fixed exposure (auto exposure blows the boat out against the dark room), soft bloom, a little vignette.
	FPostProcessSettings& PP = Camera->PostProcessSettings;
	PP.bOverride_AutoExposureMinBrightness = true;
	PP.bOverride_AutoExposureMaxBrightness = true;
	PP.AutoExposureMinBrightness = 6.0f; // EV100, fixed: exposed for the softbox-lit boat
	PP.AutoExposureMaxBrightness = 6.0f;
	PP.bOverride_AutoExposureBias = true;
	PP.AutoExposureBias = 0.6f;    // a touch brighter than the bare EV 6
	PP.bOverride_IndirectLightingIntensity = true;
	PP.IndirectLightingIntensity = 0.5f;   // keep the dark room dark: little bounce wash
	PP.bOverride_BloomIntensity = true;
	PP.BloomIntensity = 0.12f;
	PP.bOverride_BloomThreshold = true;
	PP.BloomThreshold = 1.5f;
	PP.bOverride_VignetteIntensity = true;
	PP.VignetteIntensity = 0.45f;
	PP.bOverride_ColorContrast = true;
	PP.ColorContrast = FVector4(1.08f, 1.08f, 1.08f, 1.0f);
	PP.bOverride_SceneFringeIntensity = true;
	PP.SceneFringeIntensity = 0.15f;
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

	HideWorldLighting(true);

	// Dark gallery: near-black matte walls and ceiling, a dark glossy floor that mirrors the softboxes.
	if (CubeMesh)
	{
		const float T = 0.4f; // slab thickness, metres
		const FLinearColor Black(0.006f, 0.0065f, 0.008f);
		AddSlab(TEXT("Floor"), FVector(0, 0, -20.0f), FVector(RoomHalf / 50.0f, RoomHalf / 50.0f, T), FLinearColor(0.012f, 0.013f, 0.015f), CubeMesh, 0.2f, 0.0f);
		AddSlab(TEXT("Ceiling"), FVector(0, 0, RoomHeight), FVector(RoomHalf / 50.0f, RoomHalf / 50.0f, T), Black, CubeMesh, 0.95f);
		AddSlab(TEXT("WallN"), FVector(RoomHalf, 0, RoomHeight * 0.5f), FVector(T, RoomHalf / 50.0f, RoomHeight / 100.0f), Black, CubeMesh, 0.95f);
		AddSlab(TEXT("WallS"), FVector(-RoomHalf, 0, RoomHeight * 0.5f), FVector(T, RoomHalf / 50.0f, RoomHeight / 100.0f), Black, CubeMesh, 0.95f);
		AddSlab(TEXT("WallE"), FVector(0, RoomHalf, RoomHeight * 0.5f), FVector(RoomHalf / 50.0f, T, RoomHeight / 100.0f), Black, CubeMesh, 0.95f);
		AddSlab(TEXT("WallW"), FVector(0, -RoomHalf, RoomHeight * 0.5f), FVector(RoomHalf / 50.0f, T, RoomHeight / 100.0f), Black, CubeMesh, 0.95f);
		// softbox frames on the ceiling (the lights hang just below them)
		for (int32 i = -1; i <= 1; ++i)
		{
			AddSlab(*FString::Printf(TEXT("SoftboxFrame%d"), i + 1), FVector(i * 450.0f, 0, 930.0f), FVector(2.2f, 7.2f, 0.12f), FLinearColor(0.02f, 0.02f, 0.022f), CubeMesh, 0.6f, 0.6f);
		}
	}
	// Turntable: dark satin metal disc with a thin brushed edge that catches the light.
	if (BaseMaterial)
	{
		UMaterialInstanceDynamic* M = UMaterialInstanceDynamic::Create(BaseMaterial, this);
		M->SetVectorParameterValue(TEXT("Color"), FLinearColor(0.025f, 0.027f, 0.03f));
		M->SetScalarParameterValue(TEXT("Metallic"), 0.6f);
		M->SetScalarParameterValue(TEXT("Roughness"), 0.32f);
		Turntable->SetMaterial(0, M);
	}
	if (CylinderMesh)
	{
		TurntableRim = AddSlab(TEXT("TurntableRim"), FVector(0, 0, TurntableTop - 4.0f), FVector(16.25f, 16.25f, 0.08f), FLinearColor(0.55f, 0.57f, 0.6f), CylinderMesh, 0.35f, 1.0f);
	}

	// Lighting: three overhead softboxes (even, flattering reflections along the hull), a warm key from the front
	// quarter, a cool rim from behind for the silhouette, and a faint fill so the shadow side is not black.
	for (int32 i = -1; i <= 1; ++i)
	{
		URectLightComponent* R = NewObject<URectLightComponent>(this, *FString::Printf(TEXT("Softbox%d"), i + 1));
		R->SetupAttachment(Root);
		R->SetRelativeLocation(FVector(i * 450.0f, 0.0f, 900.0f));
		R->SetRelativeRotation(FRotator(-90.0f, 0.0f, 0.0f));
		R->SetSourceWidth(700.0f);
		R->SetSourceHeight(200.0f);
		R->SetIntensityUnits(ELightUnits::Candelas);
		R->SetIntensity(700.0f);
		R->SetLightColor(FLinearColor(1.0f, 0.98f, 0.95f));
		R->SetAttenuationRadius(3000.0f);
		R->SetBarnDoorAngle(60.0f);
		R->SetBarnDoorLength(40.0f);
		R->RegisterComponent();
		Softboxes.Add(R);
	}
	struct FSpot { FVector Pos; float Candela; FLinearColor Color; float Cone; };
	const FSpot SpotDefs[] = {
		{FVector(-1300.0f, -900.0f, 700.0f), 2200.0f, FLinearColor(1.0f, 0.9f, 0.78f), 30.0f},   // warm key
		{FVector(1400.0f, 700.0f, 650.0f), 3200.0f, FLinearColor(0.7f, 0.82f, 1.0f), 26.0f},     // cool rim
	};
	int32 Idx = 0;
	for (const FSpot& D : SpotDefs)
	{
		USpotLightComponent* S = NewObject<USpotLightComponent>(this, *FString::Printf(TEXT("Spot%d"), Idx++));
		S->SetupAttachment(Root);
		S->SetRelativeLocation(D.Pos);
		S->SetRelativeRotation((FVector(0, 0, 120.0f) - D.Pos).Rotation());
		S->SetIntensityUnits(ELightUnits::Candelas);
		S->SetIntensity(D.Candela);
		S->SetLightColor(D.Color);
		S->SetAttenuationRadius(4000.0f);
		S->SetInnerConeAngle(D.Cone * 0.5f);
		S->SetOuterConeAngle(D.Cone);
		S->SetSourceRadius(40.0f);   // soft shadow edges
		S->RegisterComponent();
		Spots.Add(S);
	}
	Fill = NewObject<UPointLightComponent>(this, TEXT("Fill"));
	Fill->SetupAttachment(Root);
	Fill->SetRelativeLocation(FVector(-900.0f, 900.0f, 300.0f));
	Fill->SetIntensityUnits(ELightUnits::Candelas);
	Fill->SetIntensity(200.0f);
	Fill->SetLightColor(FLinearColor(0.75f, 0.85f, 1.0f));
	Fill->SetAttenuationRadius(3500.0f);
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
