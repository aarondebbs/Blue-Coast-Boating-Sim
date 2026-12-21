#include "BlueCoastHUD.h"

#include "BoatPawn.h"
#include "Engine/Canvas.h"
#include "Engine/Engine.h"
#include "Engine/Font.h"

void ABlueCoastHUD::DrawHUD()
{
	Super::DrawHUD();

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
	const TCHAR* Gear = Throttle > 0.01f ? TEXT("FWD") : (Throttle < -0.01f ? TEXT("REV") : TEXT("NEUTRAL"));
	DrawText(FString::Printf(TEXT("%s  %.0f%%"), Gear, FMath::Abs(Throttle) * 100.0f), White, X + 170.0f, Y + 80.0f, Small, 1.4f);

	// Throttle bar (centre = neutral)
	const float BarX = X;
	const float BarY = Y + 115.0f;
	const float BarW = 330.0f;
	const float Mid = BarX + BarW * 0.5f;
	DrawRect(FLinearColor(1.0f, 1.0f, 1.0f, 0.15f), BarX, BarY, BarW, 10.0f);
	const float Fill = Throttle * BarW * 0.5f;
	DrawRect(Throttle >= 0.0f ? FLinearColor(0.2f, 0.8f, 0.4f, 0.9f) : FLinearColor(0.9f, 0.4f, 0.2f, 0.9f),
		Fill >= 0.0f ? Mid : Mid + Fill, BarY, FMath::Abs(Fill), 10.0f);

	// Steering indicator
	const float SteerY = BarY + 22.0f;
	DrawRect(FLinearColor(1.0f, 1.0f, 1.0f, 0.15f), BarX, SteerY, BarW, 6.0f);
	DrawRect(FLinearColor(0.3f, 0.7f, 1.0f, 0.95f), Mid + Boat->GetSteer() * BarW * 0.5f - 4.0f, SteerY - 3.0f, 8.0f, 12.0f);

	// Controls (bottom right)
	const float CX = Canvas->ClipX - 430.0f;
	const float CY = Canvas->ClipY - 120.0f;
	DrawText(TEXT("W/S or RT/LT or pedals: throttle    A/D, left stick or wheel: steer"), Dim, CX, CY, Small, 1.0f);
	DrawText(TEXT("Mouse / right stick: look    C / Y: camera    R / View: reset"), Dim, CX, CY + 20.0f, Small, 1.0f);
	DrawText(TEXT("Q / E or LB / RB: change boat"), Dim, CX, CY + 40.0f, Small, 1.0f);

	if (!Boat->HasWaterBody())
	{
		DrawText(TEXT("No Water Body in this level: flat sea at Z = 0. Add a Water Body Ocean for real waves."),
			FLinearColor(1.0f, 0.6f, 0.2f, 1.0f), Canvas->ClipX * 0.5f - 330.0f, 20.0f, Small, 1.1f);
	}
}
