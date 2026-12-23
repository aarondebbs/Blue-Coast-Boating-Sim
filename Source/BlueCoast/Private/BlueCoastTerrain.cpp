#include "BlueCoastTerrain.h"
#include "BlueCoastHarbourLife.h"

#include "Async/Async.h"
#include "Components/SceneComponent.h"
#include "Components/StaticMeshComponent.h"
#include "Components/HierarchicalInstancedStaticMeshComponent.h"
#include "HAL/IConsoleManager.h"
#include "Engine/StaticMesh.h"
#include "Engine/World.h"
#include "EngineUtils.h"
#include "GameFramework/Pawn.h"
#include "GameFramework/PlayerController.h"
#include "Camera/PlayerCameraManager.h"
#include "IImageWrapper.h"
#include "LandscapeProxy.h"
#include "IImageWrapperModule.h"
#include "Materials/MaterialInstanceDynamic.h"
#include "Materials/MaterialInterface.h"
#include "MeshDescription.h"
#include "Misc/FileHelper.h"
#include "Misc/Paths.h"
#include "Modules/ModuleManager.h"
#include "StaticMeshAttributes.h"

DEFINE_LOG_CATEGORY_STATIC(LogBlueCoastTerrain, Log, All);

// Heightmap layout (Tools/World/build_malta.py): 4 x 4 tiles of 4033 px (shared edges) = 16129 px over 48 km,
// heights 16-bit from -150 m to +900 m. Tile file x{tx}_y{Yf}: column = world X index; rows run towards -Y and
// tile rows are numbered from the north (ty = 3 - Yf).
namespace BlueCoastTerrainLayout
{
	constexpr int32 Tiles = 4;
	constexpr int32 TilePx = 4033;
	constexpr int32 FullPx = Tiles * (TilePx - 1) + 1; // 16129
	constexpr int32 Step = 2;                          // grid keeps every 2nd pixel: 14.88 m
	constexpr double WorldSizeCm = 4800000.0; // 48 km: the Maltese islands (Tools/World/build_malta.py)
}

struct FBlueCoastTerrainLoad
{
	TArray<uint16> Grid;
	int32 N = 0;
	int32 ChunksPerSide = 0;
	TArray<uint16> ChunkMin, ChunkMax;
	FString Error;
	TAtomic<bool> bDone { false };
	TAtomic<bool> bCancel { false };
};

ABlueCoastTerrain::ABlueCoastTerrain()
{
	PrimaryActorTick.bCanEverTick = true;
	PrimaryActorTick.TickInterval = 0.0f;
	RootComponent = CreateDefaultSubobject<USceneComponent>(TEXT("Root"));
	RootComponent->SetMobility(EComponentMobility::Static);
	bReplicates = false;
	CubeMesh = LoadObject<UStaticMesh>(nullptr, TEXT("/Engine/BasicShapes/Cube.Cube"));
	SphereMesh = LoadObject<UStaticMesh>(nullptr, TEXT("/Engine/BasicShapes/Sphere.Sphere"));
	CylinderMesh = LoadObject<UStaticMesh>(nullptr, TEXT("/Engine/BasicShapes/Cylinder.Cylinder"));
	ConeMesh = LoadObject<UStaticMesh>(nullptr, TEXT("/Engine/BasicShapes/Cone.Cone"));
}

ABlueCoastTerrain* ABlueCoastTerrain::Get(const UWorld* World)
{
	if (!World)
	{
		return nullptr;
	}
	for (TActorIterator<ABlueCoastTerrain> It(const_cast<UWorld*>(World)); It; ++It)
	{
		return *It;
	}
	return nullptr;
}

ABlueCoastTerrain* ABlueCoastTerrain::GetOrSpawn(UWorld* World)
{
	if (ABlueCoastTerrain* T = Get(World))
	{
		return T;
	}
	if (!World)
	{
		return nullptr;
	}
	FActorSpawnParameters P;
	P.SpawnCollisionHandlingOverride = ESpawnActorCollisionHandlingMethod::AlwaysSpawn;
	return World->SpawnActor<ABlueCoastTerrain>(ABlueCoastTerrain::StaticClass(), FTransform::Identity, P);
}

void ABlueCoastTerrain::BeginPlay()
{
	Super::BeginPlay();
	const double Cells = (BlueCoastTerrainLayout::FullPx - 1) / BlueCoastTerrainLayout::Step;
	CellCm = BlueCoastTerrainLayout::WorldSizeCm / Cells;
	// An older manually imported Landscape would double (or misplace) the land: hide it and turn its collision off.
	int32 Hidden = 0;
	for (TActorIterator<ALandscapeProxy> It(GetWorld()); It; ++It)
	{
		It->SetActorHiddenInGame(true);
		It->SetActorEnableCollision(false);
		++Hidden;
	}
	if (Hidden > 0)
	{
		UE_LOG(LogBlueCoastTerrain, Log, TEXT("Terrain: hid %d old Landscape actor(s); the game builds its own land."), Hidden);
	}
	StartLoading();
}

void ABlueCoastTerrain::EndPlay(const EEndPlayReason::Type Reason)
{
	if (LoadState.IsValid())
	{
		LoadState->bCancel = true;
	}
	Super::EndPlay(Reason);
}

void ABlueCoastTerrain::StartLoading()
{
	FString Folder = FPaths::ProjectDir() / TilesFolder;
	if (!FPaths::DirectoryExists(Folder))
	{
		Folder = FPaths::ProjectContentDir() / TEXT("Data/World/tiles");
	}
	// The image module must be loaded on the game thread.
	IImageWrapperModule* ImageModule = &FModuleManager::LoadModuleChecked<IImageWrapperModule>(FName(TEXT("ImageWrapper")));
	LoadState = MakeShared<FBlueCoastTerrainLoad, ESPMode::ThreadSafe>();
	TSharedPtr<FBlueCoastTerrainLoad, ESPMode::ThreadSafe> State = LoadState;
	const int32 CellsPerChunk = ChunkCells;
	UE_LOG(LogBlueCoastTerrain, Log, TEXT("Loading terrain tiles from %s"), *Folder);

	Async(EAsyncExecution::Thread, [State, Folder, ImageModule, CellsPerChunk]()
	{
		using namespace BlueCoastTerrainLayout;
		const int32 NS = (FullPx - 1) / Step + 1; // 8065
		State->N = NS;
		State->Grid.SetNumZeroed(NS * NS);
		int32 Loaded = 0;
		for (int32 Tx = 0; Tx < Tiles && !State->bCancel; ++Tx)
		{
			for (int32 Yf = 0; Yf < Tiles && !State->bCancel; ++Yf)
			{
				const FString File = Folder / FString::Printf(TEXT("height_x%d_y%d.png"), Tx, Yf);
				TArray<uint8> Compressed;
				if (!FFileHelper::LoadFileToArray(Compressed, *File))
				{
					State->Error = FString::Printf(TEXT("missing %s"), *File);
					continue;
				}
				TSharedPtr<IImageWrapper> Wrapper = ImageModule->CreateImageWrapper(EImageFormat::PNG);
				TArray64<uint8> Raw;
				if (!Wrapper.IsValid() || !Wrapper->SetCompressed(Compressed.GetData(), Compressed.Num())
					|| !Wrapper->GetRaw(ERGBFormat::Gray, 16, Raw) || Wrapper->GetWidth() != TilePx || Wrapper->GetHeight() != TilePx)
				{
					State->Error = FString::Printf(TEXT("could not decode %s (expects %dx%d 16-bit grey)"), *File, TilePx, TilePx);
					continue;
				}
				const uint16* Px = reinterpret_cast<const uint16*>(Raw.GetData());
				const int32 Ty = Tiles - 1 - Yf;
				const int32 Gx0 = Tx * (TilePx - 1), Gy0 = Ty * (TilePx - 1);
				// every grid sample inside this tile (global pixel = Step x grid index)
				const int32 I0 = FMath::DivideAndRoundUp(Gx0, Step), I1 = (Gx0 + TilePx - 1) / Step;
				const int32 J0 = FMath::DivideAndRoundUp(Gy0, Step), J1 = (Gy0 + TilePx - 1) / Step;
				for (int32 J = J0; J <= J1; ++J)
				{
					const int32 Row = (TilePx - 1) - (J * Step - Gy0);
					for (int32 I = I0; I <= I1; ++I)
					{
						const int32 Col = I * Step - Gx0;
						State->Grid[J * NS + I] = Px[(int64)Row * TilePx + Col];
					}
				}
				++Loaded;
			}
		}
		// per-chunk height range (to skip open sea and place chunks)
		const int32 CPS = (NS - 1) / CellsPerChunk;
		State->ChunksPerSide = CPS;
		State->ChunkMin.SetNumZeroed(CPS * CPS);
		State->ChunkMax.SetNumZeroed(CPS * CPS);
		for (int32 Cy = 0; Cy < CPS && !State->bCancel; ++Cy)
		{
			for (int32 Cx = 0; Cx < CPS; ++Cx)
			{
				uint16 Lo = 65535, Hi = 0;
				for (int32 J = Cy * CellsPerChunk; J <= (Cy + 1) * CellsPerChunk; ++J)
				{
					for (int32 I = Cx * CellsPerChunk; I <= (Cx + 1) * CellsPerChunk; ++I)
					{
						const uint16 V = State->Grid[J * NS + I];
						Lo = FMath::Min(Lo, V);
						Hi = FMath::Max(Hi, V);
					}
				}
				State->ChunkMin[Cy * CPS + Cx] = Lo;
				State->ChunkMax[Cy * CPS + Cx] = Hi;
			}
		}
		if (Loaded == 0 && State->Error.IsEmpty())
		{
			State->Error = TEXT("no tiles loaded");
		}
		State->bDone = true;
	});
}

