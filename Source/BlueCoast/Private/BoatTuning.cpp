#include "BoatTuning.h"
#include "EngineCatalog.h"

namespace
{
	constexpr float TuningKnotsToMps = 0.514444f;
	constexpr float InchToM = 0.0254f;

	const FPropFamily Families[] = {
		// name, blades, cup, accel, top, vent resist, slip, surfacing, pair, use
		{TEXT("Custom (choose blades and cup)"),   3, false, 1.00f, 1.00f, 0.05f, 0.10f, false, false, TEXT("your own combination")},
		{TEXT("Utility 3-blade"),                  3, false, 1.00f, 1.00f, 0.05f, 0.14f, false, false, TEXT("all-round starter prop")},
		{TEXT("Cruising 3-blade"),                 3, true,  1.02f, 1.02f, 0.10f, 0.12f, false, false, TEXT("cruisers and family boats")},
		{TEXT("Performance 3-blade high-rake"),    3, true,  1.00f, 1.06f, 0.25f, 0.10f, false, false, TEXT("bow lift, high engine height")},
		{TEXT("4-blade holeshot"),                 4, true,  1.12f, 0.97f, 0.20f, 0.11f, false, false, TEXT("heavy boats, grip in turns")},
		{TEXT("4-blade bass/bay"),                 4, true,  1.08f, 1.02f, 0.28f, 0.09f, false, false, TEXT("high-mounted engines, pad hulls")},
		{TEXT("5-blade cleaver"),                  5, true,  0.95f, 1.05f, 0.30f, 0.07f, true,  false, TEXT("offshore racing, surface-piercing")},
		{TEXT("5-blade offshore"),                 5, true,  1.08f, 1.00f, 0.30f, 0.08f, false, false, TEXT("quad/quint outboards, smooth")},
		{TEXT("Racing lab-finished 4-blade"),      4, true,  1.04f, 1.08f, 0.32f, 0.07f, false, false, TEXT("go-fast, hand-finished edges")},
		{TEXT("Chopper (2-blade cleaver)"),        2, true,  0.80f, 1.12f, 0.20f, 0.06f, true,  false, TEXT("drag racing, all top end")},
		{TEXT("Surface drive 6-blade"),            6, true,  0.92f, 1.10f, 0.40f, 0.05f, true,  false, TEXT("surface drives on racing cats")},
		{TEXT("Duoprop (counter-rotating pair)"),  4, true,  1.18f, 1.00f, 0.35f, 0.08f, false, true,  TEXT("sterndrive duoprop legs")},
		{TEXT("Bravo-style twin prop"),            4, true,  1.16f, 1.03f, 0.35f, 0.08f, false, true,  TEXT("high-power sterndrive twin props")},
		{TEXT("Kicker/small 3-blade"),             3, false, 1.00f, 1.00f, 0.05f, 0.16f, false, false, TEXT("2.5-30 hp tiller motors")},
		{TEXT("High-thrust 4-blade"),              4, false, 1.20f, 0.90f, 0.15f, 0.14f, false, false, TEXT("pontoons, workboats")},
		{TEXT("Weedless (swept)"),                 3, false, 0.95f, 0.95f, 0.05f, 0.16f, false, false, TEXT("shallow weedy water")},
	};
	const FPropFinish Finishes[] = {
		// name, material, accel, top, flex, colour, metallic, roughness
		{TEXT("Aluminium - painted black"),     TEXT("aluminium"), 1.00f, 1.00f, 0.12f, FLinearColor(0.015f, 0.015f, 0.017f), 0.3f, 0.35f},
		{TEXT("Aluminium - phantom grey"),      TEXT("aluminium"), 1.00f, 1.00f, 0.12f, FLinearColor(0.18f, 0.19f, 0.2f),    0.3f, 0.35f},
		{TEXT("Aluminium - gloss white"),       TEXT("aluminium"), 1.00f, 1.00f, 0.12f, FLinearColor(0.85f, 0.86f, 0.86f),   0.1f, 0.25f},
		{TEXT("Aluminium - bare satin"),        TEXT("aluminium"), 1.00f, 1.00f, 0.12f, FLinearColor(0.78f, 0.79f, 0.8f),    1.0f, 0.4f},
		{TEXT("Stainless - polished"),          TEXT("stainless"), 1.03f, 1.03f, 0.03f, FLinearColor(0.86f, 0.87f, 0.89f),   1.0f, 0.07f},
		{TEXT("Stainless - black PVD"),         TEXT("stainless"), 1.03f, 1.03f, 0.03f, FLinearColor(0.035f, 0.035f, 0.04f), 1.0f, 0.15f},
		{TEXT("Stainless - satin"),             TEXT("stainless"), 1.03f, 1.03f, 0.03f, FLinearColor(0.8f, 0.81f, 0.83f),    1.0f, 0.3f},
		{TEXT("Stainless - gold PVD"),          TEXT("stainless"), 1.03f, 1.03f, 0.03f, FLinearColor(1.0f, 0.72f, 0.3f),     1.0f, 0.12f},
		{TEXT("Nibral - bronze"),               TEXT("nibral"),    1.02f, 1.02f, 0.04f, FLinearColor(0.75f, 0.47f, 0.22f),   1.0f, 0.22f},
		{TEXT("Titanium - raw"),                TEXT("titanium"),  1.04f, 1.04f, 0.02f, FLinearColor(0.56f, 0.54f, 0.52f),   1.0f, 0.28f},
		{TEXT("Titanium - blue anodised"),      TEXT("titanium"),  1.04f, 1.04f, 0.02f, FLinearColor(0.12f, 0.28f, 0.85f),   1.0f, 0.2f},
		{TEXT("Composite - black"),             TEXT("composite"), 0.98f, 0.98f, 0.20f, FLinearColor(0.02f, 0.02f, 0.022f),  0.0f, 0.5f},
		{TEXT("Composite - grey"),              TEXT("composite"), 0.98f, 0.98f, 0.20f, FLinearColor(0.25f, 0.26f, 0.27f),   0.0f, 0.5f},
	};
	struct FAntifoul { const TCHAR* Id; const TCHAR* Name; FLinearColor Color; float Drag; };
	const FAntifoul Antifoulings[] = {
		{TEXT("ablative_black"), TEXT("Ablative - black"),           FLinearColor(0.012f, 0.012f, 0.014f), 1.01f},
		{TEXT("ablative_red"),   TEXT("Ablative - red"),             FLinearColor(0.32f, 0.02f, 0.015f),   1.01f},
		{TEXT("ablative_blue"),  TEXT("Ablative - blue"),            FLinearColor(0.02f, 0.06f, 0.3f),     1.01f},
		{TEXT("hard_green"),     TEXT("Hard modified epoxy - green"), FLinearColor(0.04f, 0.18f, 0.06f),   1.0f},
		{TEXT("copper_epoxy"),   TEXT("Copper epoxy - bronze"),      FLinearColor(0.55f, 0.3f, 0.12f),     1.0f},
		{TEXT("racing_vinyl"),   TEXT("Hard racing vinylester - white (fastest)"), FLinearColor(0.82f, 0.83f, 0.84f), 0.975f},
		{TEXT("none"),           TEXT("None - bare gelcoat (trailer boat)"),        FLinearColor(0.85f, 0.86f, 0.86f), 0.985f},
	};

