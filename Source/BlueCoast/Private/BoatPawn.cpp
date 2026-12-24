#include "BoatPawn.h"
#include "BlueCoastTerrain.h"
#include "BlueCoastLocations.h"
#include "EngineSynthWave.h"
#include "HAL/IConsoleManager.h"
#include "BlueCoastWheelFF.h"
#include "ProceduralMeshComponent.h"
#include "EngineCatalog.h"
#include "BoatCatalog.h"
#include "Engine/Engine.h"
#include "BoatSprayComponent.h"

#include "BlueCoastGameMode.h"
#include "BlueCoastGameInstance.h"
#include "BlueCoastGameState.h"
#include "Materials/MaterialInstanceDynamic.h"
#include "Materials/MaterialInterface.h"
#include "Engine/Texture.h"
#include "Net/UnrealNetwork.h"
#include "Camera/CameraComponent.h"
#include "Components/AudioComponent.h"
#include "Components/BoxComponent.h"
#include "Components/StaticMeshComponent.h"
#include "Engine/LocalPlayer.h"
#include "Kismet/GameplayStatics.h"
#include "Misc/FileHelper.h"
#include "Misc/Paths.h"
#include "Dom/JsonObject.h"
#include "Serialization/JsonReader.h"
#include "Serialization/JsonSerializer.h"
#include "Engine/StaticMesh.h"
#include "Engine/StaticMeshSocket.h"
#include "Camera/PlayerCameraManager.h"
#include "Engine/World.h"
#include "EngineUtils.h"
#include "EnhancedInputComponent.h"
#include "EnhancedInputSubsystems.h"
#include "GameFramework/PlayerController.h"
#include "GameFramework/SpringArmComponent.h"
#include "InputAction.h"
#include "InputMappingContext.h"
#include "InputModifiers.h"
#include "Sound/SoundBase.h"
#include "Sound/SoundAttenuation.h"
#include "UObject/ConstructorHelpers.h"
#include "Misc/SecureHash.h"
#include "WaterBodyActor.h"
#include "WaterBodyComponent.h"

DEFINE_LOG_CATEGORY_STATIC(LogBoat, Log, All);

namespace
{
	constexpr float KnotsToMps = 0.514444f;
	constexpr float WattsPerHP = 745.7f;
	constexpr float MetresToCm = 100.0f;
}

ABoatPawn::ABoatPawn()
{
	PrimaryActorTick.bCanEverTick = true;
	PrimaryActorTick.TickGroup = TG_PrePhysics;

	// Multiplayer: the server owns the physics; movement is replicated and smoothed on clients.
	bReplicates = true;
	SetReplicateMovement(true);
	SetNetUpdateFrequency(60.0f);
	SetMinNetUpdateFrequency(30.0f);
	SetNetCullDistanceSquared(FMath::Square(1500000.0f)); // 15 km: see boats far across the water

	Body = CreateDefaultSubobject<UBoxComponent>(TEXT("Body"));
	RootComponent = Body;
	Body->SetBoxExtent(HalfExtent, false);
	Body->SetCollisionProfileName(UCollisionProfile::PhysicsActor_ProfileName);
	Body->SetSimulatePhysics(true);
	Body->SetLinearDamping(0.02f);
	Body->SetAngularDamping(0.9f);
	Body->SetHiddenInGame(true);

	Hull = CreateDefaultSubobject<UStaticMeshComponent>(TEXT("Hull"));
	Hull->SetupAttachment(Body);
	Hull->SetCollisionEnabled(ECollisionEnabled::NoCollision);
	Hull->SetGenerateOverlapEvents(false);
	Hull->bDisallowNanite = true;   // the boat has glass (translucent), which Nanite cannot draw

	static ConstructorHelpers::FObjectFinder<UStaticMesh> CubeFinder(TEXT("/Engine/BasicShapes/Cube.Cube"));
	if (CubeFinder.Succeeded())
	{
		PlaceholderMesh = CubeFinder.Object;
		Hull->SetStaticMesh(PlaceholderMesh);
	}

	SpringArm = CreateDefaultSubobject<USpringArmComponent>(TEXT("SpringArm"));
	SpringArm->SetupAttachment(Body);
	SpringArm->bDoCollisionTest = false;
	SpringArm->bUsePawnControlRotation = false;
	SpringArm->bInheritPitch = true;
	SpringArm->bInheritYaw = true;
	SpringArm->bInheritRoll = true;

	Camera = CreateDefaultSubobject<UCameraComponent>(TEXT("Camera"));
	Camera->SetupAttachment(SpringArm, USpringArmComponent::SocketName);
	Camera->SetFieldOfView(80.0f);

	EngineAudio = CreateDefaultSubobject<UAudioComponent>(TEXT("EngineAudio"));
	EngineAudio->SetupAttachment(Body);
	EngineAudio->bAutoActivate = false;

	StarterAudio = CreateDefaultSubobject<UAudioComponent>(TEXT("StarterAudio"));
	StarterAudio->SetupAttachment(Body);
	StarterAudio->bAutoActivate = false;
	TrimAudio = CreateDefaultSubobject<UAudioComponent>(TEXT("TrimAudio"));
	TrimAudio->SetupAttachment(Body);
	TrimAudio->bAutoActivate = false;
	for (int32 i = 0; i < 4; ++i)
	{
		UAudioComponent* A = CreateDefaultSubobject<UAudioComponent>(*FString::Printf(TEXT("OneShotAudio%d"), i));
		A->SetupAttachment(Body);
		A->bAutoActivate = false;
		OneShotAudio.Add(A);
	}

	Spray = CreateDefaultSubobject<UBoatSprayComponent>(TEXT("Spray"));
	Spray->SetupAttachment(Body);
}

void ABoatPawn::SetBoatIndex(int32 InIndex)
{
	BoatIndex = UBoatCatalog::WrapIndex(InIndex);
	RebuildSpec();
}

void ABoatPawn::OnConstruction(const FTransform& Transform)
{
	Super::OnConstruction(Transform);
	SetBoatIndex(BoatIndex);
	ApplySpecToComponents();
}

void ABoatPawn::ApplySpecToComponents()
{
	HalfExtent = FVector(Spec.LengthM, Spec.BeamM, Spec.HullHeightM) * MetresToCm * 0.5f;
	Body->SetBoxExtent(HalfExtent, true);

	UStaticMesh* Mesh = nullptr;
	if (!Spec.MeshPath.IsEmpty())
	{
		Mesh = LoadObject<UStaticMesh>(nullptr, *Spec.MeshPath);
		if (!Mesh)
		{
			UE_LOG(LogBoat, Warning, TEXT("Boat '%s': mesh '%s' not found, using placeholder."), *Spec.Id.ToString(), *Spec.MeshPath);
		}
	}

	if (Mesh)
	{
		// Boat-factory meshes have their origin at the hull keel, centred on the hull: seat that on the body's bottom.
		Hull->SetStaticMesh(Mesh);
		Hull->SetRelativeScale3D(FVector(Tuning.ScaleL, Tuning.ScaleB, Tuning.ScaleH)); // custom hull length
		Hull->SetRelativeRotation(FRotator(0.0f, MeshYawDeg, 0.0f));
		Hull->SetRelativeLocation(FVector(0.0f, 0.0f, -HalfExtent.Z));
	}
	else if (PlaceholderMesh)
	{
		// Engine cube is 100 cm, so scale = size in metres.
		Hull->SetStaticMesh(PlaceholderMesh);
		Hull->SetRelativeScale3D(FVector(Spec.LengthM, Spec.BeamM, Spec.HullHeightM));
		Hull->SetRelativeRotation(FRotator::ZeroRotator);
		Hull->SetRelativeLocation(FVector::ZeroVector);
	}

	BuildPontoons();
}

namespace
{
	constexpr float WaterDensity = 1025.0f; // kg/m^3, sea water

	float TypicalDeadrise(EBoatCategory C)
	{
		switch (C)
		{
		case EBoatCategory::Offshore:      return 24.0f;
		case EBoatCategory::CenterConsole: return 23.0f;
		case EBoatCategory::RIB:           return 22.0f;
		case EBoatCategory::DayCruiser:    return 21.0f;
		case EBoatCategory::Bowrider:      return 19.0f;
		case EBoatCategory::SportCruiser:  return 19.0f;
		case EBoatCategory::Runabout:      return 17.0f;
		case EBoatCategory::CabinCruiser:  return 15.0f;
		case EBoatCategory::JetBoat:       return 12.0f;
		default:                           return 20.0f;
		}
	}

	/** Wet share (0..1) of a panel whose lower/upper edges sit at Za/Zb under a water surface at W, and the depth (m) of the wet part's centroid. */
	void PanelWetness(float Za, float Zb, float W, float& OutFrac, float& OutDepthM)
	{
		const float Lo = FMath::Min(Za, Zb);
		const float Hi = FMath::Max(Za, Zb);
		if (W <= Lo)
		{
			OutFrac = 0.0f;
			OutDepthM = 0.0f;
			return;
		}
		if (W >= Hi || Hi - Lo < 1.0f)
		{
			OutFrac = 1.0f;
			OutDepthM = (W - 0.5f * (Lo + Hi)) / 100.0f;
			return;
		}
		OutFrac = (W - Lo) / (Hi - Lo);
		OutDepthM = 0.5f * (W - Lo) / 100.0f;
	}
}

void ABoatPawn::BuildPontoons()
{
	// Pressure-model hull: NX sections from transom to stem; each has a port and starboard bottom panel (V with the
	// local deadrise, keel rising into the forefoot) and a topside panel from the chine to the sheer.
	Pontoons.Reset();
	HullPanels.Reset();
	HullSamples.Reset();
	const int32 NX = FMath::Clamp(HullSections, 6, 30);
	const float HX = HalfExtent.X, HY = HalfExtent.Y, HZ = HalfExtent.Z;
	const float L = 2.0f * HX;
	const float Beta0 = DeadriseOverrideDeg > 0.0f ? DeadriseOverrideDeg : TypicalDeadrise(Spec.Category);
	HullDeadriseDeg = Beta0;
	const bool bRIB = Spec.Category == EBoatCategory::RIB;

	auto HalfBeam = [HY](float T)
	{
		const float U = FMath::Clamp((T - 0.5f) / 0.5f, 0.0f, 1.0f);
		return HY * 0.92f * FMath::Max(FMath::Sqrt(FMath::Max(1.0f - U * U, 0.0f)), 0.05f);
	};
	auto KeelZ = [HZ](float T)
	{
		const float U = FMath::SmoothStep(0.45f, 1.0f, T);
		return -HZ + HZ * 1.15f * U * U; // forefoot sweeps up to the stem
	};
	auto Deadrise = [Beta0](float T)
	{
		return FMath::DegreesToRadians(Beta0 + (52.0f - Beta0) * FMath::SmoothStep(0.4f, 1.0f, T));
	};

	SectionLengthCm = L / NX;
	BottomAreaM2 = 0.0f;
	WaterplaneAreaM2 = 0.0f;
	for (int32 i = 0; i < NX; ++i)
	{
		const float T = (i + 0.5f) / NX;
		const float X = -HX + (i + 0.5f) * SectionLengthCm;
		const float B = HalfBeam(T);
		const float Kz = KeelZ(T);
		const float Beta = Deadrise(T);
		const float Cz = FMath::Min(Kz + B * FMath::Tan(Beta), HZ * 0.85f);
		const float Slope = (KeelZ(FMath::Min(T + 0.01f, 1.0f)) - KeelZ(FMath::Max(T - 0.01f, 0.0f))) / (0.02f * L);
		const float TanB = FMath::Max((Cz - Kz) / FMath::Max(B, 1.0f), 0.0f);
		for (int32 Side = -1; Side <= 1; Side += 2)
		{
			const int32 SampleIdx = HullSamples.Add(FVector(X, Side * B * 0.6f, 0.0f));

			FHullPanel Bottom;
			Bottom.Normal = FVector(Slope, Side * TanB, -1.0f).GetSafeNormal();
			Bottom.EdgeA = FVector(X, 0.0f, Kz);
			Bottom.EdgeB = FVector(X, Side * B, Cz);
			Bottom.Local = 0.5f * (Bottom.EdgeA + Bottom.EdgeB);
			Bottom.AreaM2 = SectionLengthCm * B * FMath::Sqrt(1.0f + Slope * Slope + TanB * TanB) / 10000.0f;
			Bottom.SectionT = T;
			Bottom.HalfBeamCm = B;
			Bottom.Sample = SampleIdx;
			Bottom.TanBeta = FMath::Max(TanB, 0.05f);
			HullPanels.Add(Bottom);
			BottomAreaM2 += Bottom.AreaM2;
			WaterplaneAreaM2 += SectionLengthCm * B / 10000.0f;

			const float SideTop = HZ;
			if (SideTop - Cz > 2.0f)
			{
				FHullPanel Top;
				// slight flare: topsides lean out towards the sheer (more so at the bow); RIB tubes are round, ~vertical
				const float Flare = bRIB ? 0.0f : FMath::Lerp(0.12f, 0.45f, FMath::SmoothStep(0.5f, 1.0f, T));
				Top.Normal = FVector(Slope * 0.3f, Side * 1.0f, -Flare).GetSafeNormal();
				Top.EdgeA = FVector(X, Side * B, Cz);
				Top.EdgeB = FVector(X, Side * B, SideTop);
				Top.Local = 0.5f * (Top.EdgeA + Top.EdgeB);
				Top.AreaM2 = SectionLengthCm * (SideTop - Cz) / 10000.0f;
				Top.SectionT = T;
				Top.HalfBeamCm = B;
				Top.Sample = SampleIdx;
				Top.bSide = true;
				HullPanels.Add(Top);
			}
		}
	}
	// link every bottom panel to the same-side bottom panel of the next section forward (the flow comes from the bow)
	for (int32 k = 0; k < HullPanels.Num(); ++k)
	{
		if (HullPanels[k].bSide)
		{
			continue;
		}
		const float SideK = FMath::Sign(HullPanels[k].EdgeB.Y);
		for (int32 m = k + 1; m < HullPanels.Num(); ++m)
		{
			const FHullPanel& O = HullPanels[m];
			if (!O.bSide && FMath::Sign(O.EdgeB.Y) == SideK && O.SectionT > HullPanels[k].SectionT)
			{
				HullPanels[k].Upstream = m;
				break;
			}
		}
	}
	PanelMomentum.SetNumZeroed(HullPanels.Num());
	PanelFlowU.SetNumZeroed(HullPanels.Num());
	SampleWaterZs.SetNumZeroed(HullSamples.Num());
	PanelWetArea.SetNumZeroed(HullPanels.Num());
	PanelDepth.SetNumZeroed(HullPanels.Num());

	// Rest draft: the level at which the hull displaces its own weight (bisection on the panel volume).
	const float TargetVol = Spec.MassKg / WaterDensity;
	float Lo = -HZ, Hi = HZ;
	for (int32 It = 0; It < 40; ++It)
	{
		const float Mid = 0.5f * (Lo + Hi);
		(ComputeHullVolume(Mid) < TargetVol ? Lo : Hi) = Mid;
	}
	RestDraftCm = FMath::Clamp(0.5f * (Lo + Hi) + HZ, 5.0f, 2.0f * HZ * 0.9f);
	if (ComputeHullVolume(HZ) < TargetVol)
	{
		UE_LOG(LogBoat, Warning, TEXT("Boat '%s': hull volume too small for %.0f kg; it will float with the deck awash."), *Spec.Id.ToString(), Spec.MassKg);
	}

	// Heave radiation damping (linear), as a fraction of critical: c = 2 zeta sqrt(k m), k = rho g Awp.
	const float K = WaterDensity * 9.81f * FMath::Max(WaterplaneAreaM2, 0.5f);
	HeaveDampPerArea = 2.0f * HeaveDampingRatio * FMath::Sqrt(K * Spec.MassKg) / (WaterDensity * FMath::Max(WaterplaneAreaM2, 0.5f));
}

float ABoatPawn::ComputeHullVolume(float WaterLocalZ) const
{
	// Displaced volume (m^3) with the hull level and the water at body-local height WaterLocalZ (cm):
	// the vertical part of the hydrostatic pressure integrated over the panels.
	float Vol = 0.0f;
	for (const FHullPanel& P : HullPanels)
	{
		float Frac, DepthM;
		PanelWetness(P.EdgeA.Z, P.EdgeB.Z, WaterLocalZ, Frac, DepthM);
		Vol += DepthM * P.AreaM2 * Frac * FMath::Max(-P.Normal.Z, 0.0f);
	}
	return Vol;
}

float ABoatPawn::SectionAddedMass(const FHullPanel& P, float KeelDepthM) const
{
	// Wagner: the wetted half-beam of a V section is pi/2 x (immersion / tan deadrise) (water piles up the sides),
	// limited by the chine; the 2D added mass of one side is rho pi c^2 / 4.
	if (KeelDepthM <= 0.0f)
	{
		return 0.0f;
	}
	const float C = FMath::Min(0.5f * PI * KeelDepthM / P.TanBeta, P.HalfBeamCm / MetresToCm);
	return WaterDensity * 0.25f * PI * C * C * PlaningLiftCoeff;
}

void ABoatPawn::BeginPlay()
{
	Super::BeginPlay();

	if (bShowroom)
	{
		Body->SetSimulatePhysics(false);
		Body->SetCollisionEnabled(ECollisionEnabled::NoCollision);
		SetBoatIndex(BoatIndex);
		ApplySpecToComponents();
		ApplyLoadoutVisuals();
		BuildProps();
		SetActorTickEnabled(false);
		return;
	}

	SetBoatIndex(BoatIndex);
	ApplySpecToComponents();
	ApplyPhysicsSetup();
	FindWaterBody();
	if (HasAuthority())
	{
		SnapToWater();
	}
	ApplyLoadoutVisuals();
	BuildProps();
	OnRep_CollidesWithBoats();

	USoundBase* Sound = nullptr;
	if (!Spec.EngineSoundPath.IsEmpty())
	{
		Sound = LoadObject<USoundBase>(nullptr, *Spec.EngineSoundPath);
	}
	if (!Sound)
	{
		Sound = DefaultEngineSound;
	}
	if (!Sound)
	{
		// Imported by Tools/Unreal/setup_world.py from Content/Audio/Source/Engine_Loop.wav
		Sound = LoadObject<USoundBase>(nullptr, TEXT("/Game/Audio/Engine_Loop.Engine_Loop"));
	}
	// Engine sound is made in code from the fitted engine (cylinders, stroke, layout, drive type, power):
	// every engine sounds different. A sound asset in the boat spec still wins.
	if (Spec.EngineSoundPath.IsEmpty() || !Sound)
	{
		EngineSynth = NewObject<UEngineSynthWave>(this);
		EngineSynth->SetVoice(MakeEngineVoice());
		Sound = EngineSynth;
	}
	if (Sound)
	{
		EngineAudio->SetSound(Sound); // plays once the engine is started
	}
	LoadSounds();
	// Sounds come from the boat and fade with distance (other players' boats are heard only nearby).
	ApplyAudioAttenuation(EngineAudio, 250000.0f);
	ApplyAudioAttenuation(StarterAudio, 6000.0f);
	ApplyAudioAttenuation(TrimAudio, 5000.0f);
	for (UAudioComponent* A : OneShotAudio)
	{
		ApplyAudioAttenuation(A, 8000.0f);
	}

	// Engine starts switched off: key on (I), hold to crank.
	EngineRPM = 0.0f;
	PrevTrimPos = TrimPos;
	PrevRepState = EngineState;
	PrevRepGear = EngagedGear;
}

void ABoatPawn::LoadSounds()
{
	auto Load = [](const TCHAR* Name) -> USoundBase*
	{
		return LoadObject<USoundBase>(nullptr, *FString::Printf(TEXT("/Game/Audio/%s.%s"), Name, Name));
	};
	// starting sounds per engine family (Tools/AudioSynth/make_sfx.py), else the plain set
	FString Suffix;
	if (Tuning.EngineModel != INDEX_NONE)
	{
		const FEngineModel& E = EngineCatalog::Get(Tuning.EngineModel);
		const bool bDI = FString(E.Name).Contains(TEXT("DI"));
		if (E.Stroke == 2)
		{
			Suffix = bDI ? TEXT("_DI") : (E.Cylinders >= 6 ? TEXT("_V6Carb") : (E.Cylinders == 4 ? TEXT("_V4") : TEXT("_I3")));
		}
		else if (E.Kind == EEngineKind::Outboard)
		{
			Suffix = E.Cylinders >= 8 ? TEXT("_4SV8") : (E.Cylinders >= 6 ? TEXT("_4S") : TEXT("_4SSmall"));
		}
	}
	auto LoadFam = [&Load, &Suffix](const TCHAR* Name) -> USoundBase*
	{
		USoundBase* S = Suffix.IsEmpty() ? nullptr : Load(*(FString(Name) + Suffix));
		return S ? S : Load(Name);
	};
	SndKeyOn = LoadFam(TEXT("SFX_KeyOn"));
	SndStarterEngage = LoadFam(TEXT("SFX_StarterEngage"));
	SndStarterLoop = LoadFam(TEXT("SFX_StarterLoop"));
	SndCatch = LoadFam(TEXT("SFX_EngineCatch"));
	SndStop = LoadFam(TEXT("SFX_EngineStop"));
	SndTrimStart = Load(TEXT("SFX_TrimStart"));
	SndTrimLoop = Load(TEXT("SFX_TrimPumpLoop"));
	SndTrimRelief = Load(TEXT("SFX_TrimReliefLoop"));
	SndClunk = Load(TEXT("SFX_GearClunk"));
	SndNeutral = Load(TEXT("SFX_GearNeutral"));
	SndGrind = Load(TEXT("SFX_GearGrind"));
	SndLanyard = Load(TEXT("SFX_Lanyard"));
	if (!SndKeyOn || !SndStarterLoop || !SndTrimLoop || !SndClunk)
	{
		UE_LOG(LogBoat, Warning, TEXT("Helm sounds missing: run Tools/Unreal/setup_world.py in the editor to import Content/Audio/Source."));
	}
}

void ABoatPawn::ApplyAudioAttenuation(UAudioComponent* Comp, float FalloffCm) const
{
	if (!Comp)
	{
		return;
	}
	Comp->bOverrideAttenuation = true;
	FSoundAttenuationSettings& A = Comp->AttenuationOverrides;
	A.bAttenuate = true;
	A.bSpatialize = true;
	A.AttenuationShape = EAttenuationShape::Sphere;
	A.AttenuationShapeExtents = FVector(1200.0f, 0.0f, 0.0f); // full volume within 12 m (the whole boat)
	A.FalloffDistance = FalloffCm;
}

float ABoatPawn::VolumeScale(bool bEngine) const
{
	float Master = 1.0f, Engine = 1.0f;
	if (UBlueCoastGameInstance* GI = GetGameInstance<UBlueCoastGameInstance>())
	{
		Master = FMath::Clamp(GI->GetOptions().MasterVolume, 0.0f, 1.0f);
		Engine = FMath::Clamp(GI->GetOptions().EngineVolume, 0.0f, 1.0f);
	}
	// Base mix: engine at 45%, helm sounds at 55% of the raw recordings.
	return Master * (bEngine ? 0.45f * Engine : 0.55f);
}

void ABoatPawn::PlayOneShot(USoundBase* Sound, float Volume)
{
	if (!Sound || OneShotAudio.Num() == 0)
	{
		return;
	}
	// Prefer a free voice; otherwise take the oldest.
	UAudioComponent* Use = nullptr;
	for (int32 i = 0; i < OneShotAudio.Num(); ++i)
	{
		UAudioComponent* A = OneShotAudio[(NextOneShot + i) % OneShotAudio.Num()];
		if (A && !A->IsPlaying())
		{
			Use = A;
			break;
		}
	}
	if (!Use)
	{
		Use = OneShotAudio[NextOneShot % OneShotAudio.Num()];
	}
	NextOneShot = (NextOneShot + 1) % OneShotAudio.Num();
	if (Use)
	{
		Use->SetSound(Sound);
		Use->SetVolumeMultiplier(Volume * VolumeScale(false));
		Use->Play();
	}
}

void ABoatPawn::ApplyPhysicsSetup()
{
	Body->SetMassOverrideInKg(NAME_None, Spec.MassKg, true);
	// Engines and ballast sit low: lower the centre of mass for realistic stability.
	// and aft: planing hulls carry their weight ~30% of the length forward of the transom.
	CoMOffsetCm = FVector(-LCGAftFraction * 2.0f * HalfExtent.X, 0.0f, -HalfExtent.Z * 0.35f);
	Body->SetCenterOfMass(CoMOffsetCm);

	const float TopSpeedMps = FMath::Max(Spec.TopSpeedKnots * KnotsToMps, 1.0f);
	MaxThrustN = Spec.EnginePowerHP * WattsPerHP * PropEfficiency / TopSpeedMps;
	// Quadratic drag sized so that drag equals thrust exactly at the rated top speed.
	ForwardDragCoeff = MaxThrustN / (TopSpeedMps * TopSpeedMps);

	CalibrateDrag(TopSpeedMps);
}

