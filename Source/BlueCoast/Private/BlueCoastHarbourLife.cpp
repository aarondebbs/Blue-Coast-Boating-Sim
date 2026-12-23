#include "BlueCoastHarbourLife.h"

#include "BlueCoastTerrain.h"
#include "BlueCoastLocations.h"
#include "BlueCoastGameState.h"
#include "BoatCatalog.h"
#include "BoatPawn.h"
#include "Camera/PlayerCameraManager.h"
#include "Components/BoxComponent.h"
#include "Components/PointLightComponent.h"
#include "Components/StaticMeshComponent.h"
#include "Engine/StaticMesh.h"
#include "Engine/World.h"
#include "EngineUtils.h"
#include "GameFramework/Pawn.h"
#include "GameFramework/PlayerController.h"
#include "Materials/MaterialInstanceDynamic.h"
#include "Materials/MaterialInterface.h"
#include "WaterBodyActor.h"
#include "WaterBodyComponent.h"

DEFINE_LOG_CATEGORY_STATIC(LogHarbourLife, Log, All);

namespace HarbourLife
{
	constexpr float MotionRangeCm = 50000.0f;     // moored boats ride the waves within 500 m of the camera
	constexpr float SmoothRangeCm = 15000.0f;     // ... and are moved every frame within 150 m (else 10 times a second)
	constexpr float BoatDrawCm = 200000.0f;       // drawn out to 2 km
	constexpr float GullRangeCm = 250000.0f;      // gulls fly (and are drawn) within 2.5 km of the camera
	constexpr float LampLightRangeCm = 60000.0f;  // the nearest lamps within 600 m cast real light at night
	constexpr int32 MaxLampLights = 12;
	constexpr int32 MaxMoored = 400;
	constexpr float SpawnClearCm = 6000.0f;       // no moored boat within 60 m of a place where players start
}

ABlueCoastHarbourLife::ABlueCoastHarbourLife()
{
	PrimaryActorTick.bCanEverTick = true;
	RootComponent = CreateDefaultSubobject<USceneComponent>(TEXT("Root"));
	RootComponent->SetMobility(EComponentMobility::Static);
	bReplicates = false;
}

UMaterialInterface* ABlueCoastHarbourLife::Colour(const FLinearColor& C, float Rough, float Metal)
{
	UMaterialInterface* Base = LoadObject<UMaterialInterface>(nullptr, TEXT("/Game/Boats/M_BlueCoastPBR.M_BlueCoastPBR"));
	if (!Base)
	{
		Base = LoadObject<UMaterialInterface>(nullptr, TEXT("/Engine/BasicShapes/BasicShapeMaterial.BasicShapeMaterial"));
	}
	if (!Base)
	{
		return nullptr;
	}
	UMaterialInstanceDynamic* MID = UMaterialInstanceDynamic::Create(Base, this);
	MID->SetVectorParameterValue(TEXT("Color"), C);
	MID->SetScalarParameterValue(TEXT("Roughness"), Rough);
	MID->SetScalarParameterValue(TEXT("Metallic"), Metal);
	MID->SetScalarParameterValue(TEXT("ClearCoat"), 0.0f);
	MID->SetScalarParameterValue(TEXT("Opacity"), 1.0f);
	Keep.Add(MID);
	return MID;
}

UStaticMeshComponent* ABlueCoastHarbourLife::NewMesh(UStaticMesh* Mesh, UMaterialInterface* Mat, bool bMovable)
{
	UStaticMeshComponent* C = NewObject<UStaticMeshComponent>(this);
	C->SetMobility(EComponentMobility::Movable);   // placed after registering, so never Static
	(void)bMovable;
	C->SetupAttachment(RootComponent);
	C->SetStaticMesh(Mesh);
	if (Mat)
	{
		C->SetMaterial(0, Mat);
	}
	C->SetCollisionEnabled(ECollisionEnabled::NoCollision);
	C->SetGenerateOverlapEvents(false);
	C->RegisterComponent();
	AddInstanceComponent(C);
	Keep.Add(C);
	return C;
}