	float BladeLoad(int32 Blades)
	{
		switch (Blades) { case 2: return 0.9f; case 3: return 1.0f; case 4: return 1.07f; case 5: return 1.12f; default: return 1.17f; }
	}
	float BladeGrip(int32 Blades)
	{
		switch (Blades) { case 2: return 0.85f; case 3: return 1.0f; case 4: return 1.1f; case 5: return 1.15f; default: return 1.18f; }
	}
	float BladeEfficiency(int32 Blades)
	{
		switch (Blades) { case 2: return 1.02f; case 3: return 1.0f; case 4: return 0.975f; case 5: return 0.955f; default: return 0.935f; }
	}
}

FBoatTuning BoatTuning::Compute(const FBoatSpec& Base, const FBoatLoadout& L, FBoatSpec& Out)
{
	FBoatTuning T;
	Out = Base;

	// --- hull length: beam and depth grow less than length (longer boats are slimmer), weight ~ L^2.4
	const float Length = L.LengthM > 0.5f ? FMath::Clamp(L.LengthM, 2.0f, 45.0f) : Base.LengthM;
	const float S = Length / FMath::Max(Base.LengthM, 0.5f);
	T.ScaleL = S;
	T.ScaleB = FMath::Pow(S, 0.8f);
	T.ScaleH = FMath::Pow(S, 0.75f);
	Out.LengthM = Base.LengthM * T.ScaleL;
	Out.BeamM = Base.BeamM * T.ScaleB;
	Out.HullHeightM = Base.HullHeightM * T.ScaleH;
	const float BaseEngines = FMath::Max(1, Base.EngineCount);
	const float BaseHpEach = Base.EnginePowerHP / BaseEngines;
	const float HullMass = FMath::Max(Base.MassKg - BaseEngines * (BaseHpEach * 1.1f + 60.0f), Base.MassKg * 0.4f) * FMath::Pow(S, 2.4f);
	// planing speed follows the Froude number: ~sqrt(length)
	Out.PlaningSpeedKnots = Base.PlaningSpeedKnots * FMath::Sqrt(S);

	// --- engines: a catalog engine model (garage ENGINE tab), or a custom power (ADVANCED), or the stock power plant.
	int32 Model = EngineCatalog::Find(L.EngineId);
	// an engine of the wrong drive type for this hull (e.g. an old save) falls back to the stock engines
	if (Model != INDEX_NONE && EngineCatalog::Get(Model).Kind != UBoatCatalog::DriveKind(Base))
	{
		Model = INDEX_NONE;
	}
	const bool bCustomHp = L.EngineHP > 0.0f;
	T.EngineModel = bCustomHp ? INDEX_NONE : Model;
	if (bCustomHp)
	{
		T.Engines = FMath::Clamp(L.EngineCount, 1, 6);
		T.HpEach = FMath::Clamp(L.EngineHP, 2.5f, 5000.0f);
	}
	else if (Model != INDEX_NONE)
	{
		T.Engines = FMath::Clamp(L.EngineCount, 1, 6);
		T.HpEach = EngineCatalog::Get(Model).HP;
	}
	else
	{
		T.Engines = FMath::Clamp(Base.EngineCount, 1, 6);
		T.HpEach = BaseHpEach;
	}
	Out.EngineCount = T.Engines;
	Out.EnginePowerHP = T.HpEach * T.Engines;
	// engine weight: the model's dry weight, else ~1.1 kg/hp; plus rigging (controls, cables, battery, fuel system)
	const float EngineKg = T.EngineModel != INDEX_NONE ? EngineCatalog::Get(T.EngineModel).WeightKg : FMath::Max(T.HpEach * 1.1f, 13.0f);
	Out.MassKg = HullMass + T.Engines * (EngineKg + 60.0f * FMath::Clamp(T.HpEach / 100.0f, 0.1f, 1.0f));

	// --- hull-limited top speed: drag coefficient from the stock boat, wetted area ~ mass^(2/3)
	const float BaseV = FMath::Max(Base.TopSpeedKnots * TuningKnotsToMps, 1.0f);
	const float BaseDragC = Base.EnginePowerHP * 745.7f / (BaseV * BaseV * BaseV);
	const float DragC = BaseDragC * FMath::Pow(Out.MassKg / FMath::Max(Base.MassKg, 1.0f), 2.0f / 3.0f);
	T.JackPlateIn = FMath::Clamp(L.JackPlateIn, 0.0f, 14.0f);
	const float JackDrag = (1.0f - 0.012f * FMath::Min(T.JackPlateIn, 8.0f)) // raising the lower unit cuts drag
		* AntifoulingDrag(FindAntifouling(L.AntifoulingId));                  // smooth hard racing bottoms are fastest
	const float HullV = FMath::Pow(Out.EnginePowerHP * 745.7f / (DragC * JackDrag), 1.0f / 3.0f);
	T.HullTopKnots = HullV / TuningKnotsToMps;
	Out.TopSpeedKnots = T.HullTopKnots;

	// --- propeller
	// Catalog engines use their real lower-unit ratio; custom engines may set one in ADVANCED.
	T.GearRatio = T.EngineModel != INDEX_NONE ? EngineCatalog::Get(T.EngineModel).GearRatio : FMath::Clamp(L.GearRatio > 0.0f ? L.GearRatio : 1.85f, 1.0f, 3.5f);
	T.Family = FMath::Clamp(L.PropFamily, 0, (int32)UE_ARRAY_COUNT(Families) - 1);
	T.Finish = FMath::Clamp(L.PropFinish, 0, (int32)UE_ARRAY_COUNT(Finishes) - 1);
	const FPropFamily& Fam = Families[T.Family];
	const FPropFinish& Fin = Finishes[T.Finish];
	T.Blades = T.Family == 0 ? FMath::Clamp(L.PropBlades, 2, 6) : Fam.Blades;
	T.bCupped = T.Family == 0 ? L.bPropCupped : Fam.bCupped;
	T.bPair = Fam.bPair;
	T.bSurfacing = Fam.bSurfacing;
	T.Slip = Fam.Slip + Fin.Flex * 0.3f - 0.04f; // flexible materials slip more
	T.RecommendedDiameterIn = 6.5f * FMath::Pow(T.HpEach, 0.16f);
	// pitch that lets the engine just reach rated rpm at the hull's top speed
	const float RatedRPM = T.EngineModel != INDEX_NONE ? EngineCatalog::Get(T.EngineModel).RatedRPM : Base.MaxRPM;
	T.RatedRPM = RatedRPM;
	Out.MaxRPM = RatedRPM;
	const float PropRevPerSec = RatedRPM * 0.97f / T.GearRatio / 60.0f;
	T.RecommendedPitchIn = HullV / ((1.0f - T.Slip) * PropRevPerSec) / InchToM;
	if (T.bPair)
	{
		T.RecommendedDiameterIn *= 0.92f; // twin props share the load: smaller diameter
	}
	T.PropDiameterIn = L.PropDiameterIn > 0.0f ? FMath::Clamp(L.PropDiameterIn, 5.0f, 36.0f) : T.RecommendedDiameterIn;
	T.PropPitchIn = L.PropPitchIn > 0 ? FMath::Clamp((float)L.PropPitchIn, 3.0f, 70.0f) : T.RecommendedPitchIn;

	const float DiaRatio = T.PropDiameterIn / T.RecommendedDiameterIn;
	T.PropLoad = FMath::Pow(DiaRatio, 3.0f) * (T.PropPitchIn / T.RecommendedPitchIn) * BladeLoad(T.Blades) * (T.bCupped ? 1.05f : 1.0f) * (T.bPair ? 1.06f : 1.0f);
	// power absorbed ~ rpm^3 at a given prop: over-propped engines settle lower; under-propped hit the limiter
	T.WotRPM = FMath::Clamp(RatedRPM * 0.97f * FMath::Pow(T.PropLoad, -1.0f / 3.0f), RatedRPM * 0.45f, RatedRPM * 1.03f);
	T.PropTopKnots = (T.WotRPM / T.GearRatio / 60.0f) * T.PropPitchIn * InchToM * (1.0f - T.Slip) / TuningKnotsToMps;
	// a lugging (over-propped) engine also makes less power, so the hull can't reach its top speed either
	const float PowerFrac = FMath::Clamp(T.WotRPM / (RatedRPM * 0.97f), 0.3f, 1.0f);
	T.HullTopKnots *= FMath::Pow(PowerFrac, 1.0f / 3.0f) * FMath::Pow(BladeEfficiency(T.Blades), 1.0f / 3.0f);

	T.Grip = FMath::Clamp(FMath::Sqrt(DiaRatio), 0.6f, 1.4f) * BladeGrip(T.Blades) * (T.bCupped ? 1.05f : 1.0f) * Fam.Accel * Fin.Accel * (T.bPair ? 1.1f : 1.0f);
	T.TopEfficiency = BladeEfficiency(T.Blades) * Fam.Top * Fin.Top;
	T.VentilationGrip = FMath::Clamp(0.1f + (T.bCupped ? 0.1f : 0.0f) + 0.04f * (T.Blades - 3) + Fam.VentResist * 0.5f + (T.bSurfacing ? 0.25f : 0.0f), 0.05f, 0.75f);
	T.HullTopKnots *= FMath::Pow(Fam.Top * Fin.Top, 1.0f / 3.0f);
	// The physics calibrates its drag to this speed, so it must include every prop effect above.
	Out.TopSpeedKnots = T.HullTopKnots;

	// --- capacity plate (rough, for the warning): stock rating grows with length x beam
	T.PlateMaxHP = Base.EnginePowerHP * 1.25f * T.ScaleL * T.ScaleB;
	return T;
}