void ABlueCoastTerrain::OnGridLoaded()
{
	FBlueCoastTerrainLoad& S = *LoadState;
	if (!S.Error.IsEmpty())
	{
		UE_LOG(LogBlueCoastTerrain, Warning, TEXT("Terrain: %s"), *S.Error);
	}
	Grid = MoveTemp(S.Grid);
	N = S.N;
	bGridReady = N > 1 && Grid.Num() == N * N;
	if (!bGridReady)
	{
		UE_LOG(LogBlueCoastTerrain, Error, TEXT("Terrain: no height data - the world will be open sea. Check %s."), *TilesFolder);
		return;
	}

	uint16 GMin = 65535, GMax = 0;
	for (int32 k = 0; k < Grid.Num(); k += 997)
	{
		GMin = FMath::Min(GMin, Grid[k]);
		GMax = FMath::Max(GMax, Grid[k]);
	}
	UE_LOG(LogBlueCoastTerrain, Log, TEXT("Terrain loaded: %dx%d samples, %.0f m apart, heights %.0f .. %.0f m"),
		N, N, CellCm / 100.0, (ZMinCm + GMin / 65535.0f * ZRangeCm) / 100.0f, (ZMinCm + GMax / 65535.0f * ZRangeCm) / 100.0f);

	if (GetNetMode() != NM_DedicatedServer)
	{
		const int32 CPS = S.ChunksPerSide;
		const uint16 Keep = (uint16)FMath::Clamp((-4000.0f - ZMinCm) / ZRangeCm * 65535.0f, 0.0f, 65535.0f); // land + shallows above -40 m
		for (int32 Cy = 0; Cy < CPS; ++Cy)
		{
			for (int32 Cx = 0; Cx < CPS; ++Cx)
			{
				if (S.ChunkMax[Cy * CPS + Cx] < Keep)
				{
					continue; // open sea
				}
				FChunk C;
				C.CX = Cx;
				C.CY = Cy;
				C.MinZ = ZMinCm + S.ChunkMin[Cy * CPS + Cx] / 65535.0f * ZRangeCm;
				C.MaxZ = ZMinCm + S.ChunkMax[Cy * CPS + Cx] / 65535.0f * ZRangeCm;
				Chunks.Add(C);
			}
		}
		UE_LOG(LogBlueCoastTerrain, Log, TEXT("Terrain: %d land/shallow chunks of %.1f km"), Chunks.Num(), ChunkCells * CellCm / 100000.0);
		LodTimer = 0.0f;
		UpdateLods();
	}
	LoadState.Reset();
}

float ABlueCoastTerrain::GridZ(int32 I, int32 J) const
{
	I = FMath::Clamp(I, 0, N - 1);
	J = FMath::Clamp(J, 0, N - 1);
	return ZMinCm + Grid[J * N + I] / 65535.0f * ZRangeCm;
}

bool ABlueCoastTerrain::GetHeightAt(double X, double Y, float& OutZ) const
{
	if (!bGridReady)
	{
		return false;
	}
	const double Fx = (X - WorldMin) / CellCm;
	const double Fy = (Y - WorldMin) / CellCm;
	if (Fx < 0.0 || Fy < 0.0 || Fx > N - 1 || Fy > N - 1)
	{
		return false;
	}
	OutZ = SmoothZ(Fx, Fy, true); // the same surface the full-detail mesh shows
	return true;
}

UMaterialInterface* ABlueCoastTerrain::ResolveMaterial()
{
	if (!ResolvedMaterial)
	{
		ResolvedMaterial = TerrainMaterial;
		if (!ResolvedMaterial)
		{
			ResolvedMaterial = LoadObject<UMaterialInterface>(nullptr, TEXT("/Game/World/M_TerrainV2.M_TerrainV2"));
		}
		if (!ResolvedMaterial)
		{
			ResolvedMaterial = LoadObject<UMaterialInterface>(nullptr, TEXT("/Game/World/M_Terrain.M_Terrain"));
		}
		if (!ResolvedMaterial)
		{
			UE_LOG(LogBlueCoastTerrain, Warning, TEXT("Terrain: /Game/World/M_Terrain missing (run Tools/Unreal/setup_world.py); using an engine vertex-colour material."));
			ResolvedMaterial = LoadObject<UMaterialInterface>(nullptr, TEXT("/Engine/EngineDebugMaterials/VertexColorMaterial.VertexColorMaterial"));
		}
	}
	return ResolvedMaterial;
}

namespace
{
	FLinearColor GroundColour(float ZCm, float NormalZ, float Wobble, float Field = -1.0f)
	{
		const float H = ZCm / 100.0f; // m
		auto C = [](uint8 R, uint8 G, uint8 B) { return FLinearColor::FromSRGBColor(FColor(R, G, B)); };
		const FLinearColor SeaSand = C(150, 136, 100), Sand = C(214, 196, 150), Grass = C(78, 104, 46), DryGrass = C(128, 124, 70);
		const FLinearColor Forest = C(44, 66, 32), Rock = C(104, 98, 90), Snow = C(236, 238, 242);
		FLinearColor Col;
		if (H < -1.5f)
		{
			Col = FLinearColor::LerpUsingHSV(Sand, SeaSand, FMath::Clamp((-H - 1.5f) / 12.0f, 0.0f, 1.0f));
		}
		else if (H < 2.5f + Wobble * 1.5f)
		{
			Col = Sand;
		}
		else
		{
			const float Up = FMath::Clamp((H - 2.5f) / 10.0f, 0.0f, 1.0f);
			Col = FMath::Lerp(Sand, DryGrass, Up);
			Col = FMath::Lerp(Col, Grass, FMath::Clamp((H - 10.0f) / 30.0f, 0.0f, 1.0f));
			Col = FMath::Lerp(Col, Forest, FMath::Clamp((H - 60.0f) / 120.0f, 0.0f, 1.0f) * (0.6f + 0.4f * Wobble));
			Col = FMath::Lerp(Col, Rock, FMath::Clamp((H - 450.0f) / 200.0f, 0.0f, 1.0f));
			Col = FMath::Lerp(Col, Snow, FMath::Clamp((H - 760.0f) / 80.0f, 0.0f, 1.0f));
		}
		// Maltese countryside: small walled fields in a patchwork - red-brown terra rossa soil (ploughed), green crops,
		// pale dry stubble and grey-green garrigue scrub - on gentle ground above the shore (Field: 0..1 per field)
		if (Field >= 0.0f && H > 4.0f && NormalZ > 0.93f)
		{
			const FLinearColor Soil = C(146, 94, 60), Crop = C(98, 120, 54), Stubble = C(178, 162, 108), Scrub = C(116, 116, 82);
			const FLinearColor F = Field < 0.3f ? Soil : (Field < 0.55f ? Crop : (Field < 0.8f ? Stubble : Scrub));
			const float In = FMath::Clamp((H - 4.0f) / 6.0f, 0.0f, 1.0f) * FMath::Clamp((NormalZ - 0.93f) / 0.04f, 0.0f, 1.0f);
			Col = FMath::Lerp(Col, F, 0.75f * In);
		}
		// steep ground is bare rock (cliffs), on land and under water
		const float Steep = FMath::Clamp((0.86f - NormalZ) / 0.18f, 0.0f, 1.0f);
		return FMath::Lerp(Col, Rock, Steep);
	}
}

namespace
{
	float Hash01(int32 X, int32 Y, int32 Seed)
	{
		uint32 H = (uint32)X * 374761393u + (uint32)Y * 668265263u + (uint32)Seed * 2246822519u;
		H = (H ^ (H >> 13)) * 1274126177u;
		return (float)((H ^ (H >> 16)) & 0xFFFFFF) / (float)0xFFFFFF;
	}
	float ValueNoise(double X, double Y, int32 Seed)
	{
		const int32 X0 = FMath::FloorToInt(X), Y0 = FMath::FloorToInt(Y);
		const float Fx = (float)(X - X0), Fy = (float)(Y - Y0);
		const float Sx = Fx * Fx * (3.0f - 2.0f * Fx), Sy = Fy * Fy * (3.0f - 2.0f * Fy);
		const float A = FMath::Lerp(Hash01(X0, Y0, Seed), Hash01(X0 + 1, Y0, Seed), Sx);
		const float B = FMath::Lerp(Hash01(X0, Y0 + 1, Seed), Hash01(X0 + 1, Y0 + 1, Seed), Sx);
		return FMath::Lerp(A, B, Sy) * 2.0f - 1.0f;
	}
	float CatmullRom(float P0, float P1, float P2, float P3, float T)
	{
		return 0.5f * ((2.0f * P1) + (-P0 + P2) * T + (2.0f * P0 - 5.0f * P1 + 4.0f * P2 - P3) * T * T + (-P0 + 3.0f * P1 - 3.0f * P2 + P3) * T * T * T);
	}
}

float ABlueCoastTerrain::SmoothZ(double Fi, double Fj, bool bDetail) const
{
	// bicubic (Catmull-Rom) through the height samples: no faceting between them
	const int32 I = FMath::FloorToInt(Fi), J = FMath::FloorToInt(Fj);
	const float Tx = (float)(Fi - I), Ty = (float)(Fj - J);
	float Rows[4];
	for (int32 r = 0; r < 4; ++r)
	{
		const int32 Jr = J - 1 + r;
		Rows[r] = CatmullRom(GridZ(I - 1, Jr), GridZ(I, Jr), GridZ(I + 1, Jr), GridZ(I + 2, Jr), Tx);
	}
	float Z = CatmullRom(Rows[0], Rows[1], Rows[2], Rows[3], Ty);
	if (bDetail)
	{
		// fine relief on land (dunes, hummocks, rock steps), fading out at the waterline so beaches stay clean
		const double Xm = Fi * CellCm / 100.0, Ym = Fj * CellCm / 100.0; // metres
		const float Land = FMath::Clamp((Z - 150.0f) / 800.0f, 0.0f, 1.0f);
		if (Land > 0.0f)
		{
			const float Relief = 0.55f * ValueNoise(Xm / 28.0, Ym / 28.0, 11) + 0.3f * ValueNoise(Xm / 11.0, Ym / 11.0, 23) + 0.15f * ValueNoise(Xm / 4.5, Ym / 4.5, 37);
			const float Amp = 60.0f + 120.0f * FMath::Clamp((Z - 2000.0f) / 20000.0f, 0.0f, 1.0f); // rougher up high (cm)
			Z += Relief * Amp * Land;
		}
	}
	return Z;
}

