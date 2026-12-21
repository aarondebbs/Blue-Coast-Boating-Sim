#pragma once

#include "CoreMinimal.h"
#include "BoatCatalog.h"
#include "BlueCoastTypes.h"

/**
 * Turns a stock boat + a garage loadout into the boat you actually drive: custom length (the hull is scaled with
 * realistic proportions), engine count and power, and the propeller. Used by the boat physics and by the garage screen
 * (so the numbers shown there are the numbers you get on the water).
 *
 * Propeller model (what a real prop shop would tell you):
 *  - Prop "load" grows with diameter^3, pitch, blade count and cup. Too much load and the engine can't reach its rated rpm
 *    (over-propped: slow hole shot, low top speed). Too little and it hits the rev limiter early (under-propped).
 *  - Top speed can't exceed what the prop screws through the water: prop rpm x pitch, minus ~6-12% slip.
 *  - More blades and bigger diameter grip better (hole shot, less ventilation); fewer blades are slightly faster on top.
 */
/** A prop design family (mirrors Tools/Catalog PROP_FAMILIES). */
struct FPropFamily
{
	const TCHAR* Name;
	int32 Blades;        // per prop (pairs: front prop; the rear has one fewer)
	bool bCupped;
	float Accel;         // hole-shot multiplier
	float Top;           // top-end multiplier
	float VentResist;    // grip when the prop surfaces
	float Slip;          // typical slip at speed
	bool bSurfacing;     // cleaver / surface-piercing designs
	bool bPair;          // duoprop / twin-prop sterndrive legs
	const TCHAR* Use;
};

/** Prop material and finish. Material changes performance (flex, edge thickness); finish is the look. */
struct FPropFinish
{
	const TCHAR* Name;
	const TCHAR* Material;
	float Accel, Top, Flex;
	FLinearColor Color;
	float Metallic, Roughness;
};

struct FBoatTuning
{
	float ScaleL = 1.0f, ScaleB = 1.0f, ScaleH = 1.0f;
	float HpEach = 0.0f;
	int32 Engines = 1;
	float GearRatio = 1.85f;
	float PropDiameterIn = 15.0f;
	float PropPitchIn = 21.0f;
	int32 Blades = 3;
	bool bCupped = false;
	float JackPlateIn = 0.0f;
	/** Prop load relative to a perfectly matched prop (1 = ideal). */
	float PropLoad = 1.0f;
	/** Highest rpm the engine reaches at full throttle with this prop. */
	float WotRPM = 6000.0f;
	/** Low-speed thrust multiplier (hole shot). */
	float Grip = 1.0f;
	/** High-speed efficiency multiplier. */
	float TopEfficiency = 1.0f;
	/** Fraction of thrust kept when the prop surfaces. */
	float VentilationGrip = 0.1f;
	/** Speed the hull/power combination could reach with a perfect prop (knots). */
	float HullTopKnots = 40.0f;
	/** Speed the prop allows at WotRPM (knots). */
	float PropTopKnots = 40.0f;
	/** Rough capacity-plate rating (hp, all engines) for this hull at this length. */
	float PlateMaxHP = 300.0f;
	float RecommendedPitchIn = 21.0f;
	float RecommendedDiameterIn = 15.0f;
	int32 Family = 0;
	int32 Finish = 4;
	bool bPair = false;
	bool bSurfacing = false;
	float Slip = 0.08f;
	/** Fitted engine model (EngineCatalog index), INDEX_NONE for the stock or a custom-hp engine. */
	int32 EngineModel = INDEX_NONE;
	float RatedRPM = 6000.0f;

	float TopKnots() const { return FMath::Min(HullTopKnots, PropTopKnots); }
	bool IsOverPlate() const { return HpEach * Engines > PlateMaxHP * 1.001f; }
};

namespace BoatTuning
{
	/** Out: the spec to drive (scaled, re-powered). Base is the stock catalog boat. */
	BLUECOAST_API FBoatTuning Compute(const FBoatSpec& Base, const FBoatLoadout& Loadout, FBoatSpec& OutSpec);
	BLUECOAST_API int32 NumPropFamilies();
	BLUECOAST_API const FPropFamily& PropFamily(int32 Index);
	BLUECOAST_API int32 NumPropFinishes();
	BLUECOAST_API const FPropFinish& PropFinish(int32 Index);
	/** Antifouling bottom paints: name, colour, hull drag multiplier. */
	BLUECOAST_API int32 NumAntifouling();
	BLUECOAST_API int32 FindAntifouling(const FString& Id);
	BLUECOAST_API FString AntifoulingId(int32 Index);
	BLUECOAST_API FString AntifoulingName(int32 Index);
	BLUECOAST_API FLinearColor AntifoulingColor(int32 Index);
	BLUECOAST_API float AntifoulingDrag(int32 Index);
	/** One-line summary for the garage, e.g. "Est. 54 kn @ 5900 rpm - prop matched". */
	BLUECOAST_API FString Describe(const FBoatTuning& T);
	/** Standard jack plate settings (inches) the garage offers. */
	BLUECOAST_API const TArray<float>& JackPlateOptions();
	/** Factory lengths offered for a hull (metres), around its stock length. */
	BLUECOAST_API TArray<float> LengthOptions(float StockLengthM);
	/** Stock prop sizes for this setup: pairs of (diameter in, pitch in), sorted by pitch. */
	BLUECOAST_API TArray<FVector2f> PropSizes(const FBoatTuning& T);
	/** "14 1/4" */
	BLUECOAST_API FString Inches(float In);
}