void ABoatPawn::CalibrateDrag(float TopSpeedMps)
{
	FrictionScale = 1.0f;
	ExtraDragCoeff = 0.0f;
	if (HullPanels.Num() == 0 || MaxThrustN <= 0.0f)
	{
		return;
	}
	const float M = Spec.MassKg;
	const float G = 9.81f;
	const float Iy = M * (Spec.LengthM * Spec.LengthM + Spec.HullHeightM * Spec.HullHeightM) / 12.0f;
	const float CgX = CoMOffsetCm.X / MetresToCm;
	const float CgZ = CoMOffsetCm.Z / MetresToCm;
	const float Dt = 1.0f / 60.0f;
	const int32 NP = HullPanels.Num();
	TArray<float> Aw, Dep, Mom, Uf;
	Aw.SetNumZeroed(NP);
	Dep.SetNumZeroed(NP);
	Mom.SetNumZeroed(NP);
	Uf.SetNumZeroed(NP);

	// Tow at the rated speed for 14 s (heave + pitch free, water at Z = 0), average the last 5 s.
	auto Tow = [&](float Fs, float& OutR, float& OutRf)
	{
		float Z = (HalfExtent.Z - RestDraftCm) / MetresToCm; // body centre above the water, m
		float W = 0.0f, Th = 0.0f, Q = 0.0f;
		const float U = TopSpeedMps;
		double SumR = 0.0, SumRf = 0.0;
		int32 Count = 0;
		const int32 Steps = 14 * 60;
		for (int32 Step = 0; Step < Steps; ++Step)
		{
			const float C = FMath::Cos(Th), S = FMath::Sin(Th);
			const float Gx = CgX * C - CgZ * S, Gz = CgX * S + CgZ * C;
			auto WorldZ = [&](const FVector& L) { return Z * MetresToCm + L.X * S + L.Z * C; };
			float TotalWet = 0.0f;
			for (int32 k = 0; k < NP; ++k)
			{
				float Frac, D;
				PanelWetness(WorldZ(HullPanels[k].EdgeA), WorldZ(HullPanels[k].EdgeB), 0.0f, Frac, D);
				Aw[k] = HullPanels[k].AreaM2 * Frac;
				Dep[k] = FMath::Max(D, 0.0f);
				TotalWet += Aw[k];
			}
			float Fx = 0.0f, Fz = 0.0f, My = 0.0f, Ff = 0.0f, Vd = 0.0f;
			for (int32 k = 0; k < NP; ++k)
			{
				const FHullPanel& P = HullPanels[k];
				const float Lx = P.Local.X / MetresToCm, Lz = P.Local.Z / MetresToCm;
				const float Px = Lx * C - Lz * S - Gx, Pz = Lx * S + Lz * C - Gz;
				const float Nx = P.Normal.X * C - P.Normal.Z * S, Nz = P.Normal.X * S + P.Normal.Z * C;
				const float Vx = U - Q * Pz, Vz = W + Q * Px;
				const float Vn = Vx * Nx + Vz * Nz;
				Mom[k] = 0.0f;
				Uf[k] = FMath::Max(Vx * C + Vz * S, 0.0f);
				if (!P.bSide)
				{
					const float KeelDepth = -WorldZ(P.EdgeA) / MetresToCm;
					Mom[k] = SectionAddedMass(P, KeelDepth) * Vn;
				}
				if (Aw[k] <= 0.0f)
				{
					continue;
				}
				float Fxk = -Nx * WaterDensity * G * Dep[k] * Aw[k];
				float Fzk = -Nz * WaterDensity * G * Dep[k] * Aw[k];
				Vd += Dep[k] * Aw[k] * FMath::Max(-Nz, 0.0f);
				const float Cpa = (Vn > 0.0f ? 0.5f * SlamCoeff * Vn : 0.0f) + HeaveDampPerArea;
				const float Ce = FMath::Min(WaterDensity * Aw[k] * Cpa, 0.7f * M * Aw[k] / TotalWet / Dt);
				Fxk -= Nx * Ce * Vn;
				Fzk -= Nz * Ce * Vn;
				const float Vtx = Vx - Vn * Nx, Vtz = Vz - Vn * Nz;
				const float Ut = FMath::Sqrt(Vtx * Vtx + Vtz * Vtz);
				if (Ut > 0.05f)
				{
					const float Re = FMath::Max(Ut * FMath::Max(Spec.LengthM * 0.5f, 1.0f) / 1.19e-6f, 1.0e5f);
					const float Cf = 0.075f / FMath::Square(FMath::LogX(10.0f, Re) - 2.0f) + 0.0004f;
					const float Fr = FMath::Min(0.5f * WaterDensity * Cf * Ut * Ut * Aw[k] * Fs, 0.7f * M * Aw[k] / TotalWet * Ut / Dt);
					Fxk -= Vtx / Ut * Fr;
					Fzk -= Vtz / Ut * Fr;
					Ff += Vtx / Ut * Fr;
				}
				Fx += Fxk;
				Fz += Fzk;
				My += Px * Fzk - Pz * Fxk;
			}
			for (int32 k = 0; k < NP; ++k)
			{
				const FHullPanel& P = HullPanels[k];
				if (P.bSide)
				{
					continue;
				}
				const float Up = P.Upstream >= 0 ? Mom[P.Upstream] : 0.0f;
				float F = Uf[k] * (Mom[k] - Up);
				F = FMath::Max(F, -0.12f * FMath::Abs(F));
				const float Lx = P.Local.X / MetresToCm, Lz = P.Local.Z / MetresToCm;
				const float Px = Lx * C - Lz * S - Gx, Pz = Lx * S + Lz * C - Gz;
				const float Nx = P.Normal.X * C - P.Normal.Z * S, Nz = P.Normal.X * S + P.Normal.Z * C;
				Fx -= Nx * F;
				Fz -= Nz * F;
				My += Px * (-Nz * F) - Pz * (-Nx * F);
			}
			const float Fn = U / FMath::Sqrt(G * FMath::Max(Spec.LengthM, 1.0f));
			const float Cw = 0.05f * FMath::Exp(-FMath::Square((Fn - 0.45f) / 0.22f));
			Fx -= M * G * Cw * FMath::Clamp(Vd / (M / WaterDensity), 0.0f, 1.5f);
			if (Step >= Steps - 5 * 60)
			{
				SumR += -Fx;
				SumRf += Ff;
				++Count;
			}
			Fz -= M * G;
			W += Fz / M * Dt;
			Q += My / Iy * Dt;
			Th += Q * Dt;
			Z += W * Dt;
		}
		OutR = Count > 0 ? (float)(SumR / Count) : 0.0f;
		OutRf = Count > 0 ? (float)(SumRf / Count) : 0.0f;
	};

	float R = 0.0f, Rf = 0.0f;
	for (int32 It = 0; It < 2; ++It)
	{
		Tow(FrictionScale, R, Rf);
		if (R <= 0.85f * MaxThrustN)
		{
			break;
		}
		FrictionScale = FMath::Clamp(FrictionScale * (0.85f * MaxThrustN - (R - Rf)) / FMath::Max(Rf, 1.0f), 0.2f, 1.0f);
	}
	Tow(FrictionScale, R, Rf);
	ExtraDragCoeff = FMath::Max(MaxThrustN - R, 0.0f) / (TopSpeedMps * TopSpeedMps);
	UE_LOG(LogBoat, Log, TEXT("Boat '%s': tow test at %.0f kn: hull drag %.0f N of %.0f N thrust, friction x%.2f, appendage %.1f N/(m/s)^2"),
		*Spec.Id.ToString(), TopSpeedMps / KnotsToMps, R, MaxThrustN, FrictionScale, ExtraDragCoeff);
}

void ABoatPawn::FindWaterBody()
{
	WaterBody.Reset();
	UWorld* World = GetWorld();
	if (!World)
	{
		return;
	}
	for (TActorIterator<AWaterBody> It(World); It; ++It)
	{
		UWaterBodyComponent* Comp = It->GetWaterBodyComponent();
		if (!Comp)
		{
			continue;
		}
		if (Comp->GetWaterBodyType() == EWaterBodyType::Ocean)
		{
			WaterBody = Comp;
			break;
		}
		if (!WaterBody.IsValid())
		{
			WaterBody = Comp;
		}
	}
	if (!WaterBody.IsValid())
	{
		UE_LOG(LogBoat, Warning, TEXT("No Water Body in level: using a flat sea at Z=%.0f."), FallbackSeaLevelZ);
	}
}

float ABoatPawn::BaseWaterZ(const FVector& WorldPos) const
{
	if (const UWaterBodyComponent* Water = WaterBody.Get())
	{
		const FWaterBodyQueryResult Result = Water->QueryWaterInfoClosestToWorldLocation(
			WorldPos, EWaterBodyQueryFlags::ComputeLocation | EWaterBodyQueryFlags::IncludeWaves);
		return Result.GetWaterSurfaceLocation().Z;
	}
	return FallbackSeaLevelZ;
}

float ABoatPawn::SampleWaterZ(const FVector& WorldPos) const
{
	return BaseWaterZ(WorldPos) + WakeHeightAt(GetWorld(), FVector2D(WorldPos), this);
}

void ABoatPawn::SnapToWater()
{
	const FVector Loc = GetActorLocation();
	const float WaterZ = SampleWaterZ(Loc);
	const float DraftCm = HullPanels.Num() > 0 ? RestDraftCm : Spec.HullHeightM * MetresToCm * DesignDraftFraction;
	const FVector NewLoc(Loc.X, Loc.Y, WaterZ - DraftCm + HalfExtent.Z);
	SetActorLocationAndRotation(NewLoc, FRotator(0.0f, GetActorRotation().Yaw, 0.0f), false, nullptr, ETeleportType::TeleportPhysics);
	Body->SetPhysicsLinearVelocity(FVector::ZeroVector);
	Body->SetPhysicsAngularVelocityInDegrees(FVector::ZeroVector);
}

namespace
{
	TArray<TWeakObjectPtr<ABoatPawn>> GWakeBoats;
	constexpr float WakeLifeS = 24.0f;
	constexpr float KelvinRingSpeed = 0.334f; // ring growth / boat speed: gives the 19.5 degree Kelvin wedge
}

void ABoatPawn::EndPlay(const EEndPlayReason::Type Reason)
{
	if (IsLocallyControlled())
	{
		FBlueCoastWheelFF::Get().Stop(); // forces off while there is no boat (menus, boat switch)
	}
	GWakeBoats.Remove(this);
	Super::EndPlay(Reason);
}

float ABoatPawn::WakeHeightAt(const UWorld* World, const FVector2D& P, const ABoatPawn* Ignore)
{
	if (!World)
	{
		return 0.0f;
	}
	const float Now = World->GetTimeSeconds();
	float H = 0.0f;
	for (const TWeakObjectPtr<ABoatPawn>& W : GWakeBoats)
	{
		const ABoatPawn* B = W.Get();
		if (!B || B == Ignore || B->GetWorld() != World)
		{
			continue;
		}
		for (const FWakeSample& S : B->WakeTrail)
		{
			const float Age = Now - S.Time;
			if (Age <= 0.2f)
			{
				continue;
			}
			const float R = KelvinRingSpeed * S.Speed * Age;         // cm
			const float Dr = FVector2D::Distance(P, S.P) - R;
			const float Wd = 0.6f * S.Lambda;
			if (FMath::Abs(Dr) > 2.5f * Wd)
			{
				continue;
			}
			const float Spread = FMath::Sqrt(400.0f / (400.0f + R / 100.0f)); // energy spreads as the ring grows
			H += S.Amp * Spread * FMath::Exp(-Age / 10.0f) * FMath::Exp(-FMath::Square(Dr / Wd)) * FMath::Cos(2.0f * PI * Dr / S.Lambda);
		}
	}
	return FMath::Clamp(H, -150.0f, 150.0f);
}

void ABoatPawn::UpdateWake(float Dt)
{
	if (!GWakeBoats.Contains(this))
	{
		GWakeBoats.Add(this);
		LastWakePos = GetActorLocation();
	}
	const float Now = GetWorld()->GetTimeSeconds();
	WakeTrail.RemoveAll([Now](const FWakeSample& S) { return Now - S.Time > WakeLifeS; });
	WakeEmitTimer += Dt;
	constexpr float Every = 0.25f;
	if (WakeEmitTimer >= Every)
	{
		const FVector Pos = GetActorLocation();
		const float U = FVector::Dist2D(Pos, LastWakePos) / WakeEmitTimer / MetresToCm; // m/s (works for replicated boats too)
		LastWakePos = Pos;
		const float Ds = U * WakeEmitTimer;
		WakeEmitTimer = 0.0f;
		if (U > 1.0f && U < 60.0f && Pos.Z > -500.0f)
		{
			// wake height: grows to the hump (Froude ~0.5), lower once the boat planes; bigger, heavier boats make more
			const float L = FMath::Max(Spec.LengthM, 3.0f);
			const float Fr = U / FMath::Sqrt(9.81f * L);
			const float Shape = Fr < 0.5f ? Fr / 0.5f : FMath::Clamp(0.5f / Fr, 0.35f, 1.0f);
			const float Size = FMath::Clamp(FMath::Pow(Spec.MassKg / 2000.0f, 0.33f), 0.5f, 3.0f);
			const float Lambda = FMath::Clamp(0.5f * 2.0f * PI * U * U / 9.81f, 2.0f, 40.0f);     // m
			const float Overlap = FMath::Min(1.0f, Ds / (0.6f * Lambda));                          // rings overlap: keep the sum right
			FWakeSample S;
			S.P = FVector2D(Pos);
			S.Time = Now;
			S.Amp = 30.0f * Size * Shape * Overlap * 2.2f;       // cm (about 0.3 m near a 7 m boat at hump speed)
			S.Lambda = Lambda * MetresToCm;
			S.Speed = U * MetresToCm;
			WakeTrail.Add(S);
		}
	}
	WakeMeshTimer += Dt;
	if (WakeMeshTimer >= 0.1f)
	{
		WakeMeshTimer = 0.0f;
		UpdateWakeMesh();
	}
}

void ABoatPawn::UpdateWakeMesh()
{
	// Visible wake: a sheet over the water behind the boat that follows the wave heights, with foam on the crests.
	if (WakeTrail.Num() < 3)
	{
		if (WakeMesh)
		{
			WakeMesh->SetVisibility(false);
		}
		return;
	}
	if (!WakeMesh)
	{
		WakeMesh = NewObject<UProceduralMeshComponent>(this, TEXT("WakeMesh"));
		WakeMesh->SetUsingAbsoluteLocation(true);
		WakeMesh->SetUsingAbsoluteRotation(true);
		WakeMesh->SetCollisionEnabled(ECollisionEnabled::NoCollision);
		WakeMesh->SetCastShadow(false);
		WakeMesh->SetupAttachment(Body);
		WakeMesh->RegisterComponent();
		if (UMaterialInterface* M = LoadObject<UMaterialInterface>(nullptr, TEXT("/Game/FX/M_Wake.M_Wake")))
		{
			WakeMesh->SetMaterial(0, M);
		}
	}
	WakeMesh->SetVisibility(true);
	const FVector Pos = GetActorLocation();
	const FVector2D Fwd = FVector2D(GetActorForwardVector()).GetSafeNormal();
	const FVector2D Side(-Fwd.Y, Fwd.X);
	const float L = FMath::Max(Spec.LengthM, 3.0f) * MetresToCm;
	const float Len = FMath::Clamp(L * 14.0f, 6000.0f, 25000.0f);
	const float HalfW = Len * 0.45f;
	constexpr int32 NX = 56, NY = 30;
	TArray<FVector> V;
	TArray<int32> Tri;
	TArray<FLinearColor> C;
	V.Reserve((NX + 1) * (NY + 1));
	C.Reserve((NX + 1) * (NY + 1));
	for (int32 i = 0; i <= NX; ++i)
	{
		const float Ax = -L * 0.3f - Len * i / NX;
		for (int32 j = 0; j <= NY; ++j)
		{
			const float Ay = HalfW * (2.0f * j / NY - 1.0f);
			const FVector2D P = FVector2D(Pos) + Fwd * Ax + Side * Ay;
			const float H = WakeHeightAt(GetWorld(), P, nullptr);
			const float Hn = WakeHeightAt(GetWorld(), P + Fwd * 150.0f, nullptr);
			const float Slope = FMath::Abs(Hn - H) / 150.0f;
			const float Foam = FMath::Clamp(H / 25.0f, 0.0f, 1.0f) * 0.6f + FMath::Clamp(Slope * 6.0f, 0.0f, 0.5f);
			const float Edge = FMath::Min(FMath::Min((float)i, (float)(NX - i)) / 4.0f, FMath::Min((float)j, (float)(NY - j)) / 4.0f);
			V.Add(FVector(P.X, P.Y, BaseWaterZ(FVector(P, 0.0)) + H + 4.0f));
			C.Add(FLinearColor(1.0f, 1.0f, 1.0f, FMath::Clamp(Foam, 0.0f, 0.85f) * FMath::Clamp(Edge, 0.0f, 1.0f)));
		}
	}
	for (int32 i = 0; i < NX; ++i)
	{
		for (int32 j = 0; j < NY; ++j)
		{
			const int32 A = i * (NY + 1) + j, B = A + NY + 1;
			Tri.Append({ A, A + 1, B, B, A + 1, B + 1 });
		}
	}
	WakeMesh->CreateMeshSection_LinearColor(0, V, Tri, TArray<FVector>(), TArray<FVector2D>(), C, TArray<FProcMeshTangent>(), false);
}

void ABoatPawn::Tick(float DeltaSeconds)
{
	Super::Tick(DeltaSeconds);
	EnsureAfloat(DeltaSeconds);
	if (DeltaSeconds > 0.0f)
	{
		// vertical load factor felt in the seat (1 = at rest), smoothed a little
		const FVector Vel = GetVelocity();
		const float Az = (Vel.Z - TelemetryPrevVel.Z) / DeltaSeconds / 981.0f;
		TelemetryPrevVel = Vel;
		LastAccelG = FMath::FInterpTo(LastAccelG, 1.0f + Az, DeltaSeconds, 8.0f);
	}

	if (PendingBoatSwitch != 0)
	{
		const int32 Direction = PendingBoatSwitch;
		PendingBoatSwitch = 0;
		if (HasAuthority())
		{
			ABlueCoastGameMode* GM = GetWorld() ? GetWorld()->GetAuthGameMode<ABlueCoastGameMode>() : nullptr;
			APlayerController* PC = Cast<APlayerController>(GetController());
			if (GM && PC)
			{
				GM->SwitchBoat(PC, Direction); // destroys this pawn
				return;
			}
		}
		else
		{
			ServerSwitchBoat(Direction);
		}
	}

	if (DeltaSeconds > 0.0f && !bShowroom)
	{
		UpdateWake(DeltaSeconds); // every machine: wakes come from each boat's own motion
	}

	if (!Body->IsSimulatingPhysics() || DeltaSeconds <= 0.0f)
	{
		// Other players' boats on a client are not physics-simulated here, but their outboards must still
		// steer, trim and spin with the replicated helm.
		if (!IsLocallyControlled() && !bShowroom && DeltaSeconds > 0.0f)
		{
			Power = RepPower;
			Steer = RepSteer;
			UpdateProps(DeltaSeconds);
			UpdateCaptain(DeltaSeconds);
			UpdateHelmDetail(DeltaSeconds);
		}
		return;
	}

	if (IsLocallyControlled())
	{
		UpdateControls(DeltaSeconds);
		UpdateHelm(DeltaSeconds);
		if (HasAuthority())
		{
			RepPower = Power;
			RepSteer = Steer;
		}
		else
		{
			// Send controls ~30 times a second, or at once on a big change (full lock, slammed throttle).
			ControlSendTimer += DeltaSeconds;
			const bool bBigChange = FMath::Abs(Power - LastSentPower) > 0.15f || FMath::Abs(Steer - LastSentSteer) > 0.15f;
			if (ControlSendTimer >= 1.0f / 30.0f || bBigChange)
			{
				if (Power != LastSentPower || Steer != LastSentSteer || TrimPos != PrevSentTrim || ControlSendTimer > 0.5f)
				{
					ServerSendControls(Power, Steer, TrimPos);
					LastSentPower = Power;
					LastSentSteer = Steer;
					PrevSentTrim = TrimPos;
				}
				ControlSendTimer = 0.0f;
			}
		}
	}
	else if (bAIDriven && HasAuthority())
	{
		UpdateAI(DeltaSeconds);
		RepPower = Power;
		RepSteer = Steer;
	}
	else
	{
		// Remote boat (or the server simulating a client's boat): drive it with the replicated helm.
		Power = RepPower;
		Steer = RepSteer;
	}

	UpdateEngine(DeltaSeconds);
	UpdateHelmAudio(DeltaSeconds);
	UpdateProps(DeltaSeconds);
	ApplyBuoyancy();
	ApplyHydrodynamics();
	ApplyGrounding();
	ApplyThrust();
	ApplyWind();
	UpdateCamera(DeltaSeconds);
	UpdateCaptain(DeltaSeconds);
	UpdateHelmDetail(DeltaSeconds);
	UpdateRumble(DeltaSeconds);
	UpdateWheelFF(DeltaSeconds);
	UpdateAudio();
}

// ---------------------------------------------------------------- Controls

float ABoatPawn::MoveLever(float Dir, float Rate, float Dt)
{
	// A binnacle control lever: it stays where it is left; it clicks into detents at neutral and at the in-gear
	// idle points (+-0.25 here: gear engaged, engine at idle) and needs a moment's push to come out of one.
	if (FMath::IsNearlyZero(Dir))
	{
		return Throttle;
	}
	if (DetentHold > 0.0f)
	{
		DetentHold -= Dt;
		return Throttle;
	}
	const float Prev = Throttle;
	float Next = Prev + Dir * Rate * Dt;
	if (!bManualGears)
	{
		const float Detents[] = { -0.25f, 0.0f, 0.25f };
		for (float D : Detents)
		{
			if ((Prev < D && Next >= D) || (Prev > D && Next <= D))
			{
				if (!FMath::IsNearlyEqual(Prev, D, 1e-4f))
				{
					Next = D;
					DetentHold = 0.22f;
					PlayOneShot(SndNeutral, 0.3f);   // the detent clicks
				}
				break;
			}
		}
	}
	return Next;
}

void ABoatPawn::StepThrottle(int32 Dir)
{
	if (bManualGears)
	{
		// gear buttons: the lever is power only, 0-100 % in 5 % steps
		Throttle = FMath::Clamp(FMath::RoundToFloat(Throttle * 20.0f + Dir) / 20.0f, 0.0f, 1.0f);
		return;
	}
	// notch index: 0 neutral, +-1 in gear at idle (lever +-0.25), +-2..21 = 5 %..100 % power
	const float A = FMath::Abs(Throttle);
	int32 Idx = A < 0.125f ? 0 : (int32)FMath::Sign(Throttle) * (1 + FMath::RoundToInt(FMath::Max(A - 0.25f, 0.0f) / 0.75f * 20.0f));
	const int32 Next = FMath::Clamp(Idx + Dir, -21, 21);
	if (Next == Idx)
	{
		return;
	}
	const float Mag = Next == 0 ? 0.0f : 0.25f + 0.75f * (FMath::Abs(Next) - 1) / 20.0f;
	Throttle = Mag * (float)FMath::Sign(Next);
	if (FMath::Abs(Next) <= 1)
	{
		PlayOneShot(SndNeutral, 0.3f);   // the neutral and in-gear detents click
	}
}

void ABoatPawn::UpdateControls(float Dt)
{
	if (bAnalogThrottleEvent && !bHandThrottle)
	{
		Throttle = AnalogThrottle;          // pedal style: the trigger is the throttle position
		bAnalogThrottleEvent = false;
	}
	else if (bWheelPedalEvent)
	{
		Throttle = WheelThrottleValue - WheelReverseValue;
		bWheelPedalEvent = false;
	}
	bAnalogThrottleEvent = false;

	// Hand throttle: each press of a trigger or key moves the lever one notch - neutral, in gear at idle, then power in
	// 5 % steps up to 100 % - and it stays there. Holding the button keeps stepping (after a short pause).
	const int32 StepDir = (bHandThrottle && FMath::Abs(AnalogThrottle) > 0.35f) ? (int32)FMath::Sign(AnalogThrottle)
		: (!FMath::IsNearlyZero(KeyThrottleInput) ? (int32)FMath::Sign(KeyThrottleInput) : 0);
	if (StepDir != 0 && (bHandThrottle || !bAnalogThrottleEvent))
	{
		bool bStep = false;
		if (StepDir != StepHeldDir)
		{
			bStep = true;
			StepRepeat = 0.4f;
		}
		else if ((StepRepeat -= Dt) <= 0.0f)
		{
			bStep = true;
			StepRepeat = 0.09f;
		}
		StepHeldDir = StepDir;
		if (bStep)
		{
			StepThrottle(StepDir);
		}
	}
	else
	{
		StepHeldDir = 0;
		DetentHold = 0.0f;
	}
	// With gear buttons the lever only sets power (no reverse half).
	Throttle = FMath::Clamp(Throttle, bManualGears ? 0.0f : -1.0f, 1.0f);

	if (bManualGears)
	{
		Power = Throttle;
	}
	else
	{
		// Single-lever control box: neutral detent, then the shift range (in gear at idle), then the throttle range.
		const float A = FMath::Abs(Throttle);
		RequestedGear = A >= 0.1f ? (Throttle > 0.0f ? 1 : -1) : 0;
		Power = FMath::Clamp((A - 0.25f) / 0.75f, 0.0f, 1.0f);
	}

	KeySteerSmoothed = FMath::FInterpConstantTo(KeySteerSmoothed, KeySteerInput, Dt, KeyboardSteerRate);
	Steer = bAnalogSteerActive ? AnalogSteer : KeySteerSmoothed;
	Steer = FMath::Clamp(Steer, -1.0f, 1.0f);
}

void ABoatPawn::UpdateEngine(float Dt)
{
	const float IdleRPM = FMath::Max(600.0f, Spec.MaxRPM * 0.13f);
	SpeedKnots = Body->GetPhysicsLinearVelocity().Size2D() / MetresToCm / KnotsToMps;
	if (EngineState != EEngineState::Running)
	{
		// Cranking: the starter turns it over at ~250 rpm. Off: it runs down and stops.
		EngineLoad = FMath::FInterpTo(EngineLoad, 0.0f, Dt, 4.0f);
		EngineRPM = FMath::FInterpTo(EngineRPM, EngineState == EEngineState::Cranking ? CrankRPM : 0.0f, Dt, EngineState == EEngineState::Cranking ? 6.0f : 3.0f);
		return;
	}
	EngineLoad = FMath::FInterpTo(EngineLoad, Power, Dt, 2.0f);
	CatchFlare = FMath::FInterpTo(CatchFlare, 0.0f, Dt, FlareRate);
	WarmIdle = FMath::FInterpTo(WarmIdle, 0.0f, Dt, WarmRate);

	// In gear the prop loads the engine: it can only reach the rpm this prop allows (WotRPM). In neutral it revs freely.
	const bool bInGear = EngagedGear != 0;
	const float TopRPM = bInGear ? Tuning.WotRPM : Spec.MaxRPM;
	// Hole shot: at low speed the prop slips heavily and holds the rpm down until the hull starts to move.
	const float Vx = FMath::Abs(FVector::DotProduct(Body->GetPhysicsLinearVelocity(), GetActorForwardVector())) / MetresToCm;
	const float PlaneV = FMath::Max(Spec.PlaningSpeedKnots * KnotsToMps, 1.0f);
	const float Hole = bInGear ? FMath::Lerp(0.72f, 1.0f, FMath::Clamp(Vx / PlaneV, 0.0f, 1.0f)) : 1.0f;
	// Prop lifted out of the water (tilted / big trim): nothing loads it, so it over-revs towards the limiter.
	// Trimming out lifts the bow and frees the prop: a few hundred rpm more at speed. A prop that ventilates
	// (too high on the jack plate, trimmed too far, hard turns) loses its load and the engine flares up.
	const float SpeedFrac = FMath::Clamp(Vx / FMath::Max(Spec.TopSpeedKnots * KnotsToMps, 1.0f), 0.0f, 1.0f);
	const float TrimFree = 1.0f + 0.05f * FMath::Clamp(TrimPos, 0.0f, 1.0f) * SpeedFrac + 0.006f * FMath::Min(GetJackPlateIn(), 8.0f) * SpeedFrac;
	const float BlowOut = 1.0f + 0.22f * PropVentilation;
	const float TopFree = (bInGear && TrimPos > 1.25f) ? Spec.MaxRPM : FMath::Min(TopRPM * Hole * TrimFree * BlowOut, Spec.MaxRPM);
	const float TargetRPM = IdleRPM * (1.0f + FlareExcess * CatchFlare + WarmExtra * WarmIdle) + (TopFree - IdleRPM) * EngineLoad;
	EngineRPM = FMath::FInterpTo(EngineRPM, FMath::Min(TargetRPM, Spec.MaxRPM * 1.02f), Dt, 3.0f);
}