UStaticMesh* ABlueCoastTerrain::BuildChunkMesh(const FChunk& Ch, int32 Lod) const
{
	const int32 Stride = Lod == 0 ? 1 : (Lod == 1 ? 4 : 16);
	// full detail: two vertices per height sample (7.4 m), smooth bicubic between samples plus fine dunes / rocks
	const int32 Sub = (Lod == 0 && CellCm > 1000.0) ? 2 : 1; // fine grids (Malta: 6 m) need no extra subdivision
	const double StepCells = (double)Stride / Sub;
	const int32 Q = ChunkCells * Sub / Stride; // quads per side
	const int32 I0 = Ch.CX * ChunkCells, J0 = Ch.CY * ChunkCells;
	const float SkirtCm = 2500.0f;

	FMeshDescription MD;
	FStaticMeshAttributes Attr(MD);
	Attr.Register();
	TVertexAttributesRef<FVector3f> Pos = Attr.GetVertexPositions();
	TVertexInstanceAttributesRef<FVector3f> Nrm = Attr.GetVertexInstanceNormals();
	TVertexInstanceAttributesRef<FVector3f> Tan = Attr.GetVertexInstanceTangents();
	TVertexInstanceAttributesRef<float> BSign = Attr.GetVertexInstanceBinormalSigns();
	TVertexInstanceAttributesRef<FVector4f> Col = Attr.GetVertexInstanceColors();
	TVertexInstanceAttributesRef<FVector2f> UVs = Attr.GetVertexInstanceUVs();
	const FPolygonGroupID PG = MD.CreatePolygonGroup();
	Attr.GetPolygonGroupMaterialSlotNames()[PG] = FName(TEXT("Terrain"));

	const int32 NV = (Q + 1) * (Q + 1);
	MD.ReserveNewVertices(NV + 4 * (Q + 1));
	MD.ReserveNewVertexInstances(NV + 4 * (Q + 1));
	MD.ReserveNewTriangles(2 * Q * Q + 8 * Q);

	TArray<FVertexInstanceID> Ids;
	Ids.SetNum(NV);
	const double Cell = CellCm;
	const bool bDetail = Lod == 0;
	const double Dn = StepCells * 0.5; // finite-difference step for the normal (grid cells)
	auto AddVertex = [&](int32 a, int32 b, float ZOffset) -> FVertexInstanceID
	{
		const double Fi = I0 + a * StepCells, Fj = J0 + b * StepCells;
		const int32 I = (int32)Fi, J = (int32)Fj;
		const float Z = SmoothZ(Fi, Fj, bDetail);
		const float Dzdx = (SmoothZ(Fi + Dn, Fj, bDetail) - SmoothZ(Fi - Dn, Fj, bDetail)) / (float)(2.0 * Dn * Cell);
		const float Dzdy = (SmoothZ(Fi, Fj + Dn, bDetail) - SmoothZ(Fi, Fj - Dn, bDetail)) / (float)(2.0 * Dn * Cell);
		const FVector3f Normal = FVector3f(-Dzdx, -Dzdy, 1.0f).GetSafeNormal();
		const FVertexID V = MD.CreateVertex();
		Pos[V] = FVector3f((float)(a * StepCells * Cell), (float)(b * StepCells * Cell), Z + ZOffset);
		const FVertexInstanceID VI = MD.CreateVertexInstance(V);
		Nrm[VI] = Normal;
		Tan[VI] = FVector3f(1.0f, 0.0f, Dzdx).GetSafeNormal();
		BSign[VI] = 1.0f;
		const float Wobble = 0.5f + 0.5f * FMath::Sin(I * 0.037f) * FMath::Cos(J * 0.041f);
		// field patchwork: fields of ~45 x 30 m, each its own crop
		const double Xm = Fi * Cell, Ym = Fj * Cell;
		const float Field = Hash01((int32)FMath::FloorToDouble(Xm / 4500.0), (int32)FMath::FloorToDouble(Ym / 3000.0), 17);
		const FLinearColor C = GroundColour(Z, Normal.Z, Wobble, Field);
		Col[VI] = FVector4f(C.R, C.G, C.B, 1.0f);
		UVs.Set(VI, 0, FVector2f((float)(Fi * Cell / 1000.0), (float)(Fj * Cell / 1000.0)));
		return VI;
	};

	for (int32 b = 0; b <= Q; ++b)
	{
		for (int32 a = 0; a <= Q; ++a)
		{
			Ids[b * (Q + 1) + a] = AddVertex(a, b, 0.0f);
		}
	}
	auto Tri = [&](FVertexInstanceID A, FVertexInstanceID B, FVertexInstanceID C)
	{
		FVertexInstanceID T3[3] = { A, B, C };
		MD.CreateTriangle(PG, MakeArrayView(T3, 3));
	};
	for (int32 b = 0; b < Q; ++b)
	{
		for (int32 a = 0; a < Q; ++a)
		{
			const FVertexInstanceID V00 = Ids[b * (Q + 1) + a], V10 = Ids[b * (Q + 1) + a + 1];
			const FVertexInstanceID V01 = Ids[(b + 1) * (Q + 1) + a], V11 = Ids[(b + 1) * (Q + 1) + a + 1];
			// Unreal's front face is clockwise seen from the front (normal = (C-A)x(B-A)): this order faces up.
			// The other order faced down, so the two-sided material lit the land from below - it rendered black.
			Tri(V00, V11, V10);
			Tri(V00, V01, V11);
		}
	}
	// skirts hanging under the four edges hide the cracks between neighbouring chunks at different detail
	auto Skirt = [&](int32 a0, int32 b0, int32 da, int32 db)
	{
		FVertexInstanceID PrevTop = Ids[b0 * (Q + 1) + a0];
		FVertexInstanceID PrevBot = AddVertex(a0, b0, -SkirtCm);
		for (int32 k = 1; k <= Q; ++k)
		{
			const int32 a = a0 + da * k, b = b0 + db * k;
			const FVertexInstanceID Top = Ids[b * (Q + 1) + a];
			const FVertexInstanceID Bot = AddVertex(a, b, -SkirtCm);
			Tri(PrevTop, Bot, PrevBot);
			Tri(PrevTop, Top, Bot);
			PrevTop = Top;
			PrevBot = Bot;
		}
	};
	Skirt(0, 0, 1, 0);
	Skirt(0, Q, 1, 0);
	Skirt(0, 0, 0, 1);
	Skirt(Q, 0, 0, 1);

	UStaticMesh* Mesh = NewObject<UStaticMesh>(const_cast<ABlueCoastTerrain*>(this));
	Mesh->GetStaticMaterials().Add(FStaticMaterial(ResolvedMaterial, FName(TEXT("Terrain"))));
	UStaticMesh::FBuildMeshDescriptionsParams Params;
	Params.bBuildSimpleCollision = false;
	Params.bFastBuild = true;
	TArray<const FMeshDescription*> Descs;
	Descs.Add(&MD);
	if (!Mesh->BuildFromMeshDescriptions(Descs, Params))
	{
		return nullptr;
	}
	return Mesh;
}

FVector ABlueCoastTerrain::CameraLocation() const
{
	if (UWorld* World = GetWorld())
	{
		if (APlayerController* PC = World->GetFirstPlayerController())
		{
			if (PC->PlayerCameraManager)
			{
				return PC->PlayerCameraManager->GetCameraLocation();
			}
			if (APawn* P = PC->GetPawn())
			{
				return P->GetActorLocation();
			}
		}
	}
	return FVector::ZeroVector;
}

void ABlueCoastTerrain::UpdateLods()
{
	const FVector Cam = CameraLocation();
	const double ChunkCm = ChunkCells * CellCm;
	BuildQueue.Reset();
	for (int32 k = 0; k < Chunks.Num(); ++k)
	{
		FChunk& C = Chunks[k];
		const FVector Center(WorldMin + (C.CX + 0.5) * ChunkCm, WorldMin + (C.CY + 0.5) * ChunkCm, 0.0);
		// distance to the chunk's nearest edge, not its centre
		const double Dx = FMath::Max(FMath::Abs(Cam.X - Center.X) - ChunkCm * 0.5, 0.0);
		const double Dy = FMath::Max(FMath::Abs(Cam.Y - Center.Y) - ChunkCm * 0.5, 0.0);
		const double D = FMath::Sqrt(Dx * Dx + Dy * Dy);
		C.WantLod = D < Lod0Distance ? 0 : (D < Lod1Distance ? 1 : 2);

		// free full-detail meshes far away (memory)
		if (C.WantLod == 2 && C.Comps[0])
		{
			UStaticMesh* M = C.Comps[0]->GetStaticMesh();
			C.Comps[0]->DestroyComponent();
			C.Comps[0] = nullptr;
			BuiltMeshes.Remove(M);
			if (C.ShownLod == 0)
			{
				C.ShownLod = -1;
			}
		}

		if (!C.Comps[C.WantLod])
		{
			BuildQueue.Add(k);
		}
		// show the wanted level if built, else the closest one that is
		int32 Show = -1;
		for (int32 Off = 0; Off < 3 && Show < 0; ++Off)
		{
			for (int32 L : { C.WantLod + Off, C.WantLod - Off })
			{
				if (L >= 0 && L < 3 && C.Comps[L])
				{
					Show = L;
					break;
				}
			}
		}
		if (Show != C.ShownLod)
		{
			for (int32 L = 0; L < 3; ++L)
			{
				if (C.Comps[L])
				{
					C.Comps[L]->SetVisibility(L == Show);
				}
			}
			C.ShownLod = Show;
		}
	}
	// nearest first; far (cheap) chunks interleave naturally since they are quick to build
	BuildQueue.Sort([this, Cam, ChunkCm](int32 A, int32 B)
	{
		auto Dist = [&](int32 k)
		{
			const FChunk& C = Chunks[k];
			return FVector2D(WorldMin + (C.CX + 0.5) * ChunkCm - Cam.X, WorldMin + (C.CY + 0.5) * ChunkCm - Cam.Y).SizeSquared();
		};
		return Dist(A) < Dist(B);
	});
}

