#include "BoatSprayComponent.h"

#include "BoatPawn.h"
#include "Components/InstancedStaticMeshComponent.h"
#include "Components/StaticMeshComponent.h"
#include "Engine/StaticMesh.h"
#include "Materials/MaterialInterface.h"
#include "UObject/ConstructorHelpers.h"

UBoatSprayComponent::UBoatSprayComponent()
{
	PrimaryComponentTick.bCanEverTick = true;
	PrimaryComponentTick.TickGroup = TG_PostPhysics;
}

void UBoatSprayComponent::BeginPlay()
{
	Super::BeginPlay();

	const ABoatPawn* Boat = Cast<ABoatPawn>(GetOwner());
	if (!Boat || Boat->IsShowroom() || GetNetMode() == NM_DedicatedServer)
	{
		SetComponentTickEnabled(false);
		return;
	}
	UStaticMesh* Sphere = LoadObject<UStaticMesh>(nullptr, TEXT("/Engine/BasicShapes/Sphere.Sphere"));
	UStaticMesh* Plane = LoadObject<UStaticMesh>(nullptr, TEXT("/Engine/BasicShapes/Plane.Plane"));
	UMaterialInterface* DropMat = LoadObject<UMaterialInterface>(nullptr, TEXT("/Game/FX/M_SprayDrop.M_SprayDrop"));
	UMaterialInterface* FoamMat = LoadObject<UMaterialInterface>(nullptr, TEXT("/Game/FX/M_SprayFoam.M_SprayFoam"));
	if (!Sphere || !Plane || !DropMat || !FoamMat)
	{
		UE_LOG(LogTemp, Warning, TEXT("Boat spray off: run Tools/Unreal/setup_world.py to create /Game/FX/M_SprayDrop and M_SprayFoam."));
		SetComponentTickEnabled(false);
		return;
	}

	// World-space instances: puffs stay where they were thrown, they don't move with the boat.
	auto MakeIsm = [this](const TCHAR* Name, UStaticMesh* Mesh, UMaterialInterface* Mat)
	{
		UInstancedStaticMeshComponent* C = NewObject<UInstancedStaticMeshComponent>(GetOwner(), Name);
		C->SetUsingAbsoluteLocation(true);
		C->SetUsingAbsoluteRotation(true);
		C->SetUsingAbsoluteScale(true);
		C->SetupAttachment(this);
		C->SetStaticMesh(Mesh);
		C->SetMaterial(0, Mat);
		C->SetCollisionEnabled(ECollisionEnabled::NoCollision);
		C->SetCastShadow(false);
		C->SetGenerateOverlapEvents(false);
		C->RegisterComponent();
		C->SetWorldTransform(FTransform::Identity);
		return C;
	};
	Puffs = MakeIsm(TEXT("SprayPuffs"), Sphere, DropMat);
	FoamPatches = MakeIsm(TEXT("SprayFoam"), Plane, FoamMat);

	Particles.SetNum(MaxParticles);
	const FTransform Hidden(FQuat::Identity, FVector(0, 0, -100000.0f), FVector::ZeroVector);
	Xforms.Init(Hidden, MaxParticles);
	FoamXforms.Init(Hidden, MaxParticles);
	Puffs->AddInstances(Xforms, false, true);
	FoamPatches->AddInstances(FoamXforms, false, true);
	bReady = true;
}

void UBoatSprayComponent::Emit(const FVector& Pos, const FVector& Vel, float Size, float Life, bool bFoam, float WaterZ)
{
	FParticle& P = Particles[NextSlot];
	NextSlot = (NextSlot + 1) % Particles.Num();
	P.P = Pos;
	P.V = Vel;
	P.Age = 0.0f;
	P.Life = Life;
	P.Size = Size;
	P.WaterZ = WaterZ;
	P.bFoam = bFoam;
}

void UBoatSprayComponent::EmitRate(float& Accum, float Rate, float Dt, TFunctionRef<void()> Fn)
{
	Accum += Rate * Dt * Intensity;
	int32 Guard = 0;
	while (Accum >= 1.0f && Guard++ < 64)
	{
		Accum -= 1.0f;
		Fn();
	}
	if (Guard >= 64)
	{
		Accum = 0.0f;
	}
}

