#include "BlueCoastHUD.h"

#include "BlueCoastGameInstance.h"
#include "BlueCoastLocations.h"
#include "BlueCoastMapUtil.h"
#include "BlueCoastPlayerController.h"
#include "BoatPawn.h"
#include "CanvasItem.h"
#include "Engine/Canvas.h"
#include "Engine/Engine.h"
#include "Engine/Font.h"
#include "Engine/Texture2D.h"
#include "Engine/World.h"
#include "EngineUtils.h"
#include "GameFramework/GameStateBase.h"
#include "GameFramework/PlayerState.h"
#include "ImageUtils.h"

namespace
{
	const FLinearColor PanelBg(0.0f, 0.015f, 0.035f, 0.55f);
	const FLinearColor Frame(1.0f, 1.0f, 1.0f, 0.12f);
	const FLinearColor TextW(1.0f, 1.0f, 1.0f, 0.95f);
	const FLinearColor TextDim(0.75f, 0.82f, 0.9f, 0.8f);
	const FLinearColor AccentC(0.82f, 0.6f, 0.26f, 1.0f);
	const FLinearColor Red(1.0f, 0.3f, 0.25f, 1.0f);
	const FLinearColor Amber(1.0f, 0.75f, 0.25f, 1.0f);
	const FLinearColor Green(0.3f, 0.95f, 0.5f, 1.0f);
}

// ------------------------------------------------------------------ drawing helpers

void ABlueCoastHUD::DrawLine(const FVector2D& A, const FVector2D& B, float Thickness, const FLinearColor& Color)
{
	FCanvasLineItem L(A, B);
	L.LineThickness = Thickness;
	L.SetColor(Color);
	L.BlendMode = SE_BLEND_Translucent;
	Canvas->DrawItem(L);
}

void ABlueCoastHUD::DrawArc(float CX, float CY, float R, float StartDeg, float EndDeg, float Thickness, const FLinearColor& Color, int32 Segments)
{
	// Angles: 0 = right, clockwise on screen.
	FVector2D Prev;
	for (int32 i = 0; i <= Segments; ++i)
	{
		const float A = FMath::DegreesToRadians(FMath::Lerp(StartDeg, EndDeg, (float)i / Segments));
		const FVector2D P(CX + R * FMath::Cos(A), CY + R * FMath::Sin(A));
		if (i > 0)
		{
			DrawLine(Prev, P, Thickness, Color);
		}
		Prev = P;
	}
}

void ABlueCoastHUD::DrawTextC(const FString& Text, float CX, float Y, const FLinearColor& Color, float Scale, bool bLarge)
{
	UFont* F = bLarge ? GEngine->GetLargeFont() : GEngine->GetSmallFont();
	float W = 0.0f, H = 0.0f;
	Canvas->StrLen(F, Text, W, H);
	DrawText(Text, Color, CX - W * Scale * 0.5f, Y, F, Scale);
}

void ABlueCoastHUD::DrawGauge(float CX, float CY, float R, float Frac, const FString& Value, const FString& Label, const FLinearColor& Color, const TArray<float>& Ticks)
{
	// 240-degree dial from lower-left (150 deg) clockwise to lower-right (390 deg)
	const float Start = 150.0f, Sweep = 240.0f;
	for (int32 k = 0; k < 6; ++k) // soft dark disc behind the dial
	{
		DrawArc(CX, CY, R * (0.15f + 0.17f * k), 0.0f, 360.0f, R * 0.18f, FLinearColor(0.0f, 0.015f, 0.035f, 0.11f), 36);
	}
	DrawArc(CX, CY, R, Start, Start + Sweep, 5.0f, FLinearColor(1, 1, 1, 0.14f));
	DrawArc(CX, CY, R, Start, Start + Sweep * FMath::Clamp(Frac, 0.0f, 1.0f), 5.0f, Color);
	for (const float T : Ticks)
	{
		const float A = FMath::DegreesToRadians(Start + Sweep * T);
		const FVector2D Dir(FMath::Cos(A), FMath::Sin(A));
		DrawLine(FVector2D(CX, CY) + Dir * (R - 12.0f), FVector2D(CX, CY) + Dir * (R - 4.0f), 2.0f, FLinearColor(1, 1, 1, 0.5f));
	}
	// needle
	const float NA = FMath::DegreesToRadians(Start + Sweep * FMath::Clamp(Frac, 0.0f, 1.05f));
	const FVector2D ND(FMath::Cos(NA), FMath::Sin(NA));
	DrawLine(FVector2D(CX, CY) - ND * R * 0.12f, FVector2D(CX, CY) + ND * (R - 8.0f), 3.0f, FLinearColor(1.0f, 0.35f, 0.2f, 0.95f));
	DrawTextC(Value, CX, CY + R * 0.18f, TextW, 1.15f, true);
	DrawTextC(Label, CX, CY + R * 0.55f, TextDim, 1.0f, false);
}