void ABlueCoastTerrain::Tick(float DeltaSeconds)
{
	Super::Tick(DeltaSeconds);

	if (!bGridReady)
	{
		if (LoadState.IsValid() && LoadState->bDone)
		{
			OnGridLoaded();
		}
		return;
	}
	// built on every machine, dedicated servers included: piers, quays, harbour walls and moored boats block boats,
	// and the server simulates the boats
	if (!bPortsBuilt && bHaveLocations)
	{
		BuildPorts();
	}
	if (Chunks.Num() == 0)
	{
		return;
	}

	LodTimer -= DeltaSeconds;
	if (LodTimer <= 0.0f)
	{
		LodTimer = 0.3f;
		UpdateLods();
	}

	UMaterialInterface* Mat = ResolveMaterial();
	const double Start = FPlatformTime::Seconds();
	const double ChunkCm = ChunkCells * CellCm;
	// Behind the loading screen nobody sees the frame rate: build the first full set of land as fast as the CPU allows
	// (60 ms of every frame instead of 5), then drop back to the smooth in-game budget.
	if (!bFirstBuildDone && BuildQueue.Num() == 0 && (bPortsBuilt || !bHaveLocations))
	{
		bFirstBuildDone = true;
	}
	const double Budget = bFirstBuildDone ? BuildBudgetMs : FMath::Max(BuildBudgetMs, 60.0f);
	while (BuildQueue.Num() > 0 && (FPlatformTime::Seconds() - Start) * 1000.0 < Budget)
	{
		const int32 k = BuildQueue[0];
		BuildQueue.RemoveAt(0, 1, EAllowShrinking::No);
		FChunk& C = Chunks[k];
		const int32 Lod = C.WantLod;
		if (C.Comps[Lod])
		{
			continue;
		}
		UStaticMesh* Mesh = BuildChunkMesh(C, Lod);
		if (!Mesh)
		{
			continue;
		}
		BuiltMeshes.Add(Mesh);
		UStaticMeshComponent* Comp = NewObject<UStaticMeshComponent>(this);
		Comp->SetMobility(EComponentMobility::Static);
		Comp->SetupAttachment(RootComponent);
		Comp->SetRelativeLocation(FVector(WorldMin + C.CX * ChunkCm, WorldMin + C.CY * ChunkCm, 0.0));
		Comp->SetCollisionEnabled(ECollisionEnabled::NoCollision);
		Comp->SetStaticMesh(Mesh);
		Comp->SetMaterial(0, Mat);
		Comp->SetVisibility(false);
		Comp->RegisterComponent();
		AddInstanceComponent(Comp);
		C.Comps[Lod] = Comp;

		// swap to it now
		for (int32 L = 0; L < 3; ++L)
		{
			if (C.Comps[L])
			{
				C.Comps[L]->SetVisibility(L == Lod);
			}
		}
		C.ShownLod = Lod;
	}
}

void ABlueCoastTerrain::SetLocations(const TArray<FBlueCoastLocation>& InLocations)
{
	PendingLocations = InLocations;
	bHaveLocations = true;
	bPortsBuilt = false;
}

UMaterialInterface* ABlueCoastTerrain::FacadeMaterial(const FLinearColor& Color)
{
	// Limestone facades with windows and shutters (made by setup_world.py); plain colour if it isn't there yet
	if (UMaterialInterface* Base = LoadObject<UMaterialInterface>(nullptr, TEXT("/Game/World/M_Facade.M_Facade")))
	{
		UMaterialInstanceDynamic* MID = UMaterialInstanceDynamic::Create(Base, this);
		MID->SetVectorParameterValue(TEXT("Color"), Color);
		PortMaterials.Add(MID);
		return MID;
	}
	return SurfaceMaterial(Color);
}

UMaterialInterface* ABlueCoastTerrain::SurfaceMaterial(const FLinearColor& Color)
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
	MID->SetVectorParameterValue(TEXT("Color"), Color);
	MID->SetScalarParameterValue(TEXT("Roughness"), 0.85f);
	MID->SetScalarParameterValue(TEXT("Metallic"), 0.0f);
	MID->SetScalarParameterValue(TEXT("ClearCoat"), 0.0f);
	MID->SetScalarParameterValue(TEXT("Opacity"), 1.0f);
	PortMaterials.Add(MID);
	return MID;
}

UStaticMeshComponent* ABlueCoastTerrain::AddBox(const FVector& Center, const FVector& SizeCm, const FRotator& Rot, UMaterialInterface* Mat)
{
	return AddShape(CubeMesh, Center, SizeCm, Rot, Mat, true);
}

UStaticMeshComponent* ABlueCoastTerrain::AddShape(UStaticMesh* Mesh, const FVector& Center, const FVector& SizeCm, const FRotator& Rot, UMaterialInterface* Mat, bool bCollide)
{
	if (!Mesh)
	{
		return nullptr;
	}
	UStaticMeshComponent* Comp = NewObject<UStaticMeshComponent>(this);
	Comp->SetMobility(EComponentMobility::Static);
	Comp->SetupAttachment(RootComponent);
	Comp->SetRelativeLocationAndRotation(Center, Rot);
	Comp->SetRelativeScale3D(SizeCm / 100.0); // engine cube is 100 cm
	Comp->SetStaticMesh(Mesh); // engine basic shapes are 100 cm
	if (Mat)
	{
		Comp->SetMaterial(0, Mat);
	}
	Comp->SetCollisionProfileName(bCollide ? TEXT("BlockAll") : TEXT("NoCollision"));
	if (!bCollide)
	{
		Comp->SetCastShadow(Comp->Bounds.SphereRadius > 150.0f);
	}
	Comp->bVisibleInRayTracing = HardwareRayTracingOn();   // no ray-tracing copy of the island unless HW RT is on
	Comp->RegisterComponent();
	AddInstanceComponent(Comp);
	return Comp;
}

bool ABlueCoastTerrain::HardwareRayTracingOn()
{
	// Settings > Graphics > hardware ray tracing sets r.RayTracing.Enable; with it off, building ray-tracing geometry
	// for every land chunk and town instance only costs memory and load time (and shows a red memory warning)
	const IConsoleVariable* C = IConsoleManager::Get().FindConsoleVariable(TEXT("r.RayTracing.Enable"));
	return C && C->GetInt() != 0;
}