int32 BoatTuning::NumPropFamilies() { return UE_ARRAY_COUNT(Families); }
const FPropFamily& BoatTuning::PropFamily(int32 I) { return Families[FMath::Clamp(I, 0, (int32)UE_ARRAY_COUNT(Families) - 1)]; }
int32 BoatTuning::NumPropFinishes() { return UE_ARRAY_COUNT(Finishes); }
const FPropFinish& BoatTuning::PropFinish(int32 I) { return Finishes[FMath::Clamp(I, 0, (int32)UE_ARRAY_COUNT(Finishes) - 1)]; }
int32 BoatTuning::NumAntifouling() { return UE_ARRAY_COUNT(Antifoulings); }
int32 BoatTuning::FindAntifouling(const FString& Id)
{
	for (int32 i = 0; i < (int32)UE_ARRAY_COUNT(Antifoulings); ++i)
	{
		if (Id == Antifoulings[i].Id) { return i; }
	}
	return 0;
}
FString BoatTuning::AntifoulingId(int32 I) { return Antifoulings[FMath::Clamp(I, 0, (int32)UE_ARRAY_COUNT(Antifoulings) - 1)].Id; }
FString BoatTuning::AntifoulingName(int32 I) { return Antifoulings[FMath::Clamp(I, 0, (int32)UE_ARRAY_COUNT(Antifoulings) - 1)].Name; }
FLinearColor BoatTuning::AntifoulingColor(int32 I) { return Antifoulings[FMath::Clamp(I, 0, (int32)UE_ARRAY_COUNT(Antifoulings) - 1)].Color; }
float BoatTuning::AntifoulingDrag(int32 I) { return Antifoulings[FMath::Clamp(I, 0, (int32)UE_ARRAY_COUNT(Antifoulings) - 1)].Drag; }