// ------------------------------------------------------------------ main

void ABlueCoastHUD::DrawHUD()
{
	Super::DrawHUD();
	const ABlueCoastPlayerController* PC = Cast<ABlueCoastPlayerController>(PlayerOwner);
	if (PC && (PC->IsMenuOpen() || PC->IsInShowroom()))
	{
		return; // menus and the garage studio are full-screen scenes
	}
	const ABoatPawn* Boat = Cast<ABoatPawn>(GetOwningPawn());
	if (!Boat || !Canvas || !GEngine)
	{
		return;
	}
	const float W = Canvas->ClipX, H = Canvas->ClipY;
	const float UI = FMath::Clamp(H / 1080.0f, 0.75f, 2.0f); // scale with resolution

	// --- minimap, bottom-left
	const float MapSize = 300.0f * UI;
	DrawMinimap(Boat, PC, 30.0f * UI, H - MapSize - 30.0f * UI, MapSize);

	// --- instruments, bottom-right (full dash: centred row)
	const bool bDash = (PC && PC->IsFullDash()) || Boat->GetCameraMode() == EBoatCameraMode::Helm;
	if (bDash)
	{
		DrawDash(Boat, H - 150.0f * UI);
	}
	else
	{
		DrawTach(Boat, W - 170.0f * UI, H - 170.0f * UI, 125.0f * UI);
	}

	// --- helm status chips (above the tach)
	const EEngineState ES = Boat->GetEngineState();
	const float ChipY = bDash ? H - 320.0f * UI : H - 345.0f * UI;
	float ChipX = W - 330.0f * UI;
	auto Chip = [&](const FString& Text, const FLinearColor& Col)
	{
		float TW = 0.0f, TH = 0.0f;
		Canvas->StrLen(GEngine->GetSmallFont(), Text, TW, TH);
		TW *= 1.1f;
		DrawRect(PanelBg, ChipX, ChipY, TW + 16.0f, 24.0f);
		DrawRect(Col, ChipX, ChipY, 3.0f, 24.0f);
		DrawText(Text, Col, ChipX + 9.0f, ChipY + 4.0f, GEngine->GetSmallFont(), 1.1f);
		ChipX += TW + 22.0f;
	};
	Chip(ES == EEngineState::Running ? TEXT("ENGINE") : ES == EEngineState::Cranking ? TEXT("CRANKING") : ES == EEngineState::KeyOn ? TEXT("KEY ON") : TEXT("ENGINE OFF"),
		ES == EEngineState::Running ? Green : ES == EEngineState::Off ? TextDim : Amber);
	if (!Boat->IsLanyardAttached())
	{
		Chip(TEXT("KILL CORD PULLED"), Red);
	}
	if (Boat->GetTrimPos() > 1.0f)
	{
		Chip(TEXT("TILT"), Amber);
	}

	// --- helm message / hint, lower centre
	const FString Msg = Boat->GetHelmMessage();
	const FString Hint = !Msg.IsEmpty() ? Msg : (ES == EEngineState::Off ? FString(TEXT("Tap I / D-pad right: key on    Hold: start")) : FString());
	if (!Hint.IsEmpty())
	{
		float TW = 0.0f, TH = 0.0f;
		Canvas->StrLen(GEngine->GetSmallFont(), Hint, TW, TH);
		TW *= 1.3f;
		DrawRect(PanelBg, W * 0.5f - TW * 0.5f - 16.0f, H * 0.78f - 8.0f, TW + 32.0f, 34.0f);
		DrawText(Hint, Msg.IsEmpty() ? TextDim : Amber, W * 0.5f - TW * 0.5f, H * 0.78f, GEngine->GetSmallFont(), 1.3f);
	}

	// dockyard in reach: invite the player in
	if (const ABlueCoastPlayerController* DPC = Cast<ABlueCoastPlayerController>(PlayerOwner))
	{
		if (!DPC->GetNearbyDockyard().IsEmpty())
		{
			const FString Dock = FString::Printf(TEXT("DOCKYARD  %s   -   press G / left stick to mod your boat"), *DPC->GetNearbyDockyard());
			float TW = 0.0f, TH = 0.0f;
			Canvas->StrLen(GEngine->GetSmallFont(), Dock, TW, TH);
			TW *= 1.4f;
			DrawRect(PanelBg, W * 0.5f - TW * 0.5f - 18.0f, H * 0.70f - 10.0f, TW + 36.0f, 38.0f);
			DrawRect(AccentC, W * 0.5f - TW * 0.5f - 18.0f, H * 0.70f - 10.0f, 4.0f, 38.0f);
			DrawText(Dock, TextW, W * 0.5f - TW * 0.5f, H * 0.70f, GEngine->GetSmallFont(), 1.4f);
		}
	}
	DrawArrival(Boat);

	// F3: physics telemetry, to check the boat against real figures (speed, rpm, trim, porpoising limit, G, heel)
	if (PC && PC->IsTelemetryShown())
	{
		const FRotator R = Boat->GetActorRotation();
		const FVector V = Boat->GetVelocity() / 100.0f;
		const float Gz = Boat->GetLastAccelG();
		const FString Lines[] = {
			FString::Printf(TEXT("PHYSICS TELEMETRY (F3)")),
			FString::Printf(TEXT("Speed        %5.1f kn   (%5.1f km/h)"), Boat->GetSpeedKnots(), Boat->GetSpeedKnots() * 1.852f),
			FString::Printf(TEXT("Engine       %5.0f rpm   prop %4.0f rpm   load %3.0f%%"), Boat->GetRPM(), Boat->GetPropRPM(), Boat->GetPower() * 100.0f),
			FString::Printf(TEXT("Leg trim     %+5.1f deg   jack %4.1f in"), Boat->GetTrimAngleDeg(), Boat->GetJackPlateIn()),
			FString::Printf(TEXT("Running trim %+5.1f deg   porpoise limit %4.1f deg"), Boat->GetRunningTrimDeg(), Boat->GetPorpoiseLimitDeg()),
			FString::Printf(TEXT("Heel         %+5.1f deg   chine walk %3.0f%%"), R.Roll, Boat->GetChineWalk() * 100.0f),
			FString::Printf(TEXT("Vertical G   %+5.2f      prop ventilation %3.0f%%"), Gz, Boat->GetPropVentilation() * 100.0f),
			FString::Printf(TEXT("Sideslip     %5.1f kn"), FMath::Abs(FVector::DotProduct(V, Boat->GetActorRightVector())) / 0.5144f),
		};
		const float X0 = 30.0f, Y0 = 90.0f;
		DrawRect(PanelBg, X0 - 10.0f, Y0 - 8.0f, 470.0f, 22.0f * UE_ARRAY_COUNT(Lines) + 16.0f);
		for (int32 i = 0; i < (int32)UE_ARRAY_COUNT(Lines); ++i)
		{
			const bool bWarn = (i == 4 && Boat->GetRunningTrimDeg() > Boat->GetPorpoiseLimitDeg() && Boat->GetSpeedKnots() > 10.0f) || (i == 5 && Boat->GetChineWalk() > 0.0f);
			DrawText(Lines[i], i == 0 ? AccentC : (bWarn ? Amber : TextW), X0, Y0 + 22.0f * i, GEngine->GetSmallFont(), 1.1f);
		}
	}

	if (PC && PC->IsHelpShown())
	{
		DrawHelp();
	}
	else
	{
		DrawText(TEXT("F1  controls     M  map     H  dash"), FLinearColor(1, 1, 1, 0.35f), W - 330.0f * UI, 24.0f, GEngine->GetSmallFont(), 1.0f);
	}

	if (!Boat->HasWaterBody())
	{
		DrawTextC(TEXT("No Water Body in this level: flat sea at Z = 0. Add a Water Body Ocean for real waves."), W * 0.5f, 20.0f, Amber, 1.1f, false);
	}
}

