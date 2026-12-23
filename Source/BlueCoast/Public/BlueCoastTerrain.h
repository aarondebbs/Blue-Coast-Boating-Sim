#pragma once

#include "CoreMinimal.h"
#include "GameFramework/Actor.h"
#include "BlueCoastLocations.h"
#include "BlueCoastTerrain.generated.h"

class UStaticMesh;
class UStaticMeshComponent;
class UMaterialInterface;

/**
 * The 120 km land, built at runtime from the heightmap tiles in Data/World/tiles (Tools/World/generate_world.py):
 * no Landscape import needed. The tiles are decoded on a worker thread into one height grid; the land is cut into
 * ~1.9 km chunks, each meshed at three levels of detail that swap with the distance to the camera (built a few per
 * frame, nearest first). Also gives the sea-floor / land height anywhere (boats run aground on it) and builds simple
 * quays and piers at the ports, marinas, slipways and fuel docks.
 * Spawned automatically on every machine (not replicated).
 */
/** A place where a boat lies moored: the boat's bow (marina, bow-in) or stern (port, stern-to) sits at Anchor and the
 *  boat extends along Out; it must be at most MaxLengthCm long and MaxBeamCm wide to fit without touching anything. */
struct FHarbourBerth
{
	FVector Anchor = FVector::ZeroVector;
	FVector Out = FVector::ForwardVector;
	float MaxLengthCm = 900.0f;
	float MaxBeamCm = 340.0f;
	bool bSternTo = false;
};

/** Where a harbour's piers go, fitted to the real shoreline (FitHarbour): each pier is rooted at the water's edge on its own
 *  line and is only as long as the water allows; the spawn lies off the pier heads in deep, open water. */
struct FHarbourLayout
{
	FVector Edge = FVector::ZeroVector;   // nearest water that leads to open sea
	FVector Sea = FVector::ForwardVector; // out of the harbour
	struct FPier { float Off = 0.0f; float Root = 0.0f; float Len = 0.0f; };   // across, along from Edge, length (cm)
	TArray<FPier> Piers;
	bool bHasSpawn = false;
	FVector Spawn = FVector::ZeroVector;
};

UCLASS()
class BLUECOAST_API ABlueCoastTerrain : public AActor
{
	GENERATED_BODY()

public:
	ABlueCoastTerrain();

	virtual void BeginPlay() override;
	virtual void EndPlay(const EEndPlayReason::Type Reason) override;
	virtual void Tick(float DeltaSeconds) override;

	/** The terrain in this world (nullptr if none). */
	static ABlueCoastTerrain* Get(const UWorld* World);
	/** Spawns one if the world has none. */
	static ABlueCoastTerrain* GetOrSpawn(UWorld* World);

	bool IsReady() const { return bGridReady; }
	bool ArePortsBuilt() const { return bPortsBuilt; }
	/** Harbour layout recorded while building the ports, for the harbour life (moored boats, lamps, gulls). */
	const TArray<FHarbourBerth>& GetBerths() const { return Berths; }
	const TArray<FVector>& GetLampSpots() const { return LampSpots; }       // foot of each quay lamp post (top of the deck)
	const TArray<FVector>& GetHarbourCentres() const { return HarbourCentres; }
	/** Start point off a built harbour's pier heads, facing out to sea (false until the ports are built, or none fits). */
	bool GetHarbourSpawn(const FString& LocationId, FVector& OutPos, float& OutYawDeg) const;
	/** Water at least this deep (cm below sea level) here; off the map counts as open sea. */
	bool IsWet(float X, float Y, float BelowCm = -50.0f) const;
	/** Land around the players built, ports and towns placed: the loading screen waits for this. */
	bool IsWorldReady() const { return bGridReady && Chunks.Num() > 0 && BuildQueue.Num() == 0 && (bPortsBuilt || !bHaveLocations); }
	/** 0..1 for the loading bar. */
	float GetLoadProgress() const
	{
		if (!bGridReady) { return 0.05f; }
		if (Chunks.Num() == 0) { return 0.4f; }
		const float Built = 1.0f - FMath::Clamp((float)BuildQueue.Num() / FMath::Max(Chunks.Num(), 1), 0.0f, 1.0f);
		return FMath::Clamp(0.45f + 0.45f * Built + (bPortsBuilt ? 0.1f : 0.0f), 0.0f, 1.0f);
	}
	/** Ground height (cm) at a world XY; false until loaded or outside the map. */
	bool GetHeightAt(double X, double Y, float& OutZ) const;

	/** Builds quays / piers for these locations once the heights are loaded. */
	void SetLocations(const TArray<FBlueCoastLocation>& InLocations);

