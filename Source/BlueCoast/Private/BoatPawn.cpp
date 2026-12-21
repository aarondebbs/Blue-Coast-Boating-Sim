#include "BoatPawn.h"

#include "BlueCoastGameMode.h"
#include "BlueCoastGameInstance.h"
#include "BlueCoastGameState.h"
#include "Materials/MaterialInstanceDynamic.h"
#include "Net/UnrealNetwork.h"
#include "Camera/CameraComponent.h"
#include "Components/AudioComponent.h"
#include "Components/BoxComponent.h"
#include "Components/StaticMeshComponent.h"
#include "Engine/LocalPlayer.h"
#include "Engine/StaticMesh.h"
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
#include "UObject/ConstructorHelpers.h"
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
	NetUpdateFrequency = 60.0f;
	MinNetUpdateFrequency = 30.0f;
	NetCullDistanceSquared = FMath::Square(1500000.0f); // 15 km: see boats far across the water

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
}

void ABoatPawn::SetBoatIndex(int32 InIndex)
{
	BoatIndex = UBoatCatalog::WrapIndex(InIndex);
	Spec = UBoatCatalog::GetBoat(BoatIndex);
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
		// Real mesh: authored at real-world scale, +X forward. Centre it on the body and sit its keel on the body's bottom.
		const FBox MeshBox = Mesh->GetBoundingBox();
		const FVector Center = MeshBox.GetCenter();
		Hull->SetStaticMesh(Mesh);
		Hull->SetRelativeScale3D(FVector::OneVector);
		Hull->SetRelativeLocation(FVector(-Center.X, -Center.Y, -HalfExtent.Z - MeshBox.Min.Z));
	}
	else if (PlaceholderMesh)
	{
		// Engine cube is 100 cm, so scale = size in metres.
		Hull->SetStaticMesh(PlaceholderMesh);
		Hull->SetRelativeScale3D(FVector(Spec.LengthM, Spec.BeamM, Spec.HullHeightM));
		Hull->SetRelativeLocation(FVector::ZeroVector);
	}

	BuildPontoons();
}

void ABoatPawn::BuildPontoons()
{
	Pontoons.Reset();
	const int32 NX = FMath::Max(PontoonsX, 2);
	const int32 NY = FMath::Max(PontoonsY, 2);
	for (int32 i = 0; i < NX; ++i)
	{
		const float TX = (float)i / (NX - 1) * 2.0f - 1.0f;
		for (int32 j = 0; j < NY; ++j)
		{
			const float TY = (float)j / (NY - 1) * 2.0f - 1.0f;
			Pontoons.Add(FVector(TX * HalfExtent.X * 0.85f, TY * HalfExtent.Y * 0.8f, -HalfExtent.Z));
		}
	}
}

void ABoatPawn::BeginPlay()
{
	Super::BeginPlay();

	SetBoatIndex(BoatIndex);
	ApplySpecToComponents();
	ApplyPhysicsSetup();
	FindWaterBody();
	if (HasAuthority())
	{
		SnapToWater();
	}
	ApplyLoadoutVisuals();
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
	if (Sound)
	{
		EngineAudio->SetSound(Sound);
		EngineAudio->Play();
	}

	EngineRPM = FMath::Max(600.0f, Spec.MaxRPM * 0.13f);
}

