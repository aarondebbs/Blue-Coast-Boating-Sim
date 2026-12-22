#pragma once

#include "CoreMinimal.h"
#include <atomic>
#include "Sound/SoundWaveProcedural.h"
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
	FEngineVoice V;
	float Rpm = 0.0f, Load = 0.0f, Thr = 0.0f;
	double CyclePhase = 0.0;   // 0..1 per engine cycle
	double WhinePhase = 0.0, SuperPhase = 0.0, TurbinePhase = 0.0;
	float Lp1 = 0.0f, Lp2 = 0.0f, Lp3 = 0.0f, Hp1 = 0.0f, HpPrev = 0.0f, NoiseLp = 0.0f, Rumble = 0.0f;
	float Res1 = 0.0f, Res1v = 0.0f, Res2 = 0.0f, Res2v = 0.0f;
	TArray<float> CylGain;      // per-cylinder pulse strength (no two cylinders exactly alike)
	TArray<float> CylOffset;    // firing order irregularity (V engines)
	uint32 Rng = 22222u;
	float Frand() { Rng = Rng * 1664525u + 1013904223u; return (float)((Rng >> 8) & 0xFFFF) / 32768.0f - 1.0f; }
	void RebuildVoice();
};