// ------------------------------------------------------------------ minimap

ABlueCoastLocations* ABlueCoastHUD::GetLocations()
{
	if (!LocationsActor.IsValid() && GetWorld())
	{
		for (TActorIterator<ABlueCoastLocations> It(GetWorld()); It; ++It)
		{
			LocationsActor = *It;
			break;
		}
	}
	return LocationsActor.Get();
}

void ABlueCoastHUD::DrawMinimap(const ABoatPawn* Boat, const ABlueCoastPlayerController* PC, float X, float Y, float Size)
{
	if (!bTriedChart)
	{
		bTriedChart = true;
		ChartTexture = FImageUtils::ImportFileAsTexture2D(BlueCoastMap::ChartFile());
	}
	// Frame
	DrawRect(FLinearColor(0, 0, 0, 0.55f), X - 4.0f, Y - 4.0f, Size + 8.0f, Size + 8.0f);

	// Zoom out with speed: ~3 km across when idling, ~9 km at 50 kn.
	const float SpanCm = FMath::Lerp(300000.0f, 900000.0f, FMath::Clamp(Boat->GetSpeedKnots() / 50.0f, 0.0f, 1.0f));
	SmoothSpeed = FMath::FInterpTo(SmoothSpeed, SpanCm, GetWorld()->GetDeltaSeconds(), 1.0f);
	const float Span = FMath::Max(SmoothSpeed, 200000.0f);
	const FVector2D Center = BlueCoastMap::ToChart(Boat->GetActorLocation());
	const double Half = Span / BlueCoastMap::WorldSizeCm * 0.5;
	auto ToScreen = [&](const FVector& World, bool& bInside) -> FVector2D
	{
		const FVector2D C = BlueCoastMap::ToChart(World);
		const FVector2D Local = (C - (Center - FVector2D(Half))) / (2.0 * Half);
		bInside = Local.X >= 0.0 && Local.X <= 1.0 && Local.Y >= 0.0 && Local.Y <= 1.0;
		return FVector2D(X + Local.X * Size, Y + Local.Y * Size);
	};

	if (ChartTexture && ChartTexture->GetResource())
	{
		FCanvasTileItem Tile(FVector2D(X, Y), ChartTexture->GetResource(), FVector2D(Size, Size),
			FVector2D(Center - FVector2D(Half)), FVector2D(Center + FVector2D(Half)), FLinearColor(0.85f, 0.9f, 1.0f, 0.92f));
		Tile.BlendMode = SE_BLEND_Translucent;
		Canvas->DrawItem(Tile);
	}
	else
	{
		DrawRect(FLinearColor(0.02f, 0.12f, 0.2f, 0.8f), X, Y, Size, Size);
	}

	// Places
	if (const ABlueCoastLocations* Locs = GetLocations())
	{
		for (const FBlueCoastLocation& L : Locs->GetLocations())
		{
			if (!BlueCoastMap::IsMapIcon(L.Type))
			{
				continue;
			}
			bool bIn = false;
			const FVector2D P = ToScreen(L.Location, bIn);
			if (bIn)
			{
				DrawRect(FLinearColor(0, 0, 0, 0.8f), P.X - 6.0f, P.Y - 6.0f, 12.0f, 12.0f);
				DrawRect(BlueCoastMap::TypeColor(L.Type), P.X - 4.0f, P.Y - 4.0f, 8.0f, 8.0f);
			}
		}
	}
	// Other players
	if (const AGameStateBase* GS = GetWorld()->GetGameState())
	{
		for (const APlayerState* PS : GS->PlayerArray)
		{
			const APawn* Other = PS ? PS->GetPawn() : nullptr;
			if (Other && Other != Boat)
			{
				bool bIn = false;
				const FVector2D P = ToScreen(Other->GetActorLocation(), bIn);
				if (bIn)
				{
					DrawRect(FLinearColor(1.0f, 0.55f, 0.1f, 1.0f), P.X - 5.0f, P.Y - 5.0f, 10.0f, 10.0f);
				}
			}
		}
	}
	// Waypoint + GPS line
	const FVector2D Me(X + Size * 0.5f, Y + Size * 0.5f);
	if (PC && PC->HasWaypoint())
	{
		bool bIn = false;
		FVector2D P = ToScreen(PC->GetWaypoint(), bIn);
		// clamp the marker to the minimap edge when it is off the map
		const FVector2D D = P - Me;
		const float Lim = Size * 0.5f - 8.0f;
		const float K = FMath::Max(FMath::Abs(D.X), FMath::Abs(D.Y)) > Lim ? Lim / FMath::Max(FMath::Abs(D.X), FMath::Abs(D.Y)) : 1.0f;
		P = Me + D * K;
		DrawLine(Me, P, 3.0f, FLinearColor(0.85f, 0.3f, 1.0f, 0.85f));
		DrawRect(FLinearColor(0.85f, 0.3f, 1.0f, 1.0f), P.X - 7.0f, P.Y - 7.0f, 14.0f, 14.0f);
		const float DistNm = FVector::Dist2D(Boat->GetActorLocation(), PC->GetWaypoint()) / 185200.0f;
		const float Kn = Boat->GetSpeedKnots();
		const FString Eta = Kn > 2.0f ? FString::Printf(TEXT("  |  %d min"), FMath::RoundToInt(DistNm / Kn * 60.0f)) : FString();
		DrawRect(PanelBg, X, Y - 56.0f, Size, 24.0f);
		DrawText(FString::Printf(TEXT("%s  %.1f nm%s"), *PC->GetWaypointLabel(), DistNm, *Eta), FLinearColor(0.9f, 0.6f, 1.0f, 1.0f), X + 8.0f, Y - 52.0f, GEngine->GetSmallFont(), 1.05f);
	}
	// You: heading arrow (chart is north-up)
	const float Yaw = FMath::DegreesToRadians(Boat->GetActorRotation().Yaw);
	const FVector2D Fwd(FMath::Cos(Yaw), -FMath::Sin(Yaw));
	const FVector2D Side(-Fwd.Y, Fwd.X);
	FCanvasTriangleItem Tri(Me + Fwd * 13.0f, Me - Fwd * 8.0f + Side * 8.0f, Me - Fwd * 8.0f - Side * 8.0f, GWhiteTexture);
	Tri.SetColor(FLinearColor::White);
	Canvas->DrawItem(Tri);

	// Heading + north marker
	DrawRect(PanelBg, X, Y - 28.0f, Size, 24.0f);
	DrawText(BlueCoastMap::Compass(Boat->GetActorRotation().Yaw), TextW, X + 8.0f, Y - 24.0f, GEngine->GetSmallFont(), 1.15f);
	DrawText(FString::Printf(TEXT("%.1f km"), Span / 100000.0f), TextDim, X + Size - 60.0f, Y - 24.0f, GEngine->GetSmallFont(), 1.0f);
	DrawTextC(TEXT("N"), X + Size * 0.5f, Y + 4.0f, TextW, 1.1f, false);
}

