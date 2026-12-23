#include "BoatCatalog.h"

namespace
{
	FBoatSpec MakeBoat(const TCHAR* Id, const TCHAR* Name, EBoatCategory Category, const TCHAR* Origin, const TCHAR* Description,
		float LengthM, float BeamM, float HullHeightM, float MassKg,
		float PowerHP, int32 Engines, float TopKnots, float PlaningKnots, float SteerDeg, float MaxRPM, bool bJet = false)
	{
		FBoatSpec S;
		S.Id = FName(Id);
		S.DisplayName = FText::FromString(Name);
		S.Category = Category;
		S.Origin = Origin;
		S.Description = Description;
		S.LengthM = LengthM;
		S.BeamM = BeamM;
		S.HullHeightM = HullHeightM;
		S.MassKg = MassKg;
		S.EnginePowerHP = PowerHP;
		S.EngineCount = Engines;
		S.TopSpeedKnots = TopKnots;
		S.PlaningSpeedKnots = PlaningKnots;
		S.MaxSteerDeg = SteerDeg;
		S.MaxRPM = MaxRPM;
		S.bJetDrive = bJet;
		// Imported by Tools/Unreal/setup_world.py from Content/Boats/Source/SM_<Id>.fbx (placeholder box if missing).
		S.MeshPath = FString::Printf(TEXT("/Game/Boats/SM_%s.SM_%s"), Id, Id);
		return S;
	}

	TArray<FBoatSpec> BuildCatalog()
	{
		using C = EBoatCategory;
		TArray<FBoatSpec> B;
		//                  Id                  Name                          Category          Origin          Description                                         L     Beam  H    Mass    HP    Eng Top  Plane Steer RPM
		// Lvant Marine (fictional Maltese builder): classic Mediterranean single-outboard sport boats - long pointed
		// foredeck, small sunken cockpit with two buckets and a rear bench, deep-V, outboard(s) on a jack plate.
		B.Add(MakeBoat(TEXT("Lvant17"), TEXT("Lvant 17 Sport"),       C::Offshore, TEXT("Malta"), TEXT("Smallest of the classic sport boats: light, lively, one V6 two-stroke."),          5.3f, 2.0f, 1.0f,  750, 150, 1, 50, 14, 32, 5600));
		B.Add(MakeBoat(TEXT("Lvant19"), TEXT("Lvant 19 Sport"),       C::Offshore, TEXT("Malta"), TEXT("Classic Med sport boat, pointed bow and a big two-stroke on a jack plate."),     5.9f, 2.1f, 1.05f, 900, 225, 1, 57, 15, 30, 5750));
		B.Add(MakeBoat(TEXT("Lvant21"), TEXT("Lvant 21 Sport"),       C::Offshore, TEXT("Malta"), TEXT("The classic: long foredeck, red buckets, a 300 hp two-stroke hanging off the back."), 6.5f, 2.2f, 1.1f, 1050, 300, 1, 63, 16, 30, 5800));
		B.Add(MakeBoat(TEXT("Lvant23"), TEXT("Lvant 23 Twin"),        C::Offshore, TEXT("Malta"), TEXT("Longer sport boat with twin V6 two-strokes and a flat sun deck aft."),           7.1f, 2.3f, 1.15f, 1400, 400, 2, 66, 17, 28, 5750));
		B.Add(MakeBoat(TEXT("Lvant33"), TEXT("Lvant 33 Grand Sport"), C::Offshore, TEXT("Malta"), TEXT("The big one: 10 m of pointed bow, two bench rows, twin 300s."),                10.0f, 2.6f, 1.35f, 3300, 600, 2, 66, 20, 26, 5800));
		return B;
	}
}

const TArray<FBoatSpec>& UBoatCatalog::Boats()
{
	static const TArray<FBoatSpec> Catalog = BuildCatalog();
	return Catalog;
}

TArray<FBoatSpec> UBoatCatalog::GetAllBoats() { return Boats(); }

int32 UBoatCatalog::NumBoats() { return Boats().Num(); }

int32 UBoatCatalog::WrapIndex(int32 Index)
{
	const int32 N = Boats().Num();
	return ((Index % N) + N) % N;
}

FBoatSpec UBoatCatalog::GetBoat(int32 Index) { return Boats()[WrapIndex(Index)]; }

FString UBoatCatalog::CategoryToString(EBoatCategory Category)
{
	switch (Category)
	{
	case EBoatCategory::Bowrider:      return TEXT("Bowrider");
	case EBoatCategory::Runabout:      return TEXT("Runabout");
	case EBoatCategory::Offshore:      return TEXT("Offshore");
	case EBoatCategory::CenterConsole: return TEXT("Center Console");
	case EBoatCategory::DayCruiser:    return TEXT("Day Cruiser");
	case EBoatCategory::SportCruiser:  return TEXT("Sport Cruiser");
	case EBoatCategory::CabinCruiser:  return TEXT("Cabin Cruiser");
	case EBoatCategory::RIB:           return TEXT("RIB");
	case EBoatCategory::JetBoat:       return TEXT("Jet Boat");
	default:                           return TEXT("Boat");
	}
}

EEngineKind UBoatCatalog::DriveKind(const FBoatSpec& Spec)
{
	if (Spec.bJetDrive || Spec.Category == EBoatCategory::JetBoat)
	{
		return EEngineKind::Jet;
	}
	switch (Spec.Category)
	{
	case EBoatCategory::SportCruiser: return EEngineKind::Sterndrive;
	case EBoatCategory::Runabout:
	case EBoatCategory::CabinCruiser: return EEngineKind::Inboard;
	default: return EEngineKind::Outboard;
	}
}