float ABlueCoastHarbourLife::WaterZ(const FVector& P) const
{
	if (const UWaterBodyComponent* W = Water.Get())
	{
		const FWaterBodyQueryResult R = W->QueryWaterInfoClosestToWorldLocation(P, EWaterBodyQueryFlags::ComputeLocation | EWaterBodyQueryFlags::IncludeWaves);
		return R.GetWaterSurfaceLocation().Z;
	}
	return ABoatPawn::DefaultSeaLevelZ();
}

float ABlueCoastHarbourLife::CalmWaterZ(const FVector& P) const
{
	if (const UWaterBodyComponent* W = Water.Get())
	{
		const FWaterBodyQueryResult R = W->QueryWaterInfoClosestToWorldLocation(P, EWaterBodyQueryFlags::ComputeLocation);   // no waves
		return R.GetWaterSurfaceLocation().Z;
	}
	return ABoatPawn::DefaultSeaLevelZ();
}

bool ABlueCoastHarbourLife::IsNearMooring(const UWorld* World, const FVector& Where, float RadiusCm)
{
	const ABlueCoastTerrain* T = ABlueCoastTerrain::Get(World);
	if (!T)
	{
		return false;
	}
	for (const FHarbourBerth& B : T->GetBerths())
	{
		const FVector Mid = B.Anchor + B.Out * (B.MaxLengthCm * 0.5f);
		if (FVector::Dist2D(Mid, Where) < RadiusCm + B.MaxLengthCm * 0.5f + 200.0f)
		{
			return true;
		}
	}
	return false;
}