// ---------------------------------------------------------------- Helm: key, starter, gears, trim / tilt

void ABoatPawn::UpdateHelm(float Dt)
{
	HelmMessageTime = FMath::Max(HelmMessageTime - Dt, 0.0f);
	const float IdleRPM = FMath::Max(600.0f, Spec.MaxRPM * 0.13f);

	// Key held: after a moment it goes to START and cranks (from OFF it passes ON first, like turning a real key).
	if (bKeyHeld)
	{
		KeyHeldTime += Dt;
		if (!bKeyCranked && KeyHeldTime >= KeyHoldToCrank && EngineState != EEngineState::Running)
		{
			bKeyCranked = true;
			if (!bLanyardOn)
			{
				ShowHelmMessage(TEXT("Kill switch: clip the lanyard back on (K / D-pad left) to start"));
			}
			else if (RequestedGear != 0 || EngagedGear != 0)
			{
				ShowHelmMessage(TEXT("Neutral safety switch: shift to NEUTRAL to start"));
			}
			else
			{
				if (EngineState == EEngineState::Off)
				{
					SetEngineState(EEngineState::KeyOn);
				}
				CrankTime = 0.0f;
				SetupCrankProfile();   // cranking speed and time for this motor, cold or warm
				SetEngineState(EEngineState::Cranking);
			}
		}
	}
	if (EngineState == EEngineState::Cranking)
	{
		CrankTime += Dt;   // (also drives the starter's battery sag in UpdateHelmAudio)
		if (CrankTime >= CrankNeeded)
		{
			SetEngineState(EEngineState::Running);
		}
	}

	// Gears. The lower unit has a dog clutch: it engages with a clunk at idle; try it with the engine revving and
	// the dogs ratchet (grind) until the revs drop. Forward <-> reverse always passes through neutral.
	if (RequestedGear != EngagedGear)
	{
		if (EngineState != EEngineState::Running)
		{
			SetEngagedGear(RequestedGear); // shift cable moves; nothing turning, nothing to hear
		}
		else if (EngagedGear != 0)
		{
			SetEngagedGear(0);
		}
		else if (EngineRPM > IdleRPM * 1.6f)
		{
			ShiftDelay -= Dt;
			if (ShiftDelay <= 0.0f)
			{
				PlayOneShot(SndGrind, 1.0f);
				ShiftDelay = 0.5f;
				ShowHelmMessage(TEXT("GEAR GRIND - let the revs drop to idle before shifting"));
			}
		}
		else
		{
			SetEngagedGear(RequestedGear);
			ShiftDelay = 0.0f;
		}
	}
	else
	{
		ShiftDelay = 0.0f;
	}

	// No power while the engine isn't running, and (control box) the throttle stays closed until the shift completes.
	if (EngineState != EEngineState::Running || (!bManualGears && EngagedGear != RequestedGear))
	{
		Power = 0.0f;
	}

	// Hydraulic jack plate: raise / lower the engines while driving (needs the key on for the pump).
	if (HasHydraulicJack() && !FMath::IsNearlyZero(JackInput))
	{
		JackLiftIn = FMath::Clamp(JackLiftIn + JackInput * 1.5f * Dt, 0.0f, GetJackTravelIn()); // ~1.5 in/s
	}
	if (IsLocallyControlled() && !HasAuthority() && FMath::Abs(JackLiftIn - LastSentJack) > 0.05f)
	{
		ServerSetJack(JackLiftIn);
		LastSentJack = JackLiftIn;
	}

	// Power trim / tilt: one switch. Up runs through the trim range and on into tilt, which is only allowed at low rpm.
	bTrimAtStop = false;
	if (!FMath::IsNearlyZero(TrimInput))
	{
		// Sandbox: trim and tilt freely at any rpm, key on or off; the physics deals with the result.
		if (TrimInput > 0.0f)
		{
			const float Limit = TiltMax;
			if (TrimPos >= Limit - 1e-3f)
			{
				bTrimAtStop = true;
			}
			TrimPos = FMath::Min(TrimPos + Dt * (TrimPos >= 1.0f ? TiltRate : TrimRate), Limit);
		}
		else
		{
			if (TrimPos <= 1e-3f)
			{
				bTrimAtStop = true;
			}
			TrimPos = FMath::Max(TrimPos - Dt * (TrimPos > 1.0f ? TiltRate : TrimRate), 0.0f);
		}
	}
}

void ABoatPawn::SetEngineState(EEngineState NewState)
{
	if (NewState == EngineState)
	{
		return;
	}
	const EEngineState Old = EngineState;
	EngineState = NewState;
	OnHelmChanged(Old, EngagedGear);
	SendHelm();
}

void ABoatPawn::SetEngagedGear(int32 NewGear)
{
	NewGear = FMath::Clamp(NewGear, -1, 1);
	if (NewGear == EngagedGear)
	{
		return;
	}
	const int32 Old = EngagedGear;
	EngagedGear = static_cast<int8>(NewGear);
	OnHelmChanged(EngineState, Old);
	SendHelm();
}

void ABoatPawn::SendHelm()
{
	if (IsLocallyControlled() && !HasAuthority())
	{
		ServerSetHelm(EngineState, EngagedGear, bLanyardOn);
	}
}

void ABoatPawn::OnHelmChanged(EEngineState OldState, int32 OldGear)
{
	if (EngineState != OldState)
	{
		if (OldState == EEngineState::Off && EngineState != EEngineState::Off)
		{
			PlayOneShot(SndKeyOn, 0.55f); // warning-horn self test + fuel pump prime
		}
		if (EngineState == EEngineState::Cranking && CrankRPM > 0.0f)
		{
			PlayOneShot(SndStarterEngage, 0.9f);
		}
		if (EngineState == EEngineState::Running && OldState != EEngineState::Running)
		{
			PlayOneShot(SndCatch, 0.9f);
			SetupStartProfile();
			CatchFlare = 1.0f;
			EngineRPM = FMath::Max(EngineRPM, 350.0f);
		}
		if (OldState == EEngineState::Running && EngineState != EEngineState::Running)
		{
			PlayOneShot(SndStop, 0.8f);
			LastStopTime = GetWorld() ? GetWorld()->GetTimeSeconds() : 0.0f;
		}
	}
	if (EngagedGear != OldGear && EngineState == EEngineState::Running)
	{
		PlayOneShot(EngagedGear != 0 ? SndClunk : SndNeutral, EngagedGear != 0 ? 1.0f : 0.6f);
	}
}

void ABoatPawn::ShowHelmMessage(const FString& Msg)
{
	HelmMessage = Msg;
	HelmMessageTime = 3.0f;
}

void ABoatPawn::UpdateHelmAudio(float Dt)
{
	// Engine loop fades in on the catch and dies away after the key is turned off.
	RunFade = FMath::FInterpConstantTo(RunFade, EngineState == EEngineState::Running ? 1.0f : 0.0f, Dt, EngineState == EEngineState::Running ? 2.5f : 1.6f);

	// Starter motor while cranking.
	if (EngineState == EEngineState::Cranking && SndStarterLoop && CrankRPM > 0.0f)   // electric motors: no starter
	{
		if (!StarterAudio->IsPlaying())
		{
			StarterAudio->SetSound(SndStarterLoop);
			StarterAudio->Play();
			CrankPhase = 0.0f;
		}
		// Every motor's starter sounds its own: the starter speed (size), a fixed per-boat pitch (no two starters, gears
		// or batteries alike), the battery sagging the longer it cranks, and the compression rhythm - the whir labours
		// each time a cylinder comes up on compression ("rur-rur-rur"), at cylinders x crank speed / (60 or 120).
		int32 Cyl = 4, Stroke = 4;
		if (Tuning.EngineModel != INDEX_NONE)
		{
			const FEngineModel& E = EngineCatalog::Get(Tuning.EngineModel);
			Cyl = FMath::Max(E.Cylinders, 1);
			Stroke = E.Stroke == 2 ? 2 : 4;
		}
		FRandomStream R((int32)(GetTypeHash(GetName()) ^ 0x5A17));
		const float Own = R.FRandRange(0.92f, 1.08f);
		const float Depth = R.FRandRange(0.22f, 0.4f) * (Cyl <= 2 ? 1.3f : (Cyl >= 6 ? 0.75f : 1.0f));   // few cylinders: lumpier
		const float Sag = FMath::Max(1.0f - 0.06f * CrankTime, 0.82f);
		const float Spin = CrankRPM * Sag;
		const float CompHz = Spin / 60.0f * Cyl * (Stroke == 2 ? 1.0f : 0.5f);
		CrankPhase = FMath::Fmod(CrankPhase + Dt * CompHz, 1.0f);
		// the rhythm is applied once a frame: fade it out where the frame rate is too low to draw it cleanly (no warble)
		const float Clean = FMath::Clamp((0.35f - CompHz * Dt) / 0.1f, 0.0f, 1.0f);
		const float Labour = (0.5f + 0.5f * FMath::Cos(2.0f * PI * CrankPhase)) * Clean + 0.5f * (1.0f - Clean);   // 1 at each compression
		StarterAudio->SetPitchMultiplier(FMath::Clamp(Spin / 250.0f * Own * (1.0f - 0.07f * Depth * Labour), 0.6f, 1.5f));
		StarterAudio->SetVolumeMultiplier(0.9f * VolumeScale(false) * (1.0f - Depth * 0.5f + Depth * Labour));
	}
	else if (StarterAudio->IsPlaying())
	{
		StarterAudio->Stop();
	}

	// Trim pump: runs while the rams move (also heard on other players' boats), strains against an end stop.
	const bool bMoving = FMath::Abs(TrimPos - PrevTrimPos) > 1e-5f;
	PrevTrimPos = TrimPos;
	TrimSoundHold = bMoving ? 0.15f : FMath::Max(TrimSoundHold - Dt, 0.0f);
	const bool bRelief = IsLocallyControlled() && bTrimAtStop && !FMath::IsNearlyZero(TrimInput) && EngineState != EEngineState::Off;
	USoundBase* Want = TrimSoundHold > 0.0f ? SndTrimLoop.Get() : (bRelief ? SndTrimRelief.Get() : nullptr);
	if (Want)
	{
		if (!TrimAudio->IsPlaying())
		{
			PlayOneShot(SndTrimStart, 0.7f); // relay click + motor spin-up
		}
		if (TrimAudio->Sound != Want || !TrimAudio->IsPlaying())
		{
			TrimAudio->SetSound(Want);
			TrimAudio->SetVolumeMultiplier(0.7f * VolumeScale(false));
			TrimAudio->Play();
		}
	}
	else if (TrimAudio->IsPlaying())
	{
		TrimAudio->Stop();
	}
}

// ---------------------------------------------------------------- Physics

void ABoatPawn::ApplyBuoyancy()
{
	// Hull pressure model. Every wet panel gets:
	//   hydrostatic pressure  rho g depth                       (buoyancy, stability, waves lifting the hull)
	//   planing lift          U d(m' vn)/dx per section         (momentum / 2D+t theory, Wagner added mass)
	//   impact pressure       0.5 rho Cs vn^2                   (slamming, landing off a wave)
	//   radiation damping     rho c vn                          (bobbing dies out at rest)
	//   skin friction         0.5 rho Cf u^2                    (ITTC-57)
	// Lift on the bottom's V panels leans the boat into turns, the forefoot buries in a wave, and the hull climbs
	// onto the plane as the planing pressure takes over from buoyancy - none of it is scripted.
	const int32 NP = HullPanels.Num();
	if (NP == 0)
	{
		return;
	}
	const float Dt = FMath::Clamp(GetWorld()->GetDeltaSeconds(), 1.0e-4f, 0.1f);
	const float G = FMath::Abs(GetWorld()->GetGravityZ()) / MetresToCm; // m/s^2
	const FTransform T(Body->GetComponentQuat(), Body->GetComponentLocation());
	const FVector Fwd = T.GetUnitAxis(EAxis::X);

	for (int32 k = 0; k < HullSamples.Num(); ++k)
	{
		SampleWaterZs[k] = SampleWaterZ(T.TransformPosition(HullSamples[k]));
	}

	// pass 1: wetness
	float TotalWet = 0.0f;
	int32 WetBottoms = 0, Bottoms = 0;
	for (int32 k = 0; k < NP; ++k)
	{
		const FHullPanel& P = HullPanels[k];
		float Frac, DepthM;
		PanelWetness(T.TransformPosition(P.EdgeA).Z, T.TransformPosition(P.EdgeB).Z, SampleWaterZs[P.Sample], Frac, DepthM);
		PanelWetArea[k] = P.AreaM2 * Frac;
		PanelDepth[k] = DepthM;
		TotalWet += PanelWetArea[k];
		if (!P.bSide)
		{
			++Bottoms;
			WetBottoms += Frac > 0.0f ? 1 : 0;
		}
	}
	SubmergedFraction = Bottoms > 0 ? (float)WetBottoms / Bottoms : 0.0f;
	DisplacedVolumeM3 = 0.0f;
	if (TotalWet <= 0.0f)
	{
		return; // airborne
	}

	// planing: momentum (2D+t) force per bottom section, F = U d(m'vn) with the flow running bow -> stern
	for (int32 k = 0; k < NP; ++k)
	{
		const FHullPanel& P = HullPanels[k];
		PanelMomentum[k] = 0.0f;
		PanelFlowU[k] = 0.0f;
		if (P.bSide)
		{
			continue;
		}
		const float KeelDepth = (SampleWaterZs[P.Sample] - T.TransformPosition(P.EdgeA).Z) / MetresToCm;
		if (KeelDepth <= 0.0f)
		{
			continue;
		}
		const FVector Pw = T.TransformPosition(P.Local);
		const FVector V = Body->GetPhysicsLinearVelocityAtPoint(Pw) / MetresToCm;
		PanelMomentum[k] = SectionAddedMass(P, KeelDepth) * FVector::DotProduct(V, T.TransformVectorNoScale(P.Normal));
		PanelFlowU[k] = FMath::Max(FVector::DotProduct(V, Fwd), 0.0f);
	}
	for (int32 k = 0; k < NP; ++k)
	{
		const FHullPanel& P = HullPanels[k];
		if (P.bSide || PanelMomentum[k] == 0.0f)
		{
			continue;
		}
		const float Up = P.Upstream >= 0 ? PanelMomentum[P.Upstream] : 0.0f;
		float F = PanelFlowU[k] * (PanelMomentum[k] - Up);
		F = FMath::Max(F, -0.12f * FMath::Abs(F));
		Body->AddForceAtLocation(-T.TransformVectorNoScale(P.Normal) * F * MetresToCm, T.TransformPosition(P.Local));
	}

	const float Mass = Spec.MassKg;
	const float Nu = 1.19e-6f;
	for (int32 k = 0; k < NP; ++k)
	{
		const float Aw = PanelWetArea[k];
		if (Aw <= 0.0f)
		{
			continue;
		}
		const FHullPanel& P = HullPanels[k];
		const FVector Pw = T.TransformPosition(P.Local);
		const FVector Nw = T.TransformVectorNoScale(P.Normal);
		const float DepthM = FMath::Max(PanelDepth[k], 0.0f);

		// hydrostatic
		FVector F = -Nw * (WaterDensity * G * DepthM * Aw);
		DisplacedVolumeM3 += DepthM * Aw * FMath::Max(-Nw.Z, 0.0f);

		// hydrodynamic normal pressure, as a damping-like force -c vn (bounded so it stays stable at low frame rates)
		const FVector V = Body->GetPhysicsLinearVelocityAtPoint(Pw) / MetresToCm;
		const float Vn = FVector::DotProduct(V, Nw);
		const FVector Vt = V - Vn * Nw;
		const float Ut = Vt.Size();
		const bool bInto = Vn > 0.0f;
		const float CPerRhoA = (bInto ? 0.5f * SlamCoeff * Vn : 0.0f) + HeaveDampPerArea;
		const float C = WaterDensity * Aw * CPerRhoA;
		const float MShare = Mass * Aw / TotalWet;
		const float CEff = FMath::Min(C, 0.7f * MShare / Dt);
		F -= Nw * (CEff * Vn);

		// skin friction
		if (Ut > 0.05f)
		{
			const float Re = FMath::Max(Ut * FMath::Max(Spec.LengthM * 0.5f, 1.0f) / Nu, 1.0e5f);
			const float Cf = 0.075f / FMath::Square(FMath::LogX(10.0f, Re) - 2.0f) + 0.0004f;
			const float Ff = FMath::Min(0.5f * WaterDensity * Cf * Ut * Ut * Aw * FrictionScale, 0.7f * MShare * Ut / Dt);
			F -= Vt / Ut * Ff;
		}

		// green water: the bow driven under a wave - water over the deck weighs it down and drags it back
		if (P.bSide && P.SectionT > 0.55f)
		{
			const float Over = (SampleWaterZs[P.Sample] - T.TransformPosition(P.EdgeB).Z) / MetresToCm;
			if (Over > 0.0f)
			{
				const float Ux = FMath::Max(FVector::DotProduct(V, Fwd), 0.0f);
				const float SecLenM = SectionLengthCm / MetresToCm;
				const float BeamM = P.HalfBeamCm / MetresToCm;
				F += FVector(0.0f, 0.0f, -WaterDensity * G * Over * SecLenM * BeamM * 0.5f);
				F -= Fwd * FMath::Min(0.5f * WaterDensity * 1.2f * Ux * Ux * Over * BeamM, 0.7f * MShare * Ux / Dt);
			}
		}

		Body->AddForceAtLocation(F * MetresToCm, Pw);
	}
}

void ABoatPawn::ApplyHydrodynamics()
{
	if (SubmergedFraction <= 0.0f)
	{
		return; // airborne off a wave
	}
	const float Dt = FMath::Clamp(GetWorld()->GetDeltaSeconds(), 1.0e-4f, 0.1f);
	const float G = FMath::Abs(GetWorld()->GetGravityZ()) / MetresToCm;
	const FQuat Q = Body->GetComponentQuat();
	const FTransform T(Q, Body->GetComponentLocation());
	const FVector Fwd = Q.GetForwardVector();
	const FVector Right = Q.GetRightVector();
	const FVector V = Body->GetPhysicsLinearVelocity();
	const float Vx = FVector::DotProduct(V, Fwd) / MetresToCm; // m/s
	const FVector CoM = Body->GetCenterOfMass();
	const float W = Spec.MassKg * G;

	// Wave-making resistance (displacement / hump region, Froude number on length), fading as the hull rises out.
	const float Fn = FMath::Abs(Vx) / FMath::Sqrt(G * FMath::Max(Spec.LengthM, 1.0f));
	const float Cw = 0.05f * FMath::Exp(-FMath::Square((Fn - 0.45f) / 0.22f));
	const float Sub = FMath::Clamp(DisplacedVolumeM3 / FMath::Max(Spec.MassKg / WaterDensity, 0.01f), 0.0f, 1.5f);
	// Appendages, spray and air (calibrated to the rated top speed); going astern the transom pushes water (x3).
	float Fx = -FMath::Sign(Vx) * (ExtraDragCoeff * Vx * Vx + W * Cw * Sub);
	if (Vx < 0.0f)
	{
		Fx *= 3.0f;
	}
	Fx = FMath::Sign(Fx) * FMath::Min(FMath::Abs(Fx), 0.7f * Spec.MassKg * FMath::Abs(Vx) / Dt);
	Body->AddForceAtLocation(Fwd * Fx * MetresToCm, CoM);

	// Drive legs / skeg: a foil at the stern resisting sideslip (lift = 0.5 rho A a u^2, a ~ 2 pi per rad).
	// Jets have nothing in the water there - that is why they slide.
	const FVector Stern = T.TransformPosition(FVector(-HalfExtent.X - 20.0f, 0.0f, -HalfExtent.Z - 30.0f));
	if (!Spec.bJetDrive && Spec.Category != EBoatCategory::JetBoat && SampleWaterZ(Stern) > Stern.Z)
	{
		// The leg is the rudder: it turns with the steering, so its angle of attack is measured against the
		// steered leg (a straight-running boat with the wheel over gets a strong side force at the stern = it turns).
		const float SteerRad = FMath::DegreesToRadians(Steer * Spec.MaxSteerDeg);
		const FVector LegFwd = (Fwd * FMath::Cos(SteerRad) - Right * FMath::Sin(SteerRad)).GetSafeNormal();
		const FVector LegSide = (Right * FMath::Cos(SteerRad) + Fwd * FMath::Sin(SteerRad)).GetSafeNormal();
		const FVector Vs = Body->GetPhysicsLinearVelocityAtPoint(Stern) / MetresToCm;
		const float Us = FMath::Abs(FVector::DotProduct(Vs, LegFwd));
		const float Vy = FVector::DotProduct(Vs, LegSide);
		const float Area = 0.04f * FMath::Max(Spec.EngineCount, 1) * FMath::Clamp(Spec.LengthM / 7.0f, 0.7f, 2.0f);
		// lift slope ~3.5 per rad (low aspect-ratio leg, stalls past ~20 deg: the side force levels off)
		const float C = 0.5f * WaterDensity * Area * (SteerLiftSlope * Us + 1.2f * FMath::Abs(Vy));
		const float CEff = FMath::Min(C, 0.3f * Spec.MassKg / Dt);
		const float MaxSide = 0.35f * Spec.MassKg * 9.81f; // stall: the leg can't pull harder than this
		const float Side = FMath::Clamp(CEff * Vy, -MaxSide, MaxSide);
		Body->AddForceAtLocation(-LegSide * Side * MetresToCm, Stern);

		// Trim: the gearcase / anti-ventilation plate meet the flow at the trim angle. Trimmed out it presses the
		// stern down and the bow rises; trimmed in it lifts the stern and the bow drops.
		if (!Spec.bJetDrive)
		{
			const float Alpha = FMath::DegreesToRadians(FMath::Clamp(GetTrimAngleDeg(), -8.0f, 16.0f));
			const float Lift = 0.5f * WaterDensity * Area * 2.0f * Alpha * Us * Us;
			Body->AddForceAtLocation(-FVector::UpVector * FMath::Clamp(Lift, -0.25f * W, 0.25f * W) * MetresToCm, Stern);
		}
	}

	// Prop walk: a single right-hand prop going astern kicks the stern to port.
	if (EngagedGear < 0 && Spec.EngineCount == 1 && !Spec.bJetDrive && EngineState == EEngineState::Running)
	{
		Body->AddForceAtLocation(-Right * MaxThrustN * 0.08f * EngineLoad * MetresToCm, Stern);
	}

	// Dynamic instabilities of a planing hull - not scripted bounces, but loss of damping past measured limits.
	//  Porpoising (Day & Haag 1952 tank tests, Savitsky 1964 "Hydrodynamic Design of Planing Hulls"): above a critical
	//  running trim the coupled heave/pitch motion becomes self-exciting. The limit grows with the square root of the
	//  lift coefficient C_Lb = W / (0.5 rho V^2 b^2) and with deadrise; fitted here as
	//      tau_crit [deg] = 57.3 * sqrt(C_Lb / 2) * (1 + 0.06 * deadrise [deg])
	//  (beta = 0 matches Savitsky's flat-plate curve; 10 and 20 deg come out ~1.6x and ~2.2x, as Day & Haag's data).
	//  Past it, pitch damping turns negative in proportion to the excess, so the bow starts to bob by itself and grows
	//  until the bottom slams; trimming in (or slowing down) restores the damping.
	//  Chine walk (Blount & Codega 1992; Lewandowski): a deep-V running high on its keel at high speed and high trim
	//  rolls from chine to chine - roll damping goes negative the same way, earlier for deeper vee and lighter loading.
	const float PlaningMps = FMath::Max(Spec.PlaningSpeedKnots * KnotsToMps, 1.0f);
	const float PlaneFactor = FMath::SmoothStep(0.8f, 1.3f, Vx / PlaningMps);
	if (PlaneFactor > 0.0f)
	{
		const float Beam = FMath::Max(Spec.BeamM * 0.85f, 0.8f);              // chine beam
		const float Clb = W / FMath::Max(0.5f * WaterDensity * Vx * Vx * Beam * Beam, 1.0f);
		const float Beta = FMath::Clamp(HullDeadriseDeg, 0.0f, 30.0f);
		const float TauCrit = 57.3f * FMath::Sqrt(Clb * 0.5f) * (1.0f + 0.06f * Beta);
		// running trim: the keel's angle to the water (bow up +), smoothed over the wave motion
		const float Tau = Q.Rotator().Pitch;
		RunningTrimDeg = FMath::FInterpTo(RunningTrimDeg, Tau, Dt, 2.0f);
		PorpoiseLimitDeg = TauCrit;
		const FVector Omega = Body->GetPhysicsAngularVelocityInRadians();
		const FVector RightAxis = Right;
		const float Iyy = Spec.MassKg * FMath::Square(Spec.LengthM * 0.26f);   // pitch inertia (k ~ 0.26 L)
		const float Ixx = Spec.MassKg * FMath::Square(Spec.BeamM * 0.36f);     // roll inertia (k ~ 0.36 B)
		const float Excess = FMath::Clamp((RunningTrimDeg - TauCrit) / 2.0f, 0.0f, 2.0f) * PlaneFactor;
		if (Excess > 0.0f)
		{
			// negative pitch damping, plus a small seed so a dead-calm sea still starts it
			const float PitchRate = FVector::DotProduct(Omega, RightAxis);
			PorpoisePhase = FMath::Fmod(PorpoisePhase + Dt * 2.0f * PI * 1.4f, 2.0f * PI);
			const float Mn = Iyy * (2.2f * Excess * PitchRate + 0.15f * Excess * FMath::Sin(PorpoisePhase));
			Body->AddTorqueInRadians(RightAxis * FMath::Clamp(Mn, -0.12f * W * Spec.LengthM, 0.12f * W * Spec.LengthM) * MetresToCm * MetresToCm);
		}
		// chine walk: deep vee (15 deg+), past ~85% of the porpoising trim, at high speed
		const float WalkExcess = FMath::Clamp((Beta - 14.0f) / 8.0f, 0.0f, 1.0f)
			* FMath::Clamp((RunningTrimDeg - 0.85f * TauCrit) / 2.0f, 0.0f, 1.5f)
			* FMath::SmoothStep(0.6f, 0.9f, Vx / FMath::Max(Spec.TopSpeedKnots * KnotsToMps, 1.0f));
		ChineWalk = WalkExcess;
		if (WalkExcess > 0.0f)
		{
			const float RollRate = FVector::DotProduct(Omega, Fwd);
			const float Seed = 0.08f * FMath::Sin(PorpoisePhase * 0.7f);
			const float Mr = Ixx * WalkExcess * (2.5f * RollRate + Seed);
			Body->AddTorqueInRadians(Fwd * FMath::Clamp(Mr, -0.06f * W * Spec.BeamM, 0.06f * W * Spec.BeamM) * MetresToCm * MetresToCm);
		}
	}
	else
	{
		RunningTrimDeg = FMath::FInterpTo(RunningTrimDeg, 0.0f, Dt, 1.0f);
		ChineWalk = 0.0f;
	}
}