	/** Heightmap tiles folder, relative to the project directory. */
	UPROPERTY(EditAnywhere, Category = "Terrain") FString TilesFolder = TEXT("Data/World/tiles");
	/** Optional material (vertex colour = ground colour). Falls back to /Game/World/M_Terrain, then an engine material. */
	UPROPERTY(EditAnywhere, Category = "Terrain") TObjectPtr<UMaterialInterface> TerrainMaterial;
	/** Distance (cm) under which a chunk uses full detail / medium detail. */
	UPROPERTY(EditAnywhere, Category = "Terrain") float Lod0Distance = 250000.0f;
	UPROPERTY(EditAnywhere, Category = "Terrain") float Lod1Distance = 1100000.0f;
	/** Mesh building budget per frame (ms). */
	UPROPERTY(EditAnywhere, Category = "Terrain") float BuildBudgetMs = 5.0f;
	bool bFirstBuildDone = false;   // until the first full set of land is built (behind the loading screen): bigger budget
	static bool HardwareRayTracingOn();

private:
	struct FChunk
	{
		int32 CX = 0, CY = 0;
		float MinZ = 0.0f, MaxZ = 0.0f;
		int32 WantLod = 2;
		int32 ShownLod = -1;
		UStaticMeshComponent* Comps[3] = { nullptr, nullptr, nullptr };
	};

	void StartLoading();
	UMaterialInterface* SurfaceMaterial(const FLinearColor& Color);
	UMaterialInterface* FacadeMaterial(const FLinearColor& Color);
	UStaticMeshComponent* AddBox(const FVector& Center, const FVector& SizeCm, const FRotator& Rot, UMaterialInterface* Mat);
	UStaticMeshComponent* AddShape(UStaticMesh* Mesh, const FVector& Center, const FVector& SizeCm, const FRotator& Rot, UMaterialInterface* Mat, bool bCollide);
	/** Seaward direction and the water's edge near a shore location. */
	bool FindShore(const FVector& Location, FVector& OutEdge, FVector& OutSea) const;
	/** Fits a harbour of the given type to the shoreline near Location (same rule as Tools/World/add_spawn_points.py). */
	bool FitHarbour(const FVector& Location, const FString& Type, FHarbourLayout& Out) const;
	/** Swim-zone buoys, harbour beacons, moorings, dive and speed-run buoys, lighthouses, beach umbrellas. */
	void BuildCoastDetail();
	/** Real buildings, churches, roads, rubble walls, bastions, piers and trees from Data/World/towns.bin (Overture Maps / OpenStreetMap). */
	void BuildTowns();
	class UHierarchicalInstancedStaticMeshComponent* AddInstancer(UStaticMesh* Mesh, UMaterialInterface* Mat, float CullCm, bool bShadows);
	void OnGridLoaded();
	UStaticMesh* BuildChunkMesh(const FChunk& C, int32 Lod) const;
	void UpdateLods();
	void BuildPorts();
	FVector CameraLocation() const;
	float GridZ(int32 I, int32 J) const; // cm
	/** Height (cm) at fractional grid coordinates: bicubic, plus fine land relief when bDetail. */
	float SmoothZ(double Fi, double Fj, bool bDetail) const;
	UMaterialInterface* ResolveMaterial();

	// height grid: N x N samples, CellCm apart, origin at (WorldMin, WorldMin); heights as 16-bit (Z_MIN..Z_MAX)
	TArray<uint16> Grid;
	int32 N = 0;
	double CellCm = 1488.096;
	double WorldMin = -2400000.0;
	float ZMinCm = -15000.0f;
	float ZRangeCm = 105000.0f;

	/** Worker-thread load state (decoded grid + per-chunk min/max), moved in on the game thread when done. */
	TSharedPtr<struct FBlueCoastTerrainLoad, ESPMode::ThreadSafe> LoadState;
	bool bGridReady = false;
	bool bPortsBuilt = false;
	TArray<FHarbourBerth> Berths;
	TArray<FVector> LampSpots;
	TArray<FVector> HarbourCentres;
	TMap<FString, FHarbourLayout> Layouts;

	TArray<FChunk> Chunks;
	TArray<int32> BuildQueue;
	float LodTimer = 0.0f;
	int32 ChunkCells = 128;

	TArray<FBlueCoastLocation> PendingLocations;
	bool bHaveLocations = false;

	UPROPERTY(Transient) TArray<TObjectPtr<UStaticMesh>> BuiltMeshes;
	UPROPERTY(Transient) TObjectPtr<UMaterialInterface> ResolvedMaterial;
	UPROPERTY(Transient) TObjectPtr<UStaticMesh> CubeMesh;
	UPROPERTY(Transient) TObjectPtr<UStaticMesh> SphereMesh;
	UPROPERTY(Transient) TObjectPtr<UStaticMesh> CylinderMesh;
	UPROPERTY(Transient) TObjectPtr<UStaticMesh> ConeMesh;
	UPROPERTY(Transient) TArray<TObjectPtr<class UHierarchicalInstancedStaticMeshComponent>> TownInstancers;
	UPROPERTY(Transient) TArray<TObjectPtr<UMaterialInterface>> PortMaterials;
};