// ------------------------------------------------------------------ instruments

void ABlueCoastHUD::DrawTach(const ABoatPawn* Boat, float CX, float CY, float R)
{
	const float Max = FMath::Max(Boat->GetSpec().MaxRPM, 1000.0f);
	const float Rpm = Boat->GetRPM();
	const float Frac = Rpm / (Max * 1.1f);
	const bool bRed = Rpm > Max * 0.98f;
	TArray<float> Ticks;
	for (int32 k = 0; k <= FMath::CeilToInt(Max * 1.1f / 1000.0f); ++k)
	{
		Ticks.Add(k * 1000.0f / (Max * 1.1f));
	}
	// speed in the player's units
	float Speed = Boat->GetSpeedKnots();
	FString Unit = TEXT("KNOTS");
	if (UBlueCoastGameInstance* GI = GetGameInstance<UBlueCoastGameInstance>())
	{
		if (GI->GetOptions().Units == ESpeedUnits::MPH) { Speed *= 1.15078f; Unit = TEXT("MPH"); }
		else if (GI->GetOptions().Units == ESpeedUnits::KMH) { Speed *= 1.852f; Unit = TEXT("KM/H"); }
	}
	DrawGauge(CX, CY, R, Frac, FString::Printf(TEXT("%.0f"), Speed), Unit, bRed ? Red : AccentC, Ticks);
	DrawTextC(FString::Printf(TEXT("%.0f rpm"), Rpm), CX, CY - R * 0.42f, TextDim, 1.0f, false);

	// gear letter + power bar
	const int32 G = Boat->GetGear();
	DrawTextC(G > 0 ? TEXT("F") : G < 0 ? TEXT("R") : TEXT("N"), CX + R * 0.75f, CY + R * 0.62f, G == 0 ? Amber : TextW, 1.4f, true);
	// control-box lever (not a percentage): a quarter-circle quadrant with R / N / F detents and the handle
	{
		const float QX = CX - R * 0.8f, QY = CY + R * 0.78f, QR = R * 0.34f;
		DrawArc(QX, QY, QR, 200.0f, 340.0f, 2.0f, FLinearColor(1, 1, 1, 0.25f), 24);
		auto Mark = [&](float Lever, const TCHAR* Label, const FLinearColor& C)
		{
			const float A = FMath::DegreesToRadians(270.0f + Lever * 70.0f);
			DrawLine(FVector2D(QX + FMath::Cos(A) * QR * 0.85f, QY + FMath::Sin(A) * QR * 0.85f),
				FVector2D(QX + FMath::Cos(A) * QR * 1.1f, QY + FMath::Sin(A) * QR * 1.1f), 2.0f, C);
			DrawTextC(Label, QX + FMath::Cos(A) * QR * 1.38f, QY + FMath::Sin(A) * QR * 1.38f - 7.0f, C, 0.8f, false);
		};
		Mark(-1.0f, TEXT("R"), TextDim);
		Mark(0.0f, TEXT("N"), Amber);
		Mark(1.0f, TEXT("F"), TextDim);
		const float Lv = FMath::Clamp(Boat->GetLever(), -1.0f, 1.0f);
		const float A = FMath::DegreesToRadians(270.0f + Lv * 70.0f);
		DrawLine(FVector2D(QX, QY), FVector2D(QX + FMath::Cos(A) * QR, QY + FMath::Sin(A) * QR), 4.0f, TextW);
		DrawArc(QX + FMath::Cos(A) * QR, QY + FMath::Sin(A) * QR, 5.0f, 0.0f, 360.0f, 4.0f, Boat->IsLeverInDetent() ? Amber : TextW, 12);
		// throttle setting in percent (the notch the lever sits in)
		const float Pct = FMath::RoundToFloat(Boat->GetPower() * 100.0f);
		DrawTextC(G == 0 ? FString(TEXT("NEUTRAL")) : FString::Printf(TEXT("%s %.0f%%"), G > 0 ? TEXT("FWD") : TEXT("REV"), Pct),
			QX, QY + 10.0f, G == 0 ? Amber : TextW, 1.0f, true);
	}

	// trim gauge: vertical bar left of the dial
	const float TX = CX - R - 34.0f, TY = CY - R * 0.6f, TH = R * 1.2f;
	const float Trim = Boat->GetTrimPos();
	DrawRect(PanelBg, TX - 4.0f, TY - 4.0f, 16.0f, TH + 8.0f);
	DrawRect(FLinearColor(1, 1, 1, 0.15f), TX, TY, 8.0f, TH);
	const float F = FMath::Clamp(Trim / 1.6f, 0.0f, 1.0f);
	DrawRect(Trim > 1.0f ? Amber : AccentC, TX, TY + TH * (1.0f - F), 8.0f, TH * F);
	DrawRect(FLinearColor(1, 1, 1, 0.7f), TX - 3.0f, TY + TH * (1.0f - 1.0f / 1.6f), 14.0f, 2.0f);
	DrawTextC(TEXT("TRIM"), TX + 4.0f, TY + TH + 8.0f, TextDim, 0.9f, false);
	// hydraulic jack plate: second bar, with the prop's bite under it (amber when it ventilates)
	if (Boat->HasHydraulicJack())
	{
		const float JX = TX - 30.0f;
		const float JF = FMath::Clamp(Boat->GetJackPlateIn() / FMath::Max(Boat->GetJackTravelIn(), 0.1f), 0.0f, 1.0f);
		DrawRect(PanelBg, JX - 4.0f, TY - 4.0f, 16.0f, TH + 8.0f);
		DrawRect(FLinearColor(1, 1, 1, 0.15f), JX, TY, 8.0f, TH);
		DrawRect(Boat->GetPropVentilation() > 0.35f ? Amber : AccentC, JX, TY + TH * (1.0f - JF), 8.0f, TH * JF);
		DrawTextC(FString::Printf(TEXT("JACK %.1f\""), Boat->GetJackPlateIn()), JX + 4.0f, TY + TH + 8.0f, TextDim, 0.9f, false);
	}

}

