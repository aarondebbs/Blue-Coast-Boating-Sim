#pragma once

#include "CoreMinimal.h"
#include <atomic>
#include "Sound/SoundWaveProcedural.h"
#include "EnginePhysicsSim.h"
#include "EngineSynthWave.generated.h"

/** Character of one engine, taken from its catalog entry. Each fitted engine sounds different. */
struct FEngineVoice
{
	int32 Cylinders = 4;
	int32 Stroke = 4;          // 2 or 4
	bool bVee = false;         // cross-plane V: uneven firing, burble
	bool bSupercharged = false;
	bool bElectric = false;
	int32 Kind = 0;            // 0 outboard, 1 sterndrive, 2 inboard, 3 jet
	float Hp = 150.0f;
	int32 EngineCount = 1;
	uint32 Seed = 1;
	float IdleRpm = 700.0f;
	float MaxRpm = 6000.0f;
	bool bCarbTwoStroke = false;   // carburetted 2-stroke: rich, uneven "4-stroking" burble at idle
	/** Sound family: 0 general, 1 direct-injected two-stroke V6 (compressor whine, injector clatter, high scream),
	 *  2 two-stroke V4 (deep rich growl, lumpy carb idle), 3 inline-3 two-stroke ("ring-ding" buzz),
	 *  4 four-stroke outboard (smooth, muffled, intake and gear whine). */
	int32 Character = 0;
	/** Maker's "house sound" on top of the family (fictional brands, voiced after real-world makers' traits):
	 *  0 neutral, 1 raspy and aggressive (Apex, Tidewell, Velocita), 2 smooth and refined (Kaizen),
	 *  3 deep, throaty "honk" (Riptide), 4 quiet, gear-whine forward (SouthernCross, Nordkraft). */
	int32 House = 0;
	/** true: the previous pulse-and-filter voice instead of the physical engine model (cvar bc.Audio.ClassicEngine) */
	bool bClassicSynth = false;
	/** cheaper physics for boats other than the player's */
	bool bLowDetail = false;
};

/**
 * Engine sound made in code while it plays (no sound files). Firing pulses at the real firing frequency
 * (rpm/60 * cylinders / (stroke/2)), shaped by the exhaust (outboard through the prop hub, sterndrive / inboard
 * wet exhaust with a deep burble, jet with a turbine whine and water roar), intake hiss, gear whine and a
 * supercharger whine. Rpm and load are set from the game thread; the audio thread reads them.
 */
UCLASS()
class BLUECOAST_API UEngineSynthWave : public USoundWaveProcedural
{
	GENERATED_BODY()
public:
	UEngineSynthWave(const FObjectInitializer& ObjectInitializer);

	void SetVoice(const FEngineVoice& InVoice);
	void SetState(float Rpm, float Load, float Throttle);

	virtual int32 OnGeneratePCMAudio(TArray<uint8>& OutAudio, int32 NumSamples) override;

private:
	FEngineVoice Voice;
	std::atomic<float> TargetRpm { 0.0f };
	std::atomic<float> TargetLoad { 0.0f };
	std::atomic<float> TargetThrottle { 0.0f };
	std::atomic<bool> bVoiceDirty { true };
	FCriticalSection VoiceLock;

	// audio-thread state
	static constexpr int32 MaxEngines = 4;
	static constexpr int32 MaxCyl = 12;
	static constexpr int32 PipeLen = 2048;
	struct FEngineState
	{
		double CyclePhase = 0.0;           // 0..1 per engine cycle
		float Detune = 0.0f, Drift = 0.0f; // twin engines never run at exactly the same rpm: they beat
		float CylAmp[MaxCyl] = {};         // this firing's strength (cycle-to-cycle combustion variation)
		float CylAgePrev[MaxCyl] = {};
		bool CylFired[MaxCyl] = {};
		float CylJit[MaxCyl] = {};         // this firing's timing scatter (s): no engine fires like a metronome
		int32 CylSkip[MaxCyl] = {};        // carb two-stroke idle: a wet cylinder skips a few cycles in a row
		float RaspLp = 0.0f;               // combustion roughness noise shaping each pulse
		double HuntPhase = 0.0;            // idle speed hunting (carb engines lope)
		float Pipe[PipeLen] = {};          // exhaust pipe: travelling pressure wave, reflected at the open end
		int32 PipePos = 0;
		float PipeLp = 0.0f;
		float Lp1 = 0.0f, Lp2 = 0.0f, Res1 = 0.0f, Res1v = 0.0f, Res2 = 0.0f, Res2v = 0.0f, Rumble = 0.0f;
	};
	FEngineState Eng[MaxEngines];
	FEnginePhysSim Phys[MaxEngines];   // physical engine model, one per engine
	bool bPhys = false;
	float TickLp = 0.0f, TickLp2 = 0.0f, TickLp3 = 0.0f, Bubble2 = 0.0f;
	FEngineVoice V;
	float Rpm = 0.0f, Load = 0.0f, Thr = 0.0f, ThrPrev = 0.0f;
	double WhinePhase = 0.0, SuperPhase = 0.0, TurbinePhase = 0.0, TickPhase = 0.0, CompPhase = 0.0, InjPhase = 0.0;
	float InjEnv = 0.0f, RingLp = 0.0f;
	double ChirpPhase = 0.0, ChirpTone = 0.0;
	double DrivePhase = 0.0;
	float DriveWob = 0.0f;
	float ChirpEnv = 0.0f, RoarLp = 0.0f, RoarLp2 = 0.0f, RaspLp = 0.0f;
	float Lp3 = 0.0f, Hp1 = 0.0f, HpPrev = 0.0f, NoiseLp = 0.0f, Bubble = 0.0f, BubbleEnv = 0.0f, TickEnv = 0.0f;
	float LimiterCut = 0.0f;
	int32 PipeDelay = 120;
	TArray<float> CylGain;      // per-cylinder pulse strength (no two cylinders exactly alike)
	TArray<float> CylOffset;    // firing order irregularity (V engines)
	bool bClassicI4 = false;    // small four-stroke outboard: the reference voice, left as it is
	float CompEnv = 0.0f, CompLp = 0.0f, ChirpNoise = 0.0f, WhineLp = 0.0f, WhineLp2 = 0.0f;
	uint32 Rng = 22222u;
	float Frand() { Rng = Rng * 1664525u + 1013904223u; return (float)((Rng >> 8) & 0xFFFF) / 32768.0f - 1.0f; }
	void RebuildVoice();
};
