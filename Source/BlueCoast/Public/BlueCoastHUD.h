#pragma once

#include "CoreMinimal.h"
#include "GameFramework/HUD.h"
#include "BlueCoastHUD.generated.h"

/** Speedometer, tachometer, throttle and boat info. */
UCLASS()
class BLUECOAST_API ABlueCoastHUD : public AHUD
{
	GENERATED_BODY()

public:
	virtual void DrawHUD() override;
};