void ABoatPawn::ApplyGrounding()
{
	if (!TerrainRef.IsValid())
	{
		TerrainRef = ABlueCoastTerrain::Get(GetWorld());
		if (!TerrainRef.IsValid())
		{
			return;
		}
	}
	const ABlueCoastTerrain* Terrain = TerrainRef.Get();
	if (!Terrain->IsReady())
	{
		return;
	}
	const float Dt = FMath::Clamp(GetWorld()->GetDeltaSeconds(), 1.0e-4f, 0.1f);
	const FTransform T(Body->GetComponentQuat(), Body->GetComponentLocation());
	const float G = FMath::Abs(GetWorld()->GetGravityZ()) / MetresToCm;
	const FVector Points[] = {
		FVector(-HalfExtent.X, 0.0f, -HalfExtent.Z),
		FVector(0.0f, 0.0f, -HalfExtent.Z),
		FVector(HalfExtent.X * 0.6f, 0.0f, -HalfExtent.Z * 0.6f),
		FVector(HalfExtent.X * 0.95f, 0.0f, HalfExtent.Z * 0.2f),
		FVector(0.0f, HalfExtent.Y * 0.85f, -HalfExtent.Z * 0.5f),
		FVector(0.0f, -HalfExtent.Y * 0.85f, -HalfExtent.Z * 0.5f),
	};
	const float PerPoint = Spec.MassKg / UE_ARRAY_COUNT(Points);
	for (const FVector& Local : Points)
	{
		const FVector P = T.TransformPosition(Local);
		float GroundZ;
		if (!Terrain->GetHeightAt(P.X, P.Y, GroundZ))
		{
			continue;
		}
		const float PenM = (GroundZ - P.Z) / MetresToCm;
		if (PenM <= 0.0f)
		{
			continue;
		}
		// stiff spring (each point alone carries its share of the weight at 5 cm), critically damped, plus sliding friction
		const FVector V = Body->GetPhysicsLinearVelocityAtPoint(P) / MetresToCm;
		const float K = PerPoint * G / 0.05f;
		const float C = 2.0f * FMath::Sqrt(K * PerPoint);
		const float Fn = FMath::Clamp(K * FMath::Min(PenM, 0.5f) - C * V.Z, 0.0f, PerPoint * G * 20.0f);
		FVector Force(0.0f, 0.0f, Fn);
		const FVector Vh(V.X, V.Y, 0.0f);
		const float Vhs = Vh.Size();
		if (Vhs > 0.01f)
		{
			Force -= Vh / Vhs * FMath::Min(0.6f * Fn, PerPoint * Vhs / Dt);
		}
		Body->AddForceAtLocation(Force * MetresToCm, P);
	}
}

float ABoatPawn::GetTrimAngleDeg() const
{
	// Trim range about -6 (in) .. +14 deg (out); above that the tilt rams take it to ~70 deg (trailer position).
	if (TrimPos <= 1.0f)
	{
		return FMath::Lerp(-6.0f, 14.0f, FMath::Max(TrimPos, 0.0f));
	}
	return 14.0f + (TrimPos - 1.0f) / FMath::Max(TiltMax - 1.0f, 0.01f) * 56.0f;
}

void ABoatPawn::ApplyThrust()
{
	if (EngineState != EEngineState::Running || EngagedGear == 0 || FMath::IsNearlyZero(EngineLoad, 1e-3f))
	{
		return;
	}

	const FQuat Q = Body->GetComponentQuat();
	const FTransform T(Q, Body->GetComponentLocation());
	// Trimming out swings the prop aft and up; tilting lifts it clear of the water.
	const float PropRaiseCm = TrimPos <= 1.0f ? TrimPos * 6.0f : 6.0f + (TrimPos - 1.0f) * 120.0f;
	const FVector PropPoint = T.TransformPosition(FVector(-HalfExtent.X, 0.0f, -HalfExtent.Z + Spec.HullHeightM * MetresToCm * 0.12f + GetJackPlateIn() * 2.54f + PropRaiseCm));
	const bool bPropInWater = SampleWaterZ(PropPoint) > PropPoint.Z;
	// How well the prop bites: depth of the hub below the surface against the blade radius. A prop high on the
	// jack plate or trimmed out sucks air (ventilates) - more so at low speed and in turns, where the hull's
	// flow doesn't keep the water packed round it. Surfacing (cleaver) props are made to run half out.
	{
		const float DiaCm = FMath::Max(Tuning.PropDiameterIn, 10.0f) * 2.54f;
		PropDepthCm = SampleWaterZ(PropPoint) - PropPoint.Z;
		const float VxNow = FMath::Abs(FVector::DotProduct(Body->GetPhysicsLinearVelocity(), Q.GetForwardVector())) / MetresToCm;
		const float PlaneNow = FMath::SmoothStep(0.3f, 1.0f, VxNow / FMath::Max(Spec.PlaningSpeedKnots * KnotsToMps, 1.0f));
		const float Turning = FMath::Abs(Steer) * PlaneNow;
		// a planing hull packs water under the transom: the prop can run higher at speed
		const float NeedCm = DiaCm * FMath::Lerp(0.55f, 0.15f, PlaneNow) * (1.0f + 0.6f * Turning) * (Tuning.bSurfacing ? 0.45f : 1.0f);
		const float Raw = 1.0f - FMath::Clamp((PropDepthCm + DiaCm * 0.25f) / FMath::Max(NeedCm + DiaCm * 0.25f, 1.0f), 0.0f, 1.0f);
		PropVentilation = FMath::FInterpTo(PropVentilation, Raw, GetWorld()->GetDeltaSeconds(), 6.0f);
	}
	if (!bPropInWater && TrimPos > 1.15f)
	{
		return; // tilted up: the prop just spins in the air
	}

	// Sterndrive/outboard/jet: thrust is vectored by the steering angle, and pitched by the trim angle:
	// trimmed out the thrust line points down-aft of the hull, pushing the stern down and the bow up; trimmed in, the reverse.
	const float Angle = FMath::DegreesToRadians(Steer * Spec.MaxSteerDeg);
	const float TrimRad = FMath::DegreesToRadians(FMath::Min(GetTrimAngleDeg(), 20.0f));
	const FVector Fwd = Q.GetForwardVector();
	const FVector Right = Q.GetRightVector();
	const FVector Up = Q.GetUpVector();
	const FVector Flat = Fwd * FMath::Cos(Angle) - Right * FMath::Sin(Angle);
	const FVector Dir = Spec.bJetDrive ? Flat : (Flat * FMath::Cos(TrimRad) - Up * FMath::Sin(TrimRad)).GetSafeNormal();

	// More thrust at low speed (propeller static thrust), tapering to rated thrust at top speed.
	const float TopSpeedMps = FMath::Max(Spec.TopSpeedKnots * KnotsToMps, 1.0f);
	const float Vx = FVector::DotProduct(Body->GetPhysicsLinearVelocity(), Fwd) / MetresToCm;
	const float SpeedFrac = FMath::Clamp(Vx / TopSpeedMps, 0.0f, 1.0f);
	// low speed: static thrust scaled by the prop's grip (diameter, blades, cup); high speed: blade efficiency
	// (top-end efficiency and lugging are already in Spec.TopSpeedKnots, which sizes MaxThrustN and the drag)
	// Propeller thrust is power-limited (P x efficiency / V): at low speed it is several times the thrust at top speed,
	// capped by what the prop can grip (static/bollard thrust). This is what pulls a hull over the planing hump.
	const float SpeedBoost = FMath::Min(2.4f * Tuning.Grip, TopSpeedMps / FMath::Max(Vx, TopSpeedMps * 0.05f));
	(void)SpeedFrac;
	const float Gear = EngagedGear > 0 ? 1.0f : -0.45f;
	// losing grip to ventilation; raising the lower unit out of the water also cuts its drag (faster when it bites)
	const float Ventilation = bPropInWater ? FMath::Lerp(1.0f, Tuning.VentilationGrip, PropVentilation) : Tuning.VentilationGrip;
	const float JackGain = (1.0f + 0.012f * FMath::Min(GetJackPlateIn(), 8.0f)) / (1.0f + 0.012f * FMath::Min(Tuning.JackPlateIn, 8.0f));
	// The prop can't push the boat faster than it screws through the water (prop rpm x pitch, minus slip).
	float PitchLimit = 1.0f;
	if (!Spec.bJetDrive && EngagedGear > 0)
	{
		const float PropMps = GetPropRPM() / 60.0f * Tuning.PropPitchIn * 0.0254f;
		PitchLimit = FMath::Clamp((PropMps * 0.97f - Vx) / FMath::Max(0.12f * PropMps, 0.5f), 0.0f, 1.0f);
	}
	const float ThrustN = MaxThrustN * SpeedBoost * EngineLoad * Gear * Ventilation * PitchLimit * JackGain;
	Body->AddForceAtLocation(Dir * ThrustN * MetresToCm, PropPoint);
}

// ---------------------------------------------------------------- Camera & audio

// ---------------------------------------------------------------- AI skipper (harbour traffic)

bool ABoatPawn::AIWaterClear(const FVector2D& From, const FVector2D& Dir, float Dist) const
{
	const ABlueCoastTerrain* Terrain = ABlueCoastTerrain::GetOrSpawn(GetWorld());
	if (!Terrain || !Terrain->IsReady())
	{
		return true;
	}
	for (float D = 2000.0f; D <= Dist; D += 2000.0f)
	{
		const FVector2D P = From + Dir * D;
		float Z = 0.0f;
		if (Terrain->GetHeightAt(P.X, P.Y, Z) && Z > -250.0f)   // under 2.5 m of water: too shallow
		{
			return false;
		}
	}
	return true;
}

bool ABoatPawn::AIPickTarget()
{
	// cruise to a random port, marina, anchorage or beach (its offshore point), not the one we are at
	TArray<FVector> Choices;
	for (TActorIterator<ABlueCoastLocations> It(GetWorld()); It; ++It)
	{
		for (const FBlueCoastLocation& L : It->GetLocations())
		{
			if (L.bHasSpawn && FVector::DistSquared2D(L.Spawn, GetActorLocation()) > FMath::Square(80000.0f))
			{
				Choices.Add(L.Spawn);
			}
		}
		break;
	}
	if (Choices.Num() == 0)
	{
		return false;
	}
	// prefer nearer places (a few km) so traffic stays spread round the islands
	Choices.Sort([this](const FVector& A, const FVector& B) { return FVector::DistSquared2D(A, GetActorLocation()) < FVector::DistSquared2D(B, GetActorLocation()); });
	AITarget = Choices[FMath::RandRange(0, FMath::Min(5, Choices.Num() - 1))];
	bAIHasTarget = true;
	return true;
}

void ABoatPawn::UpdateAI(float Dt)
{
	if (EngineState != EEngineState::Running)
	{
		SetEngineState(EEngineState::Running);
	}
	if (!bAIHasTarget && !AIPickTarget())
	{
		Power = 0.0f;
		return;
	}
	const FVector Loc = GetActorLocation();
	const FVector2D Pos(Loc);
	const FVector2D Fwd = FVector2D(GetActorForwardVector()).GetSafeNormal();
	const float Speed = Body->GetPhysicsLinearVelocity().Size2D();
	const float ToTarget = FVector2D::Distance(Pos, FVector2D(AITarget));
	if (ToTarget < 15000.0f)
	{
		bAIHasTarget = false;   // arrived: pick the next place
		return;
	}

	// backing off something we ran into
	if (AIReverse > 0.0f)
	{
		AIReverse -= Dt;
		SetEngagedGear(-1);
		Power = 0.35f;
		Steer = 0.8f;
		return;
	}
	AIStuck = (Speed < 100.0f) ? AIStuck + Dt : 0.0f;
	if (AIStuck > 6.0f)
	{
		AIStuck = 0.0f;
		AIReverse = 4.0f;
		bAIHasTarget = false;
		return;
	}

	// a few times a second: choose the heading closest to the target that has open water ahead
	AIThink -= Dt;
	if (AIThink <= 0.0f)
	{
		AIThink = 0.25f;
		const FVector2D Want = (FVector2D(AITarget) - Pos).GetSafeNormal();
		const float WantAng = FMath::Atan2(Want.Y, Want.X);
		const float Look = FMath::Clamp(Speed * 6.0f, 6000.0f, 25000.0f);   // ~6 s ahead, 60-250 m
		float BestErr = 1e9f, BestAng = WantAng;
		bool bFound = false;
		for (int32 k = 0; k <= 12; ++k)
		{
			const float Off = FMath::DegreesToRadians(15.0f * ((k + 1) / 2) * ((k % 2) ? 1.0f : -1.0f));
			const float A = WantAng + Off;
			const FVector2D D(FMath::Cos(A), FMath::Sin(A));
			if (AIWaterClear(Pos, D, Look))
			{
				const float Err = FMath::Abs(Off);
				if (Err < BestErr) { BestErr = Err; BestAng = A; bFound = true; }
			}
		}
		// other boats close ahead: keep to starboard (turn right) and ease off
		float Caution = 1.0f;
		for (TActorIterator<ABoatPawn> It(GetWorld()); It; ++It)
		{
			if (*It == this) { continue; }
			const FVector2D Rel = FVector2D(It->GetActorLocation()) - Pos;
			const float D = Rel.Size();
			if (D < 6000.0f && FVector2D::DotProduct(Rel / FMath::Max(D, 1.0f), Fwd) > 0.5f)
			{
				BestAng += FMath::DegreesToRadians(35.0f);   // Unreal yaw grows clockwise: + = to starboard
				Caution = FMath::Min(Caution, FMath::Clamp(D / 6000.0f, 0.3f, 1.0f));
			}
		}
		const float Cur = FMath::Atan2(Fwd.Y, Fwd.X);
		const float Err = FMath::RadiansToDegrees(FMath::FindDeltaAngleRadians(Cur, BestAng));
		AISteerWant = FMath::Clamp(Err / 35.0f, -1.0f, 1.0f);
		// cruise; slow for hard turns, when boxed in, and when arriving
		AIPowerWant = AICruise * Caution * (bFound ? 1.0f : 0.35f) * FMath::Lerp(1.0f, 0.45f, FMath::Abs(AISteerWant))
			* FMath::Clamp(ToTarget / 60000.0f, 0.35f, 1.0f);
	}
	SetEngagedGear(1);
	Steer = FMath::FInterpTo(Steer, AISteerWant, Dt, 3.0f);
	Power = FMath::FInterpTo(Power, AIPowerWant, Dt, 1.0f);
}

void ABoatPawn::EnsureAfloat(float Dt)
{
	if (bSpawnChecked || !HasAuthority())
	{
		return;
	}
	SpawnCheckTime += Dt;
	if (SpawnCheckTime > 60.0f)
	{
		bSpawnChecked = true;   // terrain never loaded: leave the boat where it is
		return;
	}
	ABlueCoastTerrain* Terrain = ABlueCoastTerrain::GetOrSpawn(GetWorld());
	if (!Terrain || !Terrain->IsReady())
	{
		return;
	}
	bSpawnChecked = true;
	// The hull's footprint (bow, stern, both sides and a margin) must have at least 2 m of water under it.
	const float Sea = BaseWaterZ(GetActorLocation());
	const float Reach = FMath::Max(HalfExtent.X, 300.0f) + 400.0f;
	auto Clear = [&](const FVector2D& C) -> bool
	{
		for (int32 k = 0; k < 9; ++k)
		{
			const FVector2D P = k == 0 ? C : C + FVector2D(FMath::Cos(k * PI / 4.0f), FMath::Sin(k * PI / 4.0f)) * Reach;
			float Z = 0.0f;
			if (Terrain->GetHeightAt(P.X, P.Y, Z) && Z > Sea - 200.0f)
			{
				return false;
			}
		}
		return true;
	};
	const FVector2D Start(GetActorLocation());
	if (Clear(Start))
	{
		return;
	}
	// spiral out in 10 m steps (up to 3 km) for the nearest open water
	for (float R = 1000.0f; R <= 300000.0f; R += 1000.0f)
	{
		const int32 Steps = FMath::Max(8, FMath::CeilToInt(2.0f * PI * R / 1000.0f));
		for (int32 s = 0; s < Steps; ++s)
		{
			const float A = 2.0f * PI * s / Steps;
			const FVector2D P = Start + FVector2D(FMath::Cos(A), FMath::Sin(A)) * R;
			if (Clear(P))
			{
				// face away from the nearest land
				const FRotator Face(0.0f, FMath::RadiansToDegrees(A), 0.0f);
				SetActorLocationAndRotation(FVector(P.X, P.Y, GetActorLocation().Z), Face, false, nullptr, ETeleportType::TeleportPhysics);
				SnapToWater();
				if (Body)
				{
					Body->SetPhysicsAngularVelocityInDegrees(FVector::ZeroVector);
				}
				UE_LOG(LogBoat, Log, TEXT("Spawn was aground: moved %.0f m to open water."), R / 100.0f);
				return;
			}
		}
	}
}

void ABoatPawn::UpdateCamera(float Dt)
{
	TimeSinceLook += Dt;
	SpringArm->SetUsingAbsoluteLocation(CameraMode == EBoatCameraMode::Cinematic && CineShot == 3);
	const bool bOrbitCamera = CameraMode == EBoatCameraMode::Chase || CameraMode == EBoatCameraMode::WaterLevel;
	if (bOrbitCamera && TimeSinceLook > LookAutoCenterDelay)
	{
		LookYaw = FMath::FInterpTo(LookYaw, 0.0f, Dt, 1.5f);
		LookPitch = FMath::FInterpTo(LookPitch, 0.0f, Dt, 1.5f);
	}

	const float L = HalfExtent.X * 2.0f;
	const float B = HalfExtent.Y * 2.0f;
	const float H = HalfExtent.Z;
	const float BoatYaw = GetActorRotation().Yaw;

	switch (CameraMode)
	{
	case EBoatCameraMode::Chase:
		SpringArm->SetUsingAbsoluteRotation(true);
	{
		const float OriginZ = H + 100.0f * ChaseHeight;
		const float Arm = (L * 1.2f + 600.0f) * ChaseDistance;
		SpringArm->SetRelativeLocation(FVector(0.0f, 0.0f, OriginZ));
		SpringArm->TargetArmLength = Arm;
		{
			// swing out a little with the turn so you see the boat's side as it carves (adjustable, smoothed)
			const float YawRate = Body->GetPhysicsAngularVelocityInDegrees().Z;
			ChaseYawLead = FMath::FInterpTo(ChaseYawLead, FMath::Clamp(-YawRate * 0.35f, -22.0f, 22.0f) * ChaseTurnSwing, Dt, 1.2f);
		}
		// never let the camera dip under the sea: limit how low the arm can swing
		const float AboveWater = GetActorLocation().Z + OriginZ - SampleWaterZ(GetActorLocation()) - 60.0f;
		const float MaxPitch = FMath::RadiansToDegrees(FMath::Asin(FMath::Clamp(AboveWater / FMath::Max(Arm, 1.0f), -1.0f, 1.0f)));
		const float Pitch = FMath::Min(FMath::Clamp(-12.0f + LookPitch, -70.0f, 10.0f), MaxPitch);
		SpringArm->SetWorldRotation(FRotator(Pitch, BoatYaw + LookYaw + ChaseYawLead, 0.0f));
		// smoothing 0 = rigid; while you are looking around the camera answers at once
		const bool bLooking = TimeSinceLook < 0.3f;
		SpringArm->bEnableCameraLag = CameraSmoothing > 0.01f;
		SpringArm->bEnableCameraRotationLag = CameraSmoothing > 0.01f && !bLooking;
		SpringArm->CameraLagSpeed = 8.0f / FMath::Max(CameraSmoothing, 0.05f);
		SpringArm->CameraLagMaxDistance = 250.0f;
		SpringArm->CameraRotationLagSpeed = 6.0f / FMath::Max(CameraSmoothing, 0.05f);
		SpringArm->bDoCollisionTest = true;   // pull in instead of going through quays and other boats
		SpringArm->ProbeSize = 15.0f;
	}
		Camera->SetFieldOfView(80.0f + FovOffset);
		break;

	case EBoatCameraMode::Helm:
	{
		// First person: the driver's eyes at the wheel. The body takes the boat's motion; the head lags under
		// acceleration (pushed back on the hole shot, forward when you chop the throttle, sideways in turns) and the
		// neck keeps the horizon partly level, as a real driver's does.
		FVector Eye(-L * 0.05f, 0.0f, H + 110.0f);
		const FName EyeSocket(TEXT("SOCKET_Eye"));
		if (Hull->DoesSocketExist(EyeSocket))
		{
			Eye = Hull->GetSocketTransform(EyeSocket, RTS_Actor).GetLocation();
		}
		const FVector Vel = Body->GetPhysicsLinearVelocity();
		const FVector Accel = Dt > 0.0f ? (Vel - PrevVelocity) / Dt : FVector::ZeroVector; // cm/s^2
		PrevVelocity = Vel;
		// physics acceleration is noisy frame to frame (waves, sub-steps): low-pass it before the head reacts
		SmoothAccel = FMath::VInterpTo(SmoothAccel, Accel, Dt, 5.0f);
		const FVector LocalAccel = GetActorTransform().InverseTransformVectorNoScale(SmoothAccel) / 100.0f; // m/s^2
		const FVector Target = (FVector(-LocalAccel.X * 0.6f, -LocalAccel.Y * 0.5f, -LocalAccel.Z * 0.2f) * HelmHeadMotion).BoundToBox(FVector(-8.0f), FVector(8.0f));
		HeadOffset = FMath::VInterpTo(HeadOffset, Target, Dt, 4.0f);
		const FRotator BoatRot = GetActorRotation();
		SpringArm->SetUsingAbsoluteRotation(true);
		SpringArm->SetRelativeLocation(Eye + HeadOffset);
		SpringArm->TargetArmLength = 0.0f;
		SpringArm->SetWorldRotation(FRotator(BoatRot.Pitch * (1.0f - HelmHorizonLock * 0.8f) + FMath::Clamp(LookPitch - 4.0f, -70.0f, 50.0f), BoatYaw + FMath::Clamp(LookYaw, -160.0f, 160.0f), BoatRot.Roll * (1.0f - HelmHorizonLock)));
		SpringArm->bEnableCameraLag = false;
		SpringArm->bEnableCameraRotationLag = false;
		Camera->SetFieldOfView(78.0f + FovOffset);
		break;
	}

	case EBoatCameraMode::Bow:
		SpringArm->SetUsingAbsoluteRotation(false);
		SpringArm->SetRelativeLocation(FVector(HalfExtent.X * 0.85f, 0.0f, H + 70.0f));
		SpringArm->TargetArmLength = 0.0f;
		SpringArm->SetRelativeRotation(FRotator(FMath::Clamp(LookPitch - 8.0f, -60.0f, 45.0f), FMath::Clamp(LookYaw, -170.0f, 170.0f), 0.0f));
		SpringArm->bEnableCameraLag = false;
		SpringArm->bEnableCameraRotationLag = false;
		Camera->SetFieldOfView(85.0f + FovOffset);
		break;

	case EBoatCameraMode::WaterLevel:
		SpringArm->SetUsingAbsoluteRotation(true);
		SpringArm->SetRelativeLocation(FVector(0.0f, 0.0f, -H + Spec.HullHeightM * MetresToCm * DesignDraftFraction));
		SpringArm->TargetArmLength = L + 400.0f;
		SpringArm->SetWorldRotation(FRotator(FMath::Clamp(3.0f + LookPitch, -60.0f, 30.0f), BoatYaw + 150.0f + LookYaw, 0.0f));
		SpringArm->bEnableCameraLag = true;
		SpringArm->bEnableCameraRotationLag = true;
		SpringArm->CameraLagSpeed = 3.0f;
		SpringArm->CameraRotationLagSpeed = 3.0f;
		Camera->SetFieldOfView(70.0f + FovOffset);
		break;

	case EBoatCameraMode::Orbit:
		// free orbit: no auto-centre, zoom with the mouse wheel / d-pad
		if (OrbitDistance <= 0.0f)
		{
			OrbitDistance = L * 1.5f + 500.0f;
		}
		SpringArm->SetUsingAbsoluteRotation(true);
		SpringArm->SetRelativeLocation(FVector(0.0f, 0.0f, H + 50.0f));
		SpringArm->TargetArmLength = OrbitDistance;
		SpringArm->SetWorldRotation(FRotator(FMath::Clamp(-15.0f + LookPitch, -85.0f, 30.0f), BoatYaw + 160.0f + LookYaw, 0.0f));
		SpringArm->bEnableCameraLag = !bPhotoPaused;
		SpringArm->bEnableCameraRotationLag = false;
		SpringArm->CameraLagSpeed = 6.0f;
		Camera->SetFieldOfView(70.0f + FovOffset);
		break;

	case EBoatCameraMode::Cinematic:
	{
		CineTimer -= Dt;
		const FVector Pos = GetActorLocation();
		const FVector Fwd = FVector(GetActorForwardVector().X, GetActorForwardVector().Y, 0.0f).GetSafeNormal();
		if (CineTimer <= 0.0f)
		{
			CineShot = (CineShot + 1) % 5;
			CineTimer = 6.0f + FMath::FRand() * 3.0f;
			const float Speed = Body->GetPhysicsLinearVelocity().Size2D();
			// flyby: a fixed point just above the water ahead of the boat and off to one side
			CineAnchor = Pos + Fwd * (Speed * 3.0f + L * 2.0f) + FVector::CrossProduct(FVector::UpVector, Fwd) * (L * 1.2f + 600.0f) * (FMath::RandBool() ? 1.0f : -1.0f);
			CineAnchor.Z = SampleWaterZ(CineAnchor) + 150.0f;
			SpringArm->SetUsingAbsoluteLocation(CineShot == 3);
		}
		SpringArm->SetUsingAbsoluteRotation(true);
		SpringArm->bEnableCameraRotationLag = true;
		SpringArm->CameraRotationLagSpeed = 2.5f;
		switch (CineShot)
		{
		case 0: // low tracking shot alongside
			SpringArm->SetRelativeLocation(FVector(0.0f, 0.0f, 0.0f));
			SpringArm->TargetArmLength = L * 1.6f + 400.0f;
			SpringArm->SetWorldRotation(FRotator(-3.0f, BoatYaw + 95.0f, 0.0f));
			SpringArm->bEnableCameraLag = true;
			SpringArm->CameraLagSpeed = 3.0f;
			Camera->SetFieldOfView(55.0f);
			break;
		case 1: // high drone, slowly circling
			SpringArm->SetRelativeLocation(FVector(0.0f, 0.0f, H));
			SpringArm->TargetArmLength = L * 4.0f + 2500.0f;
			SpringArm->SetWorldRotation(FRotator(-32.0f, BoatYaw + 200.0f + CineTimer * 6.0f, 0.0f));
			SpringArm->bEnableCameraLag = true;
			SpringArm->CameraLagSpeed = 1.5f;
			Camera->SetFieldOfView(60.0f);
			break;
		case 2: // on the bow looking back at the driver
			SpringArm->SetRelativeLocation(FVector(HalfExtent.X * 0.8f, 0.0f, H + 60.0f));
			SpringArm->TargetArmLength = 0.0f;
			SpringArm->SetWorldRotation(FRotator(-8.0f, BoatYaw + 180.0f, GetActorRotation().Roll));
			SpringArm->bEnableCameraLag = false;
			SpringArm->bEnableCameraRotationLag = false;
			Camera->SetFieldOfView(85.0f);
			break;
		case 3: // flyby from a fixed point on the water
			SpringArm->SetWorldLocation(CineAnchor);
			SpringArm->TargetArmLength = 0.0f;
			SpringArm->SetWorldRotation((Pos - CineAnchor).Rotation());
			SpringArm->bEnableCameraLag = false;
			SpringArm->bEnableCameraRotationLag = false;
			Camera->SetFieldOfView(FMath::Clamp(40.0f + FVector::Dist(Pos, CineAnchor) / 300.0f, 25.0f, 70.0f));
			break;
		default: // wake shot from behind and low
			SpringArm->SetRelativeLocation(FVector(0.0f, 0.0f, -H * 0.5f));
			SpringArm->TargetArmLength = L * 2.5f + 800.0f;
			SpringArm->SetWorldRotation(FRotator(2.0f, BoatYaw + 8.0f, 0.0f));
			SpringArm->bEnableCameraLag = true;
			SpringArm->CameraLagSpeed = 2.0f;
			Camera->SetFieldOfView(65.0f);
			break;
		}
		break;
	}
	}
}