float ABlueCoastHUD::MeasureDepthM(const ABoatPawn* Boat)
{
	const double Now = GetWorld()->GetTimeSeconds();
	if (Now >= NextDepthTime)
	{
		NextDepthTime = Now + 0.5;
		const FVector P = Boat->GetActorLocation();
		const float Wz = Boat->GetWaterHeightAt(P);
		FHitResult Hit;
		FCollisionQueryParams Q(SCENE_QUERY_STAT(BoatDepth), false, Boat);
		const FVector Start(P.X, P.Y, Wz - 100.0f);
		if (GetWorld()->LineTraceSingleByChannel(Hit, Start, Start - FVector(0, 0, 40000.0f), ECC_Visibility, Q))
		{
			DepthM = (Wz - Hit.ImpactPoint.Z) / 100.0f;
		}
		else
		{
			DepthM = -1.0f; // deeper than the sounder reads (400 m)
		}
	}
	return DepthM;
}

void ABlueCoastHUD::DrawDash(const ABoatPawn* Boat, float Y)
{
	const float W = Canvas->ClipX;
	const float R = 95.0f * FMath::Clamp(Canvas->ClipY / 1080.0f, 0.75f, 2.0f);
	const float Gap = R * 2.4f;
	const float X0 = W * 0.5f - Gap * 1.5f + 120.0f; // leave the minimap clear on the left

	const float Max = FMath::Max(Boat->GetSpec().MaxRPM, 1000.0f);
	TArray<float> Ticks;
	for (int32 k = 0; k <= FMath::CeilToInt(Max * 1.1f / 1000.0f); ++k) { Ticks.Add(k * 1000.0f / (Max * 1.1f)); }
	DrawGauge(X0, Y, R, Boat->GetRPM() / (Max * 1.1f), FString::Printf(TEXT("%.1f"), Boat->GetRPM() / 1000.0f), TEXT("RPM x1000"),
		Boat->GetRPM() > Max * 0.98f ? Red : AccentC, Ticks);

	const float TopKn = FMath::Max(Boat->GetSpec().TopSpeedKnots * 1.2f, 20.0f);
	TArray<float> SpTicks;
	for (float v = 0.0f; v <= TopKn; v += 10.0f) { SpTicks.Add(v / TopKn); }
	DrawGauge(X0 + Gap, Y, R, Boat->GetSpeedKnots() / TopKn, FString::Printf(TEXT("%.0f"), Boat->GetSpeedKnots()), TEXT("KNOTS"), AccentC, SpTicks);

	const TArray<float> TrimTicks = { 0.0f, 0.25f, 0.5f, 0.75f, 1.0f };
	DrawGauge(X0 + Gap * 2.0f, Y, R, Boat->GetTrimPos() / 1.6f, FString::Printf(TEXT("%+.0f"), Boat->GetTrimAngleDeg()),
		Boat->GetTrimPos() > 1.0f ? TEXT("TILT deg") : TEXT("TRIM deg"), Boat->GetTrimPos() > 1.0f ? Amber : AccentC, TrimTicks);

	const float Depth = MeasureDepthM(Boat);
	const TArray<float> DTicks = { 0.0f, 0.2f, 0.4f, 0.6f, 0.8f, 1.0f };
	DrawGauge(X0 + Gap * 3.0f, Y, R, Depth < 0.0f ? 1.0f : Depth / 50.0f, Depth < 0.0f ? FString(TEXT("---")) : FString::Printf(TEXT("%.1f"), Depth),
		TEXT("DEPTH m"), Depth >= 0.0f && Depth < 2.0f ? Red : AccentC, DTicks);
	const int32 G = Boat->GetGear();
	DrawTextC(G > 0 ? TEXT("F") : G < 0 ? TEXT("R") : TEXT("N"), X0 + Gap * 0.5f, Y + R * 0.4f, G == 0 ? Amber : TextW, 1.6f, true);
}