void ABlueCoastTerrain::BuildPorts()
{
	bPortsBuilt = true;
	UMaterialInterface* Wood = SurfaceMaterial(FLinearColor::FromSRGBColor(FColor(120, 88, 58)));
	UMaterialInterface* Concrete = SurfaceMaterial(FLinearColor::FromSRGBColor(FColor(168, 166, 160)));
	UMaterialInterface* Piling = SurfaceMaterial(FLinearColor::FromSRGBColor(FColor(70, 58, 46)));
	int32 Built = 0;
	for (const FBlueCoastLocation& L : PendingLocations)
	{
		const bool bPort = L.Type == TEXT("port");
		const bool bMarina = L.Type == TEXT("marina");
		const bool bFuel = L.Type == TEXT("fuel_dock");
		const bool bDine = L.Type == TEXT("dock_and_dine");
		const bool bSlip = L.Type == TEXT("slipway");
		if (!(bPort || bMarina || bFuel || bDine || bSlip))
		{
			continue;
		}
		FHarbourLayout HL;
		if (!FitHarbour(L.Location, L.Type, HL))
		{
			UE_LOG(LogBlueCoastTerrain, Warning, TEXT("Terrain: no open water near %s - nothing built there"), *L.Name);
			continue;
		}
		const FVector Sea = HL.Sea;
		const FVector Edge = FVector(HL.Edge.X, HL.Edge.Y, 0.0f);
		Layouts.Add(L.Id, HL);
		const FRotator Rot = Sea.Rotation();
		const FVector Side = FVector::CrossProduct(FVector::UpVector, Sea);
		const float Deck = 120.0f;

		if (bSlip)
		{
			// concrete ramp running down into the water
			AddBox(Edge + Sea * 500.0f + FVector(0, 0, -80.0f), FVector(3200.0f, 600.0f, 40.0f), FRotator(-7.0f, Rot.Yaw, 0.0f), Concrete);
			++Built;
			continue;
		}
		if (bPort)
		{
			// quay wall along the shore
			AddBox(Edge - Sea * 900.0f + FVector(0, 0, -250.0f + Deck * 0.5f), FVector(1800.0f, 9000.0f, 500.0f + Deck), Rot, Concrete);
		}
		float FarOff = 0.0f, FarLen = 0.0f;
		for (const FHarbourLayout::FPier& Pr : HL.Piers)
		{
			FarOff = FMath::Max(FarOff, FMath::Abs(Pr.Off));
			FarLen = FMath::Max(FarLen, Pr.Root + Pr.Len);
		}
		for (const FHarbourLayout::FPier& Pr : HL.Piers)
		{
			const float Len = Pr.Len;
			const float Off = Pr.Off;
			const FVector Root = Edge + Side * Off + Sea * (Pr.Root - 300.0f);   // 3 m onto the shore
			const FVector Mid = Root + Sea * (Len * 0.5f);
			AddBox(Mid + FVector(0, 0, Deck), FVector(Len, bPort ? 600.0f : 300.0f, 30.0f), Rot, bPort ? Concrete : Wood);
			// quay lamps every 20 m along the pier, alternating sides, on the deck's edge
			if (bPort || bMarina || bDine)
			{
				int32 n = 0;
				for (float s = 800.0f; s < Len - 300.0f; s += 2000.0f, ++n)
				{
					const float Half = bPort ? 300.0f : 150.0f;
					LampSpots.Add(Root + Sea * s + Side * ((n % 2 ? 1.0f : -1.0f) * (Half - 40.0f)) + FVector(0, 0, Deck + 15.0f));
				}
			}
			// ports: boats moored stern-to along both sides of each pier (the Mediterranean way). Slots 4.6 m apart;
			// the fairway between piers keeps ~7.8 m clear
			if (bPort)
			{
				for (float s = 1200.0f; s < Len - 900.0f; s += 460.0f)
				{
					for (int32 sd = -1; sd <= 1; sd += 2)
					{
						FHarbourBerth B;
						B.Anchor = Root + Sea * s + Side * (sd * 360.0f);   // 60 cm off the pier edge (fenders)
						B.Out = Side * (float)sd;
						B.MaxLengthCm = 1000.0f;
						B.MaxBeamCm = 400.0f;
						B.bSternTo = true;
						Berths.Add(B);
					}
				}
			}
			// pilings every 6 m down to the sea floor
			for (float s = 300.0f; s < Len; s += 600.0f)
			{
				for (int32 sd = -1; sd <= 1; sd += 2)
				{
					const FVector P = Root + Sea * s + Side * (sd * (bPort ? 280.0f : 140.0f));
					float Floor = -400.0f;
					GetHeightAt(P.X, P.Y, Floor);
					Floor = FMath::Min(Floor, -100.0f);
					const float Top = Deck + 60.0f;
					AddBox(FVector(P.X, P.Y, (Top + Floor) * 0.5f), FVector(35.0f, 35.0f, Top - Floor), FRotator::ZeroRotator, Piling);
				}
			}
			// marinas: finger pontoons for berths
			if (bMarina)
			{
				for (float s = 1500.0f; s < Len - 600.0f; s += 1100.0f)
				{
					for (int32 sd = -1; sd <= 1; sd += 2)
					{
						AddBox(Root + Sea * s + Side * (sd * 600.0f) + FVector(0, 0, 40.0f), FVector(100.0f, 900.0f, 25.0f), Rot, Wood);
						// berth between this finger and the next: 10 m wide less the fingers and fenders; bow 20 cm off the pier
						if (s + 1100.0f < Len - 600.0f)
						{
							FHarbourBerth B;
							B.Anchor = Root + Sea * (s + 550.0f) + Side * (sd * 170.0f);
							B.Out = Side * (float)sd;
							B.MaxLengthCm = 1000.0f;   // stern ends in the fairway, 3.5 m from the next pier's fingers
							B.MaxBeamCm = 380.0f;
							Berths.Add(B);
						}
					}
				}
			}
		}
		if (bPort || bMarina || bDine)
		{
			HarbourCentres.Add(Edge + Sea * (FarLen * 0.5f));
		}
		if (bPort || bMarina)
		{
			// the dockyard (press G nearby): a big boat shed on the hard, a travel-lift straddling its slip, a blue sign
			// beside the outermost pier, on dry land behind the shore (walk inland until the ground is above the sea)
			const FVector Beside = Edge + Side * (FarOff + 2500.0f);
			FVector Hard = Beside - Sea * 2600.0f;
			for (float Back = 1500.0f; Back <= 12000.0f; Back += 500.0f)
			{
				float Gz = 0.0f;
				const FVector P = Beside - Sea * Back;
				if (GetHeightAt(P.X, P.Y, Gz) && Gz > 80.0f)
				{
					Hard = P - Sea * 1500.0f;   // the shed's front door faces the water
					break;
				}
			}
			float Ground = 0.0f;
			GetHeightAt(Hard.X, Hard.Y, Ground);
			Ground = FMath::Max(Ground, 50.0f);
			UMaterialInterface* Shed = SurfaceMaterial(FLinearColor::FromSRGBColor(FColor(214, 218, 222)));
			UMaterialInterface* Blue = SurfaceMaterial(FLinearColor::FromSRGBColor(FColor(20, 70, 160)));
			UMaterialInterface* Steel = SurfaceMaterial(FLinearColor::FromSRGBColor(FColor(60, 64, 70)));
			AddBox(FVector(Hard.X, Hard.Y, Ground + 600.0f), FVector(3000.0f, 1800.0f, 1200.0f), Rot, Shed);             // shed
			AddBox(FVector(Hard.X, Hard.Y, Ground + 1260.0f), FVector(3100.0f, 1900.0f, 120.0f), Rot, Steel);            // roof
			AddBox(FVector(Hard.X, Hard.Y, Ground + 400.0f) + Sea * 1505.0f, FVector(10.0f, 1200.0f, 800.0f), Rot, Steel); // big door
			AddBox(FVector(Hard.X, Hard.Y, Ground + 1000.0f) + Sea * 1510.0f, FVector(10.0f, 1400.0f, 250.0f), Rot, Blue); // sign
			// travel-lift slip: two concrete runways into the water, the lift's blue portal frames over them
			const FVector Slip = Beside + Sea * 600.0f;
			for (int32 sd = -1; sd <= 1; sd += 2)
			{
				AddBox(Slip + Side * (sd * 450.0f) + FVector(0, 0, Deck * 0.5f - 100.0f), FVector(2400.0f, 250.0f, Deck + 200.0f), Rot, Concrete);
				for (int32 fr = -1; fr <= 1; fr += 2)
				{
					AddBox(Slip + Side * (sd * 450.0f) + Sea * (fr * 350.0f) + FVector(0, 0, Deck + 450.0f), FVector(40.0f, 40.0f, 900.0f), FRotator::ZeroRotator, Blue);
				}
			}
			for (int32 fr = -1; fr <= 1; fr += 2)
			{
				AddBox(Slip + Sea * (fr * 350.0f) + FVector(0, 0, Deck + 900.0f), FVector(50.0f, 980.0f, 60.0f), Rot, Blue);
			}
		}
		if (bFuel)
		{
			AddBox(Edge + Side * (HL.Piers.Num() ? HL.Piers[0].Off : 0.0f) + Sea * (FarLen - 300.0f) + Side * 300.0f + FVector(0, 0, Deck + 110.0f), FVector(120.0f, 120.0f, 200.0f), Rot, SurfaceMaterial(FLinearColor(0.7f, 0.08f, 0.05f)));
		}
		++Built;
	}
	UE_LOG(LogBlueCoastTerrain, Log, TEXT("Terrain: built quays/piers at %d locations"), Built);
	// moored boats (all machines: they block boats), quay lamps and gulls (players' machines only)
	if (UWorld* World = GetWorld())
	{
		FActorSpawnParameters P;
		P.Owner = this;
		P.SpawnCollisionHandlingOverride = ESpawnActorCollisionHandlingMethod::AlwaysSpawn;
		World->SpawnActor<ABlueCoastHarbourLife>(ABlueCoastHarbourLife::StaticClass(), FTransform::Identity, P);
	}
	BuildCoastDetail();
	BuildTowns();
}

static TAutoConsoleVariable<float> CVarTownCoastBand(TEXT("bc.TownCoastBandM"), 500.0f,
	TEXT("Town buildings, roads and trees are only built within this many metres of the sea (0 = everywhere). Next map load."), ECVF_Default);
static TAutoConsoleVariable<float> CVarTownDensity(TEXT("bc.TownDensity"), 1.0f,
	TEXT("Fraction of town buildings, trees and farmhouses built (0.1-1). Applies on the next map load."), ECVF_Default);
static TAutoConsoleVariable<float> CVarTownDrawKm(TEXT("bc.TownDrawDistanceKm"), 5.0f,
	TEXT("How far away buildings are drawn, in km (trees and roads: half of this)."), ECVF_Default);

UHierarchicalInstancedStaticMeshComponent* ABlueCoastTerrain::AddInstancer(UStaticMesh* Mesh, UMaterialInterface* Mat, float CullCm, bool bShadows)
{
	UHierarchicalInstancedStaticMeshComponent* H = NewObject<UHierarchicalInstancedStaticMeshComponent>(this);
	H->SetMobility(EComponentMobility::Static);
	H->SetupAttachment(RootComponent);
	H->SetStaticMesh(Mesh);
	H->SetMaterial(0, Mat);
	H->SetCollisionEnabled(ECollisionEnabled::NoCollision);
	H->SetCastShadow(bShadows);
	// small town pieces add nothing to the global distance field Lumen and the water use: keep it to the big shapes
	H->bAffectDistanceFieldLighting = bShadows;
	H->bAffectDynamicIndirectLighting = bShadows;
	H->SetEvaluateWorldPositionOffset(false);
	H->bVisibleInRayTracing = HardwareRayTracingOn();
	H->SetCullDistances(0, FMath::RoundToInt(CullCm));
	H->RegisterComponent();
	AddInstanceComponent(H);
	TownInstancers.Add(H);
	return H;
}

