#pragma once

#include "CoreMinimal.h"
#include "Misc/Paths.h"

/** Shared by the HUD minimap and the full-screen map: the chart image and world <-> chart conversion. */
namespace BlueCoastMap
{
	/** The world is 48 km square, centred on the origin (Tools/World/generate_world.py). */
	constexpr double WorldSizeCm = 4800000.0; // 48 km: the Maltese islands (Tools/World/build_malta.py)
	constexpr double WorldMinCm = -2400000.0;

	/** Chart image: Content/Data/World/map_preview.png (staged as a loose file). */
	inline FString ChartFile() { return FPaths::ProjectContentDir() / TEXT("Data/World/map_preview.png"); }

	/** World position -> chart fraction (0..1, x right = +X east, y down = -Y). */
	inline FVector2D ToChart(const FVector& W)
	{
		return FVector2D((W.X - WorldMinCm) / WorldSizeCm, 1.0 - (W.Y - WorldMinCm) / WorldSizeCm);
	}
	inline FVector FromChart(const FVector2D& C)
	{
		return FVector(WorldMinCm + C.X * WorldSizeCm, WorldMinCm + (1.0 - C.Y) * WorldSizeCm, 0.0);
	}

	inline FLinearColor TypeColor(const FString& Type)
	{
		if (Type == TEXT("port") || Type == TEXT("marina")) return FLinearColor(0.2f, 0.65f, 1.0f);
		if (Type == TEXT("beach") || Type == TEXT("hotspot_sandbar")) return FLinearColor(1.0f, 0.85f, 0.35f);
		if (Type == TEXT("slipway")) return FLinearColor(0.4f, 1.0f, 0.5f);
		if (Type == TEXT("fuel_dock")) return FLinearColor(1.0f, 0.45f, 0.15f);
		if (Type == TEXT("dock_and_dine")) return FLinearColor(0.95f, 0.4f, 0.8f);
		if (Type == TEXT("hotspot_speed")) return FLinearColor(1.0f, 0.2f, 0.2f);
		if (Type == TEXT("lighthouse")) return FLinearColor(1.0f, 1.0f, 0.7f);
		return FLinearColor(0.8f, 0.8f, 0.85f);
	}

	/** Types shown as icons on the maps (islands, channels and routes are already drawn on the chart). */
	inline bool IsMapIcon(const FString& Type)
	{
		return Type == TEXT("port") || Type == TEXT("marina") || Type == TEXT("beach") || Type == TEXT("slipway") || Type == TEXT("fuel_dock")
			|| Type == TEXT("dock_and_dine") || Type == TEXT("hotspot_sandbar") || Type == TEXT("hotspot_speed") || Type == TEXT("lighthouse")
			|| Type == TEXT("wreck") || Type == TEXT("offshore_platform");
	}

	inline FString TypeLabel(const FString& Type)
	{
		if (Type == TEXT("hotspot_sandbar")) return TEXT("sandbar hangout");
		if (Type == TEXT("hotspot_speed")) return TEXT("speed run");
		if (Type == TEXT("dock_and_dine")) return TEXT("dock & dine");
		if (Type == TEXT("fuel_dock")) return TEXT("fuel dock");
		if (Type == TEXT("offshore_platform")) return TEXT("offshore platform");
		return Type;
	}

	inline FString Compass(float YawDeg)
	{
		static const TCHAR* Names[] = { TEXT("E"), TEXT("NE"), TEXT("N"), TEXT("NW"), TEXT("W"), TEXT("SW"), TEXT("S"), TEXT("SE") };
		// UE yaw 0 = +X (east on the chart), +90 = +Y (north on the chart). Bearing: 0 = north, clockwise.
		const float Bearing = FMath::Fmod(90.0f - YawDeg + 720.0f, 360.0f);
		const float MathAngle = FMath::Fmod(YawDeg + 720.0f, 360.0f);
		return FString::Printf(TEXT("%s %03.0f"), Names[FMath::RoundToInt(MathAngle / 45.0f) % 8], Bearing);
	}
}