void ABlueCoastHarbourLife::Build()
{
	bBuilt = true;
	UWorld* World = GetWorld();
	ABlueCoastTerrain* Terrain = ABlueCoastTerrain::Get(World);
	if (!World || !Terrain)
	{
		return;
	}
	for (TActorIterator<AWaterBody> It(World); It; ++It)
	{
		if (UWaterBodyComponent* C = It->GetWaterBodyComponent())
		{
			if (C->GetWaterBodyType() == EWaterBodyType::Ocean || !Water.IsValid())
			{
				Water = C;
			}
		}
	}
	// where players start: keep those clear
	TArray<FVector> Starts;
	for (TActorIterator<ABlueCoastLocations> It(World); It; ++It)
	{
		for (const FBlueCoastLocation& L : It->GetLocations())
		{
			FVector HPos;
			float HYaw = 0.0f;
			if (Terrain->GetHarbourSpawn(L.Id, HPos, HYaw))
			{
				Starts.Add(HPos);
			}
			else if (L.bHasSpawn)
			{
				Starts.Add(L.Spawn);
			}
		}
	}
	// The server and every player's machine must place exactly the same boats (the server's boxes are what boats
	// collide with), so only fixed inputs decide: the berths, the catalog, the terrain and the start points.
	const bool bServerOnly = GetNetMode() == NM_DedicatedServer;

	// ---- moored boats
	struct FCand { const FBoatSpec* Spec; UStaticMesh* Mesh; };
	TArray<FCand> Cands;
	for (const FBoatSpec& S : UBoatCatalog::Boats())
	{
		if (S.MeshPath.IsEmpty() || S.LengthM > 10.0f || S.BeamM > 4.0f)
		{
			continue;
		}
		// the model is loaded only where it is drawn; the choice never depends on it
		Cands.Add({ &S, bServerOnly ? nullptr : LoadObject<UStaticMesh>(nullptr, *S.MeshPath) });
	}
	static const FLinearColor Gelcoat[] = {
		FLinearColor(0.85f, 0.86f, 0.86f), FLinearColor(0.85f, 0.86f, 0.86f), FLinearColor(0.85f, 0.86f, 0.86f),   // white
		FLinearColor(0.80f, 0.78f, 0.70f),   // ivory
		FLinearColor(0.0f, 0.09f, 0.35f),    // navy
		FLinearColor(0.32f, 0.34f, 0.36f),   // shark grey
		FLinearColor(0.02f, 0.02f, 0.025f),  // black
		FLinearColor(0.55f, 0.03f, 0.02f),   // red
		FLinearColor(0.05f, 0.25f, 0.45f) }; // steel blue
	static const TCHAR* Brands[] = { TEXT("Apex"), TEXT("Tidewell"), TEXT("Kaizen"), TEXT("Riptide"), TEXT("SouthernCross"), TEXT("Nordkraft"), TEXT("Velocita") };
	const float MeshYaw = ABoatPawn::DefaultMeshYaw();
	const TArray<FHarbourBerth>& Berths = Terrain->GetBerths();
	for (int32 bi = 0; bi < Berths.Num() && Cands.Num() > 0 && Moored.Num() < HarbourLife::MaxMoored; ++bi)
	{
		const FHarbourBerth& B = Berths[bi];
		FRandomStream Rng((int32)(GetTypeHash(FIntPoint(FMath::RoundToInt(B.Anchor.X), FMath::RoundToInt(B.Anchor.Y))) & 0x7fffffff));
		if (Rng.FRand() > (B.bSternTo ? 0.55f : 0.75f))
		{
			continue;   // an empty berth
		}
		// a boat that fits: up to 8 tries
		const FCand* Pick = nullptr;
		for (int32 t = 0; t < 8 && !Pick; ++t)
		{
			const FCand& C = Cands[Rng.RandRange(0, Cands.Num() - 1)];
			if (C.Spec->LengthM * 100.0f <= B.MaxLengthCm && C.Spec->BeamM * 100.0f <= B.MaxBeamCm)
			{
				Pick = &C;
			}
		}
		if (!Pick)
		{
			continue;
		}
		const FBoatSpec& S = *Pick->Spec;
		FMoored M;
		M.HalfLength = S.LengthM * 50.0f;
		M.HalfBeam = S.BeamM * 50.0f;
		M.KeelBelowWater = S.HullHeightM * 100.0f * ABoatPawn::DefaultDraftFraction();
		M.BoxHalfZ = S.HullHeightM * 50.0f;
		M.Centre = B.Anchor + B.Out * M.HalfLength;
		M.Centre.Z = 0.0f;
		// stern-to: the bow points out of the berth; bow-in: the bow points at the pontoon
		M.Yaw = (B.bSternTo ? B.Out : -B.Out).Rotation().Yaw;
		M.Phase = Rng.FRandRange(0.0f, 2.0f * PI);
		// enough water under the keel along the whole boat, and nothing (players, traffic) in the way
		bool bOk = true;
		for (const float k : { -1.0f, 0.0f, 1.0f })
		{
			float G = -10000.0f;
			const FVector P = M.Centre + B.Out * (k * M.HalfLength);
			if (Terrain->GetHeightAt(P.X, P.Y, G) && G > -(M.KeelBelowWater + 60.0f))
			{
				bOk = false;
			}
		}
		for (const FVector& St : Starts)
		{
			bOk &= FVector::Dist2D(St, M.Centre) > HarbourLife::SpawnClearCm;
		}
		if (!bOk)
		{
			continue;
		}
		M.Z = WaterZ(M.Centre);
		// solid: other boats bump into it rather than through it. Fixed at the calm sea level (the same on every
		// machine), from the keel to 50 cm above the deck so a wave never lets a hull slip over it
		const float CalmZ = CalmWaterZ(M.Centre);
		UBoxComponent* Box = NewObject<UBoxComponent>(this);
		Box->SetMobility(EComponentMobility::Movable);
		Box->SetupAttachment(RootComponent);
		Box->SetBoxExtent(FVector(M.HalfLength, M.HalfBeam, M.BoxHalfZ + 25.0f));
		Box->SetCollisionProfileName(TEXT("BlockAll"));
		Box->SetWorldLocationAndRotation(FVector(M.Centre.X, M.Centre.Y, CalmZ - M.KeelBelowWater + M.BoxHalfZ + 25.0f), FRotator(0.0f, M.Yaw, 0.0f));
		Box->RegisterComponent();
		AddInstanceComponent(Box);
		Keep.Add(Box);
		M.Box = Box;
		if (bServerOnly || !Pick->Mesh)
		{
			Moored.Add(M);   // collision only: nothing to draw here
			continue;
		}
		M.Mesh = NewMesh(Pick->Mesh, nullptr, true);
		M.Mesh->SetCastShadow(true);
		M.Mesh->SetCullDistance(HarbourLife::BoatDrawCm);
		M.Mesh->SetWorldLocationAndRotation(FVector(M.Centre.X, M.Centre.Y, M.Z - M.KeelBelowWater),
			FRotator(0.0f, M.Yaw + MeshYaw, 0.0f));
		FBoatLoadout Look;
		Look.HullColor = Gelcoat[Rng.RandRange(0, (int32)UE_ARRAY_COUNT(Gelcoat) - 1)];
		Look.AccentColor = Rng.FRand() < 0.5f ? FLinearColor(0.85f, 0.86f, 0.86f) : Gelcoat[Rng.RandRange(3, (int32)UE_ARRAY_COUNT(Gelcoat) - 1)];
		TArray<UStaticMeshComponent*> Parts;
		ABoatPawn::DressStaticBoat(M.Mesh, S, Look, Brands[Rng.RandRange(0, (int32)UE_ARRAY_COUNT(Brands) - 1)], this, Parts);
		for (UStaticMeshComponent* P : Parts)
		{
			P->SetCullDistance(HarbourLife::BoatDrawCm * 0.5f);
			Keep.Add(P);
		}
		Moored.Add(M);
	}

	if (bServerOnly)
	{
		UE_LOG(LogHarbourLife, Log, TEXT("Harbour life (server): %d moored boats for collision (%d berths)"), Moored.Num(), Berths.Num());
		return;
	}

	// ---- quay lamps: a dark pole with a lantern globe; the nearest light up at night
	UStaticMesh* Cyl = LoadObject<UStaticMesh>(nullptr, TEXT("/Engine/BasicShapes/Cylinder.Cylinder"));
	UStaticMesh* Sphere = LoadObject<UStaticMesh>(nullptr, TEXT("/Engine/BasicShapes/Sphere.Sphere"));
	UStaticMesh* Cube = LoadObject<UStaticMesh>(nullptr, TEXT("/Engine/BasicShapes/Cube.Cube"));
	UMaterialInterface* PoleM = Colour(FLinearColor(0.03f, 0.05f, 0.04f), 0.5f, 0.6f);   // dark green cast iron
	GlobeOff = Colour(FLinearColor(0.75f, 0.72f, 0.62f), 0.2f, 0.0f);
	if (UMaterialInterface* LampBase = LoadObject<UMaterialInterface>(nullptr, TEXT("/Game/World/M_Lamp.M_Lamp")))
	{
		UMaterialInstanceDynamic* MID = UMaterialInstanceDynamic::Create(LampBase, this);
		MID->SetVectorParameterValue(TEXT("Color"), FLinearColor(1.0f, 0.72f, 0.42f));
		MID->SetScalarParameterValue(TEXT("Intensity"), 40.0f);
		Keep.Add(MID);
		GlobeOn = MID;
	}
	else
	{
		GlobeOn = Colour(FLinearColor(1.0f, 0.85f, 0.6f), 0.1f, 0.0f);   // setup_world.py not run yet: no glow, only the light
	}
	if (Cyl && Sphere)
	{
		for (const FVector& Spot : Terrain->GetLampSpots())
		{
			UStaticMeshComponent* Pole = NewMesh(Cyl, PoleM, false);
			Pole->SetWorldLocation(Spot + FVector(0, 0, 200.0f));
			Pole->SetWorldScale3D(FVector(0.12f, 0.12f, 4.0f));
			Pole->SetCullDistance(150000.0f);
			FLamp L;
			L.Head = Spot + FVector(0, 0, 430.0f);
			L.Globe = NewMesh(Sphere, GlobeOff, false);
			L.Globe->SetWorldLocation(L.Head);
			L.Globe->SetWorldScale3D(FVector(0.35f));
			L.Globe->SetCastShadow(false);
			L.Globe->SetCullDistance(250000.0f);
			Lamps.Add(L);
		}
	}
	for (int32 i = 0; i < HarbourLife::MaxLampLights; ++i)
	{
		UPointLightComponent* P = NewObject<UPointLightComponent>(this);
		P->SetMobility(EComponentMobility::Movable);
		P->SetupAttachment(RootComponent);
		P->SetIntensityUnits(ELightUnits::Lumens);
		P->SetIntensity(2500.0f);
		P->SetAttenuationRadius(1800.0f);
		P->SetLightColor(FLinearColor(1.0f, 0.75f, 0.48f));
		P->SetCastShadows(false);
		P->SetVisibility(false);
		P->RegisterComponent();
		AddInstanceComponent(P);
		LampLights.Add(P);
	}

	// ---- gulls: a few over each harbour, high above the rooftops
	UMaterialInterface* White = Colour(FLinearColor(0.85f, 0.86f, 0.86f), 0.8f);
	UMaterialInterface* Grey = Colour(FLinearColor(0.42f, 0.45f, 0.48f), 0.8f);
	if (Sphere && Cube)
	{
		int32 h = 0;
		for (const FVector& C : Terrain->GetHarbourCentres())
		{
			FRandomStream Rng(9173 + 131 * h++);
			for (int32 g = 0; g < 5; ++g)
			{
				FGull G;
				G.Centre = C + FVector(Rng.FRandRange(-6000.0f, 6000.0f), Rng.FRandRange(-6000.0f, 6000.0f), 0.0f);
				G.Radius = Rng.FRandRange(3000.0f, 9000.0f);
				// clear of the land and the rooftops all round the circle (buildings stand up to ~40 m)
				float Top = 0.0f;
				for (int32 a = 0; a < 16; ++a)
				{
					float Gz = 0.0f;
					const FVector P = G.Centre + FVector(FMath::Cos(a * PI / 8.0f), FMath::Sin(a * PI / 8.0f), 0.0f) * G.Radius;
					if (Terrain->GetHeightAt(P.X, P.Y, Gz))
					{
						Top = FMath::Max(Top, Gz);
					}
				}
				G.Height = Top + Rng.FRandRange(4500.0f, 8000.0f);
				G.Speed = Rng.FRandRange(800.0f, 1100.0f) / G.Radius * (Rng.FRand() < 0.5f ? 1.0f : -1.0f);   // ~9-11 m/s
				G.Angle = Rng.FRandRange(0.0f, 2.0f * PI);
				G.FlapPhase = Rng.FRandRange(0.0f, 10.0f);
				G.Body = NewMesh(Sphere, White, true);
				G.Body->SetWorldScale3D(FVector(0.4f, 0.12f, 0.11f));
				G.Body->SetCastShadow(false);
				G.WingL = NewMesh(Cube, Grey, true);
				G.WingR = NewMesh(Cube, Grey, true);
				for (UStaticMeshComponent* W : { G.WingL.Get(), G.WingR.Get() })
				{
					W->SetWorldScale3D(FVector(0.16f, 0.55f, 0.012f));
					W->SetCastShadow(false);
				}
				Gulls.Add(G);
			}
		}
	}
	UE_LOG(LogHarbourLife, Log, TEXT("Harbour life: %d moored boats (%d berths), %d quay lamps, %d gulls"),
		Moored.Num(), Berths.Num(), Lamps.Num(), Gulls.Num());
}

