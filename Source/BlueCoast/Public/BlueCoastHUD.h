#pragma once

#include "CoreMinimal.h"
#include "GameFramework/HUD.h"
#include "BlueCoastHUD.generated.h"

class ABoatPawn;
class ABlueCoastLocations;
class ABlueCoastPlayerController;
class UTexture2D;

/**
 * Driving HUD.
 *  Clean (default): minimap bottom-left (chart, places, other boats, waypoint and GPS line, heading),
 *  one round tachometer with speed, gear and trim bottom-right, small helm status chips.
 *  Full dash (H, and always in first person): marine instruments - tach, speedo, trim and depth sounder.
 *  Arrival banners when you reach a port, beach or slipway. F1 shows the controls.
 */
UCLASS()
class BLUECOAST_API ABlueCoastHUD : public AHUD
{
	GENERATED_BODY()

public:
	virtual void DrawHUD() override;

private:
	void DrawMinimap(const ABoatPawn* Boat, const ABlueCoastPlayerController* PC, float X, float Y, float Size);
	void DrawTach(const ABoatPawn* Boat, float CX, float CY, float R);
	void DrawDash(const ABoatPawn* Boat, float Y);
	void DrawGauge(float CX, float CY, float R, float Frac, const FString& Value, const FString& Label, const FLinearColor& Color, const TArray<float>& Ticks);
	void DrawArc(float CX, float CY, float R, float StartDeg, float EndDeg, float Thickness, const FLinearColor& Color, int32 Segments = 40);
	void DrawLine(const FVector2D& A, const FVector2D& B, float Thickness, const FLinearColor& Color);
	void DrawTextC(const FString& Text, float CX, float Y, const FLinearColor& Color, float Scale, bool bLarge);
	void DrawArrival(const ABoatPawn* Boat);
	void DrawHelp();
	float MeasureDepthM(const ABoatPawn* Boat);
	ABlueCoastLocations* GetLocations();

	UPROPERTY() TObjectPtr<UTexture2D> ChartTexture;
	bool bTriedChart = false;
	TWeakObjectPtr<ABlueCoastLocations> LocationsActor;

	FString ArrivalId;
	FString ArrivalTitle;
	FString ArrivalSub;
	double ArrivalTime = -100.0;
	float DepthM = -1.0f;
	double NextDepthTime = 0.0;
	float SmoothSpeed = 0.0f;
};
