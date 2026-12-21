#pragma once

#include "CoreMinimal.h"

/** Overall layout of the boat above the waterline. */
enum class EHullStyle : uint8
{
	OpenBow,       // bowrider / runabout / jet boat: open cockpit and windshield
	Offshore,      // long, narrow, small cockpit, long engine hatch
	CenterConsole, // console with T-top
	DayCruiser,    // small cabin forward
	SportCruiser,  // cabin trunk + hardtop
	CabinCruiser,  // deckhouse with windows (optional flybridge)
	RIB            // inflatable tubes
};

enum class EDriveVisual : uint8
{
	Outboard,
	Sterndrive,
	Inboard,
	Jet
};

/** Material slots of the generated mesh. */
namespace BoatMeshSection
{
	enum Type : int32
	{
		Topsides = 0,  // hull sides (paint colour)
		Bottom,        // underwater hull
		Deck,
		Superstructure,
		Glass,
		Upholstery,
		Engine,        // engine cowlings (brand colour)
		Metal,         // drives, shafts, propellers
		Tubes,         // RIB tubes
		Accent,        // hull stripes
		Stitching,     // seat stitching
		Sticker,       // engine decals
		WheelRim,      // steering wheel rim
		Num
	};
}

struct FBoatMeshSection
{
	TArray<FVector> Vertices;
	TArray<int32> Triangles;
	TArray<FVector> Normals;
	TArray<FVector2D> UVs;
};

struct FBoatVisualParams
{
	float LengthCm = 700.0f;
	float BeamCm = 250.0f;
	float HeightCm = 130.0f; // keel to sheer at the transom
	float DeadriseDeg = 20.0f;
	EHullStyle Style = EHullStyle::OpenBow;
	EDriveVisual Drive = EDriveVisual::Sterndrive;
	int32 EngineCount = 1;
	float HPPerEngine = 300.0f;
	int32 PropBlades = 3;
	bool bDuoProp = false;
	bool bFlybridge = false;
	/** Cockpit range along the hull (0 = transom, 1 = bow). */
	float CockpitStart = 0.05f;
	float CockpitEnd = 0.6f;
	/** Hull stripes as (from, to) fractions of the topside height, 0 = chine, 1 = sheer. */
	TArray<FVector2D> Stripes;
	/** Stripes rise toward the bow. */
	bool bStripeSweep = false;

	int32 SeatStyle = 0;     // 0 bench, 1 bucket, 2 bolster
	int32 WheelStyle = 0;    // 0 stainless 5-spoke, 1 sport 3-spoke, 2 classic wood, 3 racing
	int32 CowlingStyle = 0;  // 0 boxy, 1 rounded, 2 tall sculpted, 3 low racing
	int32 StickerStyle = 1;  // 0 none, 1 side stripe, 2 bold wrap, 3 twin pinstripe
	float JackPlateCm = 0.0f;   // outboard lift
	float PropDiameterCm = 36.0f;
	float PropPitchIn = 19.0f;

	/** Reverse triangle winding if the mesh renders inside-out. */
	bool bFlipWinding = false;
};

/**
 * Builds the boat mesh in body-local space (cm): X forward, Y right, Z up, origin at the
 * centre of the physics box (keel at Z = -HeightCm/2 at the transom).
 * OutSections receives BoatMeshSection::Num entries.
 */
void BuildBoatGeometry(const FBoatVisualParams& Params, TArray<FBoatMeshSection>& OutSections);