void ABoatPawn::OnZoom(const FInputActionValue& V)
{
	const float L = HalfExtent.X * 2.0f;
	OrbitDistance = FMath::Clamp((OrbitDistance > 0.0f ? OrbitDistance : L * 1.5f + 500.0f) * (1.0f - 0.1f * V.Get<float>()), L * 0.6f + 150.0f, L * 10.0f + 5000.0f);
}

void ABoatPawn::OnPhoto(const FInputActionValue& V)
{
	// photo mode: switch to the orbit camera and freeze the world (single player only - a server can't pause for everyone)
	UWorld* W = GetWorld();
	if (!W)
	{
		return;
	}
	if (!bPhotoPaused && W->GetNetMode() != NM_Standalone)
	{
		CameraMode = EBoatCameraMode::Orbit;
		return;
	}
	bPhotoPaused = !bPhotoPaused;
	if (bPhotoPaused)
	{
		CameraMode = EBoatCameraMode::Orbit;
	}
	UGameplayStatics::SetGlobalTimeDilation(this, bPhotoPaused ? 0.0001f : 1.0f);
	CustomTimeDilation = bPhotoPaused ? 10000.0f : 1.0f; // this pawn keeps ticking so the camera still moves
}

void ABoatPawn::BuildCaptain()
{
	// Stylised skipper at the helm, made from simple shapes; leans into turns and braces in waves.
	if (Captain || !Hull)
	{
		return;
	}
	UMaterialInterface* Base = LoadObject<UMaterialInterface>(nullptr, TEXT("/Game/Boats/M_BlueCoastPBR.M_BlueCoastPBR"));
	if (!Base)
	{
		Base = LoadObject<UMaterialInterface>(nullptr, TEXT("/Engine/BasicShapes/BasicShapeMaterial.BasicShapeMaterial"));
	}
	auto Mat = [this, Base](const FLinearColor& C) -> UMaterialInterface*
	{
		UMaterialInstanceDynamic* M = Base ? UMaterialInstanceDynamic::Create(Base, this) : nullptr;
		if (M)
		{
			M->SetVectorParameterValue(TEXT("Color"), C);
			M->SetScalarParameterValue(TEXT("Roughness"), 0.8f);
		}
		return M;
	};
	UStaticMesh* Cube = LoadObject<UStaticMesh>(nullptr, TEXT("/Engine/BasicShapes/Cube.Cube"));
	UStaticMesh* Sphere = LoadObject<UStaticMesh>(nullptr, TEXT("/Engine/BasicShapes/Sphere.Sphere"));
	UStaticMesh* Cyl = LoadObject<UStaticMesh>(nullptr, TEXT("/Engine/BasicShapes/Cylinder.Cylinder"));
	UMaterialInterface* Shirt = Mat(FLinearColor(0.85f, 0.86f, 0.88f));
	UMaterialInterface* Shorts = Mat(FLinearColor(0.04f, 0.07f, 0.16f));
	UMaterialInterface* Skin = Mat(FLinearColor::FromSRGBColor(FColor(200, 150, 115)));
	UMaterialInterface* CapM = Mat(FLinearColor(0.03f, 0.05f, 0.12f));
	UMaterialInterface* Shades = Mat(FLinearColor(0.01f, 0.01f, 0.01f));

	FVector Eye(-HalfExtent.X * 0.1f, 0.0f, HalfExtent.Z + 110.0f);
	const FName EyeSocket(TEXT("SOCKET_Eye"));
	if (Hull->DoesSocketExist(EyeSocket))
	{
		Eye = Hull->GetSocketTransform(EyeSocket, RTS_Component).GetLocation();
	}
	Captain = NewObject<USceneComponent>(this, TEXT("Captain"));
	Captain->SetupAttachment(Hull);
	Captain->SetRelativeLocation(Eye - FVector(0.0f, 0.0f, 75.0f)); // pivot at the hips
	Captain->RegisterComponent();
	auto Part = [this, Cube](UStaticMesh* Mesh, UMaterialInterface* M, const FVector& Loc, const FVector& SizeCm, const FRotator& Rot = FRotator::ZeroRotator)
	{
		UStaticMeshComponent* C = NewObject<UStaticMeshComponent>(this);
		C->SetStaticMesh(Mesh ? Mesh : Cube);
		C->SetMaterial(0, M);
		C->SetCollisionEnabled(ECollisionEnabled::NoCollision);
		C->SetupAttachment(Captain);
		C->SetRelativeLocationAndRotation(Loc, Rot);
		C->SetRelativeScale3D(SizeCm / 100.0);
		C->RegisterComponent();
		return C;
	};
	Part(Cyl, Shirt, FVector(0.0f, 0.0f, 32.0f), FVector(38.0f, 44.0f, 60.0f));             // torso
	Part(Sphere, Skin, FVector(2.0f, 0.0f, 78.0f), FVector(23.0f, 21.0f, 26.0f));            // head
	Part(Cyl, CapM, FVector(2.0f, 0.0f, 89.0f), FVector(24.0f, 23.0f, 7.0f));                // cap
	Part(Cube, CapM, FVector(14.0f, 0.0f, 87.0f), FVector(12.0f, 18.0f, 2.0f), FRotator(-8.0f, 0.0f, 0.0f)); // peak
	Part(Cube, Shades, FVector(12.5f, 0.0f, 80.0f), FVector(2.0f, 17.0f, 5.0f));             // sunglasses
	for (int32 sd = -1; sd <= 1; sd += 2)
	{
		Part(Cube, Shorts, FVector(18.0f, sd * 11.0f, 0.0f), FVector(44.0f, 17.0f, 16.0f));   // thighs (seated or leaning on the bolster)
		Part(Cyl, Skin, FVector(40.0f, sd * 11.0f, -24.0f), FVector(12.0f, 12.0f, 45.0f));   // shins
		// arms reach forward to the wheel; they swing with the steering in UpdateCaptain
		UStaticMeshComponent* Arm = Part(Cyl, Skin, FVector(16.0f, sd * 22.0f, 42.0f), FVector(9.0f, 9.0f, 48.0f), FRotator(-65.0f, 0.0f, 0.0f));
		CaptainArms.Add(Arm);
	}
}

static TAutoConsoleVariable<int32> CVarBoatDetail(TEXT("bc.BoatDetail"), 2,
	TEXT("Boat detail: 0 = low (static helm), 1 = high (working helm on your boat only), 2 = ultra (working helms on every boat)."));

void ABoatPawn::BuildHelmDetail()
{
	// Removes any old parts, then builds the needles, wheel and levers from the model's helm sockets.
	for (UStaticMeshComponent* C : HelmParts)
	{
		if (C)
		{
			C->DestroyComponent();
		}
	}
	HelmParts.Reset();
	HelmNeedles.Reset();
	HelmLevers.Reset();
	HelmWheel = nullptr;
	UStaticMesh* HullMesh = Hull ? Hull->GetStaticMesh() : nullptr;
	HelmBuiltFor = HullMesh;
	if (!HullMesh)
	{
		return;
	}
	UMaterialInterface* Base = LoadObject<UMaterialInterface>(nullptr, TEXT("/Game/Boats/M_BlueCoastPBR.M_BlueCoastPBR"));
	if (!Base)
	{
		Base = LoadObject<UMaterialInterface>(nullptr, TEXT("/Engine/BasicShapes/BasicShapeMaterial.BasicShapeMaterial"));
	}
	auto Mat = [this, Base](const FLinearColor& C, float Rough, float Metal) -> UMaterialInterface*
	{
		UMaterialInstanceDynamic* M = Base ? UMaterialInstanceDynamic::Create(Base, this) : nullptr;
		if (M)
		{
			M->SetVectorParameterValue(TEXT("Color"), C);
			M->SetScalarParameterValue(TEXT("Roughness"), Rough);
			M->SetScalarParameterValue(TEXT("Metallic"), Metal);
		}
		return M;
	};
	UStaticMesh* Cube = LoadObject<UStaticMesh>(nullptr, TEXT("/Engine/BasicShapes/Cube.Cube"));
	UStaticMesh* Cyl = LoadObject<UStaticMesh>(nullptr, TEXT("/Engine/BasicShapes/Cylinder.Cylinder"));
	UStaticMesh* Sphere = LoadObject<UStaticMesh>(nullptr, TEXT("/Engine/BasicShapes/Sphere.Sphere"));
	auto NewPart = [this](UStaticMesh* Mesh, UMaterialInterface* M)
	{
		UStaticMeshComponent* C = NewObject<UStaticMeshComponent>(this);
		C->SetStaticMesh(Mesh);
		if (M)
		{
			C->SetMaterial(0, M);
		}
		C->SetCollisionEnabled(ECollisionEnabled::NoCollision);
		C->SetCastShadow(false);
		C->SetupAttachment(Hull);
		C->RegisterComponent();
		HelmParts.Add(C);
		return C;
	};
	auto Sock = [this](const FString& Name, FVector& Out) -> bool
	{
		const FName N(*Name);
		if (!Hull->DoesSocketExist(N))
		{
			return false;
		}
		Out = Hull->GetSocketTransform(N, RTS_Component).GetLocation();
		return true;
	};
	// needle and centre cap match the boat's gauge set. The exporter picks the set from the boat id
	// (Tools/BoatFactory/parts.py helm_theme: md5(id) >> 32, modulo the number of sets); the same pick here.
	int32 GaugeSet = 0;
	{
		const FTCHARToUTF8 IdUtf8(*Spec.Id.ToString());
		uint8 Digest[16];
		FMD5 Md5;
		Md5.Update(reinterpret_cast<const uint8*>(IdUtf8.Get()), IdUtf8.Length());
		Md5.Final(Digest);
		uint32 R = 0;
		for (int32 k = 0; k < 12; ++k) R = (R * 256u + Digest[k]) % 6u;   // big-endian digest without its low 32 bits
		GaugeSet = (int32)R;
	}
	// 0 black face / polished ring: red; 1 black / black (Japanese sets): white; 2 white face: black;
	// 3 navy yacht set: red; 4 carbon race set: orange; 5 Italian red face / gold: cream-gold
	static const FLinearColor NeedleCol[6] = {
		FLinearColor(0.85f, 0.05f, 0.03f), FLinearColor(0.92f, 0.92f, 0.9f), FLinearColor(0.02f, 0.02f, 0.02f),
		FLinearColor(0.85f, 0.06f, 0.04f), FLinearColor(1.0f, 0.28f, 0.02f), FLinearColor(0.92f, 0.78f, 0.38f) };
	static const bool bChromeCap[6] = { true, false, true, true, false, true };
	UMaterialInterface* NeedleM = Mat(NeedleCol[GaugeSet], 0.4f, 0.0f);
	UMaterialInterface* CapM = bChromeCap[GaugeSet] ? Mat(FLinearColor(0.8f, 0.8f, 0.82f), 0.15f, 1.0f)
	                                                : Mat(FLinearColor(0.02f, 0.02f, 0.02f), 0.3f, 0.6f);
	UMaterialInterface* Steel = Mat(FLinearColor(0.8f, 0.8f, 0.82f), 0.15f, 1.0f);
	UMaterialInterface* KnobM = Mat(FLinearColor(0.015f, 0.015f, 0.015f), 0.35f, 0.0f);

	TArray<FString> Names;
	for (const UStaticMeshSocket* So : HullMesh->Sockets)
	{
		if (So)
		{
			Names.Add(So->SocketName.ToString());
		}
	}
	for (const FString& Name : Names)
	{
		// gauges: SOCKET_Gauge<i>_<KIND>, with _N (face normal) and _U (12 o'clock, at needle length)
		if (Name.StartsWith(TEXT("SOCKET_Gauge")) && !Name.EndsWith(TEXT("_N")) && !Name.EndsWith(TEXT("_U")))
		{
			FVector C = FVector::ZeroVector, Np = FVector::ZeroVector, Up = FVector::ZeroVector;
			if (!Sock(Name, C) || !Sock(Name + TEXT("_N"), Np) || !Sock(Name + TEXT("_U"), Up))
			{
				continue;
			}
			FHelmNeedle G;
			G.Centre = C;
			G.N = (Np - C).GetSafeNormal();
			G.U = (Up - C);
			G.Length = G.U.Size() * 0.9f;
			G.U = (G.U - G.N * FVector::DotProduct(G.U, G.N)).GetSafeNormal();
			int32 Us = INDEX_NONE;
			Name.FindLastChar(TEXT('_'), Us);
			G.Kind = FName(*Name.Mid(Us + 1));
			UStaticMeshComponent* Needle = NewPart(Cube, NeedleM);
			Needle->SetRelativeScale3D(FVector(G.Length * 1.25f, 0.45f, 0.15f) / 100.0f);
			G.Mesh = Needle;
			UStaticMeshComponent* Cap = NewPart(Cyl, CapM); // centre cap over the needle pivot
			Cap->SetRelativeLocationAndRotation(C + G.N * 0.35f, FRotationMatrix::MakeFromZ(G.N).Rotator());
			Cap->SetRelativeScale3D(FVector(G.Length * 0.28f, G.Length * 0.28f, 0.5f) / 100.0f);
			HelmNeedles.Add(G);
		}
		// wheel: SOCKET_Wheel_<style> at the hub, _N along the column toward the driver, _U to the spoke reference
		else if (Name.StartsWith(TEXT("SOCKET_Wheel_")) && Name != TEXT("SOCKET_Wheel_N") && Name != TEXT("SOCKET_Wheel_U"))
		{
			FVector C = FVector::ZeroVector, Np = FVector::ZeroVector, Up = FVector::ZeroVector;
			const FString Style = Name.RightChop(13);
			UStaticMesh* WheelMesh = LoadObject<UStaticMesh>(nullptr, *FString::Printf(TEXT("/Game/Boats/Props/SM_Wheel_%s.SM_Wheel_%s"), *Style, *Style));
			if (WheelMesh && Sock(Name, C) && Sock(TEXT("SOCKET_Wheel_N"), Np) && Sock(TEXT("SOCKET_Wheel_U"), Up))
			{
				HelmWheel = NewPart(WheelMesh, nullptr);
				HelmWheel->SetCastShadow(true);
				HelmWheel->SetRelativeLocation(C);
				HelmWheelN = (Np - C).GetSafeNormal();
				HelmWheelU = (Up - C).GetSafeNormal();
			}
			else
			{
				UE_LOG(LogTemp, Warning, TEXT("Helm: wheel model SM_Wheel_%s not found (run Tools/Unreal/setup_world.py)"), *Style);
			}
		}
		// throttle / shift levers: SOCKET_Throttle<i> (pivot) and _T (knob)
		else if (Name.StartsWith(TEXT("SOCKET_Throttle")) && !Name.EndsWith(TEXT("_T")))
		{
			FVector P = FVector::ZeroVector, T = FVector::ZeroVector;
			if (!Sock(Name, P) || !Sock(Name + TEXT("_T"), T))
			{
				continue;
			}
			FHelmLever L;
			L.Pivot = P;
			L.Length = FVector::Dist(P, T);
			L.Dir = (T - P).GetSafeNormal();
			L.Shaft = NewPart(Cyl, Steel);
			L.Shaft->SetRelativeScale3D(FVector(1.8f, 1.8f, L.Length) / 100.0f);
			L.Knob = NewPart(Sphere, KnobM);
			L.Knob->SetRelativeScale3D(FVector(5.5f, 5.5f, 6.5f) / 100.0f);
			HelmLevers.Add(L);
		}
	}
}

void ABoatPawn::UpdateHelmDetail(float Dt)
{
	if (!Hull || !Hull->GetStaticMesh())
	{
		return;
	}
	const int32 Detail = CVarBoatDetail.GetValueOnGameThread();
	const bool bWant = Detail >= 2 || (Detail == 1 && (IsLocallyControlled() || bShowroom));
	if (!bWant)
	{
		if (HelmParts.Num() > 0)
		{
			HelmBuiltFor = nullptr;
			for (UStaticMeshComponent* C : HelmParts)
			{
				if (C)
				{
					C->DestroyComponent();
				}
			}
			HelmParts.Reset();
			HelmNeedles.Reset();
			HelmLevers.Reset();
			HelmWheel = nullptr;
		}
		return;
	}
	if (HelmBuiltFor.Get() != Hull->GetStaticMesh())
	{
		BuildHelmDetail();
	}
	if (Dt <= 0.0f)
	{
		return;
	}
	// skip the work when nobody is close enough to read the dash
	if (const APlayerController* PC = GetWorld() ? GetWorld()->GetFirstPlayerController() : nullptr)
	{
		if (PC->PlayerCameraManager && FVector::DistSquared(PC->PlayerCameraManager->GetCameraLocation(), GetActorLocation()) > FMath::Square(6000.0f))
		{
			return;
		}
	}
	const bool bRunning = EngineRPM > 300.0f;
	EngineTempC = FMath::FInterpTo(EngineTempC, bRunning ? 72.0f + 8.0f * FMath::Abs(Power) : 20.0f, Dt, bRunning ? 0.02f : 0.005f);
	FuelLevel = FMath::Max(0.05f, FuelLevel - Dt * FMath::Abs(Power) * 0.00004f);
	const float RpmMax = 8000.0f; // dial 0-8 x1000 (Tools/BoatFactory/parts.py GAUGE_LABELS)
	for (FHelmNeedle& G : HelmNeedles)
	{
		UStaticMeshComponent* M = G.Mesh.Get();
		if (!M)
		{
			continue;
		}
		float Target = 0.0f;
		if (G.Kind == TEXT("SPEED")) { Target = FMath::Abs(SpeedKnots) / 90.0f; }  // dial 0-90 knots
		else if (G.Kind == TEXT("RPM")) { Target = EngineRPM / RpmMax; }
		else if (G.Kind == TEXT("TRIM")) { Target = TrimPos; }
		else if (G.Kind == TEXT("TEMP")) { Target = (EngineTempC - 40.0f) / 80.0f; }
		else if (G.Kind == TEXT("FUEL")) { Target = FuelLevel; }
		else if (G.Kind == TEXT("VOLT")) { Target = ((bRunning ? 14.2f : 12.6f) - 8.0f) / 8.0f; }
		Target = FMath::Clamp(Target, 0.0f, 1.0f);
		G.Value = FMath::FInterpTo(G.Value, Target, Dt, 6.0f);
		const float A = FMath::DegreesToRadians(-135.0f + 270.0f * G.Value);
		const FVector R = FVector::CrossProduct(G.N, G.U);
		const FVector Dir = G.U * FMath::Cos(A) + R * FMath::Sin(A);
		// needle from a short tail behind the pivot to the tip
		M->SetRelativeLocationAndRotation(G.Centre + G.N * 0.25f + Dir * (G.Length * 0.375f), FRotationMatrix::MakeFromXZ(Dir, G.N).Rotator());
	}
	if (HelmWheel)
	{
		// 1.75 turns lock to lock
		const FQuat Spin(HelmWheelN, FMath::DegreesToRadians(Steer * 315.0f));
		HelmWheel->SetRelativeRotation(Spin * FRotationMatrix::MakeFromXZ(HelmWheelU, HelmWheelN).ToQuat());
	}
	for (FHelmLever& L : HelmLevers)
	{
		UStaticMeshComponent* Sh = L.Shaft.Get();
		UStaticMeshComponent* Kn = L.Knob.Get();
		if (!Sh || !Kn)
		{
			continue;
		}
		const FVector D = FQuat(FVector::YAxisVector, FMath::DegreesToRadians(Throttle * 35.0f)).RotateVector(L.Dir);
		Sh->SetRelativeLocationAndRotation(L.Pivot + D * (L.Length * 0.5f), FRotationMatrix::MakeFromZ(D).Rotator());
		Kn->SetRelativeLocation(L.Pivot + D * L.Length);
	}
}

void ABoatPawn::UpdateCaptain(float Dt)
{
	if (!Captain && Hull && Hull->GetStaticMesh())
	{
		BuildCaptain(); // once the hull model is known (its SOCKET_Eye places the skipper)
	}
	if (!Captain)
	{
		return;
	}
	const bool bHide = !bShowCaptain || (IsLocallyControlled() && CameraMode == EBoatCameraMode::Helm);
	Captain->SetVisibility(!bHide, true);
	if (bHide || Dt <= 0.0f)
	{
		return;
	}
	const FVector Vel = GetVelocity();
	const FVector Accel = (Vel - CaptainPrevVel) / Dt;
	CaptainPrevVel = Vel;
	const FVector Local = GetActorTransform().InverseTransformVectorNoScale(Accel) / 100.0f; // m/s^2
	// the body sways against the acceleration (pressed back on the hole shot, out of the turn) and dips in a slam
	const FVector Target(FMath::Clamp(-Local.X * 1.2f, -14.0f, 14.0f), FMath::Clamp(Local.Y * 1.6f, -18.0f, 18.0f), FMath::Clamp(-Local.Z * 0.6f, -8.0f, 8.0f));
	CaptainLean = FMath::VInterpTo(CaptainLean, Target, Dt, 5.0f);
	Captain->SetRelativeRotation(FRotator(CaptainLean.X, 0.0f, CaptainLean.Y));
	for (int32 k = 0; k < CaptainArms.Num(); ++k)
	{
		const float Side = k == 0 ? -1.0f : 1.0f;
		CaptainArms[k]->SetRelativeLocation(FVector(16.0f + Side * Steer * 4.0f, Side * 22.0f, 42.0f + Side * Steer * 6.0f + CaptainLean.Z));
	}
}

void ABoatPawn::UpdateWheelFF(float Dt)
{
	if (!IsLocallyControlled() || Dt <= 0.0f)
	{
		return;
	}
	if (!bWheelFF || bPhotoPaused)
	{
		if (FBlueCoastWheelFF::Get().HasWheel())
		{
			FBlueCoastWheelFF::Get().Update(0.0f, 0.0f, 30.0f);
		}
		return;
	}
	// The helm loads up with speed: water on the drive/rudder pushes the wheel back to centre, light at idle and
	// heavy on plane. Waves add small kicks from the boat's sideways jolts; engine and slams come through as buzz.
	const float Kn = GetVelocity().Size2D() / 51.44f;
	const float SpeedLoad = FMath::Clamp(Kn / 40.0f, 0.0f, 1.0f);
	const FVector LocalVel = GetActorTransform().InverseTransformVectorNoScale(GetVelocity());
	const float Yaw = Body->GetPhysicsAngularVelocityInDegrees().Z;
	float Torque = -Steer * (0.1f + 0.5f * SpeedLoad) - FMath::Clamp(Yaw / 90.0f, -0.15f, 0.15f) * SpeedLoad
		+ FMath::Clamp(LocalVel.Y / 400.0f, -0.12f, 0.12f) * SpeedLoad;
	Torque *= FMath::Clamp(WheelFFStrength, 0.0f, 2.0f) * (bInvertWheelFF ? -1.0f : 1.0f);
	const float MaxRpm = FMath::Max(Spec.MaxRPM, 1000.0f);
	const float Buzz = EngineRPM > 100.0f ? 0.03f + 0.05f * FMath::Clamp(EngineRPM / MaxRpm, 0.0f, 1.0f) : 0.0f;
	const float Vib = FMath::Clamp((Buzz + SlamRumble * 0.6f) * FMath::Clamp(WheelFFStrength, 0.0f, 2.0f), 0.0f, 1.0f);
	const float Hz = SlamRumble > 0.1f ? 12.0f : FMath::Clamp(EngineRPM / 60.0f, 15.0f, 90.0f);
	FBlueCoastWheelFF::Get().Update(Torque, Vib, Hz);
}

