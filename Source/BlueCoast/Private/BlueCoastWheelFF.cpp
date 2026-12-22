#include "BlueCoastWheelFF.h"
#include "HAL/PlatformTime.h"

#if PLATFORM_WINDOWS
#include "Engine/Engine.h"
#include "Engine/GameViewportClient.h"
#include "Framework/Application/SlateApplication.h"
#include "GenericPlatform/GenericWindow.h"
#include "Widgets/SWindow.h"
#include "Windows/AllowWindowsPlatformTypes.h"
#ifndef DIRECTINPUT_VERSION
#define DIRECTINPUT_VERSION 0x0800
#endif
#include <dinput.h>
#include "Windows/HideWindowsPlatformTypes.h"

namespace
{
	struct FFound { GUID Guid; bool bFound = false; TCHAR Name[MAX_PATH]; };

	BOOL CALLBACK EnumWheel(LPCDIDEVICEINSTANCEW Inst, LPVOID Ctx)
	{
		FFound* F = static_cast<FFound*>(Ctx);
		F->Guid = Inst->guidInstance;
		FCString::Strncpy(F->Name, Inst->tszProductName, MAX_PATH);
		F->bFound = true;
		return DIENUM_STOP;
	}

	HWND GameWindow()
	{
		if (GEngine && GEngine->GameViewport)
		{
			TSharedPtr<SWindow> W = GEngine->GameViewport->GetWindow();
			if (W.IsValid() && W->GetNativeWindow().IsValid())
			{
				return static_cast<HWND>(W->GetNativeWindow()->GetOSWindowHandle());
			}
		}
		return nullptr;
	}
}
#endif

FBlueCoastWheelFF& FBlueCoastWheelFF::Get()
{
	static FBlueCoastWheelFF Instance;
	return Instance;
}

bool FBlueCoastWheelFF::Init()
{
#if PLATFORM_WINDOWS
	const HWND Wnd = GameWindow();
	if (!Wnd)
	{
		return false;
	}
	IDirectInput8W* Input = static_cast<IDirectInput8W*>(DI);
	if (!Input)
	{
		if (FAILED(DirectInput8Create(GetModuleHandleW(nullptr), DIRECTINPUT_VERSION, IID_IDirectInput8W, reinterpret_cast<void**>(&Input), nullptr)))
		{
			return false;
		}
		DI = Input;
	}
	FFound Found;
	Input->EnumDevices(DI8DEVCLASS_GAMECTRL, &EnumWheel, &Found, DIEDFL_ATTACHEDONLY | DIEDFL_FORCEFEEDBACK);
	if (!Found.bFound)
	{
		return false;
	}
	IDirectInputDevice8W* Dev = nullptr;
	if (FAILED(Input->CreateDevice(Found.Guid, &Dev, nullptr)))
	{
		return false;
	}
	Device = Dev;
	// Force feedback needs exclusive access; steering/pedals are still read through Raw Input as before.
	if (FAILED(Dev->SetDataFormat(&c_dfDIJoystick2)) || FAILED(Dev->SetCooperativeLevel(Wnd, DISCL_EXCLUSIVE | DISCL_FOREGROUND)))
	{
		Release();
		return false;
	}
	DIPROPDWORD Auto = {};
	Auto.diph.dwSize = sizeof(DIPROPDWORD);
	Auto.diph.dwHeaderSize = sizeof(DIPROPHEADER);
	Auto.diph.dwObj = 0;
	Auto.diph.dwHow = DIPH_DEVICE;
	Auto.dwData = DIPROPAUTOCENTER_OFF; // the game supplies the centring force
	Dev->SetProperty(DIPROP_AUTOCENTER, &Auto.diph);
	if (FAILED(Dev->Acquire()))
	{
		Release();
		return false; // window not in front yet: try again later
	}

	DWORD Axes[1] = { DIJOFS_X };
	LONG Dir[1] = { 0 };
	DICONSTANTFORCE CF = { 0 };
	DIEFFECT E = {};
	E.dwSize = sizeof(DIEFFECT);
	E.dwFlags = DIEFF_CARTESIAN | DIEFF_OBJECTOFFSETS;
	E.dwDuration = INFINITE;
	E.dwGain = DI_FFNOMINALMAX;
	E.dwTriggerButton = DIEB_NOTRIGGER;
	E.cAxes = 1;
	E.rgdwAxes = Axes;
	E.rglDirection = Dir;
	E.cbTypeSpecificParams = sizeof(CF);
	E.lpvTypeSpecificParams = &CF;
	IDirectInputEffect* Fx = nullptr;
	if (SUCCEEDED(Dev->CreateEffect(GUID_ConstantForce, &E, &Fx, nullptr)))
	{
		Constant = Fx;
		Fx->Start(1, 0);
	}
	DIPERIODIC Per = { 0, 0, 0, 25000 };
	E.cbTypeSpecificParams = sizeof(Per);
	E.lpvTypeSpecificParams = &Per;
	Fx = nullptr;
	if (SUCCEEDED(Dev->CreateEffect(GUID_Sine, &E, &Fx, nullptr)))
	{
		Sine = Fx;
		Fx->Start(1, 0);
	}
	if (!Constant)
	{
		Release();
		return false;
	}
	DeviceName = Found.Name;
	bReady = true;
	UE_LOG(LogTemp, Log, TEXT("BlueCoast: force feedback on '%s'"), *DeviceName);
	return true;
#else
	return false;
#endif
}

