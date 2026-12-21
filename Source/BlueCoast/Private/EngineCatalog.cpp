#include "EngineCatalog.h"

namespace
{
	const FEngineModel Engines[] = {
#include "EngineCatalogData.inl"
	};
	constexpr int32 NumEngines = UE_ARRAY_COUNT(Engines);
}

int32 EngineCatalog::Num() { return NumEngines; }

const FEngineModel& EngineCatalog::Get(int32 Index) { return Engines[FMath::Clamp(Index, 0, NumEngines - 1)]; }

int32 EngineCatalog::Find(const FString& Id)
{
	if (Id.IsEmpty())
	{
		return INDEX_NONE;
	}
	for (int32 i = 0; i < NumEngines; ++i)
	{
		if (Id == Engines[i].Id)
		{
			return i;
		}
	}
	return INDEX_NONE;
}

int32 EngineCatalog::Closest(EEngineKind Kind, float Hp)
{
	int32 Best = INDEX_NONE;
	float BestD = TNumericLimits<float>::Max();
	for (int32 i = 0; i < NumEngines; ++i)
	{
		if (Engines[i].Kind != Kind || Engines[i].bElectric)
		{
			continue;
		}
		const float D = FMath::Abs(Engines[i].HP - Hp);
		if (D < BestD)
		{
			BestD = D;
			Best = i;
		}
	}
	return Best;
}

int32 EngineCatalog::Step(int32 Index, int32 Dir)
{
	Index = FMath::Clamp(Index, 0, NumEngines - 1);
	const EEngineKind Kind = Engines[Index].Kind;
	for (int32 n = 1; n <= NumEngines; ++n)
	{
		const int32 i = ((Index + Dir * n) % NumEngines + NumEngines) % NumEngines;
		if (Engines[i].Kind == Kind)
		{
			return i;
		}
	}
	return Index;
}

int32 EngineCatalog::StepKind(int32 Index, int32 Dir)
{
	Index = FMath::Clamp(Index, 0, NumEngines - 1);
	const float Hp = Engines[Index].HP;
	int32 K = static_cast<int32>(Engines[Index].Kind);
	for (int32 n = 0; n < 4; ++n)
	{
		K = (K + Dir + 4) % 4;
		const int32 Found = Closest(static_cast<EEngineKind>(K), Hp);
		if (Found != INDEX_NONE)
		{
			return Found;
		}
	}
	return Index;
}

FString EngineCatalog::KindName(EEngineKind Kind)
{
	switch (Kind)
	{
	case EEngineKind::Outboard: return TEXT("Outboard");
	case EEngineKind::Sterndrive: return TEXT("Sterndrive");
	case EEngineKind::Inboard: return TEXT("Inboard");
	case EEngineKind::Jet: return TEXT("Jet drive");
	}
	return FString();
}

FString EngineCatalog::Summary(const FEngineModel& E)
{
	FString Type;
	if (E.bElectric)
	{
		Type = TEXT("electric");
	}
	else
	{
		Type = FString::Printf(TEXT("%s %s%s"), E.Layout, E.Stroke == 2 ? TEXT("two-stroke") : TEXT("four-stroke"), E.bSupercharged ? TEXT(", supercharged") : TEXT(""));
	}
	return FString::Printf(TEXT("%s  |  %.0f hp  |  %.0f kg  |  %.0f rpm  |  %.2f:1"), *Type, E.HP, E.WeightKg, E.RatedRPM, E.GearRatio);
}