void ABoatPawn::UpdateRumble(float Dt)
{
	APlayerController* PC = Cast<APlayerController>(GetController());
	if (!PC || !IsLocallyControlled() || !bRumble || bPhotoPaused || Dt <= 0.0f)
	{
		return;
	}
	const FVector Vel = GetVelocity();
	const float Vz = GetActorTransform().InverseTransformVectorNoScale((Vel - RumblePrevVel) / Dt).Z / 100.0f;
	RumblePrevVel = Vel;
	if (Vz > 25.0f)
	{
		SlamRumble = FMath::Max(SlamRumble, FMath::Clamp((Vz - 25.0f) / 40.0f + 0.4f, 0.0f, 1.0f)); // hull slamming into a wave
	}
	SlamRumble = FMath::Max(0.0f, SlamRumble - Dt * 3.0f);
	RumbleTimer -= Dt;
	if (RumbleTimer > 0.0f)
	{
		return;
	}
	RumbleTimer = 0.1f;
	const float MaxRpm = FMath::Max(Spec.MaxRPM, 1000.0f);
	const float Engine = EngineRPM > 100.0f ? 0.06f + 0.18f * FMath::Clamp(EngineRPM / MaxRpm, 0.0f, 1.0f) * (0.4f + 0.6f * FMath::Abs(Throttle)) : 0.0f;
	const float S = FMath::Clamp(RumbleStrength, 0.0f, 2.0f);
	if (Engine > 0.0f)
	{
		PC->PlayDynamicForceFeedback(Engine * S, 0.13f, false, true, false, true); // small motors: engine buzz
	}
	if (SlamRumble > 0.05f)
	{
		PC->PlayDynamicForceFeedback(SlamRumble * S, 0.13f, true, false, true, false); // large motors: impacts
	}
}

void ABoatPawn::SetupCrankProfile()
{
	// How fast the starter turns each motor over, and how long it takes to catch (service manuals, owner videos):
	//  - small motors spin quickly on the starter (~350 rpm), big V8s slowly (~200 rpm: heavy crank, high compression)
	//  - carburetted two-strokes need the longest crank when cold (fuel has to be drawn up; primer bulb, choke)
	//  - direct injection and EFI build fuel pressure, then catch quickly; electric motors have no starter at all
	//  - warm (stopped less than 10 minutes ago): everything catches faster
	float Rpm = 250.0f, TMin = 0.6f, TMax = 1.4f;
	if (Tuning.EngineModel != INDEX_NONE)
	{
		const FEngineModel& E = EngineCatalog::Get(Tuning.EngineModel);
		const bool bDI = E.Stroke == 2 && FString(E.Name).Contains(TEXT("DI"));
		const float Hp = E.HP;
		Rpm = FMath::Clamp(380.0f - 0.45f * Hp, 190.0f, 360.0f) * (E.Cylinders >= 8 ? 0.9f : 1.0f);
		if (E.bElectric)                    { Rpm = 0.0f;  TMin = 0.05f; TMax = 0.1f; }
		else if (E.Stroke == 2 && !bDI)     { TMin = 1.0f; TMax = 2.6f; }
		else if (bDI)                       { TMin = 0.8f; TMax = 1.5f; }
		else if (E.Cylinders >= 8)          { TMin = 1.0f; TMax = 1.8f; }
		else                                { TMin = 0.7f; TMax = 1.4f; }
	}
	const float Now = GetWorld() ? GetWorld()->GetTimeSeconds() : 0.0f;
	const bool bWarm = LastStopTime >= 0.0f && Now - LastStopTime < 600.0f;
	CrankRPM = Rpm;
	CrankNeeded = FMath::FRandRange(TMin, TMax) * (bWarm ? 0.45f : 1.0f);
}

void ABoatPawn::SetupStartProfile()
{
	// How real marine engines behave as they catch (owner videos, service manuals):
	//  - carburetted two-strokes flare hard (~2,000 rpm on a 750 idle) and drop back within a second, a little choke idle after
	//  - direct-injection two-strokes (OptiMax style) rise more gently and hold a long cold fast idle (~1,000 rpm for ~45 s)
	//  - EFI four-stroke outboards flare to ~1,500-1,800 then hold a fast idle (~1,000) for 20-30 s
	//  - supercharged four-strokes: a softer flare, a moderate fast idle
	//  - inboard / sterndrive V8s and diesels: a short, heavy flare (big flywheel), a modest fast idle
	//  - electric: no flare at all
	float Excess = 1.1f, Rate = 1.6f, Warm = 0.0f, WarmSeconds = 25.0f;
	if (Tuning.EngineModel != INDEX_NONE)
	{
		const FEngineModel& E = EngineCatalog::Get(Tuning.EngineModel);
		const bool bDI = E.Stroke == 2 && FString(E.Name).Contains(TEXT("DI"));
		if (E.bElectric)                       { Excess = 0.0f; Rate = 5.0f;  Warm = 0.0f;  }
		else if (E.Stroke == 2 && !bDI)        { Excess = 1.6f; Rate = 1.8f;  Warm = 0.12f; WarmSeconds = 15.0f; }
		else if (bDI)                          { Excess = 0.9f; Rate = 0.9f;  Warm = 0.6f;  WarmSeconds = 45.0f; }
		else if (E.bSupercharged)              { Excess = 0.9f; Rate = 1.1f;  Warm = 0.3f;  WarmSeconds = 25.0f; }
		else if (E.Kind == EEngineKind::Outboard) { Excess = 1.3f; Rate = 1.2f; Warm = 0.4f; WarmSeconds = 30.0f; }
		else                                   { Excess = 0.7f; Rate = 1.4f;  Warm = 0.2f;  WarmSeconds = 25.0f; }
		// heavier engines (more flywheel and crank) flare less; small ones snap up higher
		Excess *= FMath::Clamp(FMath::Pow(150.0f / FMath::Max((float)E.HP, 5.0f), 0.15f), 0.75f, 1.35f);
		// no two motors alike: +-10 % from the boat and engine
		FRandomStream R((int32)(GetTypeHash(GetName()) ^ GetTypeHash(FString(E.Id))));
		Excess *= R.FRandRange(0.9f, 1.1f);
		Rate *= R.FRandRange(0.9f, 1.1f);
	}
	FlareExcess = Excess;
	FlareRate = Rate;
	// a warm engine (restarted within a few minutes) has little fast idle left
	const float Now = GetWorld() ? GetWorld()->GetTimeSeconds() : 0.0f;
	const float SinceStop = Now - LastStopTime;
	WarmExtra = Warm;
	WarmIdle = (LastStopTime < 0.0f || SinceStop > 600.0f) ? 1.0f : FMath::Clamp(SinceStop / 600.0f, 0.0f, 1.0f);
	WarmRate = 3.0f / FMath::Max(WarmSeconds, 1.0f);   // ~95 % gone after WarmSeconds
}

FEngineVoice ABoatPawn::MakeEngineVoice()
{
	FEngineVoice Vc;
	EngineSynthModel = Tuning.EngineModel;
	Vc.EngineCount = FMath::Max(Spec.EngineCount, 1);
	Vc.Seed = GetTypeHash(GetName());
	if (Tuning.EngineModel != INDEX_NONE)
	{
		const FEngineModel& E = EngineCatalog::Get(Tuning.EngineModel);
		Vc.Cylinders = E.Cylinders;
		Vc.Stroke = E.Stroke;
		Vc.bVee = E.Layout && E.Layout[0] == TEXT('V');
		Vc.bSupercharged = E.bSupercharged;
		Vc.bElectric = E.bElectric;
		Vc.Kind = (int32)E.Kind;
		Vc.Hp = E.HP;
		Vc.Seed ^= GetTypeHash(FString(E.Id));
		Vc.IdleRpm = E.IdleRPM;
		Vc.MaxRpm = FMath::Max(E.RatedRPM * 1.04f, Spec.MaxRPM);
		Vc.bCarbTwoStroke = E.Stroke == 2 && !FString(E.Name).Contains(TEXT("DI"));
		if (E.Stroke == 2 && E.Cylinders == 6)       Vc.Character = 1;   // two-stroke V6: direct-injection voice
		else if (E.Stroke == 2 && E.Cylinders == 4)  Vc.Character = 2;   // two-stroke V4
		else if (E.Stroke == 2 && E.Cylinders == 3)  Vc.Character = 3;   // inline-3 two-stroke
		else if (E.Stroke == 4 && E.Kind == EEngineKind::Outboard) Vc.Character = 4;
		const FString Brand(E.Brand);
		if (Brand == TEXT("Apex") || Brand == TEXT("Tidewell") || Brand == TEXT("Velocita")) Vc.House = 1;
		else if (Brand == TEXT("Kaizen")) Vc.House = 2;
		else if (Brand == TEXT("Riptide")) Vc.House = 3;
		else if (Brand == TEXT("SouthernCross") || Brand == TEXT("Nordkraft")) Vc.House = 4;
		if (Vc.Character == 3) Vc.House = 1;   // every small two-stroke triple wears the raspy "Mariner" voice
	}
	else
	{
		Vc.Kind = (int32)UBoatCatalog::DriveKind(Spec);
		Vc.Hp = Spec.EnginePowerHP / Vc.EngineCount;
		Vc.Cylinders = Vc.Hp > 300 ? 8 : (Vc.Hp > 120 ? 6 : 4);
		Vc.bVee = Vc.Cylinders >= 6;
		Vc.IdleRpm = FMath::Max(600.0f, Spec.MaxRPM * 0.13f);
		Vc.MaxRpm = Spec.MaxRPM;
	}
	{
		// physical engine model by default; bc.Audio.ClassicEngine 1 brings back the previous voice
		static TAutoConsoleVariable<int32> CVarClassic(TEXT("bc.Audio.ClassicEngine"), 0,
			TEXT("1 = previous pulse-and-filter engine voice instead of the physical engine model (takes effect on the next engine change)"));
		Vc.bClassicSynth = CVarClassic.GetValueOnGameThread() != 0;
		Vc.bLowDetail = !IsPlayerControlled();   // other boats: one physics step per sample
		bSynthLowDetail = Vc.bLowDetail;
	}
	return Vc;
}

void ABoatPawn::UpdateAudio()
{
	if (!EngineAudio->Sound)
	{
		return;
	}
	// other boats far from the listener: the procedural engine voice costs CPU on the audio thread whether or not
	// it can be heard, so it is stopped beyond ~800 m (restarted inside ~700 m)
	bool bFar = false;
	if (!IsLocallyControlled())
	{
		if (const APlayerController* PC = GetWorld() ? GetWorld()->GetFirstPlayerController() : nullptr)
		{
			if (PC->PlayerCameraManager)
			{
				const float D = FVector::Dist(PC->PlayerCameraManager->GetCameraLocation(), GetActorLocation());
				bFar = D > (EngineAudio->IsPlaying() ? 80000.0f : 70000.0f);
			}
		}
	}
	if (RunFade <= 0.001f || bFar)
	{
		if (EngineAudio->IsPlaying())
		{
			EngineAudio->Stop();
		}
		return;
	}
	if (!EngineAudio->IsPlaying())
	{
		EngineAudio->Play();
	}
	if (EngineSynth && EngineAudio->Sound == EngineSynth)
	{
		if (EngineSynthModel != Tuning.EngineModel || bSynthLowDetail != !IsPlayerControlled())
		{
			EngineSynth->SetVoice(MakeEngineVoice()); // engine swapped in the garage
			LoadSounds();                              // and its own starting sounds
		}
		EngineSynth->SetState(EngineRPM, EngineLoad, Throttle);
		EngineAudio->SetPitchMultiplier(1.0f);
		EngineAudio->SetVolumeMultiplier((0.55f + 0.45f * EngineLoad) * RunFade * VolumeScale(true));
		return;
	}
	const float RpmFrac = Spec.MaxRPM > 0.0f ? EngineRPM / Spec.MaxRPM : 0.0f;
	EngineAudio->SetPitchMultiplier(FMath::Max(0.6f + 1.4f * RpmFrac, 0.2f));
	EngineAudio->SetVolumeMultiplier((0.4f + 0.6f * EngineLoad) * RunFade * VolumeScale(true));
}

// ---------------------------------------------------------------- Input

void ABoatPawn::BuildInput()
{
	MappingContext = NewObject<UInputMappingContext>(this, MakeUniqueObjectName(this, UInputMappingContext::StaticClass(), TEXT("IMC_Boat")));

	auto MakeAction = [this](const TCHAR* Name, EInputActionValueType Type)
	{
		UInputAction* Action = NewObject<UInputAction>(this, MakeUniqueObjectName(this, UInputAction::StaticClass(), Name));
		Action->ValueType = Type;
		return Action;
	};

	// Player key bindings (Saved/BlueCoastControls.json, written by the Controls menu):
	//   { "ThrottleKeys": ["W", "-S"], "IA_CycleCamera": ["C", "Gamepad_FaceButton_Top"], ... }
	// A leading "-" makes an axis key negative. An action listed there replaces its keyboard and gamepad defaults;
	// steering-wheel buttons stay as set in the Wheel settings.
	TMap<FString, TArray<FString>> Custom;
	{
		FString Text;
		if (FFileHelper::LoadFileToString(Text, *(FPaths::ProjectSavedDir() / TEXT("BlueCoastControls.json"))))
		{
			TSharedPtr<FJsonObject> Obj;
			if (FJsonSerializer::Deserialize(TJsonReaderFactory<>::Create(Text), Obj) && Obj.IsValid())
			{
				for (const auto& Pair : Obj->Values)
				{
					TArray<FString>& Keys = Custom.Add(FString(Pair.Key));
					const TArray<TSharedPtr<FJsonValue>>* Arr = nullptr;
					if (Pair.Value.IsValid() && Pair.Value->TryGetArray(Arr))
					{
						for (const TSharedPtr<FJsonValue>& K : *Arr)
						{
							Keys.Add(K->AsString());
						}
					}
				}
			}
		}
	}
	bool bDefaults = true; // true while mapping the built-in keyboard/gamepad keys
	TMap<UInputAction*, FString> ActionNames;

	// Maps a key; skips keys that don't exist (e.g. wheel keys when Raw Input is unavailable).
	auto Map = [this, &bDefaults, &Custom, &ActionNames](UInputAction* Action, const FKey& Key, bool bNegate, float DeadZone)
	{
		if (!Key.IsValid())
		{
			return;
		}
		if (bDefaults && !Key.IsGamepadKey() && Custom.Contains(ActionNames.FindRef(Action)))
		{
			return; // the player rebound this action's keyboard keys (gamepad defaults stay)
		}
		FEnhancedActionKeyMapping& Mapping = MappingContext->MapKey(Action, Key);
		if (bNegate)
		{
			Mapping.Modifiers.Add(NewObject<UInputModifierNegate>(MappingContext));
		}
		if (DeadZone > 0.0f)
		{
			UInputModifierDeadZone* DZ = NewObject<UInputModifierDeadZone>(MappingContext);
			DZ->LowerThreshold = DeadZone;
			Mapping.Modifiers.Add(DZ);
		}
	};

	IA_ThrottleKeys   = MakeAction(TEXT("IA_ThrottleKeys"),   EInputActionValueType::Axis1D);
	IA_ThrottleAnalog = MakeAction(TEXT("IA_ThrottleAnalog"), EInputActionValueType::Axis1D);
	IA_WheelThrottle  = MakeAction(TEXT("IA_WheelThrottle"),  EInputActionValueType::Axis1D);
	IA_WheelReverse   = MakeAction(TEXT("IA_WheelReverse"),   EInputActionValueType::Axis1D);
	IA_SteerKeys      = MakeAction(TEXT("IA_SteerKeys"),      EInputActionValueType::Axis1D);
	IA_SteerAnalog    = MakeAction(TEXT("IA_SteerAnalog"),    EInputActionValueType::Axis1D);
	IA_Look           = MakeAction(TEXT("IA_Look"),           EInputActionValueType::Axis2D);
	IA_LookStick      = MakeAction(TEXT("IA_LookStick"),      EInputActionValueType::Axis2D);
	IA_CycleCamera    = MakeAction(TEXT("IA_CycleCamera"),    EInputActionValueType::Boolean);
	IA_FirstPerson    = MakeAction(TEXT("IA_FirstPerson"),    EInputActionValueType::Boolean);
	IA_NextBoat       = MakeAction(TEXT("IA_NextBoat"),       EInputActionValueType::Boolean);
	IA_PrevBoat       = MakeAction(TEXT("IA_PrevBoat"),       EInputActionValueType::Boolean);
	IA_ResetBoat      = MakeAction(TEXT("IA_ResetBoat"),      EInputActionValueType::Boolean);
	IA_Key            = MakeAction(TEXT("IA_Key"),            EInputActionValueType::Boolean);
	IA_Trim           = MakeAction(TEXT("IA_Trim"),           EInputActionValueType::Axis1D);
	IA_Jack           = MakeAction(TEXT("IA_Jack"),           EInputActionValueType::Axis1D);
	IA_ShiftFwd       = MakeAction(TEXT("IA_ShiftFwd"),       EInputActionValueType::Boolean);
	IA_ShiftNeutral   = MakeAction(TEXT("IA_ShiftNeutral"),   EInputActionValueType::Boolean);
	IA_ShiftRev       = MakeAction(TEXT("IA_ShiftRev"),       EInputActionValueType::Boolean);
	IA_Lanyard        = MakeAction(TEXT("IA_Lanyard"),        EInputActionValueType::Boolean);
	IA_Zoom           = MakeAction(TEXT("IA_Zoom"),           EInputActionValueType::Axis1D);
	IA_Photo          = MakeAction(TEXT("IA_Photo"),          EInputActionValueType::Boolean);
	const TPair<UInputAction*, const TCHAR*> Named[] = {
		{ IA_ThrottleKeys, TEXT("ThrottleKeys") }, { IA_ThrottleAnalog, TEXT("ThrottleAnalog") }, { IA_SteerKeys, TEXT("SteerKeys") },
		{ IA_SteerAnalog, TEXT("SteerAnalog") }, { IA_Look, TEXT("Look") }, { IA_LookStick, TEXT("LookStick") },
		{ IA_CycleCamera, TEXT("CycleCamera") }, { IA_FirstPerson, TEXT("FirstPerson") }, { IA_NextBoat, TEXT("NextBoat") },
		{ IA_PrevBoat, TEXT("PrevBoat") }, { IA_ResetBoat, TEXT("ResetBoat") }, { IA_Key, TEXT("Ignition") }, { IA_Trim, TEXT("Trim") }, { IA_Jack, TEXT("JackPlate") },
		{ IA_ShiftFwd, TEXT("ShiftForward") }, { IA_ShiftNeutral, TEXT("ShiftNeutral") }, { IA_ShiftRev, TEXT("ShiftReverse") },
		{ IA_Lanyard, TEXT("Lanyard") }, { IA_Zoom, TEXT("Zoom") }, { IA_Photo, TEXT("PhotoMode") } };
	for (const auto& N : Named)
	{
		ActionNames.Add(N.Key, N.Value);
	}

	// Keyboard
	Map(IA_ThrottleKeys, EKeys::W, false, 0.0f);
	Map(IA_ThrottleKeys, EKeys::Up, false, 0.0f);
	Map(IA_ThrottleKeys, EKeys::S, true, 0.0f);
	Map(IA_ThrottleKeys, EKeys::Down, true, 0.0f);
	Map(IA_SteerKeys, EKeys::D, false, 0.0f);
	Map(IA_SteerKeys, EKeys::Right, false, 0.0f);
	Map(IA_SteerKeys, EKeys::A, true, 0.0f);
	Map(IA_SteerKeys, EKeys::Left, true, 0.0f);
	Map(IA_Look, EKeys::Mouse2D, false, 0.0f);
	Map(IA_CycleCamera, EKeys::C, false, 0.0f);
	Map(IA_FirstPerson, EKeys::V, false, 0.0f);
	Map(IA_NextBoat, EKeys::E, false, 0.0f);
	Map(IA_PrevBoat, EKeys::Q, false, 0.0f);
	Map(IA_ResetBoat, EKeys::R, false, 0.0f);
	Map(IA_Key, EKeys::I, false, 0.0f);
	Map(IA_Trim, EKeys::PageUp, false, 0.0f);
	Map(IA_Trim, EKeys::PageDown, true, 0.0f);
	Map(IA_Trim, EKeys::Home, false, 0.0f);
	Map(IA_Trim, EKeys::End, true, 0.0f);
	Map(IA_Jack, EKeys::Insert, false, 0.0f);   // hydraulic jack plate up
	Map(IA_Jack, EKeys::Delete, true, 0.0f);    // and down
	Map(IA_ShiftFwd, EKeys::F, false, 0.0f);
	Map(IA_ShiftNeutral, EKeys::N, false, 0.0f);
	Map(IA_ShiftRev, EKeys::B, false, 0.0f);
	Map(IA_Lanyard, EKeys::K, false, 0.0f);
	Map(IA_Zoom, EKeys::MouseWheelAxis, false, 0.0f);
	Map(IA_Photo, EKeys::P, false, 0.0f);

	// Gamepad (Xbox / PlayStation)
	Map(IA_ThrottleAnalog, EKeys::Gamepad_RightTriggerAxis, false, 0.05f);
	Map(IA_ThrottleAnalog, EKeys::Gamepad_LeftTriggerAxis, true, 0.05f);
	Map(IA_SteerAnalog, EKeys::Gamepad_LeftX, false, 0.15f);
	Map(IA_LookStick, EKeys::Gamepad_Right2D, false, 0.0f); // deadzone + curve applied in OnLookStick (settings)
	Map(IA_CycleCamera, EKeys::Gamepad_FaceButton_Top, false, 0.0f);
	Map(IA_FirstPerson, EKeys::Gamepad_RightThumbstick, false, 0.0f);
	Map(IA_NextBoat, EKeys::Gamepad_RightShoulder, false, 0.0f);
	Map(IA_PrevBoat, EKeys::Gamepad_LeftShoulder, false, 0.0f);
	Map(IA_ResetBoat, EKeys::Gamepad_Special_Left, false, 0.0f);
	Map(IA_Key, EKeys::Gamepad_DPad_Right, false, 0.0f);
	Map(IA_Trim, EKeys::Gamepad_DPad_Up, false, 0.0f);
	Map(IA_Trim, EKeys::Gamepad_DPad_Down, true, 0.0f);
	Map(IA_ShiftFwd, EKeys::Gamepad_FaceButton_Bottom, false, 0.0f);
	Map(IA_ShiftNeutral, EKeys::Gamepad_FaceButton_Left, false, 0.0f);
	Map(IA_ShiftRev, EKeys::Gamepad_FaceButton_Right, false, 0.0f);
	Map(IA_Lanyard, EKeys::Gamepad_DPad_Left, false, 0.0f);

	// the player's own bindings
	bDefaults = false;
	for (const auto& N : Named)
	{
		if (const TArray<FString>* Keys = Custom.Find(N.Value))
		{
			for (const FString& K : *Keys)
			{
				const bool bNeg = K.StartsWith(TEXT("-"));
				Map(N.Key, FKey(FName(*(bNeg ? K.Mid(1) : K))), bNeg, K.Contains(TEXT("Gamepad")) && !K.Contains(TEXT("Button")) ? 0.1f : 0.0f);
			}
		}
	}

	// Steering wheel + pedals (Windows Raw Input plugin)
	Map(IA_SteerAnalog, FKey(WheelSteerAxis), bInvertWheelSteering, 0.0f);
	Map(IA_WheelThrottle, FKey(WheelThrottleAxis), false, 0.0f);
	Map(IA_WheelReverse, FKey(WheelReverseAxis), false, 0.0f);
	Map(IA_CycleCamera, FKey(WheelCameraButton), false, 0.0f);
	Map(IA_FirstPerson, FKey(WheelFirstPersonButton), false, 0.0f);
	Map(IA_ResetBoat, FKey(WheelResetButton), false, 0.0f);
	Map(IA_PrevBoat, FKey(WheelPrevBoatButton), false, 0.0f);
	Map(IA_NextBoat, FKey(WheelNextBoatButton), false, 0.0f);
	Map(IA_Key, FKey(WheelKeyButton), false, 0.0f);
	Map(IA_Trim, FKey(WheelTrimUpButton), false, 0.0f);
	Map(IA_Trim, FKey(WheelTrimDownButton), true, 0.0f);
	Map(IA_Lanyard, FKey(WheelLanyardButton), false, 0.0f);
}

void ABoatPawn::SetupPlayerInputComponent(UInputComponent* PlayerInputComponent)
{
	Super::SetupPlayerInputComponent(PlayerInputComponent);

	if (UBlueCoastGameInstance* GI = GetGameInstance<UBlueCoastGameInstance>())
	{
		ApplyPlayerOptions(GI->GetOptions());
	}
	if (!MappingContext)
	{
		BuildInput();
	}

	if (APlayerController* PC = Cast<APlayerController>(GetController()))
	{
		if (ULocalPlayer* LP = PC->GetLocalPlayer())
		{
			if (UEnhancedInputLocalPlayerSubsystem* Subsystem = LP->GetSubsystem<UEnhancedInputLocalPlayerSubsystem>())
			{
				Subsystem->ClearAllMappings(); // drop the previous boat's mappings when switching
				Subsystem->AddMappingContext(MappingContext, 0);
			}
		}
	}

	UEnhancedInputComponent* EIC = Cast<UEnhancedInputComponent>(PlayerInputComponent);
	if (!EIC)
	{
		UE_LOG(LogBoat, Error, TEXT("Enhanced Input is not the default input component. Check Config/DefaultInput.ini."));
		return;
	}

	EIC->BindAction(IA_ThrottleKeys, ETriggerEvent::Triggered, this, &ABoatPawn::OnThrottleKeys);
	EIC->BindAction(IA_ThrottleKeys, ETriggerEvent::Completed, this, &ABoatPawn::OnThrottleKeysDone);
	EIC->BindAction(IA_ThrottleAnalog, ETriggerEvent::Triggered, this, &ABoatPawn::OnThrottleAnalog);
	EIC->BindAction(IA_ThrottleAnalog, ETriggerEvent::Completed, this, &ABoatPawn::OnThrottleAnalogDone);
	EIC->BindAction(IA_WheelThrottle, ETriggerEvent::Triggered, this, &ABoatPawn::OnWheelThrottle);
	EIC->BindAction(IA_WheelThrottle, ETriggerEvent::Completed, this, &ABoatPawn::OnWheelThrottleDone);
	EIC->BindAction(IA_WheelReverse, ETriggerEvent::Triggered, this, &ABoatPawn::OnWheelReverse);
	EIC->BindAction(IA_WheelReverse, ETriggerEvent::Completed, this, &ABoatPawn::OnWheelReverseDone);
	EIC->BindAction(IA_SteerKeys, ETriggerEvent::Triggered, this, &ABoatPawn::OnSteerKeys);
	EIC->BindAction(IA_SteerKeys, ETriggerEvent::Completed, this, &ABoatPawn::OnSteerKeysDone);
	EIC->BindAction(IA_SteerAnalog, ETriggerEvent::Triggered, this, &ABoatPawn::OnSteerAnalog);
	EIC->BindAction(IA_SteerAnalog, ETriggerEvent::Completed, this, &ABoatPawn::OnSteerAnalogDone);
	EIC->BindAction(IA_Look, ETriggerEvent::Triggered, this, &ABoatPawn::OnLook);
	EIC->BindAction(IA_LookStick, ETriggerEvent::Triggered, this, &ABoatPawn::OnLookStick);
	EIC->BindAction(IA_CycleCamera, ETriggerEvent::Started, this, &ABoatPawn::OnCycleCamera);
	EIC->BindAction(IA_FirstPerson, ETriggerEvent::Started, this, &ABoatPawn::OnFirstPerson);
	EIC->BindAction(IA_NextBoat, ETriggerEvent::Started, this, &ABoatPawn::OnNextBoat);
	EIC->BindAction(IA_PrevBoat, ETriggerEvent::Started, this, &ABoatPawn::OnPrevBoat);
	EIC->BindAction(IA_ResetBoat, ETriggerEvent::Started, this, &ABoatPawn::OnResetBoat);
	EIC->BindAction(IA_Key, ETriggerEvent::Started, this, &ABoatPawn::OnKeyPressed);
	EIC->BindAction(IA_Key, ETriggerEvent::Completed, this, &ABoatPawn::OnKeyReleased);
	EIC->BindAction(IA_Trim, ETriggerEvent::Triggered, this, &ABoatPawn::OnTrim);
	EIC->BindAction(IA_Trim, ETriggerEvent::Completed, this, &ABoatPawn::OnTrimDone);
	EIC->BindAction(IA_Jack, ETriggerEvent::Triggered, this, &ABoatPawn::OnJack);
	EIC->BindAction(IA_Jack, ETriggerEvent::Completed, this, &ABoatPawn::OnJackDone);
	EIC->BindAction(IA_ShiftFwd, ETriggerEvent::Started, this, &ABoatPawn::OnShiftForward);
	EIC->BindAction(IA_ShiftNeutral, ETriggerEvent::Started, this, &ABoatPawn::OnShiftNeutral);
	EIC->BindAction(IA_ShiftRev, ETriggerEvent::Started, this, &ABoatPawn::OnShiftReverse);
	EIC->BindAction(IA_Lanyard, ETriggerEvent::Started, this, &ABoatPawn::OnLanyard);
	EIC->BindAction(IA_Zoom, ETriggerEvent::Triggered, this, &ABoatPawn::OnZoom);
	EIC->BindAction(IA_Photo, ETriggerEvent::Started, this, &ABoatPawn::OnPhoto);
}