FString BoatTuning::Describe(const FBoatTuning& T)
{
	FString Prop;
	if (T.PropLoad > 1.08f)
	{
		Prop = FString::Printf(TEXT("OVER-PROPPED (try ~%.0f in pitch)"), T.RecommendedPitchIn);
	}
	else if (T.PropLoad < 0.9f)
	{
		Prop = FString::Printf(TEXT("under-propped, hits the limiter (try ~%.0f in pitch)"), T.RecommendedPitchIn);
	}
	else
	{
		Prop = TEXT("prop well matched");
	}
	FString S = FString::Printf(TEXT("Est. top speed %.0f kn @ %.0f rpm (%s)  -  %s"),
		T.TopKnots(), T.WotRPM, T.PropTopKnots < T.HullTopKnots ? TEXT("prop-limited") : TEXT("hull-limited"), *Prop);
	if (T.IsOverPlate())
	{
		S += FString::Printf(TEXT("\nOVER CAPACITY PLATE: %.0f hp on a %.0f hp hull. Allowed in free roam, but the transom and handling will suffer."),
			T.HpEach * T.Engines, T.PlateMaxHP);
	}
	return S;
}

const TArray<float>& BoatTuning::JackPlateOptions()
{
	static const TArray<float> Options = { 0.0f, 2.0f, 4.0f, 6.0f, 8.0f, 10.0f, 12.0f };
	return Options;
}

