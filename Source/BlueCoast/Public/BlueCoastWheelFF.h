#pragma once

#include "CoreMinimal.h"

/**
 * Steering-wheel force feedback (Windows, DirectInput 8). Finds the first attached force-feedback game controller
 * (Logitech, Thrustmaster, Fanatec and other wheels), turns its own auto-centring off and drives two effects:
 *  - a constant force: the torque the helm puts back through the wheel (self-centring that grows with speed),
 *  - a sine vibration: engine buzz and wave slams.
 * Keeps retrying while no wheel is found, so a wheel plugged in during play is picked up.
 */
class BLUECOAST_API FBlueCoastWheelFF
{
public:
	static FBlueCoastWheelFF& Get();

	/** Torque -1..1 (positive pushes the wheel to the right); Vibration 0..1 at Hz. Call every frame. */
	void Update(float Torque, float Vibration, float VibHz);
	/** Releases the wheel (all forces off). */
	void Stop();
	bool HasWheel() const { return bReady; }
	const FString& GetDeviceName() const { return DeviceName; }

private:
	bool Init();
	void Release();
	void* DI = nullptr;      // IDirectInput8W
	void* Device = nullptr;  // IDirectInputDevice8W
	void* Constant = nullptr; // IDirectInputEffect
	void* Sine = nullptr;     // IDirectInputEffect
	bool bReady = false;
	double NextTry = 0.0;
	FString DeviceName;
};