void ABlueCoastTerrain::BuildTowns()
{
	// Towns, roads, trees and farmhouses from Data/World/towns.bin (Tools/World/build_towns.py); heights from this terrain.
	TArray<uint8> Data;
	const FString A = FPaths::ProjectDir() / TEXT("Data/World/towns.bin");
	const FString B = FPaths::ProjectContentDir() / TEXT("Data/World/towns.bin");
	if (!FFileHelper::LoadFileToArray(Data, *A) && !FFileHelper::LoadFileToArray(Data, *B))
	{
		UE_LOG(LogBlueCoastTerrain, Warning, TEXT("Terrain: no towns.bin - run Tools/World/build_towns.py"));
		return;
	}
	constexpr int32 RecSize = 2 + 6 * 4;
	if (Data.Num() < 8 || FMemory::Memcmp(Data.GetData(), "BCT1", 4) != 0)
	{
		UE_LOG(LogBlueCoastTerrain, Warning, TEXT("Terrain: towns.bin has the wrong format"));
		return;
	}
	int32 Count = 0;
	FMemory::Memcpy(&Count, Data.GetData() + 4, 4);
	Count = FMath::Clamp(Count, 0, (Data.Num() - 8) / RecSize);

	const float Density = FMath::Clamp(CVarTownDensity.GetValueOnGameThread(), 0.05f, 1.0f);
	const float Far = FMath::Clamp(CVarTownDrawKm.GetValueOnGameThread(), 1.0f, 50.0f) * 100000.0f;
	// Maltese limestone in a few tones, green-painted wooden balconies are left to the textures later
	UMaterialInterface* Stone[4] = {
		FacadeMaterial(FLinearColor::FromSRGBColor(FColor(222, 199, 150))), FacadeMaterial(FLinearColor::FromSRGBColor(FColor(210, 184, 134))),
		FacadeMaterial(FLinearColor::FromSRGBColor(FColor(232, 214, 176))), FacadeMaterial(FLinearColor::FromSRGBColor(FColor(196, 170, 124))) };
	UHierarchicalInstancedStaticMeshComponent* Blocks[4];
	for (int32 k = 0; k < 4; ++k)
	{
		Blocks[k] = AddInstancer(CubeMesh, Stone[k], Far, true);
	}
	UHierarchicalInstancedStaticMeshComponent* Roof = AddInstancer(CubeMesh, SurfaceMaterial(FLinearColor::FromSRGBColor(FColor(185, 178, 165))), Far * 0.5f, false);
	// 267k road pieces and 88k trees: drawn nearer than buildings, trees without shadows (their many small shadows
	// were a large share of the virtual shadow map cost; the terrain and buildings still shade)
	UHierarchicalInstancedStaticMeshComponent* Road = AddInstancer(CubeMesh, SurfaceMaterial(FLinearColor::FromSRGBColor(FColor(58, 58, 60))), Far * 0.35f, false);
	UHierarchicalInstancedStaticMeshComponent* Trunk = AddInstancer(CylinderMesh, SurfaceMaterial(FLinearColor::FromSRGBColor(FColor(92, 72, 52))), Far * 0.25f, false);
	UHierarchicalInstancedStaticMeshComponent* Crown = AddInstancer(SphereMesh, SurfaceMaterial(FLinearColor::FromSRGBColor(FColor(70, 98, 48))), Far * 0.35f, false);
	UHierarchicalInstancedStaticMeshComponent* Pine = AddInstancer(ConeMesh, SurfaceMaterial(FLinearColor::FromSRGBColor(FColor(52, 84, 46))), Far * 0.35f, false);
	UHierarchicalInstancedStaticMeshComponent* Church = AddInstancer(CubeMesh, Stone[2], Far * 2.0f, true);
	UHierarchicalInstancedStaticMeshComponent* Dome = AddInstancer(SphereMesh, SurfaceMaterial(FLinearColor::FromSRGBColor(FColor(150, 40, 36))), Far * 2.0f, true);
	UHierarchicalInstancedStaticMeshComponent* Wall = AddInstancer(CubeMesh, SurfaceMaterial(FLinearColor::FromSRGBColor(FColor(176, 160, 126))), Far * 0.3f, false);
	UHierarchicalInstancedStaticMeshComponent* Bastion = AddInstancer(CubeMesh, SurfaceMaterial(FLinearColor::FromSRGBColor(FColor(214, 190, 140))), Far * 2.0f, true);
	UHierarchicalInstancedStaticMeshComponent* PierM = AddInstancer(CubeMesh, SurfaceMaterial(FLinearColor::FromSRGBColor(FColor(160, 158, 150))), Far, true);
	Bastion->SetCollisionEnabled(ECollisionEnabled::QueryAndPhysics); // boats hit the harbour walls and piers
	PierM->SetCollisionEnabled(ECollisionEnabled::QueryAndPhysics);
	Bastion->SetCollisionProfileName(TEXT("BlockAll"));
	PierM->SetCollisionProfileName(TEXT("BlockAll"));

	const float CoastBandCm = CVarTownCoastBand.GetValueOnGameThread() * 100.0f;
	auto NearSea = [this](float X, float Y, float R) -> bool
	{
		// sea (ground below sea level) within R in any of 8 directions, at R/2 and R
		for (int32 d = 0; d < 8; ++d)
		{
			const float A = d * PI / 4.0f;
			for (float F : { 0.5f, 1.0f })
			{
				float Z = 1.0f;
				if (GetHeightAt(X + FMath::Cos(A) * R * F, Y + FMath::Sin(A) * R * F, Z) && Z < 0.0f)
				{
					return true;
				}
			}
		}
		return false;
	};
	TArray<FTransform> T[16];
	auto Put = [&T](int32 Slot, const FVector& C, const FVector& S, float Yaw, float Pitch = 0.0f)
	{
		T[Slot].Add(FTransform(FRotator(Pitch, Yaw, 0.0f), C, S / 100.0));
	};
	FRandomStream Rng(77);
	int32 Made = 0;
	const uint8* P = Data.GetData() + 8;
	for (int32 i = 0; i < Count; ++i, P += RecSize)
	{
		const uint8 Type = P[0], Var = P[1];
		float F[6];
		FMemory::Memcpy(F, P + 2, sizeof(F));
		const float X = F[0], Y = F[1], Sx = F[2], Sy = F[3], Sz = F[4], Yaw = F[5];
		// real buildings, roads, churches, bastions and piers are always built; trees and field walls thin out with density
		if ((Type == 2 || Type == 5) && Rng.FRand() > Density)
		{
			continue;
		}
		// Only the coast is built up: houses, roads, trees and field walls inland (out of sight from the water) are
		// skipped - far fewer instances to draw, shadow and keep in memory. Churches, bastions and piers stay.
		if (CoastBandCm > 0.0f && (Type <= 2 || Type == 4 || Type == 5) && !NearSea(X, Y, CoastBandCm))
		{
			continue;
		}
		const FVector2D Ax(FMath::Cos(FMath::DegreesToRadians(Yaw)), FMath::Sin(FMath::DegreesToRadians(Yaw)));
		const FVector2D Ay(-Ax.Y, Ax.X);
		// lowest ground under the footprint, so nothing floats on a slope
		float Zmin = TNumericLimits<float>::Max(), Zmax = -TNumericLimits<float>::Max();
		for (int32 c = 0; c < 4; ++c)
		{
			const FVector2D Q = FVector2D(X, Y) + Ax * (Sx * 0.5f * ((c & 1) ? 1 : -1)) + Ay * (Sy * 0.5f * ((c & 2) ? 1 : -1));
			float Z = 0.0f;
			GetHeightAt(Q.X, Q.Y, Z);
			Zmin = FMath::Min(Zmin, Z);
			Zmax = FMath::Max(Zmax, Z);
		}
		if (Zmin < 20.0f && Type != 6 && Type != 7 && Type != 8)
		{
			continue; // in the water
		}
		switch (Type)
		{
		case 0: case 4:
		{
			const float Hgt = Sz + (Zmax - Zmin);
			Put(Var & 3, FVector(X, Y, Zmin + Hgt * 0.5f - 30.0f), FVector(Sx, Sy, Hgt), Yaw);
			if (Type == 0)
			{
				Put(4, FVector(X, Y, Zmin + Hgt - 30.0f + 45.0f), FVector(Sx * 0.98f, Sy * 0.98f, 90.0f), Yaw); // parapet / roof
			}
			break;
		}
		case 1:
		{
			// road segment along the ground: pitch from the height at its two ends
			float Z0 = 0.0f, Z1 = 0.0f;
			GetHeightAt(X - Ax.X * Sx * 0.5f, Y - Ax.Y * Sx * 0.5f, Z0);
			GetHeightAt(X + Ax.X * Sx * 0.5f, Y + Ax.Y * Sx * 0.5f, Z1);
			const float Pitch = FMath::RadiansToDegrees(FMath::Atan2(Z1 - Z0, Sx));
			// a deep slab (top 30 cm above the ground line) so humps in the ground don't poke through the tarmac
			Put(5, FVector(X, Y, (Z0 + Z1) * 0.5f + 30.0f - (Sz + 150.0f) * 0.5f), FVector(Sx, Sy, Sz + 150.0f), Yaw, Pitch);
			break;
		}
		case 2:
		{
			Put(6, FVector(X, Y, Zmin + Sz * 0.25f), FVector(Sx * 0.08f, Sy * 0.08f, Sz * 0.5f), Yaw);
			if (Var == 2)
			{
				Put(8, FVector(X, Y, Zmin + Sz * 0.7f), FVector(Sx, Sy, Sz * 0.7f), Yaw);
			}
			else
			{
				Put(7, FVector(X, Y, Zmin + Sz * 0.65f), FVector(Sx, Sy, Sz * 0.6f), Yaw);
			}
			break;
		}
		case 3:
		{
			// parish church: nave, dome on a drum, two bell towers at the front
			Put(9, FVector(X, Y, Zmin + Sz * 0.5f), FVector(Sx, Sy, Sz), Yaw);
			Put(9, FVector(X, Y, Zmin + Sz + 300.0f), FVector(Sy * 0.55f, Sy * 0.55f, 600.0f), Yaw);
			Put(10, FVector(X, Y, Zmin + Sz + 600.0f), FVector(Sy * 0.6f, Sy * 0.6f, Sy * 0.7f), Yaw);
			for (int32 sd = -1; sd <= 1; sd += 2)
			{
				const FVector2D Tw = FVector2D(X, Y) + Ax * (Sx * 0.5f - 300.0f) + Ay * (sd * (Sy * 0.5f - 250.0f));
				Put(9, FVector(Tw.X, Tw.Y, Zmin + Sz * 0.8f), FVector(500.0f, 500.0f, Sz * 1.6f), Yaw);
			}
			break;
		}
		case 5:
			// rubble (dry-stone) field wall following the ground
			Put(11, FVector(X, Y, Zmin + Sz * 0.5f - 20.0f + (Zmax - Zmin) * 0.5f), FVector(Sx, Sy, Sz + (Zmax - Zmin)), Yaw);
			break;
		case 6:
		{
			// bastion / city wall: from below the waterline or the foot of the slope up to Sz above the top
			const float Base = FMath::Max(FMath::Min(Zmin, 0.0f), -400.0f) - 100.0f;
			const float Top = FMath::Max(Zmax, 0.0f) + Sz;
			Put(12, FVector(X, Y, (Base + Top) * 0.5f), FVector(Sx, Sy, Top - Base), Yaw);
			break;
		}
		case 7:
		{
			// pier / breakwater / pontoon: deck just above the sea, reaching down to the bed
			const float Deck = Sz > 150.0f ? Sz : 110.0f;   // breakwaters stand several metres proud of the sea
			const float Bed = FMath::Clamp(Zmin, -1500.0f, 0.0f) - 50.0f;
			Put(13, FVector(X, Y, (Deck + Bed) * 0.5f), FVector(Sx, Sy, Deck - Bed), Yaw);
			break;
		}
		case 8:
		{
			// landmark part raised off the ground (arcade roofs, lighthouse lanterns, bridge decks): base Var metres above
			// the ground or sea, Sz thick
			const float Base = FMath::Max(Zmax, 0.0f) + Var * 100.0f;
			Put(12, FVector(X, Y, Base + Sz * 0.5f), FVector(Sx, Sy, Sz), Yaw);
			break;
		}
		default:
			continue;
		}
		++Made;
	}
	UHierarchicalInstancedStaticMeshComponent* Slots[14] = { Blocks[0], Blocks[1], Blocks[2], Blocks[3], Roof, Road, Trunk, Crown, Pine, Church, Dome, Wall, Bastion, PierM };
	int32 Instances = 0;
	for (int32 k = 0; k < 14; ++k)
	{
		if (Slots[k] && T[k].Num() > 0)
		{
			Slots[k]->AddInstances(T[k], false, true);
			Instances += T[k].Num();
		}
	}
	UE_LOG(LogBlueCoastTerrain, Log, TEXT("Terrain: towns built - %d objects, %d instances (density %.2f, draw %.0f km)"), Made, Instances, Density, Far / 100000.0f);
}