// ------------------------------------------------------------------ arrival banner + help

void ABlueCoastHUD::DrawArrival(const ABoatPawn* Boat)
{
	const double Now = GetWorld()->GetTimeSeconds();
	if (const ABlueCoastLocations* Locs = GetLocations())
	{
		const TArray<const FBlueCoastLocation*> Near = Locs->FindNearest(Boat->GetActorLocation(), 1);
		if (Near.Num() && BlueCoastMap::IsMapIcon(Near[0]->Type) && FVector::Dist2D(Near[0]->Location, Boat->GetActorLocation()) < 120000.0f)
		{
			if (Near[0]->Id != ArrivalId)
			{
				ArrivalId = Near[0]->Id;
				ArrivalTitle = Near[0]->Name.ToUpper();
				ArrivalSub = BlueCoastMap::TypeLabel(Near[0]->Type);
				if (Near[0]->Services.Num())
				{
					ArrivalSub += TEXT("  |  ") + FString::Join(Near[0]->Services, TEXT(", "));
				}
				ArrivalTime = Now;
			}
		}
	}
	const float Age = static_cast<float>(Now - ArrivalTime);
	if (Age < 6.0f)
	{
		const float A = Age < 0.5f ? Age / 0.5f : (Age > 4.5f ? (6.0f - Age) / 1.5f : 1.0f);
		const float W = Canvas->ClipX;
		DrawTextC(ArrivalTitle, W * 0.5f, Canvas->ClipY * 0.12f, FLinearColor(1, 1, 1, A), 2.0f, true);
		DrawTextC(ArrivalSub, W * 0.5f, Canvas->ClipY * 0.12f + 60.0f, FLinearColor(0.6f, 0.85f, 1.0f, A), 1.2f, false);
	}
}