void UBoatSprayComponent::TickComponent(float Dt, ELevelTick TickType, FActorComponentTickFunction* ThisTickFunction)
{
	Super::TickComponent(Dt, TickType, ThisTickFunction);
	ABoatPawn* Boat = Cast<ABoatPawn>(GetOwner());
	if (!bReady || !Boat || Dt <= 0.0f)
	{
		return;
	}
	Dt = FMath::Min(Dt, 0.05f);

	const FBoatSpec& S = Boat->GetSpec();
	const FTransform T = Boat->GetActorTransform();
	const FVector Loc = T.GetLocation();
	const FVector Fwd = T.GetUnitAxis(EAxis::X);
	const FVector Right = T.GetUnitAxis(EAxis::Y);
	const FVector Up(0, 0, 1);
	const FVector Vel = Boat->GetVelocity();
	const float SpeedMs = FVector::DotProduct(Vel, Fwd) / 100.0f;
	const float AbsSpeed = FMath::Abs(SpeedMs);
	const float Len = S.LengthM * 100.0f;
	const float Beam = S.BeamM * 100.0f;
	const float Plane = FMath::Clamp((AbsSpeed - 3.0f) / 9.0f, 0.0f, 1.0f); // 0 displacement .. 1 fully on plane
	const bool bDriving = Boat->GetEngineState() == EEngineState::Running && Boat->GetGear() != 0;
	const float Power = bDriving ? Boat->GetPower() : 0.0f;
	const float SizeScale = FMath::Clamp(S.LengthM / 7.0f, 0.6f, 2.5f);
	// Trim: 0 = in (bow down, more hull wet: spray further forward, wider wake), 1 = out (bow up, contact aft, narrow wake).
	const float TrimOut = FMath::Clamp(Boat->GetTrimPos(), 0.0f, 1.0f);
	const float TrimWet = FMath::Lerp(1.3f, 0.7f, TrimOut) ; // how much hull bites the water

	// --- bow spray: where the hull meets the water. It moves aft once the boat is on plane.
	{
		const float ContactX = Len * (0.32f - 0.28f * Plane - 0.12f * Plane * (TrimOut - 0.5f));
		const FVector BowPt = Loc + Fwd * ContactX;
		const float Wz = Boat->GetWaterHeightAt(BowPt);
		const float Rate = FMath::Pow(FMath::Clamp((AbsSpeed - 1.5f) / 10.0f, 0.0f, 1.0f), 1.3f) * 320.0f * SizeScale * FMath::Lerp(1.0f, TrimWet, Plane);
		EmitRate(BowAccum, Rate, Dt, [&]()
		{
			const float Side = FMath::RandBool() ? 1.0f : -1.0f;
			const FVector Pos = BowPt + Right * Side * Beam * FMath::FRandRange(0.38f, 0.5f) + Fwd * FMath::FRandRange(-0.08f, 0.08f) * Len;
			// spray leaves the hull as a thin sheet: it keeps only part of the boat's speed (it is water, not boat)
			const FVector V = Vel * 0.25f
				+ Right * Side * FMath::FRandRange(120.0f, 220.0f + AbsSpeed * 22.0f * TrimWet)
				+ Up * FMath::FRandRange(80.0f, 140.0f + AbsSpeed * 14.0f * (1.0f - 0.5f * Plane));
			Emit(FVector(Pos.X, Pos.Y, Wz + 5.0f), V, FMath::FRandRange(0.12f, 0.28f) * SizeScale * (0.7f + 0.6f * Plane), FMath::FRandRange(0.6f, 1.2f), false, Wz);
		});

		// --- slap: the bow falling into a wave throws a burst of white water out to the sides
		SlapCooldown -= Dt;
		const float KeelZ = BowPt.Z - S.HullHeightM * 50.0f;
		const float Gap = KeelZ - Wz; // > 0: bow out of the water
		const float FallSpeed = (PrevBowGap - Gap) / Dt;  // cm/s the bow is closing on the water
		if (PrevBowGap > 5.0f && Gap <= 5.0f && FallSpeed > 120.0f && SlapCooldown <= 0.0f)
		{
			SlapCooldown = 0.3f;
			const int32 N = FMath::Clamp(FMath::RoundToInt(FallSpeed / 12.0f * SizeScale * Intensity), 8, 60);
			for (int32 i = 0; i < N; ++i)
			{
				const float Side = (i % 2 == 0) ? 1.0f : -1.0f;
				const FVector Pos = BowPt + Right * Side * Beam * FMath::FRandRange(0.3f, 0.55f) - Fwd * FMath::FRandRange(0.0f, 0.25f) * Len;
				const FVector V = Vel * 0.4f + Right * Side * FMath::FRandRange(250.0f, 450.0f + FallSpeed * 0.4f) + Up * FMath::FRandRange(150.0f, 250.0f + FallSpeed * 0.5f);
				Emit(FVector(Pos.X, Pos.Y, Wz + 5.0f), V, FMath::FRandRange(0.18f, 0.4f) * SizeScale, FMath::FRandRange(0.8f, 1.4f), false, Wz);
			}
		}
		PrevBowGap = Gap;
	}

	// --- prop wash under power, rooster tail when trimmed up and fast
	const FVector Stern = Loc - Fwd * Len * 0.5f;
	const float SternWz = Boat->GetWaterHeightAt(Stern);
	if (Power > 0.03f)
	{
		const float Trim = FMath::Clamp(Boat->GetTrimPos(), 0.0f, 1.2f);
		const float Rooster = Plane * FMath::Clamp((Trim - 0.4f) / 0.6f, 0.0f, 1.0f) * Power;
		const float Rate = (60.0f + 200.0f * Power + 260.0f * Rooster) * SizeScale;
		const float Dir = Boat->GetGear() > 0 ? -1.0f : 1.0f; // wash goes aft in forward gear
		// from each propeller (outboards hang aft of the transom on a jack plate, twins sit apart); hull stern if none
		TArray<FVector> Hubs;
		Boat->GetPropHubs(Hubs);
		EmitRate(WashAccum, Rate, Dt, [&]()
		{
			const FVector Pos = Hubs.Num() > 0
				? Hubs[FMath::RandRange(0, Hubs.Num() - 1)] + Right * FMath::FRandRange(-12.0f, 12.0f) - Fwd * FMath::FRandRange(0.0f, 25.0f)
				: Stern + Right * FMath::FRandRange(-0.15f, 0.15f) * Beam;
			const FVector V = Vel * 0.3f
				+ Fwd * Dir * FMath::FRandRange(150.0f, 300.0f + 500.0f * Power)
				+ Right * FMath::FRandRange(-90.0f, 90.0f)
				+ Up * FMath::FRandRange(60.0f, 120.0f + 200.0f * Power + 900.0f * Rooster);
			Emit(FVector(Pos.X, Pos.Y, SternWz + 5.0f), V, FMath::FRandRange(0.15f, 0.3f) * SizeScale, FMath::FRandRange(0.5f, 1.0f + Rooster), false, SternWz);
		});
	}

	// --- wake: the two diverging arms of the V, laid from the chines and spreading outward. Their half-angle is the
	// Kelvin 19.5 deg at displacement speed and closes up as the boat goes faster (Rabaud & Moisy 2013:
	// tan a ~ 1 / (2 sqrt(2 pi) Fr), Fr = U / sqrt(g L)), so a planing boat leaves a narrow V.
	if (AbsSpeed > 1.0f)
	{
		const float Fr = AbsSpeed / FMath::Sqrt(9.81f * FMath::Max(S.LengthM, 2.0f));
		const float TanA = FMath::Min(FMath::Tan(FMath::DegreesToRadians(19.47f)), 1.0f / (2.0f * FMath::Sqrt(2.0f * PI) * FMath::Max(Fr, 0.05f)));
		const float Rate = FMath::Clamp(AbsSpeed * 5.0f, 6.0f, 90.0f) * SizeScale;
		EmitRate(FoamAccum, Rate, Dt, [&]()
		{
			const float Side = FMath::RandBool() ? 1.0f : -1.0f;
			const FVector Pos = Stern + Right * Side * Beam * 0.45f * FMath::Lerp(1.0f, TrimWet, Plane) + Fwd * FMath::FRandRange(-0.05f, 0.15f) * Len;
			// the arm's crest moves outward at U tan(a) relative to the water; foam rides it, then slows
			const FVector Drift = Right * Side * AbsSpeed * 100.0f * TanA * FMath::FRandRange(0.8f, 1.1f);
			const float Size = Beam / 100.0f * FMath::FRandRange(0.25f, 0.45f);
			Emit(FVector(Pos.X, Pos.Y, SternWz), Drift, Size, FMath::FRandRange(6.0f, 10.0f) * (0.6f + 0.4f * Plane), true, SternWz);
		});
		// --- prop wash: a white, churned band straight behind the drive, dense under power, spreading as it ages
		const float WashRate = (8.0f + 70.0f * Power) * FMath::Clamp(AbsSpeed / 4.0f, 0.3f, 1.0f) * SizeScale;
		EmitRate(WashFoamAccum, WashRate, Dt, [&]()
		{
			const FVector Pos = Stern + Right * FMath::FRandRange(-0.18f, 0.18f) * Beam - Fwd * FMath::FRandRange(0.0f, 0.15f) * Len;
			const float Size = Beam / 100.0f * FMath::FRandRange(0.3f, 0.55f) * (0.6f + 0.8f * Power);
			Emit(FVector(Pos.X, Pos.Y, SternWz), Right * FMath::FRandRange(-40.0f, 40.0f), Size, FMath::FRandRange(4.0f, 8.0f) * (0.5f + 0.5f * Power), true, SternWz);
		});
	}

	// --- tell-tale ("pee stream"): every running outboard squirts cooling water from the back of its lower cowl,
	// a thin jet that arcs down into the sea; it stops when the engine stops
	if (Boat->GetEngineState() == EEngineState::Running)
	{
		const float RpmK = FMath::Clamp(Boat->GetRPM() / 3000.0f, 0.4f, 1.6f);   // more pump flow with rpm
		for (const TObjectPtr<UStaticMeshComponent>& E : Boat->GetOutboardComps())
		{
			if (!E)
			{
				continue;
			}
			if (Boat->GetTrimAngleDeg() > 25.0f)
			{
				continue;   // tilted up: the water intake is out of the sea, the stream stops
			}
			// the user's motors carry the outlet as a socket (Tools/BoatFactory/export_outboards.py)
			const FVector Outlet = E->DoesSocketExist(TEXT("SOCKET_Telltale"))
				? E->GetSocketLocation(TEXT("SOCKET_Telltale")) - Right * 6.0f
				: E->GetComponentLocation() - Fwd * 34.0f + Up * 16.0f - Right * 9.0f;
			const float OutWz = Boat->GetWaterHeightAt(Outlet);
			EmitRate(TellAccum, 70.0f, Dt, [&]()
			{
				const FVector V = Vel - Fwd * FMath::FRandRange(260.0f, 320.0f) * FMath::Sqrt(RpmK) - Right * FMath::FRandRange(20.0f, 50.0f)
					+ Up * FMath::FRandRange(10.0f, 40.0f);
				Emit(Outlet + FMath::VRand() * 0.6f, V, FMath::FRandRange(0.018f, 0.03f), 1.2f, false, OutWz);
			});
		}
	}

	// --- simulate
	const int32 Num = Particles.Num();
	const int32 FoamSamples = FMath::Max(Num / 8, 1);
	for (int32 i = 0; i < Num; ++i)
	{
		FParticle& P = Particles[i];
		FTransform& X = P.bFoam ? FoamXforms[i] : Xforms[i];
		(P.bFoam ? Xforms[i] : FoamXforms[i]).SetScale3D(FVector::ZeroVector);
		if (P.Life <= 0.0f)
		{
			X.SetScale3D(FVector::ZeroVector);
			continue;
		}
		P.Age += Dt;
		const float A = P.Age / P.Life;
		if (A >= 1.0f)
		{
			P.Life = 0.0f;
			X.SetScale3D(FVector::ZeroVector);
			continue;
		}
		if (P.bFoam)
		{
			// Foam floats: drift sideways, follow the waves (sampled a few per frame), spread and fade.
			P.P += P.V * Dt;
			P.V *= FMath::Max(0.0f, 1.0f - 0.25f * Dt);   // wake arms keep spreading for several seconds
			const int32 First = FoamSampleCursor;
			if ((i - First + Num) % Num < FoamSamples)
			{
				P.WaterZ = Boat->GetWaterHeightAt(P.P);
			}
			P.P.Z = P.WaterZ + 3.0f;
			const float Spread = P.Size * (1.0f + 1.5f * A);
			const float Fade = 1.0f - A * A;
			X.SetLocation(P.P);
			X.SetScale3D(FVector(Spread * Fade * 1.6f, Spread * Fade * 1.6f, 1.0f)); // plane is 1 m: soft patch
		}
		else
		{
			// Droplets: gravity and air drag; gone once they fall back into the sea.
			P.V.Z -= 980.0f * Dt;
			P.V *= FMath::Max(0.0f, 1.0f - 0.7f * Dt);
			P.P += P.V * Dt;
			if (P.P.Z < P.WaterZ - 20.0f && P.V.Z < 0.0f)
			{
				P.Life = 0.0f;
				X.SetScale3D(FVector::ZeroVector);
				continue;
			}
			const float Grow = P.Size < 0.04f ? 1.0f : 1.0f + 1.2f * A;   // spray mists out as it flies (the tell-tale jet stays thin)
			const float Fade = A < 0.7f ? 1.0f : 1.0f - (A - 0.7f) / 0.3f;
			X.SetLocation(P.P);
			X.SetScale3D(FVector(P.Size * Grow * Fade));
		}
	}
	FoamSampleCursor = (FoamSampleCursor + FoamSamples) % Num;
	Puffs->BatchUpdateInstancesTransforms(0, Xforms, true, true, true);
	FoamPatches->BatchUpdateInstancesTransforms(0, FoamXforms, true, true, true);
}