bool ABlueCoastTerrain::FindShore(const FVector& Location, FVector& OutEdge, FVector& OutSea) const
{
	FHarbourLayout HL;
	if (!FitHarbour(Location, TEXT("shore"), HL))
	{
		OutEdge = Location;
		OutSea = FVector::ForwardVector;
		return false;
	}
	OutEdge = FVector(HL.Edge.X, HL.Edge.Y, 0.0f);
	OutSea = HL.Sea;
	return true;
}

bool ABlueCoastTerrain::IsWet(float X, float Y, float BelowCm) const
{
	float Z = 0.0f;
	return !GetHeightAt(X, Y, Z) || Z < BelowCm;   // off the map is open sea
}

bool ABlueCoastTerrain::FitHarbour(const FVector& Location, const FString& Type, FHarbourLayout& Out) const
{
	const bool bPort = Type == TEXT("port"), bMarina = Type == TEXT("marina"), bDine = Type == TEXT("dock_and_dine");
	const float LenMax = bPort ? 16000.0f : (bMarina ? 12000.0f : (bDine ? 7000.0f : 5000.0f));
	const int32 NumPiers = bPort ? 3 : (bMarina ? 4 : 1);
	const float Spacing = bMarina ? 2600.0f : 3500.0f;
	const float HalfW = (bPort ? 300.0f : 150.0f) + 50.0f;   // deck half width and a little clear water
	const float X0 = Location.X, Y0 = Location.Y;
	auto Dir = [](int32 k, int32 n) { return FVector(FMath::Cos(2.0f * PI * k / n), FMath::Sin(2.0f * PI * k / n), 0.0f); };

	// 1. the nearest water that leads somewhere (150 m of open water in some direction), not a pond or a ditch
	auto OpenSea = [&](float Px, float Py)
	{
		for (int32 k = 0; k < 32; ++k)
		{
			const FVector D = Dir(k, 32);
			bool bAll = true;
			for (float s = 500.0f; s <= 15000.0f && bAll; s += 500.0f)
			{
				bAll = IsWet(Px + D.X * s, Py + D.Y * s);
			}
			if (bAll) { return true; }
		}
		return false;
	};
	bool bFound = IsWet(X0, Y0) && OpenSea(X0, Y0);
	FVector E(X0, Y0, 0.0f);
	for (float r = 500.0f; !bFound && r <= 80000.0f; r += 500.0f)
	{
		for (int32 k = 0; k < 64 && !bFound; ++k)
		{
			const FVector P = FVector(X0, Y0, 0.0f) + Dir(k, 64) * r;
			if (IsWet(P.X, P.Y) && OpenSea(P.X, P.Y))
			{
				E = P;
				bFound = true;
			}
		}
	}
	if (!bFound)
	{
		return false;
	}
	// 2. out to sea: the middle of the widest fan of directions with (nearly) the longest open water, to 400 m
	int32 Runs[64];
	int32 Top = 0;
	for (int32 k = 0; k < 64; ++k)
	{
		const FVector D = Dir(k, 64);
		int32 Run = 0;
		for (int32 s = 500; s <= 40000; s += 500)
		{
			if (!IsWet(E.X + D.X * s, E.Y + D.Y * s)) { break; }
			Run = s;
		}
		Runs[k] = Run;
		Top = FMath::Max(Top, Run);
	}
	int32 BestStart = 0, BestLen = 0;
	for (int32 k = 0; k < 64; ++k)
	{
		const bool bGood = Runs[k] >= 0.9f * Top;
		const bool bPrevGood = Runs[(k + 63) % 64] >= 0.9f * Top;
		if (!bGood || bPrevGood) { continue; }   // start of a block only
		int32 Len = 1;
		while (Len < 64 && Runs[(k + Len) % 64] >= 0.9f * Top) { ++Len; }
		if (Len > BestLen) { BestLen = Len; BestStart = k; }
	}
	if (BestLen == 0) { BestLen = 64; }   // open water all round
	const float A = 2.0f * PI * (BestStart + (BestLen - 1) * 0.5f) / 64.0f;
	const FVector Sea(FMath::Cos(A), FMath::Sin(A), 0.0f);
	const FVector Side = FVector::CrossProduct(FVector::UpVector, Sea);
	Out.Edge = E;
	Out.Sea = Sea;

	// 3. piers: each rooted at the shore on its own line, as long as the water allows (deck and 10 m past the head clear)
	auto Clear = [&](const FVector& B, float s)
	{
		for (const float o : { -HalfW, 0.0f, HalfW })
		{
			const FVector P = B + Sea * s + Side * o;
			if (!IsWet(P.X, P.Y)) { return false; }
		}
		return true;
	};
	auto Fit = [&](float Sp, TArray<FHarbourLayout::FPier>& Piers)
	{
		Piers.Reset();
		for (int32 p = 0; p < NumPiers; ++p)
		{
			static const float Shifts1[] = { 0.0f, 1000.0f, -1000.0f, 2000.0f, -2000.0f, 3000.0f, -3000.0f, 4000.0f, -4000.0f };
			const int32 NShift = NumPiers == 1 ? (int32)UE_ARRAY_COUNT(Shifts1) : 1;
			for (int32 si = 0; si < NShift; ++si)
			{
				const float Off = (p - (NumPiers - 1) * 0.5f) * Sp + Shifts1[si];
				const FVector B = E + Side * Off;
				bool bRoot = false;
				float Root = 0.0f;
				for (float s = -15000.0f; s <= 15000.0f; s += 250.0f)
				{
					if (Clear(B, s)) { Root = s; bRoot = true; break; }
				}
				if (!bRoot) { continue; }
				float L = 0.0f;
				for (float s = 0.0f; s <= LenMax + 1000.0f; s += 250.0f)
				{
					if (!Clear(B, Root + s)) { break; }
					L = s;
				}
				L = FMath::Min(L - 1000.0f, LenMax);
				if (L >= 4000.0f)
				{
					Piers.Add({ Off, Root, L });
					break;
				}
			}
		}
	};
	float BestTotal = 0.0f;
	for (const float F : { 1.0f, 0.85f, 0.7f })
	{
		TArray<FHarbourLayout::FPier> Try;
		Fit(Spacing * F, Try);
		float Total = 0.0f;
		for (const FHarbourLayout::FPier& Pr : Try) { Total += Pr.Len; }
		if (Total > BestTotal) { BestTotal = Total; Out.Piers = Try; }
	}
	// 4. spawn: off the pier heads, at least 2.5 m deep and clear for 15 m all round
	float Far = 2000.0f;
	for (const FHarbourLayout::FPier& Pr : Out.Piers) { Far = FMath::Max(Far, Pr.Root + Pr.Len); }
	for (float s = Far + 2500.0f; s <= Far + 30000.0f && !Out.bHasSpawn; s += 500.0f)
	{
		for (const float o : { 0.0f, 1500.0f, -1500.0f, 3000.0f, -3000.0f })
		{
			const FVector P = E + Sea * s + Side * o;
			bool bOk = IsWet(P.X, P.Y, -250.0f);
			for (int32 q = 0; q < 4 && bOk; ++q)
			{
				const FVector C = P + Dir(q, 4) * 1500.0f;
				bOk = IsWet(C.X, C.Y, -150.0f);
			}
			if (bOk)
			{
				Out.Spawn = FVector(P.X, P.Y, 0.0f);
				Out.bHasSpawn = true;
				break;
			}
		}
	}
	return true;
}

