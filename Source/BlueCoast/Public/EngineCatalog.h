#pragma once

#include "CoreMinimal.h"

enum class EEngineKind : uint8 { Outboard, Sterndrive, Inboard, Jet };

/** One engine model you can buy and fit in the garage (all brands fictional). Data comes from Data/catalog.json. */
struct FEngineModel
{
	const TCHAR* Id;
	const TCHAR* Brand;
	const TCHAR* Name;
	EEngineKind Kind;
	float HP;
	int32 Stroke;        // 2 or 4
	int32 Cylinders;
	const TCHAR* Layout; // I3, V6, V8 ...
	float WeightKg;
	float RatedRPM;
	float IdleRPM;
	float GearRatio;
	bool bSupercharged;
	bool bElectric;
	const TCHAR* Cowling;
};

namespace EngineCatalog
{
	BLUECOAST_API int32 Num();
	BLUECOAST_API const FEngineModel& Get(int32 Index);
	/** Index of the engine with this id, or INDEX_NONE. */
	BLUECOAST_API int32 Find(const FString& Id);
	/** Engine of this kind closest in power to Hp (used to pick a stock engine for a boat). */
	BLUECOAST_API int32 Closest(EEngineKind Kind, float Hp);
	/** Next/previous engine of the same kind (wraps), so the garage can step through outboards, sterndrives ... */
	BLUECOAST_API int32 Step(int32 Index, int32 Dir);
	/** Same power, next drive type (outboard -> sterndrive -> inboard -> jet). */
	BLUECOAST_API int32 StepKind(int32 Index, int32 Dir);
	BLUECOAST_API FString KindName(EEngineKind Kind);
	/** "V6 four-stroke, 225 hp, 230 kg" */
	BLUECOAST_API FString Summary(const FEngineModel& E);
}