void ABoatPawn::OnKeyPressed(const FInputActionValue& V)
{
	bKeyHeld = true;
	KeyHeldTime = 0.0f;
	bKeyCranked = false;
}

void ABoatPawn::OnKeyReleased(const FInputActionValue& V)
{
	bKeyHeld = false;
	if (bKeyCranked)
	{
		// Let go of START: the key springs back to ON (cranking stops if it hasn't caught).
		if (EngineState == EEngineState::Cranking)
		{
			SetEngineState(EEngineState::KeyOn);
		}
		return;
	}
	// A tap turns the key: OFF -> ON (chime), ON -> OFF, RUNNING -> OFF (engine stops).
	switch (EngineState)
	{
	case EEngineState::Off: SetEngineState(EEngineState::KeyOn); ShowHelmMessage(TEXT("Key ON - hold I (D-pad right) to start")); break;
	case EEngineState::KeyOn: SetEngineState(EEngineState::Off); break;
	case EEngineState::Running: SetEngineState(EEngineState::Off); break;
	case EEngineState::Cranking: SetEngineState(EEngineState::KeyOn); break;
	}
}

void ABoatPawn::OnTrim(const FInputActionValue& V) { TrimInput = FMath::Clamp(V.Get<float>(), -1.0f, 1.0f); }
void ABoatPawn::OnTrimDone(const FInputActionValue& V) { TrimInput = 0.0f; }
void ABoatPawn::OnJack(const FInputActionValue& V) { JackInput = FMath::Clamp(V.Get<float>(), -1.0f, 1.0f); }
void ABoatPawn::OnJackDone(const FInputActionValue& V) { JackInput = 0.0f; }

bool ABoatPawn::HasHydraulicJack() const
{
	return Loadout.JackPlateType == 1 && Loadout.JackPlateIn > 0.5f;
}

float ABoatPawn::GetJackTravelIn() const
{
	return HasHydraulicJack() ? FMath::Clamp(Loadout.JackPlateIn, 0.0f, 14.0f) : 0.0f;
}

float ABoatPawn::GetJackPlateIn() const
{
	return HasHydraulicJack() ? FMath::Clamp(JackLiftIn, 0.0f, GetJackTravelIn()) : Tuning.JackPlateIn;
}

void ABoatPawn::ServerSetJack_Implementation(float InLiftIn)
{
	JackLiftIn = FMath::Clamp(InLiftIn, 0.0f, GetJackTravelIn());
}
void ABoatPawn::OnShiftForward(const FInputActionValue& V) { RequestGear(1); }
void ABoatPawn::OnShiftNeutral(const FInputActionValue& V) { RequestGear(0); }
void ABoatPawn::OnShiftReverse(const FInputActionValue& V) { RequestGear(-1); }

void ABoatPawn::RequestGear(int32 Gear)
{
	if (bManualGears)
	{
		RequestedGear = Gear;
		return;
	}
	// Single lever: the buttons move the lever to the in-gear idle detent (or neutral).
	Throttle = Gear > 0 ? 0.15f : (Gear < 0 ? -0.15f : 0.0f);
	KeyThrottleInput = 0.0f;
}

void ABoatPawn::OnLanyard(const FInputActionValue& V)
{
	bLanyardOn = !bLanyardOn;
	PlayOneShot(SndLanyard, 0.8f);
	if (!bLanyardOn)
	{
		ShowHelmMessage(TEXT("Kill switch pulled - engine stopped. K / D-pad left to clip it back on"));
		if (EngineState == EEngineState::Running || EngineState == EEngineState::Cranking)
		{
			SetEngineState(EEngineState::KeyOn); // ignition killed; the key is still ON
		}
	}
	else
	{
		ShowHelmMessage(TEXT("Lanyard attached"));
	}
	SendHelm();
}

void ABoatPawn::OnThrottleKeys(const FInputActionValue& V) { KeyThrottleInput = V.Get<float>(); }
void ABoatPawn::OnThrottleKeysDone(const FInputActionValue& V) { KeyThrottleInput = 0.0f; }

void ABoatPawn::OnThrottleAnalog(const FInputActionValue& V)
{
	AnalogThrottle = V.Get<float>();
	bAnalogThrottleEvent = true;
}

void ABoatPawn::OnThrottleAnalogDone(const FInputActionValue& V)
{
	AnalogThrottle = 0.0f;
	bAnalogThrottleEvent = true;
}

float ABoatPawn::ReadPedal(float Raw) const
{
	float Value = bInvertWheelPedals ? -Raw : Raw;
	if (bWheelPedalFullRange)
	{
		Value = (Value + 1.0f) * 0.5f;
	}
	return FMath::Clamp(Value, 0.0f, 1.0f);
}

void ABoatPawn::SetWheelPedals(float NewThrottleRaw, float NewReverseRaw)
{
	// Only take over the throttle when a pedal actually moves, so resting pedals don't fight the keyboard.
	if (FMath::Abs(NewThrottleRaw - WheelThrottleRaw) > 0.01f || FMath::Abs(NewReverseRaw - WheelReverseRaw) > 0.01f)
	{
		WheelThrottleRaw = NewThrottleRaw;
		WheelReverseRaw = NewReverseRaw;
		WheelThrottleValue = ReadPedal(WheelThrottleRaw);
		WheelReverseValue = ReadPedal(WheelReverseRaw);
		bWheelPedalEvent = true;
	}
}

void ABoatPawn::OnWheelThrottle(const FInputActionValue& V) { SetWheelPedals(V.Get<float>(), WheelReverseRaw); }
void ABoatPawn::OnWheelThrottleDone(const FInputActionValue& V) { SetWheelPedals(0.0f, WheelReverseRaw); }
void ABoatPawn::OnWheelReverse(const FInputActionValue& V) { SetWheelPedals(WheelThrottleRaw, V.Get<float>()); }
void ABoatPawn::OnWheelReverseDone(const FInputActionValue& V) { SetWheelPedals(WheelThrottleRaw, 0.0f); }

void ABoatPawn::OnSteerKeys(const FInputActionValue& V) { KeySteerInput = V.Get<float>(); }
void ABoatPawn::OnSteerKeysDone(const FInputActionValue& V) { KeySteerInput = 0.0f; }

void ABoatPawn::OnSteerAnalog(const FInputActionValue& V)
{
	AnalogSteer = V.Get<float>();
	bAnalogSteerActive = FMath::Abs(AnalogSteer) > 0.03f;
}

void ABoatPawn::OnSteerAnalogDone(const FInputActionValue& V)
{
	AnalogSteer = 0.0f;
	bAnalogSteerActive = false;
}

void ABoatPawn::OnLook(const FInputActionValue& V)
{
	if (bMouseLookHold)
	{
		const APlayerController* PC = Cast<APlayerController>(GetController());
		if (!PC || !PC->IsInputKeyDown(EKeys::RightMouseButton))
		{
			return;
		}
	}
	const FVector2D Delta = V.Get<FVector2D>();
	LookYaw = FRotator::NormalizeAxis(LookYaw + Delta.X * 0.4f * LookSensitivity * MouseLookSens);
	LookPitch = FMath::Clamp(LookPitch + Delta.Y * (bInvertMouseY ? -0.4f : 0.4f) * LookSensitivity * MouseLookSens, -60.0f, 45.0f);
	TimeSinceLook = 0.0f;
}

void ABoatPawn::OnLookStick(const FInputActionValue& V)
{
	FVector2D Stick = V.Get<FVector2D>();
	// radial deadzone, then a squared response curve: fine aim near centre, fast turns at full deflection
	const float Mag = Stick.Size();
	if (Mag <= StickDeadzone)
	{
		return;
	}
	const float Scaled = FMath::Clamp((Mag - StickDeadzone) / FMath::Max(1.0f - StickDeadzone, 0.01f), 0.0f, 1.0f);
	Stick = Stick / Mag * Scaled * Scaled;
	const float Dt = GetWorld() ? GetWorld()->GetDeltaSeconds() : 1.0f / 60.0f;
	LookYaw = FRotator::NormalizeAxis(LookYaw + Stick.X * 160.0f * LookSensitivity * StickLookSens * Dt);
	LookPitch = FMath::Clamp(LookPitch + Stick.Y * (bInvertStickY ? -100.0f : 100.0f) * LookSensitivity * StickLookSens * Dt, -60.0f, 45.0f);
	TimeSinceLook = 0.0f;
}

void ABoatPawn::OnCycleCamera(const FInputActionValue& V)
{
	CameraMode = static_cast<EBoatCameraMode>((static_cast<uint8>(CameraMode) + 1) % 6);
	if (bPhotoPaused)
	{
		OnPhoto(FInputActionValue()); // leaving photo mode unpauses
	}
	CineTimer = 0.0f;
	LookYaw = 0.0f;
	LookPitch = 0.0f;
}

void ABoatPawn::OnFirstPerson(const FInputActionValue& V)
{
	// V / right-stick click / wheel button 3: jump straight into first person, press again to go back to the chase cam.
	CameraMode = CameraMode == EBoatCameraMode::Helm ? EBoatCameraMode::Chase : EBoatCameraMode::Helm;
	LookYaw = 0.0f;
	LookPitch = 0.0f;
	PrevVelocity = Body->GetPhysicsLinearVelocity();
	HeadOffset = FVector::ZeroVector;
}

void ABoatPawn::OnNextBoat(const FInputActionValue& V) { RequestSwitchBoat(+1); }
void ABoatPawn::OnPrevBoat(const FInputActionValue& V) { RequestSwitchBoat(-1); }

void ABoatPawn::RequestSwitchBoat(int32 Direction)
{
	// Deferred to Tick so the pawn isn't destroyed in the middle of input processing.
	PendingBoatSwitch = Direction;
}

void ABoatPawn::OnResetBoat(const FInputActionValue& V)
{
	Throttle = 0.0f;
	Power = 0.0f;
	EngineLoad = 0.0f;
	if (HasAuthority())
	{
		DoResetBoat();
	}
	else
	{
		ServerResetBoat();
	}
}

void ABoatPawn::DoResetBoat()
{
	Throttle = 0.0f;
	Power = 0.0f;
	EngineLoad = 0.0f;
	RepPower = 0.0f;
	RepSteer = 0.0f;
	SnapToWater();
}

// ---------------------------------------------------------------- Multiplayer

void ABoatPawn::GetLifetimeReplicatedProps(TArray<FLifetimeProperty>& OutLifetimeProps) const
{
	Super::GetLifetimeReplicatedProps(OutLifetimeProps);
	DOREPLIFETIME(ABoatPawn, BoatIndex);
	DOREPLIFETIME(ABoatPawn, Loadout);
	DOREPLIFETIME(ABoatPawn, bCollidesWithBoats);
	// The owner already knows its own controls.
	DOREPLIFETIME_CONDITION(ABoatPawn, RepPower, COND_SkipOwner);
	DOREPLIFETIME_CONDITION(ABoatPawn, RepSteer, COND_SkipOwner);
	DOREPLIFETIME_CONDITION(ABoatPawn, EngineState, COND_SkipOwner);
	DOREPLIFETIME_CONDITION(ABoatPawn, EngagedGear, COND_SkipOwner);
	DOREPLIFETIME_CONDITION(ABoatPawn, TrimPos, COND_SkipOwner);
	DOREPLIFETIME_CONDITION(ABoatPawn, JackLiftIn, COND_SkipOwner);
	DOREPLIFETIME_CONDITION(ABoatPawn, bLanyardOn, COND_SkipOwner);
}

void ABoatPawn::ServerSendControls_Implementation(float InPower, float InSteer, float InTrimPos)
{
	RepPower = FMath::Clamp(InPower, 0.0f, 1.0f);
	RepSteer = FMath::Clamp(InSteer, -1.0f, 1.0f);
	TrimPos = FMath::Clamp(InTrimPos, 0.0f, TiltMax);
}

void ABoatPawn::ServerSetHelm_Implementation(EEngineState InState, int8 InGear, bool bInLanyard)
{
	const EEngineState OldState = EngineState;
	const int32 OldGear = EngagedGear;
	EngineState = InState;
	EngagedGear = static_cast<int8>(FMath::Clamp<int32>(InGear, -1, 1));
	bLanyardOn = bInLanyard;
	OnHelmChanged(OldState, OldGear); // the host hears the client's boat too
}

void ABoatPawn::OnRep_Helm()
{
	OnHelmChanged(PrevRepState, PrevRepGear);
	PrevRepState = EngineState;
	PrevRepGear = EngagedGear;
}

void ABoatPawn::ServerResetBoat_Implementation() { DoResetBoat(); }

void ABoatPawn::ServerSwitchBoat_Implementation(int32 Direction)
{
	PendingBoatSwitch = FMath::Clamp(Direction, -1, 1);
}

void ABoatPawn::OnRep_BoatIndex()
{
	RefreshBoat();
}

void ABoatPawn::SetLoadout(const FBoatLoadout& InLoadout)
{
	Loadout = InLoadout;
	RefreshBoat();
}

void ABoatPawn::OnRep_Loadout()
{
	RefreshBoat();
}

void ABoatPawn::RebuildSpec()
{
	const FBoatSpec Base = UBoatCatalog::GetBoat(BoatIndex);
	Tuning = BoatTuning::Compute(Base, Loadout, Spec);
	// Keep the stock mesh path: the model is scaled to the custom length below.
	Spec.MeshPath = Base.MeshPath;
	Spec.EngineSoundPath = Base.EngineSoundPath;
}

void ABoatPawn::RefreshBoat()
{
	RebuildSpec();
	if (HasActorBegunPlay())
	{
		ApplySpecToComponents();
		if (!bShowroom)
		{
			ApplyPhysicsSetup();
		}
		ApplyLoadoutVisuals();
		BuildProps();
	}
}

void ABoatPawn::BuildProps()
{
	for (UStaticMeshComponent* P : PropComps)
	{
		if (P)
		{
			P->DestroyComponent();
		}
	}
	PropComps.Reset();
	for (UStaticMeshComponent* E : EngineComps)
	{
		if (E)
		{
			E->DestroyComponent();
		}
	}
	EngineComps.Reset();
	EngineBaseLoc.Reset();
	if (Spec.bJetDrive)
	{
		return; // jet boats have an impeller inside the hull, nothing to see
	}

	// Separate outboards: fitted at the hull's engine mount, one per engine, sized by power and styled by brand.
	const bool bOutboard = UBoatCatalog::DriveKind(Spec) == EEngineKind::Outboard;
	if (bOutboard && !Hull->DoesSocketExist(TEXT("SOCKET_Engine")))
	{
		UE_LOG(LogTemp, Warning, TEXT("BlueCoast: hull %s has no SOCKET_Engine - re-run Tools/Unreal/setup_world.py to import the new boat models"),
			Hull->GetStaticMesh() ? *Hull->GetStaticMesh()->GetName() : TEXT("(none)"));
		if (GEngine)
		{
			GEngine->AddOnScreenDebugMessage(INDEX_NONE, 12.0f, FColor::Orange, TEXT("Outboards missing: this hull is an old import. Run setup_world.py in the editor (not while playing)."));
		}
	}
	if (bOutboard && Hull->DoesSocketExist(TEXT("SOCKET_Engine")))
	{
		const float Hp = FMath::Max(Tuning.HpEach, 2.5f);
		const TCHAR* Cls = Hp <= 10.0f ? TEXT("S") : Hp <= 40.0f ? TEXT("M") : Hp <= 90.0f ? TEXT("L") : Hp <= 160.0f ? TEXT("XL")
			: Hp <= 250.0f ? TEXT("XXL") : Hp <= 375.0f ? TEXT("V8") : TEXT("V12");
		// shaft length used for each class by Tools/BoatFactory/export_game_boats.py (pivot to anti-ventilation plate - 5 cm)
		const float ShaftCm = Hp <= 40.0f ? 50.8f : Hp < 200.0f ? 63.5f : 76.2f;
		FString Brand = Tuning.EngineModel != INDEX_NONE ? FString(EngineCatalog::Get(Tuning.EngineModel).Brand) : FString(TEXT("Tidewell"));
		if (Tuning.EngineModel == INDEX_NONE && Spec.Id.ToString().StartsWith(TEXT("Lvant")))
		{
			Brand = TEXT("Apex");   // the Lvants come with Apex racing outboards as stock
		}
		Brand.ReplaceInline(TEXT(" "), TEXT(""));
		auto LoadOb = [Cls](const FString& B) -> UStaticMesh*
		{
			const FString Name = FString::Printf(TEXT("SM_OB_%s_%s"), *B, Cls);
			return LoadObject<UStaticMesh>(nullptr, *FString::Printf(TEXT("/Game/Boats/Outboards/%s.%s"), *Name, *Name));
		};
		UStaticMesh* ObMesh = nullptr;
		// the user's own outboard models are exported per engine: SM_OB_<Brand>_<hp> (Tools/BoatFactory/export_outboards.py)
		{
			const float ExactHp = Tuning.EngineModel != INDEX_NONE ? EngineCatalog::Get(Tuning.EngineModel).HP : Hp;
			const FString Name = FString::Printf(TEXT("SM_OB_%s_%d"), *Brand, FMath::RoundToInt(ExactHp));
			ObMesh = LoadObject<UStaticMesh>(nullptr, *FString::Printf(TEXT("/Game/Boats/Outboards/%s.%s"), *Name, *Name));
		}
		// an engine with its own hood shape (e.g. the Apex classic carb V6s: tall boxy hood) uses that variant if exported
		if (Tuning.EngineModel != INDEX_NONE && FString(EngineCatalog::Get(Tuning.EngineModel).Cowling) == TEXT("boxy"))
		{
			const FString Name = FString::Printf(TEXT("SM_OB_%s_%s_Boxy"), *Brand, Cls);
			ObMesh = LoadObject<UStaticMesh>(nullptr, *FString::Printf(TEXT("/Game/Boats/Outboards/%s.%s"), *Name, *Name));
		}
		if (!ObMesh)
		{
			ObMesh = LoadOb(Brand);
		}
		if (!ObMesh)
		{
			ObMesh = LoadOb(TEXT("Tidewell"));
		}
		if (!ObMesh)
		{
			UE_LOG(LogTemp, Warning, TEXT("BlueCoast: outboard models not found in /Game/Boats/Outboards - re-run Tools/Unreal/setup_world.py"));
			if (GEngine)
			{
				GEngine->AddOnScreenDebugMessage(INDEX_NONE, 12.0f, FColor::Orange, TEXT("Outboard models not imported. Run setup_world.py in the editor (not while playing)."));
			}
		}
		if (ObMesh)
		{
			const FVector Mount = Hull->GetSocketTransform(TEXT("SOCKET_Engine"), RTS_Actor).GetLocation();
			const float KeelZ = Hull->GetRelativeLocation().Z;            // hull origin is the keel
			const float Spacing = FMath::Min(78.0f, Spec.BeamM * 100.0f * Tuning.ScaleB * 0.72f / Tuning.Engines);
			// jack plate: engines sit 20 cm further aft and are raised by the plate
			// (hulls with a modelled jack plate - SOCKET_JackPlate - already have their mount on its motor plate)
			const float Setback = (Tuning.JackPlateIn > 0.0f && !Hull->DoesSocketExist(TEXT("SOCKET_JackPlate"))) ? 20.0f : 0.0f;
			const float Z = KeelZ + ShaftCm + 5.0f + Tuning.JackPlateIn * 2.54f;
			for (int32 e = 0; e < Tuning.Engines; ++e)
			{
				UStaticMeshComponent* E = NewObject<UStaticMeshComponent>(this, MakeUniqueObjectName(this, UStaticMeshComponent::StaticClass(), TEXT("Outboard")));
				E->SetupAttachment(Body);
				E->SetStaticMesh(ObMesh);
				E->SetCollisionEnabled(ECollisionEnabled::NoCollision);
				E->SetGenerateOverlapEvents(false);
				E->bDisallowNanite = true;
				E->SetRelativeLocation(FVector(Mount.X - Setback, (e - (Tuning.Engines - 1) * 0.5f) * Spacing, Z));
				E->RegisterComponent();
				ApplySurfaceMaterials(E);
				EngineComps.Add(E);
			}
			UpdateEngines();
		}
	}
	// Diagnostic line: Output Log only, never on screen
	if (!IsShowroom() && IsLocallyControlled())
	{
		UE_LOG(LogTemp, Verbose, TEXT("%s"), *FString::Printf(
			TEXT("Engines: hull %s | drive %s | SOCKET_Engine %s | outboards fitted %d of %d"),
			Hull->GetStaticMesh() ? *Hull->GetStaticMesh()->GetName() : TEXT("none"),
			*EngineCatalog::KindName(UBoatCatalog::DriveKind(Spec)),
			Hull->DoesSocketExist(TEXT("SOCKET_Engine")) ? TEXT("yes") : TEXT("NO"),
			EngineComps.Num(), Tuning.Engines));
	}
	auto LoadProp = [](int32 Blades, bool bCup) -> UStaticMesh*
	{
		const FString Name = FString::Printf(TEXT("SM_Prop_%dB%s"), FMath::Clamp(Blades, 2, 6), bCup ? TEXT("_Cup") : TEXT(""));
		return LoadObject<UStaticMesh>(nullptr, *FString::Printf(TEXT("/Game/Boats/Props/%s.%s"), *Name, *Name));
	};
	UStaticMesh* PropMesh = LoadProp(Tuning.Blades, Tuning.bCupped);
	// Duoprop / twin-prop legs: a front prop and a counter-rotating rear prop with one blade fewer.
	UStaticMesh* RearMesh = Tuning.bPair ? LoadProp(Tuning.Blades - 1, Tuning.bCupped) : nullptr;
	if (!PropMesh)
	{
		return;
	}
	// Finish: one master material with Color / Metallic / Roughness parameters (made by setup_world.py).
	UMaterialInterface* Master = LoadObject<UMaterialInterface>(nullptr, TEXT("/Game/Boats/M_BlueCoastPaint.M_BlueCoastPaint"));
	const FPropFinish& Finish = BoatTuning::PropFinish(Tuning.Finish);
	// Prop models are 16 in diameter; scale to the chosen prop.
	const float PropScale = Tuning.PropDiameterIn / 16.0f;
	// Hub positions: the hull's prop sockets (in actor space, so they follow the custom-length scaling),
	// extra engines are spread 0.66 m apart along the same line.
	TArray<FVector> Hubs;
	for (int32 i = 0; i < 8; ++i)
	{
		const FName Socket(*FString::Printf(TEXT("SOCKET_Prop%d"), i));
		if (Hull->DoesSocketExist(Socket))
		{
			Hubs.Add(Hull->GetSocketTransform(Socket, RTS_Actor).GetLocation());
		}
	}
	const FVector Base = Hubs.Num() ? Hubs[0] : FVector(-HalfExtent.X - 45.0f, 0.0f, -HalfExtent.Z - 15.0f);
	float CenterY = 0.0f;
	for (const FVector& H : Hubs)
	{
		CenterY += H.Y / Hubs.Num();
	}
	if (Hubs.Num() != Tuning.Engines)
	{
		Hubs.Reset();
		for (int32 e = 0; e < Tuning.Engines; ++e)
		{
			Hubs.Add(FVector(Base.X, CenterY + (e - (Tuning.Engines - 1) * 0.5f) * 66.0f, Base.Z));
		}
	}
	// Outboard-ready hull fitted with a sterndrive/inboard model: no outboards to carry the props, so put the props
	// where a drive leg would put them, under the transom, instead of floating where the outboards were.
	if (EngineComps.Num() == 0 && Hull->DoesSocketExist(TEXT("SOCKET_Engine")))
	{
		const FVector Mount = Hull->GetSocketTransform(TEXT("SOCKET_Engine"), RTS_Actor).GetLocation();
		const float KeelZ = Hull->GetRelativeLocation().Z;
		Hubs.Reset();
		for (int32 e = 0; e < Tuning.Engines; ++e)
		{
			Hubs.Add(FVector(Mount.X - 25.0f, (e - (Tuning.Engines - 1) * 0.5f) * 66.0f, KeelZ + 12.0f));
		}
	}
	// Jack plate raises the engines (and props) with the plate.
	const float Lift = Tuning.JackPlateIn * 2.54f;
	auto AddProp = [&](UStaticMesh* Mesh, const FVector& Where, float Scale)
	{
		UStaticMeshComponent* P = NewObject<UStaticMeshComponent>(this, MakeUniqueObjectName(this, UStaticMeshComponent::StaticClass(), TEXT("Prop")));
		P->SetupAttachment(Body);
		P->SetStaticMesh(Mesh);
		P->SetCollisionEnabled(ECollisionEnabled::NoCollision);
		P->SetGenerateOverlapEvents(false);
		P->SetRelativeLocation(Where);
		P->SetRelativeScale3D(FVector(Scale));
		P->RegisterComponent();
		if (Master)
		{
			for (int32 m = 0; m < P->GetNumMaterials(); ++m)
			{
				if (UMaterialInstanceDynamic* MID = UMaterialInstanceDynamic::Create(Master, P))
				{
					MID->SetVectorParameterValue(TEXT("Color"), Finish.Color);
					MID->SetScalarParameterValue(TEXT("Metallic"), Finish.Metallic);
					MID->SetScalarParameterValue(TEXT("Roughness"), Finish.Roughness);
					P->SetMaterial(m, MID);
				}
			}
		}
		PropComps.Add(P);
	};
	PropsPerEngine = (Tuning.bPair && RearMesh) ? 2 : 1;
	if (EngineComps.Num() > 0)
	{
		// props ride on the separate outboards, so they trim, tilt and steer with them
		for (UStaticMeshComponent* E : EngineComps)
		{
			const int32 First = PropComps.Num();
			AddProp(PropMesh, FVector::ZeroVector, PropScale);
			if (PropsPerEngine == 2)
			{
				AddProp(RearMesh, FVector(-16.0f * PropScale, 0.0f, 0.0f), PropScale * 0.94f);
			}
			// models with their own modelled propeller (the user's outboards): the game prop stays as an invisible hub,
			// so prop wash, spin state and the rest still work
			const bool bBuiltIn = E->DoesSocketExist(TEXT("SOCKET_PropBuiltIn"));
			for (int32 i = First; i < PropComps.Num(); ++i)
			{
				const FVector Rel = PropComps[i]->GetRelativeLocation();
				PropComps[i]->AttachToComponent(E, FAttachmentTransformRules::SnapToTargetNotIncludingScale, TEXT("SOCKET_Prop"));
				PropComps[i]->SetRelativeLocation(Rel);
				PropComps[i]->SetVisibility(!bBuiltIn);
			}
		}
		return;
	}
	for (int32 e = 0; e < Hubs.Num(); ++e)
	{
		const FVector Hub = Hubs[e] + FVector(0.0f, 0.0f, Lift);
		AddProp(PropMesh, Hub, PropScale);
		if (PropsPerEngine == 2)
		{
			AddProp(RearMesh, Hub - FVector(16.0f * PropScale, 0.0f, 0.0f), PropScale * 0.94f);
		}
	}
}

