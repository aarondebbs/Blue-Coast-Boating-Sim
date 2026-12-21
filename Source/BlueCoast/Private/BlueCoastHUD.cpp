#include "BlueCoastHUD.h"

#include "BoatPawn.h"
#include "BlueCoastPlayerController.h"
#include "Engine/Canvas.h"
#include "Engine/Engine.h"
#include "Engine/Font.h"

void ABlueCoastHUD::DrawHUD()
{
	Super::DrawHUD();

	if (const ABlueCoastPlayerController* PC = Cast<ABlueCoastPlayerController>(PlayerOwner))
	{
		if (PC->IsMenuOpen() || PC->IsInShowroom())
		{
			return; // menus and the garage studio are full-screen scenes: no driving HUD
		}
	}
	const ABoatPawn* Boat = Cast<ABoatPawn>(GetOwningPawn());
	if (!Boat || !Canvas || !GEngine)
	{
		return;
	}

	UFont* Large = GEngine->GetLargeFont();
	UFont* Small = GEngine->GetSmallFont();
	const FBoatSpec& Spec = Boat->GetSpec();
	const FLinearColor White(1.0f, 1.0f, 1.0f, 0.95f);
	const FLinearColor Dim(0.8f, 0.85f, 0.9f, 0.85f);
	const FLinearColor Panel(0.0f, 0.02f, 0.05f, 0.45f);

	// Boat info (top left)
	DrawRect(Panel, 20.0f, 20.0f, 470.0f, 96.0f);
	DrawText(Spec.DisplayName.ToString(), White, 32.0f, 28.0f, Large, 1.2f);
	DrawText(FString::Printf(TEXT("%s  |  %s  |  %.1f m  |  %d x engine, %.0f hp  |  %.0f kn max"),
		*UBoatCatalog::CategoryToString(Spec.Category), *Spec.Origin, Spec.LengthM, Spec.EngineCount, Spec.EnginePowerHP, Spec.TopSpeedKnots),
		Dim, 32.0f, 64.0f, Small, 1.0f);
	DrawText(Spec.Description, Dim, 32.0f, 86.0f, Small, 1.0f);

	// Gauges (bottom left)
	const float X = 30.0f;
	const float Y = Canvas->ClipY - 190.0f;
	DrawRect(Panel, X - 10.0f, Y - 10.0f, 360.0f, 180.0f);
	DrawText(FString::Printf(TEXT("%.0f"), Boat->GetSpeedKnots()), White, X, Y, Large, 3.0f);
	DrawText(TEXT("KNOTS"), Dim, X + 170.0f, Y + 30.0f, Small, 1.2f);
	DrawText(FString::Printf(TEXT("%.0f RPM"), Boat->GetRPM()), White, X, Y + 80.0f, Small, 1.4f);

	const float Throttle = Boat->GetThrottle();
	const int32 GearNow = Boat->GetGear();
	const TCHAR* Gear = GearNow > 0 ? TEXT("FWD") : (GearNow < 0 ? TEXT("REV") : TEXT("NEUTRAL"));
	DrawText(FString::Printf(TEXT("%s  %.0f%%"), Gear, Boat->GetPower() * 100.0f), White, X + 170.0f, Y + 80.0f, Small, 1.4f);

	// Lever bar (centre = neutral; manual gears: 0..100% power from the left)
	const float BarX = X;
	const float BarY = Y + 115.0f;
	const float BarW = 330.0f;
	const float Mid = BarX + BarW * 0.5f;
	DrawRect(FLinearColor(1.0f, 1.0f, 1.0f, 0.15f), BarX, BarY, BarW, 10.0f);
	if (Boat->IsManualGears())
	{
		DrawRect(FLinearColor(0.2f, 0.8f, 0.4f, 0.9f), BarX, BarY, BarW * Throttle, 10.0f);
	}
	else
	{
		const float Fill = Throttle * BarW * 0.5f;
		DrawRect(Throttle >= 0.0f ? FLinearColor(0.2f, 0.8f, 0.4f, 0.9f) : FLinearColor(0.9f, 0.4f, 0.2f, 0.9f),
			Fill >= 0.0f ? Mid : Mid + Fill, BarY, FMath::Abs(Fill), 10.0f);
	}

	// Steering indicator
	const float SteerY = BarY + 22.0f;
	DrawRect(FLinearColor(1.0f, 1.0f, 1.0f, 0.15f), BarX, SteerY, BarW, 6.0f);
	DrawRect(FLinearColor(0.3f, 0.7f, 1.0f, 0.95f), Mid + Boat->GetSteer() * BarW * 0.5f - 4.0f, SteerY - 3.0f, 8.0f, 12.0f);

	// Helm panel: ignition, kill switch, trim gauge (next to the gauges)
	const float HX = X + 370.0f;
	DrawRect(Panel, HX - 10.0f, Y - 10.0f, 200.0f, 180.0f);
	const EEngineState ES = Boat->GetEngineState();
	const TCHAR* State = ES == EEngineState::Running ? TEXT("RUNNING") : ES == EEngineState::Cranking ? TEXT("CRANKING") : ES == EEngineState::KeyOn ? TEXT("KEY ON") : TEXT("OFF");
	const FLinearColor StateCol = ES == EEngineState::Running ? FLinearColor(0.3f, 0.95f, 0.5f) : ES == EEngineState::Off ? FLinearColor(0.7f, 0.7f, 0.7f) : FLinearColor(1.0f, 0.8f, 0.3f);
	DrawText(TEXT("ENGINE"), Dim, HX, Y, Small, 1.0f);
	DrawText(State, StateCol, HX, Y + 16.0f, Small, 1.4f);
	DrawText(Boat->IsLanyardAttached() ? TEXT("Lanyard: ON") : TEXT("Lanyard: PULLED"),
		Boat->IsLanyardAttached() ? Dim : FLinearColor(1.0f, 0.35f, 0.3f), HX, Y + 44.0f, Small, 1.0f);
	// Trim gauge: bar from IN to OUT, tilt range shown in orange
	const float Trim = Boat->GetTrimPos();
	DrawText(FString::Printf(TEXT("TRIM %+.0f deg%s"), Boat->GetTrimAngleDeg(), Trim > 1.0f ? TEXT(" (TILT)") : TEXT("")), Dim, HX, Y + 70.0f, Small, 1.0f);
	const float TW = 170.0f;
	DrawRect(FLinearColor(1.0f, 1.0f, 1.0f, 0.15f), HX, Y + 92.0f, TW, 10.0f);
	DrawRect(Trim > 1.0f ? FLinearColor(1.0f, 0.55f, 0.15f, 0.95f) : FLinearColor(0.3f, 0.7f, 1.0f, 0.95f), HX, Y + 92.0f, TW * FMath::Clamp(Trim / 1.6f, 0.0f, 1.0f), 10.0f);
	DrawRect(FLinearColor(1.0f, 1.0f, 1.0f, 0.6f), HX + TW / 1.6f, Y + 89.0f, 2.0f, 16.0f); // top of trim range

	// Helm messages (centre)
	const FString Msg = Boat->GetHelmMessage();
	if (!Msg.IsEmpty())
	{
		float TWd = 0.0f, THt = 0.0f;
		Canvas->StrLen(Small, Msg, TWd, THt);
		TWd *= 1.3f;
		DrawRect(Panel, Canvas->ClipX * 0.5f - TWd * 0.5f - 14.0f, Canvas->ClipY * 0.72f - 8.0f, TWd + 28.0f, 36.0f);
		DrawText(Msg, FLinearColor(1.0f, 0.9f, 0.5f), Canvas->ClipX * 0.5f - TWd * 0.5f, Canvas->ClipY * 0.72f, Small, 1.3f);
	}
	else if (ES == EEngineState::Off)
	{
		const FString Hint = TEXT("Engine off - tap I (D-pad right) for key ON, hold it to start");
		float TWd = 0.0f, THt = 0.0f;
		Canvas->StrLen(Small, Hint, TWd, THt);
		TWd *= 1.2f;
		DrawText(Hint, Dim, Canvas->ClipX * 0.5f - TWd * 0.5f, Canvas->ClipY * 0.72f, Small, 1.2f);
	}

	// Controls (bottom right)
	const float CX = Canvas->ClipX - 520.0f;
	const float CY = Canvas->ClipY - 140.0f;
	DrawText(TEXT("I / D-pad right: key (tap) / start (hold)    K / D-pad left: kill switch"), Dim, CX, CY, Small, 1.0f);
	DrawText(TEXT("W/S, RT/LT or pedals: throttle (single lever)    F N B / A X B: gears"), Dim, CX, CY + 20.0f, Small, 1.0f);
	DrawText(TEXT("PgUp/PgDn, D-pad up/down: trim (keep holding up to tilt)    A/D, stick: steer"), Dim, CX, CY + 40.0f, Small, 1.0f);
	DrawText(TEXT("C / Y: camera    V / R-stick: first person    R / View: reset    Q E / LB RB: boat"), Dim, CX, CY + 60.0f, Small, 1.0f);

	if (!Boat->HasWaterBody())
	{
		DrawText(TEXT("No Water Body in this level: flat sea at Z = 0. Add a Water Body Ocean for real waves."),
			FLinearColor(1.0f, 0.6f, 0.2f, 1.0f), Canvas->ClipX * 0.5f - 330.0f, 20.0f, Small, 1.1f);
	}
}