void FBlueCoastWheelFF::Update(float Torque, float Vibration, float VibHz)
{
#if PLATFORM_WINDOWS
	if (!bReady)
	{
		const double Now = FPlatformTime::Seconds();
		if (Now < NextTry)
		{
			return;
		}
		NextTry = Now + 3.0;
		if (!Init())
		{
			return;
		}
	}
	IDirectInputDevice8W* Dev = static_cast<IDirectInputDevice8W*>(Device);
	Dev->Poll();
	DWORD Axes[1] = { DIJOFS_X };
	LONG Dir[1] = { 0 };
	DIEFFECT E = {};
	E.dwSize = sizeof(DIEFFECT);
	E.dwFlags = DIEFF_CARTESIAN | DIEFF_OBJECTOFFSETS;
	E.cAxes = 1;
	E.rgdwAxes = Axes;
	E.rglDirection = Dir;

	DICONSTANTFORCE CF = { FMath::RoundToInt(FMath::Clamp(Torque, -1.0f, 1.0f) * DI_FFNOMINALMAX) };
	E.cbTypeSpecificParams = sizeof(CF);
	E.lpvTypeSpecificParams = &CF;
	HRESULT Hr = static_cast<IDirectInputEffect*>(Constant)->SetParameters(&E, DIEP_TYPESPECIFICPARAMS | DIEP_START);
	if (Hr == DIERR_INPUTLOST || Hr == DIERR_NOTACQUIRED || Hr == DIERR_NOTEXCLUSIVEACQUIRED)
	{
		// game lost focus and came back: take the wheel again (effects restart with DIEP_START)
		if (FAILED(Dev->Acquire()))
		{
			return;
		}
		static_cast<IDirectInputEffect*>(Constant)->SetParameters(&E, DIEP_TYPESPECIFICPARAMS | DIEP_START);
	}
	if (Sine)
	{
		DIPERIODIC Per = {};
		Per.dwMagnitude = static_cast<DWORD>(FMath::Clamp(Vibration, 0.0f, 1.0f) * DI_FFNOMINALMAX);
		Per.dwPeriod = static_cast<DWORD>(1000000.0f / FMath::Clamp(VibHz, 5.0f, 120.0f));
		E.cbTypeSpecificParams = sizeof(Per);
		E.lpvTypeSpecificParams = &Per;
		static_cast<IDirectInputEffect*>(Sine)->SetParameters(&E, DIEP_TYPESPECIFICPARAMS | DIEP_START);
	}
#endif
}

void FBlueCoastWheelFF::Stop()
{
	Release();
	NextTry = 0.0;
}

void FBlueCoastWheelFF::Release()
{
#if PLATFORM_WINDOWS
	if (IDirectInputEffect* Fx = static_cast<IDirectInputEffect*>(Constant)) { Fx->Stop(); Fx->Release(); }
	if (IDirectInputEffect* Fx = static_cast<IDirectInputEffect*>(Sine)) { Fx->Stop(); Fx->Release(); }
	if (IDirectInputDevice8W* Dev = static_cast<IDirectInputDevice8W*>(Device)) { Dev->Unacquire(); Dev->Release(); }
#endif
	Constant = Sine = Device = nullptr;
	bReady = false;
}