void ABlueCoastHUD::DrawHelp()
{
	const TCHAR* Lines[] = {
		TEXT("CONTROLS                      keyboard  /  gamepad"),
		TEXT("Key on (tap) / start (hold)   I  /  D-pad right"),
		TEXT("Kill cord                     K  /  D-pad left"),
		TEXT("Throttle (5 % per press, hold)   W S  /  RT LT  (or wheel pedals)"),
		TEXT("Steer                         A D  /  left stick"),
		TEXT("Gears (shift buttons)         F N B  /  A X B"),
		TEXT("Trim / tilt                   PgUp PgDn  /  D-pad up down"),
		TEXT("Hydraulic jack plate          Insert Delete"),
		TEXT("Dockyard (at a port/marina)   G  /  left stick click"),
		TEXT("Physics telemetry             F3"),
		TEXT("Camera / first person         C V  /  Y  R-stick click"),
		TEXT("Map  /  menu                  M  /  Esc  Start"),
		TEXT("HUD dash  /  this help        H  /  F1"),
	};
	const float X = Canvas->ClipX - 560.0f, Y = 60.0f;
	DrawRect(PanelBg, X - 16.0f, Y - 12.0f, 540.0f, 24.0f * UE_ARRAY_COUNT(Lines) + 24.0f);
	for (int32 i = 0; i < (int32)UE_ARRAY_COUNT(Lines); ++i)
	{
		DrawText(Lines[i], i == 0 ? AccentC : TextW, X, Y + i * 24.0f, GEngine->GetSmallFont(), 1.1f);
	}
}