void ABoatPawn::GetPropHubs(TArray<FVector>& Out) const
{
	Out.Reset();
	for (int32 i = 0; i < PropComps.Num(); i += FMath::Max(PropsPerEngine, 1))
	{
		if (PropComps[i]) { Out.Add(PropComps[i]->GetComponentLocation()); }
	}
}

void ABoatPawn::UpdateEngines()
{
	// Trim/tilt about the transom pivot (lower unit swings aft and up) and steer about the swivel.
	const float Pitch = -GetTrimAngleDeg();
	const float Yaw = -Steer * Spec.MaxSteerDeg;
	if (EngineBaseLoc.Num() != EngineComps.Num())
	{
		EngineBaseLoc.Reset();
		for (UStaticMeshComponent* E : EngineComps)
		{
			EngineBaseLoc.Add(E ? E->GetRelativeLocation() : FVector::ZeroVector);
		}
		EngineBuiltJack = Tuning.JackPlateIn;
	}
	const float LiftCm = (GetJackPlateIn() - EngineBuiltJack) * 2.54f;
	for (int32 i = 0; i < EngineComps.Num(); ++i)
	{
		if (UStaticMeshComponent* E = EngineComps[i])
		{
			E->SetRelativeLocationAndRotation(EngineBaseLoc[i] + FVector(0.0f, 0.0f, LiftCm), FRotator(Pitch, Yaw, 0.0f));
		}
	}
}

void ABoatPawn::UpdateProps(float Dt)
{
	UpdateEngines();
	if (PropComps.Num() == 0)
	{
		return;
	}
	// Forward gear: right-hand rotation; reverse: the other way; neutral: stopped (dog clutch disengaged).
	const float Gear = EngineState == EEngineState::Running ? static_cast<float>(EngagedGear) : 0.0f;
	// Spin as fast as the eye can follow; real prop rpm would just alias on screen.
	const float ShownRPM = FMath::Min(GetPropRPM(), 420.0f);
	PropAngle = FMath::Fmod(PropAngle + Gear * ShownRPM / 60.0f * 360.0f * Dt, 360.0f);
	const int32 Engines = PropComps.Num() / FMath::Max(PropsPerEngine, 1);
	for (int32 i = 0; i < PropComps.Num(); ++i)
	{
		const int32 Engine = i / FMath::Max(PropsPerEngine, 1);
		// Twin+ engines counter-rotate: starboard props turn right-hand, port props left-hand.
		float Dir = (Engines > 1 && Engine < Engines / 2) ? -1.0f : 1.0f;
		// The rear prop of a duoprop pair turns the other way.
		if (PropsPerEngine == 2 && (i % 2) == 1)
		{
			Dir = -Dir;
		}
		PropComps[i]->SetRelativeRotation(FRotator(0.0f, 0.0f, PropAngle * Dir));
	}
}

namespace
{
	struct FBoatSurface
	{
		FLinearColor Color = FLinearColor::White;
		float Metallic = 0.0f;
		float Roughness = 0.4f;
		float ClearCoat = 0.0f;
		float Opacity = 1.0f;   // < 1: glass
	};

	/** Real-world surface for each material the boat factory (Tools/BoatFactory) puts on its models. */
	bool SurfaceForSlot(const FString& S, const FBoatLoadout& L, FBoatSurface& O)
	{
		auto Set = [&O](FLinearColor C, float Met, float Rough, float Coat, float Opacity = 1.0f)
		{
			O.Color = C; O.Metallic = Met; O.Roughness = Rough; O.ClearCoat = Coat; O.Opacity = Opacity;
			return true;
		};
		if (S.Contains(TEXT("Decal"))) { return false; }   // keep the imported textured decals
		if (S.Contains(TEXT("M_Paint"))) { return Set(L.HullColor, 0.0f, 0.18f, 1.0f); }                 // gloss gelcoat
		if (S.Contains(TEXT("VinylAccent"))) { return Set(L.AccentColor, 0.0f, 0.5f, 0.0f); }
		if (S.Contains(TEXT("Antifouling")))
		{
			const bool bRace = L.AntifoulingId == TEXT("racing_vinyl");
			return Set(BoatTuning::AntifoulingColor(BoatTuning::FindAntifouling(L.AntifoulingId)), 0.0f, bRace ? 0.15f : 0.8f, bRace ? 1.0f : 0.0f);
		}
		if (S.Contains(TEXT("BootStripe"))) { return Set(FLinearColor(0.01f, 0.01f, 0.012f), 0.0f, 0.15f, 1.0f); }
		if (S.Contains(TEXT("M_White")) || S.Contains(TEXT("SeatBase"))) { return Set(FLinearColor(0.85f, 0.85f, 0.84f), 0.0f, 0.2f, 1.0f); }
		if (S.Contains(TEXT("M_Deck"))) { return Set(FLinearColor(0.78f, 0.78f, 0.76f), 0.0f, 0.7f, 0.0f); }   // non-skid
		// per-boat upholstery: the colour is in the name (M_Vinyl_RRGGBB, sRGB hex)
		{
			const int32 At = S.Find(TEXT("M_Vinyl_"));
			if (At != INDEX_NONE && S.Len() >= At + 14)
			{
				const FString Hex = S.Mid(At + 8, 6);
				bool bHex = true;
				for (TCHAR Ch : Hex) { bHex &= FChar::IsHexDigit(Ch); }
				if (bHex) { return Set(FLinearColor(FColor::FromHex(Hex)), 0.0f, 0.45f, 0.0f); }
			}
		}
		if (S.Contains(TEXT("M_Teak"))) { return Set(FLinearColor(FColor::FromHex(TEXT("8A5A32"))), 0.0f, 0.6f, 0.0f); }
		if (S.Contains(TEXT("M_Vinyl"))) { return Set(FLinearColor(0.8f, 0.76f, 0.66f), 0.0f, 0.45f, 0.0f); }   // marine upholstery
		if (S.Contains(TEXT("Stitch"))) { return Set(FLinearColor(0.7f, 0.7f, 0.72f), 0.0f, 0.8f, 0.0f); }
		if (S.Contains(TEXT("Stainless")) || S.Contains(TEXT("M_Prop"))) { return Set(FLinearColor(0.9f, 0.91f, 0.92f), 1.0f, 0.1f, 0.0f); }
		if (S.Contains(TEXT("JackPlate"))) { return Set(FLinearColor(0.55f, 0.56f, 0.58f), 1.0f, 0.35f, 0.0f); }
		if (S.Contains(TEXT("CanopyTint")) || S.Contains(TEXT("WindowTint"))) { return Set(FLinearColor(0.02f, 0.03f, 0.05f), 0.0f, 0.03f, 0.0f, 0.75f); }
		if (S.Contains(TEXT("Glass"))) { return Set(FLinearColor(0.55f, 0.65f, 0.68f), 0.0f, 0.02f, 0.0f, 0.25f); }
		if (S.Contains(TEXT("Grip")) || S.Contains(TEXT("Rubber"))) { return Set(FLinearColor(0.02f, 0.02f, 0.022f), 0.0f, 0.85f, 0.0f); }
		if (S.Contains(TEXT("Hypalon"))) { return Set(FLinearColor(0.035f, 0.037f, 0.04f), 0.0f, 0.65f, 0.0f); }
		if (S.Contains(TEXT("Carbon"))) { return Set(FLinearColor(0.02f, 0.02f, 0.022f), 0.0f, 0.3f, 1.0f); }
		if (S.Contains(TEXT("Mahogany")) || S.Contains(TEXT("M_Wood"))) { return Set(FLinearColor(0.22f, 0.06f, 0.02f), 0.0f, 0.25f, 1.0f); }  // varnished
		if (S.Contains(TEXT("NavRed"))) { return Set(FLinearColor(0.6f, 0.02f, 0.02f), 0.0f, 0.05f, 1.0f, 0.85f); }
		if (S.Contains(TEXT("NavGreen"))) { return Set(FLinearColor(0.02f, 0.45f, 0.08f), 0.0f, 0.05f, 1.0f, 0.85f); }
		if (S.Contains(TEXT("M_Dash"))) { return Set(FLinearColor(0.015f, 0.015f, 0.017f), 0.0f, 0.6f, 0.0f); }
		if (S.Contains(TEXT("M_Engine_")))
		{
			// outboard cowlings: automotive paint with clear coat, colour by brand
			static const TMap<FString, FLinearColor> Brands = {
				{TEXT("Tidewell"), FLinearColor(0.16f, 0.17f, 0.18f)}, {TEXT("Kaizen"), FLinearColor(0.82f, 0.83f, 0.84f)},
				{TEXT("Velocita"), FLinearColor(0.42f, 0.01f, 0.01f)}, {TEXT("Nordkraft"), FLinearColor(0.55f, 0.57f, 0.59f)},
				{TEXT("Apex"), FLinearColor(0.012f, 0.012f, 0.014f)}, {TEXT("SouthernCross"), FLinearColor(0.86f, 0.86f, 0.86f)},
				{TEXT("Riptide"), FLinearColor(0.85f, 0.86f, 0.87f)}};
			FLinearColor C(0.85f, 0.86f, 0.87f);
			for (const TPair<FString, FLinearColor>& B : Brands)
			{
				if (S.Contains(B.Key)) { C = B.Value; break; }
			}
			return Set(C, 0.0f, 0.25f, 1.0f);
		}
		return false;
	}
}

bool ABoatPawn::ApplySurfaceMaterials(UStaticMeshComponent* Comp)
{
	return ApplySurfacesTo(Comp, Loadout, this);
}

void ABoatPawn::DressStaticBoat(UStaticMeshComponent* HullComp, const FBoatSpec& BoatSpec, const FBoatLoadout& Look, const FString& Brand,
	AActor* Owner, TArray<UStaticMeshComponent*>& OutParts)
{
	if (!HullComp || !Owner)
	{
		return;
	}
	ApplySurfacesTo(HullComp, Look, Owner);
	if (BoatSpec.bJetDrive || UBoatCatalog::DriveKind(BoatSpec) != EEngineKind::Outboard || !HullComp->DoesSocketExist(TEXT("SOCKET_Engine")))
	{
		return;   // inboards / sterndrives / jets: the drive is part of the hull model
	}
	// same outboard class and shaft as a driven boat of this power (see BuildEngines)
	const int32 N = FMath::Clamp(BoatSpec.EngineCount, 1, 4);
	const float Hp = FMath::Max(BoatSpec.EnginePowerHP / N, 2.5f);
	const TCHAR* Cls = Hp <= 10.0f ? TEXT("S") : Hp <= 40.0f ? TEXT("M") : Hp <= 90.0f ? TEXT("L") : Hp <= 160.0f ? TEXT("XL")
		: Hp <= 250.0f ? TEXT("XXL") : Hp <= 375.0f ? TEXT("V8") : TEXT("V12");
	const float ShaftCm = Hp <= 40.0f ? 50.8f : Hp < 200.0f ? 63.5f : 76.2f;
	auto LoadOb = [Cls](const FString& B) -> UStaticMesh*
	{
		const FString Name = FString::Printf(TEXT("SM_OB_%s_%s"), *B, Cls);
		return LoadObject<UStaticMesh>(nullptr, *FString::Printf(TEXT("/Game/Boats/Outboards/%s.%s"), *Name, *Name));
	};
	const FString Exact = FString::Printf(TEXT("SM_OB_%s_%d"), *Brand, FMath::RoundToInt(Hp));   // the user's per-engine models
	UStaticMesh* ObMesh = LoadObject<UStaticMesh>(nullptr, *FString::Printf(TEXT("/Game/Boats/Outboards/%s.%s"), *Exact, *Exact));
	if (!ObMesh)
	{
		ObMesh = LoadOb(Brand);
	}
	if (!ObMesh)
	{
		ObMesh = LoadOb(TEXT("Tidewell"));
	}
	if (!ObMesh)
	{
		return;
	}
	// in the hull model's own space: the mount socket, engines side by side, the hull origin is the keel
	const FVector Mount = HullComp->GetSocketTransform(TEXT("SOCKET_Engine"), RTS_Component).GetLocation();
	const float MeshYaw = DefaultMeshYaw();
	const float Spacing = FMath::Min(78.0f, BoatSpec.BeamM * 100.0f * 0.72f / N);
	for (int32 e = 0; e < N; ++e)
	{
		UStaticMeshComponent* E = NewObject<UStaticMeshComponent>(Owner);
		E->SetupAttachment(HullComp);
		E->SetMobility(EComponentMobility::Movable);
		E->SetStaticMesh(ObMesh);
		E->SetCollisionEnabled(ECollisionEnabled::NoCollision);
		E->SetGenerateOverlapEvents(false);
		E->bDisallowNanite = true;
		E->SetRelativeLocation(FVector(Mount.X, (e - (N - 1) * 0.5f) * Spacing, ShaftCm + 5.0f));
		E->SetRelativeRotation(FRotator(0.0f, -MeshYaw, 0.0f));   // a driven boat's outboards face the boat, not the model
		E->RegisterComponent();
		Owner->AddInstanceComponent(E);
		ApplySurfacesTo(E, Look, Owner);
		OutParts.Add(E);
	}
}

bool ABoatPawn::ApplySurfacesTo(UStaticMeshComponent* Comp, const FBoatLoadout& Loadout, UObject* Outer)
{
	if (!Comp)
	{
		return false;
	}
	// Prefer the clear-coat master (setup_world.py); fall back to the plain paint master of older setups.
	UMaterialInterface* Opaque = LoadObject<UMaterialInterface>(nullptr, TEXT("/Game/Boats/M_BlueCoastPBR.M_BlueCoastPBR"));
	if (!Opaque)
	{
		Opaque = LoadObject<UMaterialInterface>(nullptr, TEXT("/Game/Boats/M_BlueCoastPaint.M_BlueCoastPaint"));
	}
	UMaterialInterface* Glass = LoadObject<UMaterialInterface>(nullptr, TEXT("/Game/Boats/M_BlueCoastGlass.M_BlueCoastGlass"));
	if (!Opaque)
	{
		return false;
	}
	const TArray<FName> Slots = Comp->GetMaterialSlotNames();
	bool bAny = false;
	UMaterialInterface* DecalBase = LoadObject<UMaterialInterface>(nullptr, TEXT("/Game/Boats/M_BlueCoastDecal.M_BlueCoastDecal"));
	for (int32 i = 0; i < Slots.Num(); ++i)
	{
		const FString SlotName = Slots[i].ToString();
		// baked surfaces (Tools/BoatFactory/export_lvant.py): the imported texture on the clear-coat master, with the
		// roughness and clear coat written in the slot name: M_..._Baked_R<00-99>[_CC]
		if (SlotName.Contains(TEXT("_Baked_")))
		{
			UMaterialInterface* BakedBase = LoadObject<UMaterialInterface>(nullptr, TEXT("/Game/Boats/M_BlueCoastBaked.M_BlueCoastBaked"));
			UMaterialInterface* Imported = Comp->GetMaterial(i);
			TArray<UTexture*> Textures;
			if (Imported)
			{
				Imported->GetUsedTextures(Textures, EMaterialQualityLevel::High, true, ERHIFeatureLevel::SM5, true);
			}
			UMaterialInterface* Base = BakedBase ? BakedBase : DecalBase;
			if (Base && Textures.Num() > 0 && Textures[0])
			{
				float Rough = 0.4f;
				const int32 At = SlotName.Find(TEXT("_Baked_R"));
				if (At != INDEX_NONE && SlotName.Len() >= At + 10)
				{
					Rough = FCString::Atoi(*SlotName.Mid(At + 8, 2)) / 100.0f;
				}
				UMaterialInstanceDynamic* MID = UMaterialInstanceDynamic::Create(Base, Outer);
				MID->SetTextureParameterValue(TEXT("Tex"), Textures[0]);
				MID->SetScalarParameterValue(TEXT("Roughness"), Rough);
				MID->SetScalarParameterValue(TEXT("ClearCoat"), SlotName.Contains(TEXT("_CC")) ? 1.0f : 0.0f);
				Comp->SetMaterial(i, MID);
				bAny = true;
			}
			continue;   // never repaint a baked livery with a flat colour
		}
		if (DecalBase && (SlotName.Contains(TEXT("Graphic")) || SlotName.Contains(TEXT("TransomName")) || SlotName.Contains(TEXT("Decal"))))
		{
			// printed graphics: keep the imported image, but cut out by its alpha (opaque import shows black)
			if (UMaterialInterface* Imported = Comp->GetMaterial(i))
			{
				TArray<UTexture*> Textures;
				Imported->GetUsedTextures(Textures, EMaterialQualityLevel::High, true, ERHIFeatureLevel::SM5, true);
				if (Textures.Num() > 0 && Textures[0])
				{
					UMaterialInstanceDynamic* MID = UMaterialInstanceDynamic::Create(DecalBase, Outer);
					MID->SetTextureParameterValue(TEXT("Tex"), Textures[0]);
					Comp->SetMaterial(i, MID);
					bAny = true;
					continue;
				}
			}
		}
		FBoatSurface Surf;
		if (!SurfaceForSlot(Slots[i].ToString(), Loadout, Surf))
		{
			continue;
		}
		UMaterialInterface* Parent = (Surf.Opacity < 1.0f && Glass) ? Glass : Opaque;
		if (UMaterialInstanceDynamic* MID = UMaterialInstanceDynamic::Create(Parent, Outer))
		{
			MID->SetVectorParameterValue(TEXT("Color"), Surf.Color);
			MID->SetScalarParameterValue(TEXT("Metallic"), Surf.Metallic);
			MID->SetScalarParameterValue(TEXT("Roughness"), Surf.Roughness);
			MID->SetScalarParameterValue(TEXT("ClearCoat"), Surf.ClearCoat);
			MID->SetScalarParameterValue(TEXT("Opacity"), Surf.Opacity);
			Comp->SetMaterial(i, MID);
			bAny = true;
		}
	}
	return bAny;
}

void ABoatPawn::ApplyLoadoutVisuals()
{
	// Factory boat models: every slot gets its real surface; hull and accent colours come from the loadout.
	if (ApplySurfaceMaterials(Hull))
	{
		for (UStaticMeshComponent* E : EngineComps)
		{
			ApplySurfaceMaterials(E);
		}
		return;
	}
	if (!Hull || !Hull->GetMaterial(0))
	{
		return;
	}
	if (!HullMID || Hull->GetMaterial(0) != HullMID)
	{
		HullMID = Hull->CreateDynamicMaterialInstance(0);
	}
	if (HullMID)
	{
		// Parameter names used by the boat master material (M_BoatHull). Unknown names are ignored safely.
		HullMID->SetVectorParameterValue(TEXT("HullColor"), Loadout.HullColor);
		HullMID->SetVectorParameterValue(TEXT("AccentColor"), Loadout.AccentColor);
		HullMID->SetVectorParameterValue(TEXT("Color"), Loadout.HullColor); // engine BasicShapes material
	}
}

void ABoatPawn::SetCollidesWithBoats(bool bCollide)
{
	bCollidesWithBoats = bCollide;
	OnRep_CollidesWithBoats();
}

void ABoatPawn::OnRep_CollidesWithBoats()
{
	// Boats are PhysicsBody objects: ignoring that channel lets them pass through each other but still hit land/docks.
	Body->SetCollisionResponseToChannel(ECC_PhysicsBody, bCollidesWithBoats ? ECR_Block : ECR_Ignore);
}

void ABoatPawn::RebuildInput()
{
	if (!MappingContext || !IsLocallyControlled())
	{
		return;
	}
	if (APlayerController* PC = Cast<APlayerController>(GetController()))
	{
		if (ULocalPlayer* LP = PC->GetLocalPlayer())
		{
			if (UEnhancedInputLocalPlayerSubsystem* Subsystem = LP->GetSubsystem<UEnhancedInputLocalPlayerSubsystem>())
			{
				Subsystem->RemoveMappingContext(MappingContext);
				MappingContext = nullptr;
				BuildInput();
				Subsystem->AddMappingContext(MappingContext, 0);
			}
		}
	}
}

void ABoatPawn::ApplyPlayerOptions(const FBlueCoastPlayerOptions& Options)
{
	FovOffset = FMath::Clamp(Options.FieldOfView, 60.0f, 110.0f) - 80.0f;
	MouseLookSens = FMath::Clamp(Options.MouseLookSensitivity, 0.1f, 5.0f);
	StickLookSens = FMath::Clamp(Options.StickLookSensitivity, 0.1f, 5.0f);
	StickDeadzone = FMath::Clamp(Options.StickDeadzone, 0.0f, 0.5f);
	bInvertMouseY = Options.bInvertMouseY;
	bHandThrottle = Options.bHandThrottle;
	bInvertStickY = Options.bInvertStickY;
	bMouseLookHold = Options.bMouseLookHold;
	LookAutoCenterDelay = Options.CameraAutoCenterDelay <= 0.05f ? 1e9f : Options.CameraAutoCenterDelay;
	CameraSmoothing = FMath::Clamp(Options.CameraSmoothing, 0.0f, 2.0f);
	ChaseDistance = FMath::Clamp(Options.ChaseDistance, 0.5f, 2.5f);
	ChaseHeight = FMath::Clamp(Options.ChaseHeight, 0.3f, 3.0f);
	ChaseTurnSwing = FMath::Clamp(Options.ChaseTurnSwing, 0.0f, 1.0f);
	HelmHeadMotion = FMath::Clamp(Options.HelmHeadMotion, 0.0f, 1.5f);
	HelmHorizonLock = FMath::Clamp(Options.HelmHorizonLock, 0.0f, 1.0f);
	bRumble = Options.bRumble;
	RumbleStrength = Options.RumbleStrength;
	bShowCaptain = Options.bShowCaptain;
	bWheelFF = Options.bWheelForceFeedback;
	WheelFFStrength = Options.WheelForceStrength;
	bInvertWheelFF = Options.bInvertWheelForce;
	bInvertWheelPedals = Options.bInvertWheelPedals;
	bWheelPedalFullRange = Options.bWheelPedalFullRange;
	if (bManualGears != Options.bManualGears)
	{
		bManualGears = Options.bManualGears;
		Throttle = 0.0f;
		RequestedGear = 0;
	}
	if (bInvertWheelSteering != Options.bInvertWheelSteering)
	{
		bInvertWheelSteering = Options.bInvertWheelSteering;
		// Steering inversion lives in the input mapping: rebuild it on the next input setup.
		RebuildInput();
	}
}

void ABoatPawn::ApplyWind()
{
	const ABlueCoastGameState* GS = GetWorld() ? GetWorld()->GetGameState<ABlueCoastGameState>() : nullptr;
	if (!GS)
	{
		return;
	}
	// Air drag on the topsides: F = 0.5 * rho * Cd*A * |Vrel| * Vrel, applied above the centre of mass
	// (and slightly forward, so a beam wind weathercocks the bow like a real boat with a high bow).
	const FVector WindMps = GS->GetWindAt(GetActorLocation());
	const FVector BoatMps = Body->GetPhysicsLinearVelocity() / MetresToCm;
	const FVector Rel = FVector(WindMps.X - BoatMps.X, WindMps.Y - BoatMps.Y, 0.0f);
	if (Rel.SizeSquared() < 0.01f)
	{
		return;
	}
	const FQuat Q = Body->GetComponentQuat();
	const FVector Fwd = Q.GetForwardVector();
	const FVector Right = Q.GetRightVector();
	const float Freeboard = Spec.HullHeightM * (1.0f - DesignDraftFraction) + 0.6f; // + console/windscreen
	const float AreaSide = Spec.LengthM * Freeboard * WindageCoefficient;
	const float AreaFront = Spec.BeamM * Freeboard * WindageCoefficient;
	const float RelX = FVector::DotProduct(Rel, Fwd);
	const float RelY = FVector::DotProduct(Rel, Right);
	const float Rho = 1.225f;
	const float Fx = 0.5f * Rho * AreaFront * 0.6f * FMath::Abs(RelX) * RelX;
	const float Fy = 0.5f * Rho * AreaSide * 0.9f * FMath::Abs(RelY) * RelY;
	const FTransform T(Q, Body->GetComponentLocation());
	const FVector Point = T.TransformPosition(FVector(HalfExtent.X * 0.15f, 0.0f, HalfExtent.Z));
	Body->AddForceAtLocation((Fwd * Fx + Right * Fy) * MetresToCm, Point);
}