void ABlueCoastHarbourLife::UpdateMoored(float Dt, const FVector& Cam)
{
	const float MeshYaw = ABoatPawn::DefaultMeshYaw();
	const float T = GetWorld()->GetTimeSeconds();
	const bool bSample = MotionTimer <= 0.0f;
	// a moored hull follows the waves with some lag (0.6 s); near boats move every frame, far ones every 0.1 s
	const float ANear = 1.0f - FMath::Exp(-Dt / 0.6f);
	const float AFar = 1.0f - FMath::Exp(-0.1f / 0.6f);
	for (FMoored& M : Moored)
	{
		const float D = FVector::Dist2D(M.Centre, Cam);
		if (D > HarbourLife::MotionRangeCm || !M.Mesh)
		{
			continue;
		}
		if (!bSample && D > HarbourLife::SmoothRangeCm)
		{
			continue;
		}
		const float A = D <= HarbourLife::SmoothRangeCm ? ANear : AFar;
		const FRotator Head(0.0f, M.Yaw, 0.0f);
		const FVector Fwd = Head.Vector();
		const FVector Right = FVector::CrossProduct(FVector::UpVector, Fwd);
		const float Bow = WaterZ(M.Centre + Fwd * M.HalfLength * 0.8f);
		const float Stern = WaterZ(M.Centre - Fwd * M.HalfLength * 0.8f);
		const float Stbd = WaterZ(M.Centre + Right * M.HalfBeam * 0.8f);
		const float Port = WaterZ(M.Centre - Right * M.HalfBeam * 0.8f);
		const float TZ = 0.25f * (Bow + Stern + Stbd + Port);
		// lines and fenders hold it: the hull follows the water's slope only partly, plus a slow roll at the berth
		const float TPitch = FMath::Clamp(FMath::RadiansToDegrees(FMath::Atan2(Bow - Stern, 1.6f * M.HalfLength)) * 0.7f, -6.0f, 6.0f);
		const float TRoll = FMath::Clamp(FMath::RadiansToDegrees(FMath::Atan2(Port - Stbd, 1.6f * M.HalfBeam)) * 0.7f, -8.0f, 8.0f)
			+ 0.8f * FMath::Sin(0.55f * T + M.Phase);
		M.Z += (TZ - M.Z) * A;
		M.Pitch += (TPitch - M.Pitch) * A;
		M.Roll += (TRoll - M.Roll) * A;
		const FQuat Q = FRotator(M.Pitch, M.Yaw, M.Roll).Quaternion() * FRotator(0.0f, MeshYaw, 0.0f).Quaternion();
		M.Mesh->SetWorldLocationAndRotation(FVector(M.Centre.X, M.Centre.Y, M.Z - M.KeelBelowWater), Q);
	}
}