void ABoatPawn::ApplyPhysicsSetup()
{
	Body->SetMassOverrideInKg(NAME_None, Spec.MassKg, true);
	// Engines and ballast sit low: lower the centre of mass for realistic stability.
	Body->SetCenterOfMass(FVector(0.0f, 0.0f, -HalfExtent.Z * 0.35f));

	const float TopSpeedMps = FMath::Max(Spec.TopSpeedKnots * KnotsToMps, 1.0f);
	MaxThrustN = Spec.EnginePowerHP * WattsPerHP * PropEfficiency / TopSpeedMps;
	// Quadratic drag sized so that drag equals thrust exactly at the rated top speed.
	ForwardDragCoeff = MaxThrustN / (TopSpeedMps * TopSpeedMps);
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

float ABoatPawn::SampleWaterZ(const FVector& WorldPos) const
{
	if (const UWaterBodyComponent* Water = WaterBody.Get())
	{
		const FWaterBodyQueryResult Result = Water->QueryWaterInfoClosestToWorldLocation(
			WorldPos, EWaterBodyQueryFlags::ComputeLocation | EWaterBodyQueryFlags::IncludeWaves);
		return Result.GetWaterSurfaceLocation().Z;
	}
	return FallbackSeaLevelZ;
}

void ABoatPawn::SnapToWater()
{
	const FVector Loc = GetActorLocation();
	const float WaterZ = SampleWaterZ(Loc);
	const float DraftCm = Spec.HullHeightM * MetresToCm * DesignDraftFraction;
	const FVector NewLoc(Loc.X, Loc.Y, WaterZ - DraftCm + HalfExtent.Z);
	SetActorLocationAndRotation(NewLoc, FRotator(0.0f, GetActorRotation().Yaw, 0.0f), false, nullptr, ETeleportType::TeleportPhysics);
	Body->SetPhysicsLinearVelocity(FVector::ZeroVector);
	Body->SetPhysicsAngularVelocityInDegrees(FVector::ZeroVector);
}

void ABoatPawn::Tick(float DeltaSeconds)
{
	Super::Tick(DeltaSeconds);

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

	if (!Body->IsSimulatingPhysics() || DeltaSeconds <= 0.0f)
	{
		return;
	}

	if (IsLocallyControlled())
	{
		UpdateControls(DeltaSeconds);
		if (HasAuthority())
		{
			RepThrottle = Throttle;
			RepSteer = Steer;
		}
		else
		{
			// Send controls ~30 times a second, or at once on a big change (gear shift, full lock).
			ControlSendTimer += DeltaSeconds;
			const bool bBigChange = FMath::Abs(Throttle - LastSentThrottle) > 0.15f || FMath::Abs(Steer - LastSentSteer) > 0.15f;
			if (ControlSendTimer >= 1.0f / 30.0f || bBigChange)
			{
				if (Throttle != LastSentThrottle || Steer != LastSentSteer || ControlSendTimer > 0.5f)
				{
					ServerSendControls(Throttle, Steer);
					LastSentThrottle = Throttle;
					LastSentSteer = Steer;
				}
				ControlSendTimer = 0.0f;
			}
		}
	}
	else
	{
		// Remote boat (or the server simulating a client's boat): drive it with the replicated controls.
		Throttle = RepThrottle;
		Steer = RepSteer;
	}

	UpdateEngine(DeltaSeconds);
	ApplyBuoyancy();
	ApplyHydrodynamics();
	ApplyThrust();
	ApplyWind();
	UpdateCamera(DeltaSeconds);
	UpdateAudio();
}

// ---------------------------------------------------------------- Controls

void ABoatPawn::UpdateControls(float Dt)
{
	if (bAnalogThrottleEvent)
	{
		Throttle = AnalogThrottle;
		bAnalogThrottleEvent = false;
	}
	else if (bWheelPedalEvent)
	{
		Throttle = WheelThrottleValue - WheelReverseValue;
		bWheelPedalEvent = false;
	}

	if (!FMath::IsNearlyZero(KeyThrottleInput))
	{
		const float Prev = Throttle;
		Throttle += KeyThrottleInput * KeyboardThrottleRate * Dt;
		// Neutral detent: stop at zero when the lever crosses it, like a real throttle.
		if ((Prev > 0.0f && Throttle < 0.0f) || (Prev < 0.0f && Throttle > 0.0f))
		{
			Throttle = 0.0f;
			KeyThrottleInput = 0.0f;
		}
	}
	Throttle = FMath::Clamp(Throttle, -1.0f, 1.0f);

	KeySteerSmoothed = FMath::FInterpConstantTo(KeySteerSmoothed, KeySteerInput, Dt, KeyboardSteerRate);
	Steer = bAnalogSteerActive ? AnalogSteer : KeySteerSmoothed;
	Steer = FMath::Clamp(Steer, -1.0f, 1.0f);
}

void ABoatPawn::UpdateEngine(float Dt)
{
	EngineLoad = FMath::FInterpTo(EngineLoad, FMath::Abs(Throttle), Dt, 2.0f);

	const float IdleRPM = FMath::Max(600.0f, Spec.MaxRPM * 0.13f);
	const float TargetRPM = IdleRPM + (Spec.MaxRPM - IdleRPM) * EngineLoad;
	EngineRPM = FMath::FInterpTo(EngineRPM, TargetRPM, Dt, 3.0f);

	SpeedKnots = Body->GetPhysicsLinearVelocity().Size2D() / MetresToCm / KnotsToMps;
}

// ---------------------------------------------------------------- Physics

void ABoatPawn::ApplyBuoyancy()
{
	const int32 N = Pontoons.Num();
	if (N == 0)
	{
		return;
	}

	const float G = FMath::Abs(GetWorld()->GetGravityZ()); // cm/s^2
	const float DraftCm = FMath::Max(Spec.HullHeightM * MetresToCm * DesignDraftFraction, 5.0f);
	const float MaxDepthCm = Spec.HullHeightM * MetresToCm;
	const float MassPerPontoon = Spec.MassKg / N;
	// Spring stiffness so all pontoons at design draft carry exactly the boat's weight.
	const float K = Spec.MassKg * G / (N * DraftCm);
	const float C = 2.0f * BuoyancyDampingRatio * FMath::Sqrt(K * MassPerPontoon);

	const FTransform T(Body->GetComponentQuat(), Body->GetComponentLocation());
	int32 Wet = 0;
	for (const FVector& Local : Pontoons)
	{
		const FVector P = T.TransformPosition(Local);
		const float Depth = SampleWaterZ(P) - P.Z;
		if (Depth <= 0.0f)
		{
			continue;
		}
		++Wet;
		const float D = FMath::Min(Depth, MaxDepthCm);
		const float Vz = Body->GetPhysicsLinearVelocityAtPoint(P).Z;
		const float Force = FMath::Max(K * D - C * Vz, -K * D);
		Body->AddForceAtLocation(FVector(0.0f, 0.0f, Force), P);
	}
	SubmergedFraction = (float)Wet / N;
}

void ABoatPawn::ApplyHydrodynamics()
{
	if (SubmergedFraction <= 0.0f)
	{
		return; // airborne off a wave
	}

	const float WetScale = FMath::Clamp(SubmergedFraction * 1.5f, 0.0f, 1.0f);
	const FQuat Q = Body->GetComponentQuat();
	const FVector Fwd = Q.GetForwardVector();
	const FVector Right = Q.GetRightVector();
	const FVector V = Body->GetPhysicsLinearVelocity();
	const float Vx = FVector::DotProduct(V, Fwd) / MetresToCm;   // m/s
	const float Vy = FVector::DotProduct(V, Right) / MetresToCm; // m/s
	const FVector CoM = Body->GetCenterOfMass();

	// Forward drag: quadratic, plus the planing "hump" the hull must climb over, much worse going astern.
	const float PlaningMps = FMath::Max(Spec.PlaningSpeedKnots * KnotsToMps, 1.0f);
	const float Hump = Vx > 0.0f ? FMath::Exp(-FMath::Square((Vx / PlaningMps - 0.75f) / 0.35f)) * FMath::Clamp(Vx / 0.5f, 0.0f, 1.0f) : 0.0f;
	float Fx = -FMath::Sign(Vx) * ForwardDragCoeff * Vx * Vx - MaxThrustN * 0.45f * Hump;
	if (Vx < 0.0f)
	{
		Fx *= 3.0f;
	}
	Body->AddForceAtLocation(Fwd * Fx * MetresToCm * WetScale, CoM);

	// Lateral resistance from the keel/chines, applied aft of centre so the hull tracks like a real boat.
	const float Cy = ForwardDragCoeff * LateralDragMultiplier;
	const float Fy = -FMath::Sign(Vy) * Cy * Vy * Vy - Spec.MassKg * 0.6f * Vy;
	const FVector LateralPoint = CoM - Fwd * (HalfExtent.X * 0.2f);
	Body->AddForceAtLocation(Right * Fy * MetresToCm * WetScale, LateralPoint);

	// Planing: dynamic lift raises the hull, and the bow rises through the hump then settles.
	const float G = FMath::Abs(GetWorld()->GetGravityZ());
	const float PlaneFactor = FMath::SmoothStep(0.5f, 1.2f, Vx / PlaningMps);
	Body->AddForceAtLocation(FVector::UpVector * Spec.MassKg * G * 0.2f * PlaneFactor * WetScale, CoM);

	const FTransform T(Q, Body->GetComponentLocation());
	const FVector BowPoint = T.TransformPosition(FVector(HalfExtent.X * 0.7f, 0.0f, -HalfExtent.Z));
	Body->AddForceAtLocation(FVector::UpVector * Spec.MassKg * G * 0.06f * Hump * WetScale, BowPoint);
}

void ABoatPawn::ApplyThrust()
{
	if (FMath::IsNearlyZero(EngineLoad, 1e-3f) || FMath::IsNearlyZero(Throttle, 1e-3f))
	{
		return;
	}

	const FQuat Q = Body->GetComponentQuat();
	const FTransform T(Q, Body->GetComponentLocation());
	const FVector PropPoint = T.TransformPosition(FVector(-HalfExtent.X, 0.0f, -HalfExtent.Z + Spec.HullHeightM * MetresToCm * 0.12f));
	const bool bPropInWater = SampleWaterZ(PropPoint) > PropPoint.Z;

	// Sterndrive/outboard/jet: thrust is vectored by the steering angle.
	const float Angle = FMath::DegreesToRadians(Steer * Spec.MaxSteerDeg);
	const FVector Fwd = Q.GetForwardVector();
	const FVector Right = Q.GetRightVector();
	const FVector Dir = Fwd * FMath::Cos(Angle) - Right * FMath::Sin(Angle);

	// More thrust at low speed (propeller static thrust), tapering to rated thrust at top speed.
	const float TopSpeedMps = FMath::Max(Spec.TopSpeedKnots * KnotsToMps, 1.0f);
	const float Vx = FVector::DotProduct(Body->GetPhysicsLinearVelocity(), Fwd) / MetresToCm;
	const float SpeedBoost = FMath::Lerp(1.6f, 1.0f, FMath::Clamp(Vx / TopSpeedMps, 0.0f, 1.0f));
	const float Gear = Throttle > 0.0f ? 1.0f : -0.45f;
	const float Ventilation = bPropInWater ? 1.0f : 0.1f;

	const float ThrustN = MaxThrustN * SpeedBoost * EngineLoad * Gear * Ventilation;
	Body->AddForceAtLocation(Dir * ThrustN * MetresToCm, PropPoint);
}

// ---------------------------------------------------------------- Camera & audio

void ABoatPawn::UpdateCamera(float Dt)
{
	TimeSinceLook += Dt;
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
		SpringArm->SetRelativeLocation(FVector(0.0f, 0.0f, H + 100.0f));
		SpringArm->TargetArmLength = L * 1.2f + 600.0f;
		SpringArm->SetWorldRotation(FRotator(FMath::Clamp(-12.0f + LookPitch, -70.0f, 10.0f), BoatYaw + LookYaw, 0.0f));
		SpringArm->bEnableCameraLag = true;
		SpringArm->bEnableCameraRotationLag = true;
		SpringArm->CameraLagSpeed = 5.0f;
		SpringArm->CameraRotationLagSpeed = 4.0f;
		Camera->SetFieldOfView(80.0f + FovOffset);
		break;

	case EBoatCameraMode::Helm:
		SpringArm->SetUsingAbsoluteRotation(false);
		SpringArm->SetRelativeLocation(FVector(-L * 0.05f, B * 0.18f, H + 110.0f));
		SpringArm->TargetArmLength = 0.0f;
		SpringArm->SetRelativeRotation(FRotator(FMath::Clamp(LookPitch - 5.0f, -60.0f, 45.0f), FMath::Clamp(LookYaw, -150.0f, 150.0f), 0.0f));
		SpringArm->bEnableCameraLag = false;
		SpringArm->bEnableCameraRotationLag = false;
		Camera->SetFieldOfView(75.0f + FovOffset);
		break;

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
	}
}