bool ABlueCoastTerrain::GetHarbourSpawn(const FString& LocationId, FVector& OutPos, float& OutYawDeg) const
{
	const FHarbourLayout* HL = Layouts.Find(LocationId);
	if (!bPortsBuilt || !HL || !HL->bHasSpawn)
	{
		return false;
	}
	OutPos = HL->Spawn;
	OutYawDeg = HL->Sea.Rotation().Yaw;
	return true;
}

void ABlueCoastTerrain::BuildCoastDetail()
{
	// Seamarks and beach life, laid out from the real places in world.json:
	//  - swim zones: a line of yellow buoys about 150-200 m off each beach (5 kn inside), with a marker buoy at each end,
	//  - harbour and marina entrances: red and green beacons (IALA region A: red on your left as you come in),
	//  - mooring buoys in bays and at raft-up spots, dive buoys over wrecks, start/finish buoys at speed runs,
	//  - lighthouse towers, and umbrellas / sun loungers on the beaches.
	UMaterialInterface* Yellow = SurfaceMaterial(FLinearColor(0.95f, 0.75f, 0.02f));
	UMaterialInterface* BuoyRed = SurfaceMaterial(FLinearColor(0.75f, 0.04f, 0.03f));
	UMaterialInterface* BuoyGreen = SurfaceMaterial(FLinearColor(0.02f, 0.45f, 0.12f));
	UMaterialInterface* White = SurfaceMaterial(FLinearColor(0.9f, 0.9f, 0.88f));
	UMaterialInterface* Orange = SurfaceMaterial(FLinearColor(0.95f, 0.35f, 0.02f));
	UMaterialInterface* Steel = SurfaceMaterial(FLinearColor(0.3f, 0.3f, 0.32f));
	UMaterialInterface* Canvas[] = { SurfaceMaterial(FLinearColor(0.9f, 0.2f, 0.1f)), SurfaceMaterial(FLinearColor(0.1f, 0.3f, 0.7f)),
		SurfaceMaterial(FLinearColor(0.95f, 0.9f, 0.8f)), SurfaceMaterial(FLinearColor(0.95f, 0.7f, 0.1f)) };
	FRandomStream Rng(1234);
	int32 Buoys = 0, Props = 0;
	auto Buoy = [&](const FVector& P, UMaterialInterface* M, float Size, bool bPole)
	{
		AddShape(SphereMesh, FVector(P.X, P.Y, Size * 0.15f), FVector(Size), FRotator::ZeroRotator, M, true);
		if (bPole)
		{
			AddShape(CylinderMesh, FVector(P.X, P.Y, Size * 0.6f), FVector(8.0f, 8.0f, Size * 0.9f), FRotator::ZeroRotator, M, false);
		}
		++Buoys;
	};
	for (const FBlueCoastLocation& L : PendingLocations)
	{
		FVector Edge, Sea;
		const bool bBeach = L.Type == TEXT("beach");
		const bool bHarbour = L.Type == TEXT("port") || L.Type == TEXT("marina");
		if (bBeach || bHarbour)
		{
			if (!FindShore(L.Location, Edge, Sea))
			{
				continue;
			}
		}
		const FVector Side = FVector::CrossProduct(FVector::UpVector, Sea);
		if (bBeach)
		{
			// swim zone: semicircle of yellow buoys, 25 m apart, about 170 m out; only where there is water
			const float R = 17000.0f;
			for (float A = -80.0f; A <= 80.0f; A += 8.0f)
			{
				const FVector Dir = Sea.RotateAngleAxis(A, FVector::UpVector);
				const FVector P = Edge + Dir * R * (0.75f + 0.25f * FMath::Cos(FMath::DegreesToRadians(A)));
				float Z;
				if (GetHeightAt(P.X, P.Y, Z) && Z < -80.0f)
				{
					Buoy(P, Yellow, FMath::Abs(A) >= 79.0f ? 90.0f : 45.0f, FMath::Abs(A) >= 79.0f);
				}
			}
			// moorings just outside the swim zone
			for (int32 k = 0; k < 6; ++k)
			{
				const FVector P = Edge + Sea * Rng.FRandRange(22000.0f, 32000.0f) + Side * Rng.FRandRange(-15000.0f, 15000.0f);
				float Z;
				if (GetHeightAt(P.X, P.Y, Z) && Z < -200.0f)
				{
					Buoy(P, White, 55.0f, false);
				}
			}
			// umbrellas and loungers on the sand (low, gentle land just behind the water's edge)
			for (int32 k = 0; k < 40; ++k)
			{
				const FVector P = Edge - Sea * Rng.FRandRange(800.0f, 4500.0f) + Side * Rng.FRandRange(-9000.0f, 9000.0f);
				float Z;
				if (!GetHeightAt(P.X, P.Y, Z) || Z < 30.0f || Z > 400.0f)
				{
					continue;
				}
				UMaterialInterface* C = Canvas[Rng.RandHelper(UE_ARRAY_COUNT(Canvas))];
				AddShape(CylinderMesh, FVector(P.X, P.Y, Z + 110.0f), FVector(5.0f, 5.0f, 220.0f), FRotator::ZeroRotator, White, false);
				AddShape(ConeMesh, FVector(P.X, P.Y, Z + 230.0f), FVector(230.0f, 230.0f, 45.0f), FRotator::ZeroRotator, C, false);
				for (int32 sd = -1; sd <= 1; sd += 2)
				{
					AddShape(CubeMesh, P + Side * (sd * 80.0f) + FVector(0, 0, Z + 25.0f - P.Z), FVector(190.0f, 60.0f, 12.0f), Sea.Rotation(), White, false);
				}
				++Props;
			}
		}
		if (bHarbour)
		{
			// entrance beacons 120-200 m out: red on the left and green on the right of a boat coming in (IALA region A)
			const float Out = L.Type == TEXT("port") ? 20000.0f : 12000.0f;
			const float Gap = L.Type == TEXT("port") ? 4500.0f : 2500.0f;
			const FVector In = -Sea;
			const FVector Left = -FVector::CrossProduct(FVector::UpVector, In); // UE: Up x Forward = right
			const FVector Mouth = Edge + Sea * Out;
			for (int32 sd = -1; sd <= 1; sd += 2)
			{
				const FVector P = Mouth + Left * (sd * Gap);
				float Z;
				if (GetHeightAt(P.X, P.Y, Z) && Z < -100.0f)
				{
					UMaterialInterface* M = sd > 0 ? BuoyRed : BuoyGreen;
					AddShape(CylinderMesh, FVector(P.X, P.Y, 120.0f), FVector(90.0f, 90.0f, 260.0f), FRotator::ZeroRotator, M, true);
					AddShape(sd > 0 ? CubeMesh : ConeMesh, FVector(P.X, P.Y, 300.0f), FVector(70.0f), FRotator::ZeroRotator, M, false);
					++Buoys;
				}
			}
			// moorings in the harbour approach
			for (int32 k = 0; k < 10; ++k)
			{
				const FVector P = Edge + Sea * Rng.FRandRange(4000.0f, 15000.0f) + Side * Rng.FRandRange(-8000.0f, 8000.0f);
				float Z;
				if (GetHeightAt(P.X, P.Y, Z) && Z < -200.0f)
				{
					Buoy(P, White, 55.0f, false);
				}
			}
		}
		if (L.Type == TEXT("hotspot_sandbar"))
		{
			for (int32 k = 0; k < 14; ++k)
			{
				const FVector P = L.Location + FVector(Rng.FRandRange(-12000.0f, 12000.0f), Rng.FRandRange(-12000.0f, 12000.0f), 0.0f);
				float Z;
				if (GetHeightAt(P.X, P.Y, Z) && Z < -150.0f)
				{
					Buoy(P, White, 55.0f, false);
				}
			}
		}
		if (L.Type == TEXT("wreck"))
		{
			Buoy(L.Location, BuoyRed, 70.0f, true);   // dive site buoy (red with a white band = dive flag colours)
			AddShape(CylinderMesh, FVector(L.Location.X, L.Location.Y, 60.0f), FVector(72.0f, 72.0f, 18.0f), FRotator::ZeroRotator, White, false);
		}
		if (L.Type == TEXT("hotspot_speed"))
		{
			for (int32 sd = -1; sd <= 1; sd += 2)
			{
				Buoy(L.Location + FVector(sd * 50000.0f, -2000.0f, 0.0f), Orange, 120.0f, true);
				Buoy(L.Location + FVector(sd * 50000.0f, 2000.0f, 0.0f), Orange, 120.0f, true);
			}
		}
		if (L.Type == TEXT("lighthouse"))
		{
			float Z = 0.0f;
			GetHeightAt(L.Location.X, L.Location.Y, Z);
			Z = FMath::Max(Z, 0.0f);
			AddShape(CylinderMesh, FVector(L.Location.X, L.Location.Y, Z + 900.0f), FVector(320.0f, 320.0f, 1800.0f), FRotator::ZeroRotator, White, true);
			AddShape(CylinderMesh, FVector(L.Location.X, L.Location.Y, Z + 1900.0f), FVector(260.0f, 260.0f, 250.0f), FRotator::ZeroRotator, Steel, false);
			AddShape(ConeMesh, FVector(L.Location.X, L.Location.Y, Z + 2130.0f), FVector(300.0f, 300.0f, 220.0f), FRotator::ZeroRotator, BuoyRed, false);
			++Props;
		}
	}
	UE_LOG(LogBlueCoastTerrain, Log, TEXT("Terrain: %d buoys and beacons, %d beach/lighthouse props"), Buoys, Props);
}