void ABlueCoastHarbourLife::UpdateGulls(float Dt, const FVector& Cam)
{
	for (FGull& G : Gulls)
	{
		const bool bNear = FVector::Dist2D(G.Centre, Cam) < HarbourLife::GullRangeCm;
		if (G.Body->IsVisible() != bNear)
		{
			G.Body->SetVisibility(bNear);
			G.WingL->SetVisibility(bNear);
			G.WingR->SetVisibility(bNear);
		}
		if (!bNear)
		{
			continue;
		}
		G.Angle += G.Speed * Dt;
		G.FlapPhase += Dt;
		// flap in bursts (about 3 beats a second), then glide with the wings held slightly up
		const float Cycle = FMath::Fmod(G.FlapPhase, 7.0f);
		const bool bFlap = Cycle < 2.5f;
		const float Wing = bFlap ? 30.0f * FMath::Sin(2.0f * PI * 3.0f * G.FlapPhase) : 8.0f;
		const float Bob = 120.0f * FMath::Sin(0.4f * G.FlapPhase);
		const FVector P = G.Centre + FVector(FMath::Cos(G.Angle), FMath::Sin(G.Angle), 0.0f) * G.Radius + FVector(0, 0, G.Height + Bob);
		const float Heading = FMath::RadiansToDegrees(G.Angle) + (G.Speed > 0.0f ? 90.0f : -90.0f);
		const float Bank = G.Speed > 0.0f ? -14.0f : 14.0f;   // leaning into the turn
		const FRotator Rot(0.0f, Heading, Bank);
		G.Body->SetWorldLocationAndRotation(P, Rot);
		const FVector Right = Rot.Quaternion().GetRightVector();
		const FVector Up = Rot.Quaternion().GetUpVector();
		for (int32 s = -1; s <= 1; s += 2)
		{
			// each wing hinges at the shoulder: its centre sits half a span out along the raised direction
			const float Ang = FMath::DegreesToRadians(Wing) * 1.0f;
			const FVector Out = Right * (float)s * FMath::Cos(Ang) + Up * FMath::Sin(Ang);
			UStaticMeshComponent* W = s < 0 ? G.WingL.Get() : G.WingR.Get();
			W->SetWorldLocationAndRotation(P + Out * 30.0f, FRotator(0.0f, Heading, Bank - s * Wing));
		}
	}
}