void ABoatPawn::UpdateAudio()
{
	if (!EngineAudio->Sound)
	{
		return;
	}
	if (!EngineAudio->IsPlaying())
	{
		EngineAudio->Play();
	}
	const float RpmFrac = Spec.MaxRPM > 0.0f ? EngineRPM / Spec.MaxRPM : 0.0f;
	EngineAudio->SetPitchMultiplier(0.6f + 1.4f * RpmFrac);
	EngineAudio->SetVolumeMultiplier(0.4f + 0.6f * EngineLoad);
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

	// Maps a key; skips keys that don't exist (e.g. wheel keys when Raw Input is unavailable).
	auto Map = [this](UInputAction* Action, const FKey& Key, bool bNegate, float DeadZone)
	{
		if (!Key.IsValid())
		{
			return;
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
	IA_NextBoat       = MakeAction(TEXT("IA_NextBoat"),       EInputActionValueType::Boolean);
	IA_PrevBoat       = MakeAction(TEXT("IA_PrevBoat"),       EInputActionValueType::Boolean);
	IA_ResetBoat      = MakeAction(TEXT("IA_ResetBoat"),      EInputActionValueType::Boolean);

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
	Map(IA_NextBoat, EKeys::E, false, 0.0f);
	Map(IA_PrevBoat, EKeys::Q, false, 0.0f);
	Map(IA_ResetBoat, EKeys::R, false, 0.0f);

	// Gamepad (Xbox / PlayStation)
	Map(IA_ThrottleAnalog, EKeys::Gamepad_RightTriggerAxis, false, 0.05f);
	Map(IA_ThrottleAnalog, EKeys::Gamepad_LeftTriggerAxis, true, 0.05f);
	Map(IA_SteerAnalog, EKeys::Gamepad_LeftX, false, 0.15f);
	Map(IA_LookStick, EKeys::Gamepad_Right2D, false, 0.2f);
	Map(IA_CycleCamera, EKeys::Gamepad_FaceButton_Top, false, 0.0f);
	Map(IA_NextBoat, EKeys::Gamepad_RightShoulder, false, 0.0f);
	Map(IA_PrevBoat, EKeys::Gamepad_LeftShoulder, false, 0.0f);
	Map(IA_ResetBoat, EKeys::Gamepad_Special_Left, false, 0.0f);

	// Steering wheel + pedals (Windows Raw Input plugin)
	Map(IA_SteerAnalog, FKey(WheelSteerAxis), bInvertWheelSteering, 0.0f);
	Map(IA_WheelThrottle, FKey(WheelThrottleAxis), false, 0.0f);
	Map(IA_WheelReverse, FKey(WheelReverseAxis), false, 0.0f);
	Map(IA_CycleCamera, FKey(WheelCameraButton), false, 0.0f);
	Map(IA_ResetBoat, FKey(WheelResetButton), false, 0.0f);
	Map(IA_PrevBoat, FKey(WheelPrevBoatButton), false, 0.0f);
	Map(IA_NextBoat, FKey(WheelNextBoatButton), false, 0.0f);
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
	EIC->BindAction(IA_NextBoat, ETriggerEvent::Started, this, &ABoatPawn::OnNextBoat);
	EIC->BindAction(IA_PrevBoat, ETriggerEvent::Started, this, &ABoatPawn::OnPrevBoat);
	EIC->BindAction(IA_ResetBoat, ETriggerEvent::Started, this, &ABoatPawn::OnResetBoat);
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
	const FVector2D Delta = V.Get<FVector2D>();
	LookYaw += Delta.X * 0.4f * LookSensitivity;
	LookPitch = FMath::Clamp(LookPitch + Delta.Y * 0.4f * LookSensitivity, -60.0f, 45.0f);
	TimeSinceLook = 0.0f;
}

void ABoatPawn::OnLookStick(const FInputActionValue& V)
{
	const FVector2D Stick = V.Get<FVector2D>();
	const float Dt = GetWorld() ? GetWorld()->GetDeltaSeconds() : 1.0f / 60.0f;
	LookYaw += Stick.X * 120.0f * LookSensitivity * Dt;
	LookPitch = FMath::Clamp(LookPitch + Stick.Y * 80.0f * LookSensitivity * Dt, -60.0f, 45.0f);
	TimeSinceLook = 0.0f;
}

void ABoatPawn::OnCycleCamera(const FInputActionValue& V)
{
	CameraMode = static_cast<EBoatCameraMode>((static_cast<uint8>(CameraMode) + 1) % 4);
	LookYaw = 0.0f;
	LookPitch = 0.0f;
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
	EngineLoad = 0.0f;
	RepThrottle = 0.0f;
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
	DOREPLIFETIME_CONDITION(ABoatPawn, RepThrottle, COND_SkipOwner);
	DOREPLIFETIME_CONDITION(ABoatPawn, RepSteer, COND_SkipOwner);
}

void ABoatPawn::ServerSendControls_Implementation(float InThrottle, float InSteer)
{
	RepThrottle = FMath::Clamp(InThrottle, -1.0f, 1.0f);
	RepSteer = FMath::Clamp(InSteer, -1.0f, 1.0f);
}

void ABoatPawn::ServerResetBoat_Implementation() { DoResetBoat(); }

void ABoatPawn::ServerSwitchBoat_Implementation(int32 Direction)
{
	PendingBoatSwitch = FMath::Clamp(Direction, -1, 1);
}

void ABoatPawn::OnRep_BoatIndex()
{
	SetBoatIndex(BoatIndex);
	if (HasActorBegunPlay())
	{
		ApplySpecToComponents();
		ApplyPhysicsSetup();
		ApplyLoadoutVisuals();
	}
}

void ABoatPawn::SetLoadout(const FBoatLoadout& InLoadout)
{
	Loadout = InLoadout;
	if (HasActorBegunPlay())
	{
		ApplyLoadoutVisuals();
	}
}

void ABoatPawn::OnRep_Loadout()
{
	ApplyLoadoutVisuals();
}

void ABoatPawn::ApplyLoadoutVisuals()
{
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

void ABoatPawn::ApplyPlayerOptions(const FPlayerOptions& Options)
{
	FovOffset = FMath::Clamp(Options.FieldOfView, 60.0f, 110.0f) - 80.0f;
	bInvertWheelPedals = Options.bInvertWheelPedals;
	bWheelPedalFullRange = Options.bWheelPedalFullRange;
	if (bInvertWheelSteering != Options.bInvertWheelSteering)
	{
		bInvertWheelSteering = Options.bInvertWheelSteering;
		// Steering inversion lives in the input mapping: rebuild it on the next input setup.
		if (MappingContext && IsLocallyControlled())
		{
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