TArray<float> BoatTuning::LengthOptions(float StockLengthM)
{
	// Builders stretch a mould in ~1-2 ft steps: offer the stock length and three sizes either side, in whole feet.
	TArray<float> Out;
	const float StockFt = StockLengthM / 0.3048f;
	const float StepFt = StockFt < 25.0f ? 1.0f : 2.0f;
	for (int32 i = -3; i <= 3; ++i)
	{
		const float Ft = i == 0 ? StockFt : FMath::RoundToFloat(StockFt + i * StepFt);
		Out.Add(Ft * 0.3048f);
	}
	return Out;
}

FString BoatTuning::Inches(float In)
{
	const int32 Whole = FMath::FloorToInt(In + 0.001f);
	const int32 Quarters = FMath::RoundToInt((In - Whole) * 4.0f) % 4;
	static const TCHAR* Frac[] = { TEXT(""), TEXT(" 1/4"), TEXT(" 1/2"), TEXT(" 3/4") };
	return FString::Printf(TEXT("%d%s"), Whole, Frac[Quarters]);
}

TArray<FVector2f> BoatTuning::PropSizes(const FBoatTuning& T)
{
	// A prop maker's range for this engine: whole-inch pitches around the matched pitch, diameter getting a little
	// smaller as pitch goes up (as in real catalogues), in quarter inches.
	TArray<FVector2f> Out;
	const int32 Mid = FMath::RoundToInt(T.RecommendedPitchIn);
	for (int32 P = FMath::Max(Mid - 8, 3); P <= Mid + 8; ++P)
	{
		const float Dia = FMath::RoundToFloat((T.RecommendedDiameterIn - (P - T.RecommendedPitchIn) * 0.12f) * 4.0f) / 4.0f;
		Out.Add(FVector2f(FMath::Clamp(Dia, 5.0f, 36.0f), static_cast<float>(P)));
	}
	return Out;
}