void ABlueCoastHarbourLife::UpdateLamps(const FVector& Cam)
{
	float Hour = 14.0f;
	if (const ABlueCoastGameState* GS = GetWorld()->GetGameState<ABlueCoastGameState>())
	{
		Hour = GS->GetTimeOfDay();
	}
	const bool bNight = Hour < 6.5f || Hour > 19.5f;   // dusk to dawn
	if (bNight != bLampsOn)
	{
		bLampsOn = bNight;
		for (FLamp& L : Lamps)
		{
			L.Globe->SetMaterial(0, bNight ? GlobeOn.Get() : GlobeOff.Get());
		}
	}
	// the nearest lamps get the real lights
	TArray<int32> Order;
	if (bNight)
	{
		for (int32 i = 0; i < Lamps.Num(); ++i)
		{
			if (FVector::Dist(Lamps[i].Head, Cam) < HarbourLife::LampLightRangeCm)
			{
				Order.Add(i);
			}
		}
		Order.Sort([this, &Cam](int32 a, int32 b) { return FVector::DistSquared(Lamps[a].Head, Cam) < FVector::DistSquared(Lamps[b].Head, Cam); });
	}
	for (int32 k = 0; k < LampLights.Num(); ++k)
	{
		UPointLightComponent* P = LampLights[k];
		if (k < Order.Num())
		{
			P->SetWorldLocation(Lamps[Order[k]].Head - FVector(0, 0, 30.0f));
			P->SetVisibility(true);
		}
		else if (P->IsVisible())
		{
			P->SetVisibility(false);
		}
	}
}

void ABlueCoastHarbourLife::Tick(float DeltaSeconds)
{
	Super::Tick(DeltaSeconds);
	if (!bBuilt)
	{
		const ABlueCoastTerrain* T = ABlueCoastTerrain::Get(GetWorld());
		if (T && T->ArePortsBuilt())
		{
			Build();
		}
		return;
	}
	if (GetNetMode() == NM_DedicatedServer)
	{
		SetActorTickEnabled(false);   // the server's moored boats are fixed collision: nothing to update
		return;
	}
	FVector Cam = FVector::ZeroVector;
	if (const APlayerController* PC = GetWorld()->GetFirstPlayerController())
	{
		if (PC->PlayerCameraManager)
		{
			Cam = PC->PlayerCameraManager->GetCameraLocation();
		}
	}
	MotionTimer -= DeltaSeconds;
	UpdateMoored(DeltaSeconds, Cam);
	if (MotionTimer <= 0.0f)
	{
		MotionTimer = 0.1f;
	}
	UpdateGulls(DeltaSeconds, Cam);
	LampTimer -= DeltaSeconds;
	if (LampTimer <= 0.0f)
	{
		LampTimer = 0.5f;
		UpdateLamps(Cam);
	}
}
