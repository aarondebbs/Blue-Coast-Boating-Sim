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
		B.Add(MakeBoat(TEXT("Coastline23"),  TEXT("Coastline 23 Bowrider"),      C::Bowrider,      TEXT("USA"),         TEXT("Family sport bowrider, single sterndrive."),    7.0f, 2.55f, 1.3f, 2100,  300, 1, 47,  15, 30, 6000));
		B.Add(MakeBoat(TEXT("Ipanema25"),    TEXT("Ipanema 25 Lancha"),          C::Bowrider,      TEXT("Brazil"),      TEXT("Open beach-club speedboat."),                   7.6f, 2.5f,  1.3f, 2300,  350, 1, 48,  15, 30, 6000));
		B.Add(MakeBoat(TEXT("Setouchi24"),   TEXT("Setouchi 24 Speedboat"),      C::Bowrider,      TEXT("Japan"),       TEXT("Light, nimble inland-sea runabout."),           7.3f, 2.4f,  1.3f, 1900,  250, 1, 44,  14, 30, 6000));
		B.Add(MakeBoat(TEXT("LagoClassico"), TEXT("Lago Classico 27 Runabout"),  C::Runabout,      TEXT("Italy"),       TEXT("Varnished-wood style twin-inboard runabout."),  8.3f, 2.5f,  1.2f, 2900,  740, 2, 44,  16, 28, 5200));
		B.Add(MakeBoat(TEXT("Stormline39"),  TEXT("Stormline 39 Offshore"),      C::Offshore,      TEXT("USA"),         TEXT("Stepped-hull offshore performance boat."),     11.9f, 2.6f,  1.4f, 4700, 2100, 2, 98,  28, 22, 6800));
		B.Add(MakeBoat(TEXT("Reefrunner30"), TEXT("Reefrunner 30 Center Console"),C::CenterConsole,TEXT("Australia"),   TEXT("Twin-outboard offshore fishing console."),      9.2f, 2.9f,  1.6f, 3600,  700, 2, 52,  16, 30, 6000));
		B.Add(MakeBoat(TEXT("Gulf42"),       TEXT("Gulf 42 Quad Console"),       C::CenterConsole, TEXT("UAE"),         TEXT("Quad-outboard big-water center console."),     12.8f, 3.7f,  2.0f, 8600, 1800, 4, 62,  18, 28, 6000));
		B.Add(MakeBoat(TEXT("Nordfjord28"),  TEXT("Nordfjord 28 Day Cruiser"),   C::DayCruiser,    TEXT("Norway"),      TEXT("Deep-V fjord day cruiser for rough water."),    8.6f, 2.9f,  1.8f, 3800,  600, 2, 42,  15, 28, 6000));
		B.Add(MakeBoat(TEXT("Cote33"),       TEXT("Cote 33 Sport Coupe"),        C::SportCruiser,  TEXT("France"),      TEXT("Hardtop Riviera-coast sport coupe."),          10.1f, 3.3f,  2.2f, 6200,  860, 2, 40,  15, 28, 5800));
		B.Add(MakeBoat(TEXT("Marmara31"),    TEXT("Marmara 31 Sport Cruiser"),   C::SportCruiser,  TEXT("Turkey"),      TEXT("Overnight sport cruiser with cabin."),          9.6f, 3.0f,  2.1f, 5200,  640, 2, 38,  15, 28, 5600));
		B.Add(MakeBoat(TEXT("Solent36"),     TEXT("Solent 36 Cabin Cruiser"),    C::CabinCruiser,  TEXT("UK"),          TEXT("Twin-diesel semi-planing cabin cruiser."),     11.0f, 3.6f,  2.6f, 9500,  900, 2, 32,  14, 28, 3800));
		B.Add(MakeBoat(TEXT("Baltic46"),     TEXT("Baltic 46 Flybridge"),        C::CabinCruiser,  TEXT("Finland"),     TEXT("Heavy flybridge motor yacht."),                14.2f, 4.4f,  3.4f, 17500, 1400, 2, 30,  15, 26, 2800));
		B.Add(MakeBoat(TEXT("Waitemata65"),  TEXT("Waitemata 6.5 RIB"),          C::RIB,           TEXT("New Zealand"), TEXT("Rigid-inflatable, soft-riding and fast."),      6.5f, 2.5f,  1.1f, 1100,  200, 1, 45,  12, 32, 6000));
		B.Add(MakeBoat(TEXT("CanterburyJet"),TEXT("Canterbury Jet 21"),          C::JetBoat,       TEXT("New Zealand"), TEXT("Shallow-water jet boat, turns very sharply."),  6.4f, 2.2f,  1.0f, 1150,  450, 1, 48,  10, 35, 6500, true));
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
